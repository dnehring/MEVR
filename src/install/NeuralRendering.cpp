// SPDX-License-Identifier: MIT
#include "install/NeuralRendering.hpp"

#include "install/Http.hpp"

#include <Windows.h>
#include <dxgi1_2.h>
#include <objbase.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>

namespace mevr::install::neural {
namespace {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

constexpr char kArchiveUrl[] = "https://github.com/NVIDIAGameWorks/rtx-remix/releases/download/remix-1.6.1/"
    "rtx-remix-for-x64-games-release-remix-1.6.1.zip";
constexpr char kArchiveHash[] = "7dd1d44492a609050e44b0e3581cec31135d1ed88b4a91123b4faae91955716a";
constexpr std::uint64_t kArchiveSize = 557087446;
constexpr char kModelMember[] = "nvngx_dlssnr.dll";
constexpr char kModel[] = "nvngx_dlssnr.dll";
constexpr char kModelHash[] = "2bc19bc09a7b89dd44f73e2ac0108fcc586e2154bdd0830f242f4f040e28789f";
constexpr std::uint64_t kModelSize = 266424944;
constexpr std::array kFiles{
    "CheekyFoveatedDLSSRuntime.dll", "CheekyOpenXRLayer.dll", "Cheeky-LICENSE.txt", "Cheeky-SOURCE.txt",
    "XR_APILAYER_CHEEKY_foveated_dlss.json"};
constexpr char kSettings[] = "CheekyFoveatedDLSS.ini";
constexpr char kDefaults[] = "[CheekyFoveatedDLSS]\nSchemaVersion=1\nEnabled=0\nFgEnabled=0\n"
    "NrEnabled=0\nNrProcessingOrder=2\n";

fs::path PayloadDir(Payload const& payload) { return payload.dir / L"neural-rendering"; }
std::string Target(Layout const& layout) { return layout.Paths().asi + "/MEVR-NeuralRendering/"; }

bool VerifiedModel(fs::path const& path) {
    std::error_code ec;
    return fs::file_size(path, ec) == kModelSize && Sha256File(path) == kModelHash;
}
} // namespace

bool EligibleGpu() {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, &adapter))) return false;
        DXGI_ADAPTER_DESC1 d{};
        if (SUCCEEDED(adapter->GetDesc1(&d)) && d.VendorId == 0x10de && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
            std::wstring_view(d.Description).find(L"RTX 50") != std::wstring_view::npos) return true;
    }
}

bool HasPayload(Payload const& payload) {
    auto const dir = PayloadDir(payload);
    return std::ranges::all_of(kFiles, [&](char const* file) {
        std::error_code ec;
        return fs::is_regular_file(dir / file, ec);
    });
}

bool HasInstalledFiles(Transaction const& tx) {
    return std::ranges::any_of(tx.Data().files, [](FileEntry const& file) { return file.content == kContent; });
}

bool NeedsInstall(Transaction const& tx, bool deep, Payload const* payload) {
    auto const target = Target(tx.Where());
    std::error_code ec;
    if (!fs::is_regular_file(tx.Where().Full(target + kSettings), ec)) return true;
    auto current = [&](char const* file) {
        auto const entry = tx.Data().Find(target + file);
        if (!entry || entry->content != kContent) return false;
        if (std::string_view(file) == kModel) return entry->sha256 == kModelHash;
        return !payload || entry->sha256 == Sha256File(PayloadDir(*payload) / file);
    };
    return !current(kModel) || !std::ranges::all_of(kFiles, current) || !tx.VerifyContent(kContent, deep).empty();
}

Bundle::~Bundle() {
    if (!workspace_.empty()) {
        std::error_code ec;
        fs::remove_all(workspace_, ec);
    }
}

std::string Bundle::Prepare(Payload const& payload, updates::Progress const& progress, std::atomic<bool> const* cancel) {
    if (!HasPayload(payload)) return "This Setup package is missing the Cheeky Neural Rendering files.";
    auto cancelled = [&] { return cancel && cancel->load(); };
    if (cancelled()) return "Neural Rendering download cancelled.";
    auto const local = LocalDataDir();
    if (local.empty()) return "Couldn't find the Neural Rendering download cache.";
    GUID id{};
    wchar_t guid[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, guid, 40)) return "Couldn't create a download workspace.";
    try {
        auto const cache = local / L"neural-rendering-downloads";
        auto const cached = cache / (std::string(kModelHash) + ".dll");
        fs::create_directories(cache);
        auto const workspace = cache / guid;
        if (!fs::create_directory(workspace)) return "Couldn't create a fresh Neural Rendering download workspace.";
        workspace_ = workspace;
        model_ = workspace_ / kModel;
        if (progress) progress("Checking the NVIDIA Neural Rendering runtime cache", 0);
        std::error_code ec;
        if (fs::copy_file(cached, model_, ec) && VerifiedModel(model_)) {
            if (cancelled()) return "Neural Rendering download cancelled.";
            if (progress) progress("Using the verified NVIDIA Neural Rendering runtime", 100);
            return {};
        }
        fs::remove(model_, ec);
        auto const archive = workspace_ / L"nvidia.zip";
        if (progress) progress("Downloading the Neural Rendering runtime from NVIDIA", 0);
        auto const error = http::Download(kArchiveUrl, archive, [&](http::Progress const& p) {
            if (progress) progress("Downloading from NVIDIA (" + http::SizeText(p.received) + " / " +
                http::SizeText(kArchiveSize) + ")", static_cast<int>(std::min<std::uint64_t>(80, p.received * 80 / kArchiveSize)));
        }, cancel, {kArchiveSize, kArchiveHash});
        if (cancelled()) return "Neural Rendering download cancelled.";
        if (!error.empty()) return "Couldn't download the NVIDIA Neural Rendering runtime. " + error;
        if (progress) progress("Extracting and verifying the NVIDIA Neural Rendering runtime", 85);
        auto const unpack = workspace_ / L"nvidia";
        auto const extraction = updates::ExtractVerifiedZip(archive, unpack, cancel, kModelMember);
        if (cancelled()) return "Neural Rendering download cancelled.";
        if (!extraction.empty()) return extraction;
        auto const extracted = unpack / kModelMember;
        if (!VerifiedModel(extracted)) return "The extracted NVIDIA Neural Rendering DLL failed verification.";
        if (cancelled()) return "Neural Rendering download cancelled.";
        auto moveRetrying = [](fs::path const& from, fs::path const& to) {
            static constexpr DWORD kWaitsMs[] = {0, 10, 20, 40, 80, 160, 320, 640};
            for (DWORD const wait : kWaitsMs) {
                if (wait != 0) Sleep(wait);
                if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) != FALSE) {
                    return true;
                }
                DWORD const err = GetLastError();
                if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION && err != ERROR_LOCK_VIOLATION) {
                    break;
                }
            }
            return false;
        };
        if (!moveRetrying(extracted, model_)) {
            return "Couldn't stage the extracted NVIDIA Neural Rendering DLL.";
        }
        auto const candidate = workspace_ / L"cache.dll";
        if (fs::copy_file(model_, candidate, fs::copy_options::overwrite_existing, ec)) {
            (void)moveRetrying(candidate, cached);
        }
        if (progress) progress("NVIDIA Neural Rendering runtime verified", 100);
        return {};
    } catch (std::exception const& e) {
        return "Couldn't prepare Neural Rendering. " + std::string(e.what());
    }
}

bool Bundle::Install(Transaction& tx, Payload const& payload) {
    auto const target = Target(tx.Where());
    auto const dir = PayloadDir(payload);
    if (!tx.WriteIfMissing(target + kSettings, kDefaults, true)) return false;
    if (!tx.PlaceIn(model_, target + kModel, kModelHash, kContent)) return false;
    // Install the layer manifest last so an interrupted first install stays inactive.
    for (auto const* file : kFiles) {
        if (!tx.CopyIn(dir / file, target + file, false, kContent)) return false;
    }
    return true;
}
} // namespace mevr::install::neural

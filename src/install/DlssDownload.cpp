// SPDX-License-Identifier: MIT
#include "install/DlssDownload.hpp"

#include "core/Json.hpp"
#include "install/Http.hpp"

#include <Windows.h>
#include <objbase.h>

#include <algorithm>
#include <exception>

namespace mevr::install {
namespace {
namespace fs = std::filesystem;

struct DownloadList {
    std::string version;
    std::string productVersion;
    std::string tag;  // the GitHub release holding the ZIPs: dlss-v<version> since 0.5.2, v<version> before
    http::Expect runtime, renderer;
};

http::Expect ArchiveInfo(json::Value const& entry) {
    auto const size = entry.Number("size");
    auto const hash = entry.String("sha256");
    if (size <= 0 || size > (256ull << 20) || hash.size() != 64 ||
        hash.find_first_not_of("0123456789abcdef") != std::string::npos) return {};
    return {static_cast<std::uint64_t>(size), hash};
}

std::optional<DownloadList> ReadDownloads(Payload const& payload, GameId game) {
    auto const file = payload.dir / L"dlss-downloads.json";
    std::error_code ec;
    if (fs::file_size(file, ec) > 16 * 1024 || ec) return std::nullopt;
    auto const text = ReadFile(file);
    auto const index = text ? json::Parse(*text, json::ParseOptions{.rejectDuplicateKeys = true, .integerNumbersOnly = true})
                            : std::nullopt;
    if (!index || index->Number("schema") != 1) return std::nullopt;
    auto const productVersion = index->String("productVersion");
    auto const version = index->String("version");
    if (version.empty() || version != updates::PackageVersion("v" + version) || !productVersion.starts_with(version + "+") ||
        detect::ReadIdentity(payload.Asi(game)).productVersion != productVersion) return std::nullopt;
    // The ZIPs' release: its own pre-release (dlss-v<version>) when the list names it, else the code's tag (0.5.1's lists).
    auto tag = index->String("tag");
    if (tag.empty()) tag = "v" + version;
    if (tag != "v" + version && tag != "dlss-v" + version) return std::nullopt;
    auto const runtime = ArchiveInfo(index->Get("runtime"));
    auto const renderer = ArchiveInfo(index->Get("games").Get(Spec(game).key));
    if (runtime.size == 0 || renderer.size == 0) return std::nullopt;
    return DownloadList{version, productVersion, tag, runtime, renderer};
}

std::string PrepareArchive(std::string const& url, std::string const& label, http::Expect const& expected,
    fs::path const& workspace, fs::path const& unpack, updates::Progress const& progress, std::atomic<bool> const* cancel) {
    auto const archive = workspace / L"download.zip";
    auto const cached = workspace.parent_path() / (expected.sha256 + ".zip");
    std::error_code ec;
    bool const cacheHit = fs::file_size(cached, ec) == expected.size && fs::copy_file(cached, archive, ec) &&
        fs::file_size(archive, ec) == expected.size && Sha256File(archive) == expected.sha256;
    if (!cacheHit) {
        fs::remove(archive, ec);
        if (progress) progress("Downloading " + label, 0);
        auto const error = http::Download(url, archive, [&](http::Progress const& p) {
            if (progress) progress("Downloading " + label + " (" + http::SizeText(p.received) + " / " +
                http::SizeText(expected.size) + ")", static_cast<int>(std::min<std::uint64_t>(80, p.received * 80 / expected.size)));
        }, cancel, expected);
        if (!error.empty()) return "Couldn't download " + label + ". " + error;
    }
    if (cancel && cancel->load()) return "DLSS download cancelled.";
    if (progress) progress("Unpacking " + label, 85);
    auto const error = updates::ExtractVerifiedZip(archive, unpack, cancel);
    if (cancel && cancel->load()) return "DLSS download cancelled.";
    if (!error.empty()) return error;
    if (cacheHit || !MoveFileExW(archive.c_str(), cached.c_str(), MOVEFILE_REPLACE_EXISTING)) fs::remove(archive, ec);
    return {};
}
} // namespace

bool Payload::CanInstallDlss(GameId game) const {
    return HasDlss(game) || ReadDownloads(*this, game).has_value();
}

DlssDownload::~DlssDownload() {
    if (!workspace_.empty()) {
        std::error_code ec;
        fs::remove_all(workspace_, ec);
    }
}

std::string DlssDownload::Prepare(Payload& payload, GameId game, updates::Progress const& progress,
    std::atomic<bool> const* cancel) {
    if (payload.HasDlss(game)) return {};
    auto const list = ReadDownloads(payload, game);
    if (!list) return "The selected game's DLSS component requires the complete DLSS-enabled setup package.";
    if (cancel && cancel->load()) return "DLSS download cancelled.";
    auto const local = LocalDataDir();
    if (local.empty()) return "Couldn't find the DLSS download cache folder.";
    GUID id{};
    wchar_t guid[40]{};
    if (FAILED(CoCreateGuid(&id)) || StringFromGUID2(id, guid, 40) == 0) return "Couldn't create a DLSS download workspace.";

    try {
        auto const directory = local / L"dlss-downloads" / guid;
        fs::create_directories(directory.parent_path());
        if (!fs::create_directory(directory)) return "Couldn't create a fresh DLSS download workspace.";
        workspace_ = directory;
        auto const prefix = std::string(updates::kDefaultRepo) + "/releases/download/" + list->tag +
            "/MEVR-" + list->version + "-DLSS-";
        auto error = PrepareArchive(prefix + "Runtime.zip", "the NVIDIA DLSS runtime", list->runtime,
            workspace_, workspace_ / L"runtime", progress, cancel);
        if (error.empty()) {
            error = PrepareArchive(prefix + Spec(game).key + ".zip", std::string("the DLSS renderer for ") + Spec(game).name,
                list->renderer, workspace_, workspace_ / L"renderer", progress, cancel);
        }
        if (!error.empty()) return error;
        payload.dlssRuntimeDir = workspace_ / L"runtime";
        payload.dlssHostDir = workspace_ / L"renderer";
        if (!payload.HasDlss(game) || detect::ReadIdentity(payload.DlssAsi(game)).productVersion != list->productVersion)
            return "The verified DLSS download is incomplete or doesn't match the release's renderer.";
        return {};
    } catch (std::exception const& e) {
        return "Couldn't prepare the DLSS component. " + std::string(e.what());
    }
}

} // namespace mevr::install

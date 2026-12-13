// SPDX-License-Identifier: MIT
#include "install/DlssDownload.hpp"

#include "install/Downloads.hpp"
#include "install/Http.hpp"

#include <Windows.h>
#include <objbase.h>

#include <algorithm>
#include <exception>

namespace mevr::install {
namespace {
namespace fs = std::filesystem;

constexpr std::uint64_t kMaxArchive = 256ull << 20;

// The DLSS pin of the release's add-ons (install/Downloads: payload\downloads.json): MEVR-DLSS.zip of the release dlss-<N>
// (since 0.5.5 the plugin and NVIDIA's runtime, the same for every game and every code version that speaks its interface).
std::optional<downloads::Asset> ReadDownloads(Payload const& payload, GameId game) {
    if (!payload.Has(game)) return std::nullopt;
    auto const list = downloads::Read(payload.dir);
    if (!list || !list->dlss || list->dlss->size > kMaxArchive) return std::nullopt;
    return list->dlss;
}

std::string PrepareArchive(std::string const& url, std::string const& label, downloads::Asset const& asset,
    fs::path const& workspace, fs::path const& unpack, updates::Progress const& progress, std::atomic<bool> const* cancel) {
    http::Expect const expected{asset.size, asset.sha256};
    if (url.empty()) return "The DLSS download's address isn't valid.";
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
    auto const pin = ReadDownloads(payload, game);
    if (!pin) return "This release doesn't name a DLSS component to download.";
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
        auto const error = PrepareArchive(downloads::Url(updates::kDefaultRepo, *pin), "NVIDIA DLSS (" + pin->tag + ")", *pin,
            workspace_, workspace_ / L"dlss", progress, cancel);
        if (!error.empty()) return error;
        payload.dlssDir = workspace_ / L"dlss";
        if (!payload.HasDlss(game)) return "The verified DLSS download is incomplete (no MEVR-DLSS.dll or nvngx_dlss.dll).";
        return {};
    } catch (std::exception const& e) {
        return "Couldn't prepare the DLSS component. " + std::string(e.what());
    }
}

} // namespace mevr::install

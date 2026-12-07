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

struct DownloadList {
    std::string productVersion;
    downloads::Asset runtime, renderer;
};

constexpr std::uint64_t kMaxArchive = 256ull << 20;

// The DLSS section of the release's pinned add-ons (install/Downloads: payload\downloads.json, its tag dlss-v<version>),
// for a game whose renderer it has and whose main build is the one the list was made with.
std::optional<DownloadList> ReadDownloads(Payload const& payload, GameId game) {
    auto const list = downloads::Read(payload.dir);
    if (!list || !list->dlss || detect::ReadIdentity(payload.Asi(game)).productVersion != list->productVersion) return std::nullopt;
    auto const renderer = list->dlss->games.find(game);
    if (renderer == list->dlss->games.end() || list->dlss->runtime.size > kMaxArchive || renderer->second.size > kMaxArchive)
        return std::nullopt;
    return DownloadList{list->productVersion, list->dlss->runtime, renderer->second};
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
        auto error = PrepareArchive(downloads::Url(updates::kDefaultRepo, list->runtime), "the NVIDIA DLSS runtime", list->runtime,
            workspace_, workspace_ / L"runtime", progress, cancel);
        if (error.empty()) {
            error = PrepareArchive(downloads::Url(updates::kDefaultRepo, list->renderer),
                std::string("the DLSS renderer for ") + Spec(game).name, list->renderer, workspace_, workspace_ / L"renderer", progress, cancel);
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

// SPDX-License-Identifier: MIT
// The release's pinned add-ons (payload\downloads.json, since 0.5.3): every file MEVR Setup may download from this mod's
// GitHub releases, named by its release tag and file name and pinned by size and SHA-256 when the release was packaged.
// Setup trusts these pins, never a release's asset listing at download time (the owner, 2026-12-06):
//
//   { "schema": 1, "version": "0.5.5", "productVersion": "0.5.5+<commit>",
//     "dlss":       { "tag": "dlss-1", "name": "MEVR-DLSS.zip", "size": N, "sha256": "..." },
//     "squadmates": { "tag": "squadmates-v2", "games": {"LE1": {"name": "MEVR-Squadmates-LE1.zip", "size": N, "sha256": "..."}} },
//     "voiceModel": { "tag": "voice-model-1", "name": "model.gguf", "size": N, "sha256": "..." } }
//
// Since 0.5.5 DLSS is a content pack like the squadmates and the voice model: the plugin MEVR-DLSS.dll and NVIDIA's
// nvngx_dlss.dll in one ZIP of its own release dlss-<N> (tools/package-dlss.ps1), which every game's ordinary host loads
// from ASI\ngx\ (plugin/DlssLoader.cpp); a code release pins the newest. Until 0.5.4 DLSS was whole renderers built with each
// code release (dlss-v<version>): those lists don't parse here, and an install of one moves to the plugin at its update.
// Every section is optional.
#pragma once

#include "install/Game.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace mevr::install::downloads {

inline constexpr char kFile[] = "downloads.json";

struct Asset {
    std::string tag;   // the GitHub release
    std::string name;  // the file in it
    std::uint64_t size = 0;
    std::string sha256;  // lowercase hex
    bool Valid() const;
};

inline constexpr char kDlssArchive[] = "MEVR-DLSS.zip";

struct Manifest {
    std::string version;         // "0.5.5"
    std::string productVersion;  // "0.5.5+<commit>": the main build's
    std::optional<Asset> dlss;   // MEVR-DLSS.zip in the release dlss-<N>
    std::optional<std::string> squadmatesTag;
    std::map<GameId, Asset> squadmates;
    std::optional<Asset> voiceModel;
};

// Parses a downloads.json; nullopt when it isn't one (any pin malformed: the whole file is refused, never half of it).
std::optional<Manifest> Parse(std::string_view text);
// payloadDir\downloads.json; nullopt when missing or not valid.
std::optional<Manifest> Read(std::filesystem::path const& payloadDir);
// For a running MEVR Setup: the downloaded release's (exeDir\payload\downloads.json), else the one Install put next to the
// game's copy of Setup (ASI\downloads.json, the in-game Optional content's).
std::optional<Manifest> ForSetup(std::filesystem::path const& exeDir);
// This game's pinned squadmate pack in ForSetup(exeDir); nullopt when there's none.
std::optional<Asset> SquadmatePin(std::filesystem::path const& exeDir, GameId game);
// https://github.com/<owner>/<repo>/releases/download/<tag>/<name> for a repository page (updates::kDefaultRepo or
// [Update] repo); empty when the repository or the asset isn't plain.
std::string Url(std::string_view repoUrl, Asset const& asset);

} // namespace mevr::install::downloads

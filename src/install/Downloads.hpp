// SPDX-License-Identifier: MIT
// The release's pinned add-ons (payload\downloads.json, since 0.5.3): every file MEVR Setup may download from this mod's
// GitHub releases, named by its release tag and file name and pinned by size and SHA-256 when the release was packaged.
// Setup trusts these pins, never a release's asset listing at download time (the owner, 2026-12-06):
//
//   { "schema": 1, "version": "0.5.3", "productVersion": "0.5.3+<commit>",
//     "dlss":       { "tag": "dlss-v0.5.3", "runtime": {"size": N, "sha256": "..."}, "games": {"LE1": {...}, ...} },
//     "squadmates": { "tag": "squadmates-v2", "games": {"LE1": {"name": "MEVR-Squadmates-LE1.zip", "size": N, "sha256": "..."}} },
//     "voiceModel": { "tag": "voice-model-1", "name": "model.gguf", "size": N, "sha256": "..." } }
//
// DLSS is built with the code (one pre-release per code release, its renderer's build the main one's); the squadmates and the
// voice model are content packs with their own tags, which a code release pins. Every section is optional.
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

struct Dlss {
    std::string tag;
    Asset runtime;
    std::map<GameId, Asset> games;  // the renderer per game
};

struct Manifest {
    std::string version;         // "0.5.3"
    std::string productVersion;  // "0.5.3+<commit>": the main build's (DLSS's renderer must carry the same)
    std::optional<Dlss> dlss;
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

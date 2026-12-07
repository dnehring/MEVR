// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/SettingsKeys.hpp"

#include <array>
#include <filesystem>
#include <string_view>

namespace mevr::voice::assets {

inline std::filesystem::path SharedDir() {
    auto const settings = vr::settings_file::DefaultPath();
    return settings.empty() ? std::filesystem::path{} : settings.parent_path() / L"voice";
}

inline std::array<std::filesystem::path, 3> LegacyDirs(std::filesystem::path const& asi) {
    auto const game = asi.parent_path().parent_path().parent_path();
    auto const games = game.parent_path();
    if (games.filename() != L"Game") {
        return {asi / L"voice", {}, {}};
    }
    std::array<std::filesystem::path, 3> dirs;
    std::size_t next = 0;
    dirs[next++] = asi / L"voice";
    for (auto const* name : {L"ME1", L"ME2", L"ME3"}) {
        if (game.filename() != name && next < dirs.size()) {
            dirs[next++] = games / name / L"Binaries" / L"Win64" / L"ASI" / L"voice";
        }
    }
    return dirs;
}

inline bool HasRecognizer(std::filesystem::path const& dir) {
    if (dir.empty()) {
        return false;
    }
    for (auto const* name : {L"streaming_config.json", L"frontend.model.ort", L"frontend.weights.ort", L"encoder.ort",
             L"adapter.ort", L"cross_kv.ort", L"decoder_kv.ort", L"tokenizer.bin"}) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(dir / name, ec)) {
            return false;
        }
    }
    return true;
}

inline std::filesystem::path FindRecognizer(std::filesystem::path const& asi, std::wstring_view model) {
    auto const relative = std::filesystem::path(L"models") / (std::wstring(model) + L"-streaming-en");
    auto const shared = SharedDir();
    if (!shared.empty() && HasRecognizer(shared / relative)) {
        return shared / relative;
    }
    for (auto const& voice : LegacyDirs(asi)) {
        if (!voice.empty() && HasRecognizer(voice / relative)) {
            return voice / relative;
        }
    }
    return {};
}

} // namespace mevr::voice::assets

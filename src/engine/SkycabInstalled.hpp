// SPDX-License-Identifier: MIT
#pragma once
#include "engine/SettingsFile.hpp"

namespace mevr::engine {
// Both pieces are required. A partial install must leave the chase camera alone.
inline bool SkycabInstalled() {
    auto const asi = GameSettingsFile().parent_path();
    if (asi.empty()) return false;
    auto const game = asi.parent_path().parent_path().parent_path();
    std::error_code ec;
    return std::filesystem::is_regular_file(asi / L"SkycarCockpit.sky", ec) &&
           std::filesystem::is_regular_file(game / L"BioGame/CookedPCConsole/BIOG_MEVR_Skycab.pcc", ec);
}
}

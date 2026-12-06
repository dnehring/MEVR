// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// What MEVR Setup's last update check found, for the game's menu: %LOCALAPPDATA%\MEVR\update-check.json. Setup checks
// GitHub's latest release each time it opens (install/Updates) and writes this file; the host reads it and shows a line
// in the menu's top bar while a newer release than the running build exists. The game itself never goes online.
namespace mevr::update_notice {

inline constexpr wchar_t kFileName[] = L"update-check.json";

struct Notice {
    std::int64_t checked = 0;  // when Setup asked GitHub (Unix seconds)
    std::string latest;        // the newest release's version ("0.5.0", from its tag); "" when GitHub listed none
    std::string page;          // its GitHub page
};

std::string Write(Notice const& notice);
// nullopt for anything that isn't the file's JSON object.
std::optional<Notice> Read(std::string_view text);

// Compares dotted versions, ignoring a leading "v" and anything after a '-', '+' or space: <0, 0, >0.
int CompareVersions(std::string_view a, std::string_view b);

// The menu's line for a running build of `running`: "" unless the notice names a newer release.
std::string MenuLine(Notice const& notice, std::string_view running);

} // namespace mevr::update_notice

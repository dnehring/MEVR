// SPDX-License-Identifier: MIT
#pragma once

#include "install/Installer.hpp"

namespace mevr::install::character_textures {

struct Status {
    std::string name;
    std::size_t packages = 0;
};

Status Inspect(Layout const& layout);
std::filesystem::path PreviewDirectory(std::filesystem::path const& root, GameId game);
std::optional<std::filesystem::path> FindPreview(Layout const& layout, std::filesystem::path const& setupDir);
Outcome Enable(Layout const& layout, std::filesystem::path const& setupDir);
Outcome Download(GameId game, std::string_view repo, std::function<void(std::string const&, int)> const& progress,
    std::atomic<bool> const* cancel);
Outcome Apply(Layout const& layout, std::filesystem::path const& manifest);
Outcome Restore(Layout const& layout);

} // namespace mevr::install::character_textures

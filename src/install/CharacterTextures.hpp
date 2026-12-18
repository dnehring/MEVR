// SPDX-License-Identifier: MIT
#pragma once

#include "install/Downloads.hpp"
#include "install/Installer.hpp"

namespace mevr::install::character_textures {

struct Status {
    std::string name;
    std::size_t packages = 0;
};

using ProgressFn = std::function<void(std::string const&, int)>;

Status Inspect(Layout const& layout);
std::filesystem::path PreviewDirectory(std::filesystem::path const& root, GameId game);
std::optional<std::filesystem::path> FindPreview(Layout const& layout, std::filesystem::path const& setupDir);
Outcome Enable(Layout const& layout, std::filesystem::path const& setupDir, ProgressFn const& progress = {});
// `pinned`: the release's pin for this game's pack (install/Downloads, payload\downloads.json): downloaded from its tag and
// checked against its size and SHA-256, with no release listing asked. Without one (a payload from before 0.5.3, a fork's
// repo), the available squadmate revisions are looked up newest first and checked against GitHub's listing.
Outcome Download(GameId game, std::string_view repo, ProgressFn const& progress,
    std::atomic<bool> const* cancel, std::optional<downloads::Asset> const& pinned = std::nullopt);
Outcome Apply(Layout const& layout, std::filesystem::path const& manifest, ProgressFn const& progress = {});
Outcome Restore(Layout const& layout, ProgressFn const& progress = {});

} // namespace mevr::install::character_textures

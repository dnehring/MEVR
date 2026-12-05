// SPDX-License-Identifier: MIT
#pragma once

#include "install/Installer.hpp"

namespace mevr::install::character_textures {

struct Status {
    std::string name;
    std::size_t packages = 0;
};

Status Inspect(Layout const& layout);
Outcome Apply(Layout const& layout, std::filesystem::path const& manifest);
Outcome Restore(Layout const& layout);

} // namespace mevr::install::character_textures

// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// Development-only console inspection commands for the Mako cockpit and vehicles (`mevr cockpit ...`,
// `mevr vehicle ...`, and `mevr reticles` cockpit reticle attribution). Compiled only under MEVR_DEV_TOOLS;
// production cockpit runtime lives in game/CockpitRuntime. Game thread.
namespace mevr::game::cockpit_probe {

std::string Command(std::string const& line);
std::string VehicleCommand(std::string const& line);
std::string ReticleReport();

} // namespace mevr::game::cockpit_probe

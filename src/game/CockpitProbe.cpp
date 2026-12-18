// SPDX-License-Identifier: MIT
#include "game/CockpitProbe.hpp"

#include "game/CockpitRuntime.hpp"

namespace mevr::game::cockpit_probe {

#if defined(MEVR_DEV_TOOLS)
std::string Command(std::string const& line) {
    return cockpit_runtime::DevCommand(line);
}

std::string VehicleCommand(std::string const& line) {
    return cockpit_runtime::DevVehicleCommand(line);
}

std::string ReticleReport() {
    return cockpit_runtime::DevReticleReport();
}
#else
std::string Command(std::string const& /*line*/) { return "mevr cockpit: dev tools disabled"; }
std::string VehicleCommand(std::string const& /*line*/) { return "mevr vehicle: dev tools disabled"; }
std::string ReticleReport() { return {}; }
#endif

} // namespace mevr::game::cockpit_probe

// SPDX-License-Identifier: MIT
#include "game/VehicleControls.hpp"

#include "engine/GameAdapter.hpp"
#include "game/CockpitPanel.hpp"
#include "game/CockpitRuntime.hpp"
#include "game/MakoControls.hpp"
#include "game/VehicleSeat.hpp"
#if defined(MEVR_GAME_LE2)
#include "game/HammerheadScope.hpp"
#endif

namespace mevr::game::vehicle_controls {

bool InVehicle(std::optional<std::uint8_t> gameMode) {
    if (gameMode && engine::adapter::GameMode(*gameMode) == engine::adapter::Mode::Vehicle) {
        return true;
    }
    return vehicle_seat::Current(false).has_value();
}

bool OpticsR3Available() {
#if defined(MEVR_GAME_LE1)
    return cockpit_runtime::OpticsR3Available();
#elif defined(MEVR_GAME_LE2)
    return hammerhead_scope::OpticsAvailable();
#else
    return false;
#endif
}

void AdjustPad(gamepad::Options& options) {
#if defined(MEVR_GAME_LE1)
    mako_controls::AdjustPad(options);
    cockpit_panel::AdjustPad(options);
    options.cockpitLook = cockpit_runtime::Riding();
    options.vehicleHotas = options.makoDrive;
#else
    (void)options;
#endif
}

} // namespace mevr::game::vehicle_controls

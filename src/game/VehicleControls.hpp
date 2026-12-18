// SPDX-License-Identifier: MIT
#pragma once

#include "game/GamepadMapping.hpp"

#include <cstdint>
#include <optional>

// Unified game-side vehicle controls and optics R3 coordinator across ME1 (Mako cockpit/panel/controls)
// and ME2 (Hammerhead optics/HOTAS & Skycar). Feeds InputArbiter and SupportGrip::RefreshPadOptions so
// all vehicle pad flags and R3 optics claims go through one trilogy seam without interfering with host-side
// FirewalkerHotas or SkycarControls.
namespace mevr::game::vehicle_controls {

// True when the player is currently in a vehicle mode or active vehicle cockpit seat.
bool InVehicle(std::optional<std::uint8_t> gameMode);

// True when an active vehicle optics system (ME1 Mako cockpit optics, ME2 Hammerhead windshield scope)
// is ready to own R3 for zoom stepping via InputArbiter.
bool OpticsR3Available();

// Applies game-side vehicle pad options (Mako lever/stick/panel, cockpit head-look, HOTAS flag).
void AdjustPad(gamepad::Options& options);

} // namespace mevr::game::vehicle_controls

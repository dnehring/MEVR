// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/InputArbiter.hpp"
#include "game/GamepadMapping.hpp"

// Game-thread 3-phase input arbiter coordinator (Sense -> Arbitrate -> Execute).
// Runs in Mod.cpp after proximity/claim sensing and before Execute consumers (holsters, reload,
// vehicle optics, power wheel, squad wheels) so every consumer sees one consistent same-tick Grant.
namespace mevr::game::input_arbiter {

struct TickInputs {
    bool menuOpen = false;
    bool calibrating = false;
    bool onFoot = false;
    bool inVehicle = false;
    bool vehicleOpticsAvailable = false;
    bool powerHoldEnabled = false;
    bool meleeKeepsB = false;
    bool squadPlaceHolding = false;
    bool squadPowerWheelOpen = false;
    bool powerWheelOpen = false;
};

// Phase 1+2: snapshots current controller edges + module claims and computes this tick's Grant.
void BeginTick(TickInputs const& inputs);

// Re-runs arbitration mid-tick after late state transitions (e.g. voice / squad placement) if needed.
void Refresh(TickInputs const& inputs);

// Current tick's resolved arbitration grant.
vr::input_arbiter::Grant const& Current();

// Applies arbiter-owned pad flags (such as kFlagVehicleOpticsR3) into gamepad::Options.
void AdjustPad(gamepad::Options& options);

// Resets edge trackers on mod shutdown / reload.
void Shutdown();

} // namespace mevr::game::input_arbiter

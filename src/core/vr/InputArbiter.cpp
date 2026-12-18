// SPDX-License-Identifier: MIT
#include "core/vr/InputArbiter.hpp"

namespace mevr::vr::input_arbiter {

Grant Resolve(Sense const& s) noexcept {
    Grant g{};

    // Left squeeze priority: Throwables > Vent > Voice > PowerWheel > SupportGrip > Reload.
    if (s.leftSqueezeThrowables) {
        g.leftSqueeze = LeftSqueezeOwner::Throwables;
    } else if (s.leftSqueezeVent) {
        g.leftSqueeze = LeftSqueezeOwner::Vent;
    } else if (s.leftSqueezeVoice) {
        g.leftSqueeze = LeftSqueezeOwner::Voice;
    } else if (s.leftSqueezePowerWheel) {
        g.leftSqueeze = LeftSqueezeOwner::PowerWheel;
    } else if (s.leftSqueezeSupportGrip) {
        g.leftSqueeze = LeftSqueezeOwner::SupportGrip;
    } else if (s.onFoot && !s.menuOpen && !s.calibrating) {
        g.leftSqueeze = LeftSqueezeOwner::Reload;
    }
    g.leftSqueezeBlockedForPowerWheel = s.leftSqueezeThrowables || s.leftSqueezeVent || s.leftSqueezeVoice;
    g.leftSqueezeBlockedForReload = s.leftSqueezeThrowables || s.leftSqueezeVent || s.leftSqueezeVoice ||
                                    s.leftSqueezePowerWheel || s.leftSqueezeSupportGrip;

    // Right grip priority: Throwables > Vehicle > Holsters.
    if (s.rightGripThrowables) {
        g.rightGrip = RightGripOwner::Throwables;
    } else if (s.rightGripVehicle) {
        g.rightGrip = RightGripOwner::Vehicle;
    } else if (s.rightGripHolsters) {
        g.rightGrip = RightGripOwner::Holsters;
    }

    // R3 priority: Menu / Calibrating > L3+R3 stick chord > Vehicle optics > Squad power wheel.
    if (s.menuOpen || s.calibrating) {
        g.r3 = R3Owner::Menu;
    } else if (s.controllersActive && s.leftClickDown && s.rightClickDown) {
        g.r3 = R3Owner::StickChord;
    } else if (s.vehicleOpticsAvailable && !s.onFoot) {
        g.r3 = R3Owner::VehicleOptics;
        g.vehicleOpticsClaimsR3 = true;
        g.r3EdgeForVehicleOptics = s.controllersActive && s.r3Pressed;
    } else if (s.powerHoldEnabled && s.onFoot && !s.inVehicle) {
        g.r3 = R3Owner::SquadPowerWheel;
        g.r3AllowedForPowerHold = true;
    }

    // B button priority: UI/wheels/placement > Game melee (when meleeButton = 1) > Reload-on-B (on foot).
    if (s.menuOpen || s.calibrating || s.squadPlaceHolding || s.squadPowerWheelOpen || s.powerWheelOpen) {
        g.b = BOwner::Menu;
    } else if (!s.meleeKeepsB) {
        g.b = BOwner::GameMelee;
    } else if (s.onFoot && !s.inVehicle) {
        g.b = BOwner::Reload;
        g.reloadBAllowed = true;
    }

    return g;
}

} // namespace mevr::vr::input_arbiter

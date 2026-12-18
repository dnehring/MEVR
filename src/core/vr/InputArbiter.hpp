// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>

// Pure, deterministic 3-phase input arbitration rules (Sense -> Arbitrate -> Execute).
// Resolves overlapping VR controller channels (left squeeze, right grip, R3 stick click, B button)
// once per tick before consumers execute, eliminating tick-order staleness and raw-input collisions
// between vehicle optics, squad power wheel, reload-on-B, melee, voice radio, and support grip.
namespace mevr::vr::input_arbiter {

enum class LeftSqueezeOwner : std::uint8_t {
    None = 0,
    Throwables,
    Vent,
    Voice,
    PowerWheel,
    SupportGrip,
    Reload,
};

enum class RightGripOwner : std::uint8_t {
    None = 0,
    Throwables,
    Vehicle,
    Holsters,
};

enum class R3Owner : std::uint8_t {
    None = 0,
    Menu,
    StickChord,
    VehicleOptics,
    SquadPowerWheel,
};

enum class BOwner : std::uint8_t {
    None = 0,
    Menu,
    GameMelee,
    Reload,
};

struct Sense {
    bool controllersActive = false;
    bool menuOpen = false;
    bool calibrating = false;
    bool onFoot = false;
    bool inVehicle = false;

    bool leftClickDown = false;
    bool rightClickDown = false;
    bool r3Pressed = false;

    bool leftSqueezeThrowables = false;
    bool leftSqueezeVent = false;
    bool leftSqueezeVoice = false;
    bool leftSqueezePowerWheel = false;
    bool leftSqueezeSupportGrip = false;

    bool rightGripThrowables = false;
    bool rightGripVehicle = false;
    bool rightGripHolsters = false;

    bool vehicleOpticsAvailable = false;
    bool powerHoldEnabled = false;

    bool meleeKeepsB = false;
    bool squadPlaceHolding = false;
    bool squadPowerWheelOpen = false;
    bool powerWheelOpen = false;
};

struct Grant {
    LeftSqueezeOwner leftSqueeze = LeftSqueezeOwner::None;
    RightGripOwner rightGrip = RightGripOwner::None;
    R3Owner r3 = R3Owner::None;
    BOwner b = BOwner::None;

    bool r3EdgeForVehicleOptics = false;
    bool r3AllowedForPowerHold = false;
    bool vehicleOpticsClaimsR3 = false;
    bool reloadBAllowed = false;
    bool leftSqueezeBlockedForReload = false;
    bool leftSqueezeBlockedForPowerWheel = false;
};

Grant Resolve(Sense const& sense) noexcept;

} // namespace mevr::vr::input_arbiter

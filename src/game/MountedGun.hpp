// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/AimRay.hpp"
#include "ue3/Types.hpp"

#include <optional>
#include <string>

// ME3's mounted guns in VR (trilogy plan T35; research/90, research/le3-mounted-guns.md). Manning one
// (SFXVehicle_MountedGun, a Vehicle: Used -> custom action 13 -> DriverEnter, or a level's SeqAct_Possess) puts the player in
// SFXGameModeVehicle, ME3's game mode 1; the gun's own script Tick aims its SkelControlLookAt (oSkelControlGun) at the camera
// plus Controller.Rotation's forward, and its instant-hit shots ask BioPlayerController.GetAdjustedAimFor like every weapon.
// - What it always does: notices the seat (the gun, its class, its moving base, whether the player may leave), logs it, and
//   publishes nothing: the on-foot systems already stand down by the game mode (research/le3-mounted-guns.md "What stands
//   down"), and the host shows the game's own crosshair there (plugin/SequelOverlays: hidden only where the ring replaces it).
// - The prototype, OFF by default ([MountedGun] handAim = 0: the owner has not chosen the interaction, research/90 question 1):
//   the right controller's aim ray traced into the world is the aim point (core/vr/GunSeat decides who aims); the shots
//   through game/hand_aim's GetAdjustedAimFor handler (ShotRotation), the gun model through a post-handler of the gun's own
//   Tick writing oSkelControlGun's (and oSkelControlShield's) TargetLocation after the script (journalled), the ring on the
//   ray through AimRay (the host draws it in the vehicle mode on the mod's ray). The camera (ControlRotation) stays the
//   game's, so the world never swings with the hand.
// - The vignette for a moving base, OFF by default ([MountedGun] vignette = 0, research/90 question 3): the gun's speed and
//   yaw rate from its positions (core/vr/GunSeat VelocityFrom, core/vr/Comfort VehicleMotion); game/comfort reads Motion().
// ME3 only: the class exists there alone, so the module and its callers are inside MEVR_GAME_LE3 (ME1's compiled code is
// unchanged; the shared rules are core/vr/GunSeat's). Game thread.
namespace mevr::game::mounted_gun {

struct Link {
    bool headTrackedView = false;  // the host shows a head-tracked world view
    bool mainMenuOpen = false;     // our VR main menu
};

// Registers the gun Tick post-handler. Call before ProcessEvent is installed; false until the script packages are there.
bool TryStartup();
// Each mod tick, before game/comfort (Motion) and game/hand_aim's tick.
void Tick(double deltaSeconds, Link const& link);

// The player mans a mounted gun now (game mode 1, the pawn an SFXVehicle_MountedGun).
bool Seated();

struct Motion {
    bool seated = false;  // a mounted gun is manned
    bool wanted = false;  // ...and [MountedGun] vignette = 1
    bool moving = false;
    bool turning = false;
    bool view = false;    // the seat's view is head-tracked (view_anchor::SeatView: ME3 calls only mode 0 a world view)
};
Motion CurrentMotion();

// For game/hand_aim's GetAdjustedAimFor handler: the shot's rotation (unwound next to `game`) while the hand aims the gun.
bool ShotRotation(ue3::Rotator const& game, ue3::Rotator& out);
// For game/hand_aim's AimRay(): the controller's ray in tracking space while it aims the gun.
std::optional<vr::aim_ray::Ray> AimRay();

// `mevr mountgun [status | list | place [n] | enter [n] | drive [n] | exit | stream <package> [off] | aim <yawDeg> <pitchDeg> | aim off |
// fire <seconds> | hand on|off|auto | vignette on|off|auto]` (ME3's console; research/le3-mounted-guns.md "Reaching a gun").
std::string Command(std::string const& rest);
std::string StatusJson();
void LogStats();
void Shutdown();

} // namespace mevr::game::mounted_gun

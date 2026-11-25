// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/AimRay.hpp"
#include "core/vr/Floor.hpp"
#include "core/vr/GunSeat.hpp"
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
// - First person at the gun with the hands on its grips, ON by default (the owner, 2026-11-25: "first person experiences where
//   we are physically operating the turrets"; research/le3-mounted-guns.md section 8; [MountedGun] firstPerson, grips): once
//   the enter animation has settled, the gunner's place is taken from the game's own authored pose (Shepard's head and wrists
//   on the gun: its logic, never its motion), the view stands there at the player's own eye height (a Camera.UpdateCamera
//   post-handler writes CameraCache.POV; the head tracked on top, carried by a moving base), Shepard's meshes are hidden
//   ([MountedGun] hideBody; research/76's rule), and core/vr/GunGrips swings the gun about its look-at bone from the hands on the
//   grips (a grip squeeze at a handle, the trigger of a holding hand fires); shots along the barrel, the ring on it, a kick of the
//   model and a pulse per shot.
// - Walk up and grip, ON by default (the owner, 2026-11-25: "walk up to the turret and grip it with both hands and can
//   immediately use it"; research/le3-mounted-guns.md section 12; [MountedGun] grabToMan, releaseLeaves, releaseLeaveS,
//   grabRoute): on foot, both hands squeezed at an unmanned gun's Socket_LHand/Socket_RHand (core/vr/GunGrips WalkUp) man it
//   through its own TryToDrive (A's route's last step), the view held where the head was (CameraForEye/HoldSeat: no seat, no
//   settle), the hands adopted on the grips (Grips::Adopt); both let go for releaseLeaveS shuts the turret down (section 13):
//   where bAllowedToLeave (LeaveTimer), the game's own forced exit DriverLeave(true) (its ExitVehicle's route: no exit
//   animation), Shepard put back where he stood, the view handed back at once (HandBack, ShutDownHandBack). The seat above stays
//   for a gun entered with A and the script-possessed moving guns.
// - The body never leaves (section 13, [MountedGun] body): BodyPawn() above; with body = 0 the old rule hides Shepard
//   ([MountedGun] hideBody) and the let-go leaves through DriverLeave(false).
// - The owner's answers (section 14): a hand on a grip is drawn closed on it as on the Mako's controls (HeldHandle below,
//   core/ik/HandleHold; [MountedGun] handsOnHandles, handleBlendS, handleAxis); the game's A (Used, from script or native) never
//   walks Shepard in VR on foot: its walk ended at once, the gun manned where he stands within useReachM of the grips (TryToDrive),
//   else the refusal buzz ([MountedGun] useFromAfar 1: the game's walk).
// - The vignette for a moving base, OFF by default ([MountedGun] vignette = 0, research/90 question 3): the gun's speed and
//   yaw rate from its positions (core/vr/GunSeat VelocityFrom, core/vr/Comfort VehicleMotion); game/comfort reads Motion().
// ME3 only: the class exists there alone, so the module and its callers are inside MEVR_GAME_LE3 (ME1's compiled code is
// unchanged; the shared rules are core/vr/GunSeat's). Game thread.
namespace mevr::game::mounted_gun {

struct Link {
    bool headTrackedView = false;  // the host shows a head-tracked world view
    bool mainMenuOpen = false;     // our VR main menu
    std::optional<vr::floor::State> floor;  // the headset's eyes over the real floor (HostServices::floor)
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;  // 0 left, 1 right
};

// Registers the gun Tick post-handler. Call before ProcessEvent is installed; false until the script packages are there.
bool TryStartup();
// Each mod tick, before game/comfort (Motion) and game/hand_aim's tick.
void Tick(double deltaSeconds, Link const& link);

// The player mans a mounted gun now (game mode 1, the pawn an SFXVehicle_MountedGun).
bool Seated();
// The body never leaves (the owner, 2026-11-25; research/le3-mounted-guns.md section 13; [MountedGun] body, on by default): while
// a gun is manned in first person, Shepard (its driver) is the player's body as on foot: game/ArmIk poses him (arm IK to the
// controllers, the body follow and legs, the body scale, fingers, hand contact) in view_anchor's gun-body frame; this module keeps
// his AnimTree's 'Driving' blend (the authored gunner pose) at the on-foot tree and bases him on the gun actor, not its turning
// Socket_Synch. The driver posed this tick, else nullptr.
ue3::Object* BodyPawn();
// The view stands at the gun in first person this tick (the seat placed, [MountedGun] firstPerson).
bool FirstPerson();
// The hands on the handles (the owner, 2026-11-25: "hands behave like the Mako's controls"; research/le3-mounted-guns.md section 14;
// [MountedGun] handsOnHandles, handleBlendS, handleAxis): while a hand holds one of the gun's grips (manned, or closed on it on
// foot before the other), game/ArmIk draws it closed on the grip (core/ik/HandleHold: the fist's middle on `point`, the hand turned
// onto `axis`), `weight` easing 0 to 1 at the grab and back at the release (the last place kept meanwhile). Side by the controller's
// role (0 left, 1 right); weight 0: the controller's hand as on foot.
struct HandleHold {
    double weight = 0.0;
    vr::gun_seat::Vec point;  // world
    bool hasAxis = false;
    vr::gun_seat::Vec axis;   // world, unit
};
HandleHold HeldHandle(int side);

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

// `mevr mountgun [status | list | near | grab on|off|auto | place [n] [metres] | enter [n] | drive [n] | exit | stream <package> [off] | aim <yawDeg> <pitchDeg> | aim off |
// fire <seconds> | hand on|off|auto | vignette on|off|auto | fp on|off|auto | grips on|off|auto | seat | swing <yawDeg> <pitchDeg> | bones | use [n] | handles|afar on|off|auto | handleaxis x|y|z|none|auto | sockets [n]]` (ME3's console; research/le3-mounted-guns.md "Reaching a gun").
std::string Command(std::string const& rest);
std::string StatusJson();
void LogStats();
void Shutdown();

} // namespace mevr::game::mounted_gun

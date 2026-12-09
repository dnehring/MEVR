// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/ArmLength.hpp"
#include "core/ik/BodySlots.hpp"
#include "core/ik/Posture.hpp"
#include "core/ik/Rigid.hpp"
#include "core/ik/Vent.hpp"
#include "core/vr/CockpitHazard.hpp"
#include "core/vr/Comfort.hpp"
#include "core/vr/HudPieces.hpp"
#include "core/vr/MakoControls.hpp"
#include "core/vr/MakoGunner.hpp"
#include "core/vr/Sprint.hpp"
#include "core/vr/InteractLabel.hpp"
#include "core/vr/ScopeCapture.hpp"
#include "core/vr/Sights.hpp"
#include "core/vr/GalaxyMap.hpp"
#include "core/vr/GunHold.hpp"
#include "core/vr/WorldUi.hpp"
#include "core/vr/Spectator.hpp"
#include "game/GamepadMapping.hpp"

#include <array>
#include <optional>
#include <string>

// Arm IK settings, from <GAME>MEVR.ini next to the host ASI (written with defaults if missing; a
// key missing from an older file keeps its default; "key = value" and "key=value" both read, the
// latter as Halcyon's menu writes them). Re-read within a second whenever the file changes, so they
// can be tuned while the game runs. Game thread.
//
//   [Hands] handPitch, handYaw, handRoll  degrees: how the hands sit on the controllers (one set,
//                                         mirrored for the left: yaw and roll flip sign)
//           gunRoll                       degrees about a held gun's barrel (ik::GunUpInHand)
//           bodyFollowsHead               1: the spine puts the shoulders under the headset
//           bodyMove, leanM, bodyMoveMaxM 1 (default): the whole body (not God or Camera) turns and steps
//                                         under the view (research/29, game/body_follow); 0: spine only
//           legsFollowMotion, legsTwistDeg 1 (default): while the pawn moves its legs keep its facing (the run
//                                         animation's) and the spine twists toward the view up to legsTwistDeg
//                                         (30..90, default 60) from them; 0: the hips turn with the view moving too
//           crouchBody                    1 (default): the whole body down (or up) to the head, the feet on the floor
//                                         and the knees bent, so a squat or a bend never puts the eyes inside the
//                                         neck or chest (research/29 "The eyes inside the body"); 0: the game's height
//           crouchBodyUp                  1 (default since 2026-11-19, the owner's yes): up to a head above it too, the legs
//                                         straightening (the game's crouch while the player stands: the hands reach the
//                                         controllers); 0: only down. crouchBodyUpMoved: an older file's 0 moved to 1 once
//           fistOnGrip                    1 (default): an empty hand holds the controller's handle in its fist, the wrist
//                                         behind it along the forearm (research/25 section 19); 0: 7 units along the handle
//           forearmTwist                  1 (default): the forearm's twist bones take the roll of the hand about the forearm
//                                         (research/14 "The forearm's twist"); 0: the whole roll at the wrist (the candy wrapper)
//           armStretch                    1-1.25: how far the arms may stretch to reach
//           trackingScale                 Unreal units per meter for hands and head; 0: the view's
//           noCover, physicalCrouch, crouchBelow, standAbove, crouchDwellS: physical cover and
//                                         crouch (below, GetPosture)
//           levelCamera                   1 (default): the game camera kept level on foot while the hand
//                                         aims (game/view_level, research/24); 0: the game's pitch
//           recoilHaptic                  0..1 (default 0.5): a shot's recoil as a controller pulse; 0: none
//           gunKick, gunKickScale         1 (default), 0..2 (default 1): each shot kicks the gun model in the hand,
//                                         muzzle up and back (game/gun_kick, research/24 section 8); visual only
//           aimAssist                    0 (default): the game's aim assist friction and adhesion off on
//                                         foot while the hand aims (game/view_level, research/24); 1: kept
//   [Arms]  armLengthM                    the player's shoulder-to-grip length (meters); 0 or absent:
//                                         reach isn't scaled. Written by MeasureArmLength.
//           measureRequest, measure*      the VR hands tab's T-pose sample (src/plugin/MevrMenuTab.cpp,
//                                         contract at its top): each new measureRequest value is
//                                         measured (ik::ArmLengthFromTPose) and saved as armLengthM.
//           reachNearFaceM                within this of the eyes a hand isn't reach-scaled (1:1 with its
//                                         controller), fading in over the next 0.15 m; 0: always scaled
//   [Controls] supportGrip, supportZone, supportAcquireM, supportReleaseM, supportFrontM,
//                                         supportPastMuzzleM, sniperAims, leftTrigger: the two-handed
//                                         grip (game/support_grip: the grab zone along the gun) and
//                                         what the left trigger is (lb: the weapon wheel, the squad's
//                                         at the hand when [Squad] is on).
//   [Holsters] body holsters (below, GetHolsters).
//   [Squad]  the squad weapon menu (below, GetSquad).
//   [Throwables] physical grenades and melee (below, GetThrowables).
//   [Comfort] turning, the comfort vignette, walking toward the left hand (below, GetComfort).
//   [Interact] what A uses and its prompt at the object (below, GetInteract).
//   [Vent]  the physical vent of a hot gun (below, GetVent).
//   [Mako]   the Mako in VR: the turret aimed by the right controller, the reticle, the vignette (below, GetMako).
namespace mevr::game::hand_calibration {

// The trim for one hand (0 left, 1 right), in the grip's own axes (ik::GripTrim).
ik::Quat Trim(int side);
// The same angles around their defaults (handPitch - 90, handYaw, handRoll; identity at 90/0/0): the fine trim on top of a
// calibrated neutral hand (game/body_calibration's HandTrim, research/25 section 10).
ik::Quat FineTrim(int side);
double GunRoll();
bool BodyFollowsHead();
double ArmStretch();
// 0: use the view's own scale.
double TrackingScale();
// The calibrated arm length (meters, shoulder to grip), 0 if not calibrated.
double ArmLength();
// [Hands] reachNearFaceM: a hand this close to the eyes (meters) follows its controller 1:1 (no reach
// scaling), so a gun at the cheek sits where the controller is; 0: off.
double ReachNearFace();
// [Hands] bodyMove, leanM, bodyMoveMaxM, legsFollowMotion, legsTwistDeg (game/body_follow, research/29).
struct BodyMove {
    bool on = true;            // the whole body turns and steps under the view
    double leanMeters = 0.20;  // the head may lean this far from the feet before they step
    double maxMeters = 0.75;   // the body moves at most this far from where the game put it
    bool legsFollowMotion = true;    // moving, the legs keep the pawn's facing (where its run animation points)
    double legsTwistDegrees = 60.0;  // ...and the spine twists at most this far from them (30..90)
    bool steadyIdle = false;         // standing still, the feet planted where the idle animation put them
    bool crouchBody = true;          // the body down to the player's head, the knees bending (research/29)
    bool crouchBodyUp = true;        // ...and up to a head above it (the game's crouch while standing, the drawn stance)
};
BodyMove GetBodyMove();
// [Hands] levelCamera: keep the game camera level while the hand aims (game/view_level).
bool LevelCamera();
// [Hands] fistOnGrip: an empty hand is placed with the controller's handle in its closed fist (game/arm_ik; research/25
// section 19); false: its wrist 7 units along the handle's axis from the grip, as before 2026-11-18.
bool FistOnGrip();
// [Hands] forearmTwist: a hand turned on its forearm turns the forearm's twist bones with it (engine/BonePose, core/ik/ForearmTwist;
// research/14 "The forearm's twist"); false: they stay rigid with the forearm and the wrist takes the whole roll.
bool ForearmTwist();
// [Hands] recoilHaptic: 0..1, how strongly a shot's recoil pulses the hand (0: none).
double RecoilHaptic();
// [Hands] gunKick, gunKickScale: each of the player's shots kicks the gun model in the hand (game/gun_kick, research/24
// section 8); the aim ray, the shots and the view don't follow it.
struct GunKick {
    bool on = true;      // gunKick = 1
    double scale = 1.0;  // gunKickScale, 0..2
};
GunKick GetGunKick();
// [Hands] aimAssist: true (1) keeps the game's aim assist friction and adhesion while the hand aims; false
// (0, the default) removes them there (game/view_level).
bool AimAssist();
// [Hands] exploreStance, exploreStanceStorm, exploreRamp, drawRate: the weapon drawn, like exploring (game/combat_stance,
// research/38). [Hands] constantEye is the host's (Halcyon's first-person camera modes, plugin/HalcyonBridge).
struct CombatStance {
    bool exploreStance = false;      // the body composes as explore while drawn, the arms as combat (A; off until the headset confirms)
    bool exploreStanceStorm = true;  // ...while sprinting too
    bool exploreRamp = true;         // combat walking ramps like exploring (C)
    bool linearWalk = true;          // VR on foot: the walk follows the stick within linearWalkS (C, research/38 "Linear walking")
    double linearWalkS = 0.1;        // ... seconds to full speed and to a stop
    double drawRate = 6.0;           // the draw animation's rate, 1..10 (D; 1: the game's)
    double holsterRate = 15.0;       // the holster animation's, 1..20
    bool linearStick = true;         // VR on foot: the speed in proportion to the push (research/38 "Linear walking", 2026-11-13)
    double linearFullAt = 0.9;       // ... the run at this MoveMag (the push past the game's dead zone)
    bool startStopAnims = false;     // VR on foot: the game's start, stop and skid steps kept (false: off)
};
CombatStance GetCombatStance();
// [Hands] sprint (game | speed), sprintStaminaS, sprintRefillS: the sprint button as a faster run with a stamina of its own
// (game/sprint, core/vr/Sprint).
struct Sprint {
    vr::sprint::Settings rules;
};
Sprint GetSprint();
// [Hands] fingers, fingerCurlDeg, fingerTouch: the fingers follow the controllers' trigger and grip, and their touch
// sensors (game/fingers, research/43).
struct Fingers {
    bool on = true;          // fingers = 1
    double curlDeg = 70.0;   // the turn of each finger joint at a full curl, degrees (0..120)
    bool touch = true;       // fingerTouch = 1: a finger off the trigger points, a thumb off the stick and buttons lifts
};
Fingers GetFingers();
// [Controls] (appended to an older file that lacks it): the two-handed grip and the left trigger.
struct Controls {
    bool leftTrigger = false;     // leftTrigger = lt: the game's LT
    bool leftTriggerLB = true;    // leftTrigger = lb (the default): the weapon wheel
    bool gripLB = false;          // leftGripAway = lb: a left grip away from the gun is LB
    bool supportGrip = true;      // supportGrip
    // supportZone = capsule (the default since 2026-10-22): the grab zone is a capsule along the gun, from
    // supportFrontM ahead of the right hand to supportPastMuzzleM past the muzzle, and a ball at the
    // foregrip, all of radius supportAcquireM; it lets go past supportReleaseM. point: the foregrip alone.
    bool supportCapsule = true;
    double acquireMeters = 0.18;  // supportAcquireM
    double releaseMeters = 0.26;  // supportReleaseM
    double frontMeters = 0.10;    // supportFrontM
    double pastMeters = 0.10;     // supportPastMuzzleM
    bool sniperAims = false;      // sniperAims: the grip holds LT with a sniper rifle too
    bool aimAtShoulder = true;    // aimAtShoulder: aimed fire (LT) needs the gun at the shoulder too
    bool shoulderStock = true;    // shoulderStock: a shouldered two-handed gun pivots at the calibrated shoulder (support_grip)
    bool shotgunOneHanded = true; // shotgunOneHanded: a shotgun in one hand takes the pistol's hold (body_calibration::StanceFor)
    // riflesOneHanded: an assault or sniper rifle in one hand takes the pistol's hold too, eased onto the rifle's as the left
    // hand takes it (research/126 section 5: one sight picture for every gun; 2026-12-08)
    bool riflesOneHanded = true;
    // sightPicture: auto (the default: the fixed grip until this controller type is calibrated), calibrated or fixed
    // (research/126, vr::gun_hold)
    vr::gun_hold::SightPicture sightPicture = vr::gun_hold::SightPicture::Auto;
};
Controls GetControls();
// [Holsters] (appended to an older file that lacks it; keys added later are appended to the section
// with their defaults): body holsters (game/holsters, research/19).
//   enabled          1: reach to a slot on the body and squeeze the right grip to draw its weapon
//   gripHolds        1 (default): the right grip holds the gun: squeeze at a slot to draw, keep it
//                    squeezed to carry, let go at the gun's slot to holster; RB moves to powerWheel.
//                    0: the old mapping (the grip is RB except a squeeze at a slot)
//   releaseGrace     seconds after letting go away from the gun's slot before it goes back (a new
//                    squeeze in time keeps it; never while the trigger is held); negative: it stays out
//   grabBufferS      with gripHolds: a grab that misses its slot by this many seconds still draws (squeezed just after
//                    the hand left the slot, or just before it got there with the grip still held; research/19 "The
//                    grab buffer"); 0: only a squeeze inside a slot
//   powerWheel       with gripHolds: the control that opens the power wheel: r3 (default; held, the mod opens the
//                    wheel and a tap does nothing, research/19 "Hold only") | y | x | b (RB: hold the wheel, tap the
//                    mapped power) | none
//   weaponWheel      1: the game's weapon wheel stays on its button (LB) as a fallback; 0: no LB
//                    from the left trigger or grip while holsters are on
//   holster          0 off; 1 at the held gun's own slot; 2 also at an empty slot
//   onlyHolstersDraw 1 (default): only a grab at a holster draws a weapon; the game's own draws when the weapon is
//                    away (DrawPrimaryWeapon: melee, grenade and power buttons, the wheels, the holster key's toggle)
//                    are refused on foot in VR. 0: the game draws as it likes
//   eyeHeightFromFloor  1: scale by the standing eye height measured from the floor (host v10);
//                    eyeHeightM is the fallback. 0: always eyeHeightM
//   eyeHeightM       the player's standing eye height: scales the slot offsets (1.65 = as written)
//   hapticAmplitude  0..1, the strength of the contact haptics (0.5 as designed; 0: no vibration)
//   hipRight, shoulderRight, hipLeft, shoulderLeft, thighRight = weapon, right, up, forward, radius
//                    weapon: pistol | shotgun | rifle | sniper | smg | none; meters from the eyes (held
//                    upright), in the body's frame, at a 1.65 m eye height. thighRight is the sequels' SMG (ME1 has no
//                    SMG: the slot is off there and its key isn't read)
//   smgSlot          the sequels only: where the SMG's slot is: thighRight (default) | lowerBack (the small of the back;
//                    its line `lowerBack = smg, ...` and `seatedLowerBack` give its place; lane SG, 2026-11-17)
//   lostHandHoldS    the sequels only: seconds a right hand that lost tracking at the lowerBack slot keeps its last place
//                    on the body (inside-out headsets can't see it there); 0: never
// The game's default layout: core/ik/BodySlots' five slots, the SMG's switched off on ME1.
inline ik::body_slots::Layout GameHolsterLayout() {
    ik::body_slots::Layout layout = ik::body_slots::DefaultLayout();
#if defined(MEVR_GAME_LE1)
    layout.slots[ik::body_slots::kSmgSlot].weapon = ik::body_slots::Weapon::None;
#endif
    return layout;
}
// The slots this game uses (and logs): ME1's four, the sequels' five.
#if defined(MEVR_GAME_LE1)
inline constexpr int kGameHolsterSlots = ik::body_slots::kSmgSlot;
#else
inline constexpr int kGameHolsterSlots = ik::body_slots::kSlots;
#endif
struct Holsters {
    bool enabled = true;
    bool gripHolds = true;
    double releaseGrace = 0.3;
    double grabBufferS = 0.2;
    gamepad::RbSource powerWheel = gamepad::RbSource::RightStickClick;
    bool weaponWheel = true;
    bool onlyHolstersDraw = true;
    ik::body_slots::Holster holster = ik::body_slots::Holster::OwnSlot;
    bool eyeHeightFromFloor = true;
    ik::body_slots::Layout layout = GameHolsterLayout();
    // [Holsters] seatedHipRight/Left, seatedShoulderRight/Left, seatedGrenade:
    // right/up/forward/radius in fixed meters from the live neutral seated head.
    ik::body_slots::Layout seatedLayout = ik::body_slots::SeatedLayout(layout);
    ik::body_slots::Slot seatedGrenade = ik::body_slots::SeatedGrenadeSlot();
    bool seatedWeaponWheel = true;  // permit deliberate wheel draws while seated
    double hapticAmplitude = 0.5;
    // ME3 only ([Holsters] le3PutAway): a gun let go is put away by the game's own put-down into no weapon
    // (SFXInventoryManager.SetCurrentWeapon(None)); the default since 2026-11-18 (the owner; checked on the combat fixture).
    // 0: it stays in the hand.
#if defined(MEVR_GAME_LE3)
    bool le3PutAway = true;
#else
    bool le3PutAway = false;  // read only on ME3
#endif
    // The sequels ([Holsters] lostHandHoldS): a right hand lost behind the back at the SMG's lowerBack slot keeps its last
    // place on the body this long (ik::body_slots::LostHand). Never on ME1 (no SMG slot there).
    double lostHandHoldS = 0.75;
    // The sequels ([Holsters] heavyBackGrab, the owner 2026-12-03: "both left and right hands to the back and both have to do a
    // grip"): the heavy weapon is drawn by both hands over the shoulders, both grips squeezed together
    // (ik::body_slots::BackGrab). Never on ME1 (no heavy weapons).
    bool heavyBackGrab = true;
    // ME3 only ([Holsters] heavyLoot, the owner 2026-12-03: "have their heavy on their back ... if they wanted to swap it, they
    // would actually just drop the heavy"): a heavy weapon found on a mission is kept (the game's switch would throw it away),
    // let go at the back it goes on the back, anywhere else it falls from the hand and stays reachable (game/HeavyLoot).
#if defined(MEVR_GAME_LE3)
    bool heavyLoot = true;
#else
    bool heavyLoot = false;  // read only on ME3
#endif
};
Holsters GetHolsters();
// [Squad] (appended to an older file that lacks it; keys added later are appended with their defaults):
// squad weapons (game/squad_weapons, docs/squad-weapons-design.md).
//   enabled           1: the left trigger ([Controls] leftTrigger = lb) is the game's own weapon wheel at the left
//                     hand: on ME1 a pull opens it at once and pointing the left hand at a squadmate preselects
//                     them; on the sequels (and ME1 with both hands on the gun) the trigger is the game's LB,
//                     whose hold opens it. (Until 2026-10-22 a left-grip squeeze away from the gun opened it; the
//                     grip never does now. `style`, our drawn menu's choice, is gone since 2026-11-18: an old
//                     file's custom moves to native once.)
//   pointConeDeg      how close to the left hand's aim ray a squadmate must be to be "pointed at"
//   pointMaxM         ...and how far away at most (meters)
//   panelDistanceM    the wheel's centre from the hand when it opens (meters)
//   panelWidthM       its width (meters)
//   confirmOnRelease  ME1: 1 = letting go of the trigger gives the highlighted weapon (nothing new: closes);
//                     0 = letting go closes it, only A (the game's own) queues a weapon
//   hapticAmplitude   0..1: its ticks and clicks (0.5 as designed; 0: none)
//   wheelStick        ME1: the stick that steers the wheel: right (the game's) | left | either
//   wheelPreselect    ME1: 1 = pointing at a squadmate puts the wheel on their weapon in hand
//   wheelPanel        1: the game's weapon and power wheels show on a panel of their own (any way they open)
//   weaponWheelAt     where that panel goes for the weapon wheel: left (hand) | right | front | hud
//   powerWheelAt      ...for the power wheel (R3 held): right | left | front | hud (stays on the HUD panel)
//   wheelCrop         the wheel's part of the UI frame: auto (measured the first time) or x, y, width, height
//                     as fractions of the frame
struct Squad {
    bool enabled = true;
    double pointConeDeg = 10.0;
    double pointMaxM = 40.0;
    double panelDistanceM = 0.27;
    double panelWidthM = 0.40;
    bool confirmOnRelease = true;
    double hapticAmplitude = 0.5;
    gamepad::WheelStick wheelStick = gamepad::WheelStick::Right;
    bool wheelPreselect = true;
    bool wheelPanel = true;
    int weaponWheelAt = 0;  // 0 left hand, 1 right hand, 2 in front, -1 the HUD panel
    int powerWheelAt = -1;  // hud (user, 2026-10-22: the right hand is busy with the gun)
    double wheelCrop[4] = {0.0, 0.0, 0.0, 0.0};  // width 0: auto
};
Squad GetSquad();
// [Throwables] (appended to an older file that lacks it): physical grenades and melee (game/throwables,
// research/20).
//   enabled          1: take a grenade from a slot on the body with a grip, throw it by letting go
//   hands            right (default) | left | both: which hands may take grenades
//   slot             right, up, forward, radius: the grenade slot, meters from the eyes as the holsters'
//                    slots (default the left side of the chest)
//   throwSpeedMinMS  a release slower than this (m/s) is no throw: the grenade goes back
//   throwGain        the hand's speed is multiplied by this for the throw (Overlord: 2.5)
//   throwSpeedMaxMS  the hand's speed is capped at this (m/s) before the gain
//   flight           disc (default): the game's own grenade (a disc that flies straight and sticks), sent
//                    where the throw would land; arc: the game's unused ballistic grenade, thrown with the
//                    hand's velocity (experimental)
//   fromHand         1: the grenade starts at the hand that threw it
//   drawForThrow     1: taking a grenade with the weapon away draws it (ME1 only throws with a weapon out)
//   earlyRelease     the analog grip lets go this far below its peak while the hand moves fast (0: off)
//   grenadeButton    0: physical throw only; 1: game X on foot with [PowerWheel] on = 0
//   melee            1: a fast stroke of a hand toward an enemy in reach is the game's melee
//   meleeSpeedMS     the free hand's speed for a strike (m/s, relative to the head)
//   meleeGunSpeedMS  the gun hand's
//   meleeTravelM     the stroke's travel at that speed (m)
//   meleeCooldownS   seconds between strikes, both hands together; never sooner than the game's own melee cooldown
//                    (0.96 s pistol whip, 1.38 s rifle butt, read live from the power)
//   meleeNeedsEnemy  1: only with a living hostile within meleeReachM and meleeConeDeg of the body's front
//   meleeReachM, meleeConeDeg
//   meleeButton      1: B still melees; 0 (default since 2026-11-05): only the physical stroke (on foot)
//   meleeFist        1: with the weapon away the right hand strikes as a fist (grip and trigger held): the game's
//                    pistol whip power through BioPlayerInput.ActivatePower (TryMelee would only draw the gun)
//   hapticAmplitude  0..1 (0.5 as designed; 0: none); holdBuzz: 1 = a faint buzz while a grenade is held
struct Throwables {
    bool enabled = true;
    bool leftHand = true;  // both hands by default since 2026-11-07 (the owner: X no longer throws, the right hand holds the gun)
    bool rightHand = true;
    ik::body_slots::Slot slot{"grenade", ik::body_slots::Weapon::None, {-0.13, -0.33, 0.0}, 0.10};
    double throwSpeedMin = 1.5;
    double throwGain = 2.5;
    double throwSpeedMax = 15.0;
    bool arc = false;
    bool fromHand = true;
    bool drawForThrow = true;
    double earlyRelease = 0.3;
    bool grenadeButton = false;
    bool melee = true;
    double meleeSpeed = 3.0;
    double meleeGunSpeed = 3.5;
    double meleeTravel = 0.12;
    double meleeCooldown = 0.8;
    bool meleeNeedsEnemy = true;
    double meleeReach = 2.0;
    double meleeConeDeg = 75.0;
    bool meleeButton = false;
    bool meleeFist = true;
    bool meleeInstant = true;    // ME3: the fist's and the gun's strike land at once, no lunge, no melee camera (the owner, 2026-12-03)
    bool meleeBladeSound = true; // ME3: the omni-blade's sounds (arming, the strike's swing, the end), the game's own events
    bool meleeHandLook = true;   // ME3: the fist shows the biotic hand (Adept, Vanguard) or the omni-blade (the others)
    double hapticAmplitude = 0.5;
    bool holdBuzz = true;
};
Throwables GetThrowables();
// [Hands], physical cover and crouch (game/posture, research/23; keys appended to an older file with
// their defaults). Both act only in VR on foot (not in the Mako, conversations, menus or cutscenes).
//   noCover          1: the game's cover snapping is off (take cover by crouching or leaning behind things);
//                    a cover the player is already in is left the A button's way
//   physicalCrouch   1: crouching for real crouches Shepard (the game's crouch: a smaller target, ducked
//                    behind low cover); standing up stands him. The crouch button (L3) still toggles it, and
//                    stays until the next physical crouch or stand
//   crouchBelow      crouch when the eyes drop below this fraction of the standing eye height (0.75)
//   standAbove       stand again above this fraction (0.85)
//   crouchDwellS     ...once the head has stayed past it this long (seconds, 0.2)
//   crouchMinDropM   the crouch at least this far under the standing eye height, whatever the calibration's threshold
//                    (meters; 0.25 by default since the owner's yes, 2026-11-18; 0 = off; research/23 "A lean is not a
//                    crouch")
//   crouchLeanRatio  a drop whose head moved forward at least this many times as far as it went down is a lean, not a
//                    crouch (1.0 by default since the owner's yes, 2026-11-18; 0 = off)
//   crouchClick      the sequels: L3 toggles the crouch in VR on foot as on ME1, kept from the game (1, the owner's
//                    2026-11-18; ME1's L3 is the game's own toggle and this key does nothing there)
//   crouchFollow     1: a crouch or stand the game makes against your real posture (not L3's) is put back once its reason
//                    (a walk, a sprint, a vault) is over, unless the game insists (the owner, 2026-11-18); 0: kept until
//                    your next physical crouch or stand, as before
struct Posture {
    bool noCover = true;
    bool physicalCrouch = true;
    ik::posture::CrouchParams crouch;
    double crouchMinDropM = 0.25;
    double crouchLeanRatio = 1.0;
    bool crouchClick = true;
    bool crouchFollow = true;
};
Posture GetPosture();
// [Sights] (appended to an older file that lacks it): gun sights (game/sights, research/21; the keys and
// their meaning are in a new file's block and core/vr/Sights.hpp's Settings).
vr::sights::Settings GetSights();
// [Sights] scopeCapture* (research/39): the scope's real zoomed render (game/ScopeCapture); core/vr/ScopeCapture.hpp's
// Settings says what each key does.
vr::scope_capture::Settings GetScopeCapture();
// Where Halcyon's first-person camera sits from Shepard's head bone with the headset at the
// recenter point (units: forward, right, up in the view's yaw), for the menu's "Put the camera at
// Shepard's eyes" button (src/plugin/MevrMenuTab.cpp). Volatile, never persisted. A host without
// the publication service gets no diagnostics; explicit calibration saves are independent.
// Publisher changes only at mod startup/shutdown while the host has excluded mod callbacks.
void SetCameraOffsetPublisher(void (*publish)(double, double, double));
void PublishCameraOffset(double forward, double right, double up);

// Arm-length calibration API (for a menu, a key or a test; the VR hands tab reaches it through the
// ini instead): measures one T-pose sample (tracking space, meters), and if it is one, saves the
// result as [Arms] armLengthM and uses it from now on (logged). Nullopt: not a T pose, unchanged.
std::optional<ik::ArmLengths> MeasureArmLength(ik::ArmLengthSample const& sample);
// Forgets the calibration (writes armLengthM = 0).
void ClearArmLength();

// Checks the file at most once a second; logs when the values change; measures new samples.
void Refresh();

// [Comfort] (appended to an older file that lacks it; research/31, game/comfort): written key by key by our VR menu's
// Comfort page too.
//   turn              game (default, the menu's Smooth): the game's own turn (its per-camera-mode rate and
//                     acceleration); snap: the mod turns by snapDeg per flick of the right stick; smooth (file only):
//                     the mod's steady turn at turnSpeed
//   snapDeg           degrees per snap (the menu: 30, 45, 60)
//   turnSpeed         smooth (file only): degrees a second at full deflection
//   deadzone, snapThreshold, snapRearm, snapCooldownS: the stick's dead zone (smooth), how far a flick must go to snap,
//                     how near the centre it must come back, and the least time between two snaps
//   vignette          1: the view's edges darken while the stick turns you (vignetteWhen = turn) or also while it
//                     moves you (move); vignetteStrength 0..1
//   walk              head (default): the left stick walks where you look; hand: where the left controller points
vr::comfort::Settings GetComfort();

// [Interact] (research/40): A uses what the head looks at (gaze), the game's prompt big at the object (label,
// labelHeightDeg, combatLabel), the prompt's part of the HUD by hand (crop = x y width height).
vr::interact::Settings GetInteract();
// [SquadContext] (research/54, game/SquadContext): the squad's world read for squad orders. enabled; refreshS: how often
// the scene is read; joinM / splitAboveM: hostiles within joinM of a group's member join it unless they stand splitAboveM
// higher or lower; maxGroups: the nearest groups kept; nearM / farM: the distance bands.
struct SquadContext {
    bool enabled = true;
    double refreshS = 0.25;
    double joinM = 6.0;
    double splitAboveM = 2.5;
    int maxGroups = 6;
    double nearM = 10.0;
    double farM = 30.0;
    double landmarkRangeM = 25.0;  // the level's cover within this of the player is a landmark ("behind that crate")
    int maxLandmarks = 5;
};
SquadContext GetSquadContext();
// [SquadOrders] (research/54, game/SquadOrders): the flat squad orders by gesture. enabled; gesture: the left-grip gesture
// (0: `mevr order` only); followWithinM: a point this close to Shepard is "on me"; enemyConeDeg / memberConeDeg: the
// ray within this of an enemy / a squadmate picks it; minHoldS: a shorter squeeze is a blip; maxHoldS: held longer, called off.
// The left-grip gesture orders and their `gesture` key are gone since 2026-11-18 (the owner: the squad moves only by squad
// placement's B arc); the cones and holds below are the voice orders' and the pointer's.
struct SquadOrders {
    bool enabled = true;
    double followWithinM = 2.0;
    double enemyConeDeg = 8.0;
    double memberConeDeg = 12.0;
    double minHoldS = 0.08;
    double maxHoldS = 8.0;
    double minConfidence = 0.6;  // `mevr say`: a parse below this isn't given
    // Standing orders (research/54): kept per squadmate and re-asserted through the game's orders until a condition ends them.
    bool standing = true;
    bool holdFormation = true;   // a hold through the game's own HOLD formation (0: a move, re-asserted when they drift)
    double reassertS = 4.0;      // a drifted hold or a dropped target is re-ordered this often at most
    double holdRadiusM = 4.0;    // this far from the held point is drifted
    double calmS = 8.0;          // a hold ends this long after the last hostile near it and the last combat
    double retreatHealth = 0.3;  // below this a squadmate gives up a standing order and falls back...
    int overwhelmCount = 3;      // ...or with this many hostiles within 8 m
    bool retreatToCover = true;  // a retreat is a hold at cover between them and the threat (0: a follow)
    double retreatM = 8.0;       // how far back the retreat point lies
    double coverSearchM = 10.0;  // a CoverLink slot within this of it is taken
    double retreatCooldownS = 10.0;
    // The acknowledgement (game/SquadAck): the game's own line is expected after every order; none within ackFallbackS,
    // the order's sound set is played on the squadmate (0: no line for that order).
    bool ackFallback = true;
    double ackFallbackS = 1.0;
    int ackMoveSet = 70;    // StartMoveToConfirmation
    int ackHoldSet = 59;    // HoldingPosition
    int ackAttackSet = 61;  // LOSestablished [verify]
    // Power orders: "tactical" = BioPlayerController.SquadOrderUsePower then ApplyTacticalOrders (the game's own order path,
    // after its m_fTacticalDelayTime); "ai" = the member's BioAiController.AddUsePower as ordered by the player. Both [verify].
    std::string powerRoute = "tactical";
    // Placement by an arc (game/SquadPlace, 2026-11-05): hold the right B on foot, an arc from the right hand, let go: they move
    // where it lands. placeSpeedMS: the arc's launch speed (14: about 20 m at 45 degrees); placeRangeM: no farther than this.
    bool place = true;  // ME1's default on every game (ME2's since its run on Save 4: research/54 "ME2 placement and orders on Save 4")
    double placeSpeedMS = 14.0;
    double placeRangeM = 30.0;
    double placeMinHoldS = 0.15;  // a shorter press of B is a blip
};
SquadOrders GetSquadOrders();
// [Voice] (research/54, game/Voice; the host reads its own keys of the section: enabled, model, device, key, tailMs, duckDb...):
// the radio gesture and what the mod does with the transcript. gesture: a left grip squeeze with the hand at the left ear
// starts a listen; radioRadiusM: how near; earSideM / earDownM: the ear from the eyes; minHoldS: a shorter squeeze is a blip;
// maxHoldS: ended by itself; earlyDispatch: a partial that settled settleMs and parses whole is given before the release;
// deicticLagS: "those" is resolved this long before the line's end; earCue: the left hand buzzes while it is open in the
// radio zone (the holsters' contact buzz: where to squeeze), earCueStrength its amplitude at the ear.
struct Voice {
    bool gesture = true;
    bool earCue = true;
    double earCueStrength = 0.4;
    double radioRadiusM = 0.20;
    double earSideM = 0.08;
    double earDownM = 0.03;
    double minHoldS = 0.15;
    double maxHoldS = 15.0;
    bool earlyDispatch = true;
    double settleMs = 250.0;
    double deicticLagS = 0.3;
};
Voice GetVoice();
// [Vent] (appended to an older file that lacks it; research/45, game/vent): the physical vent of a hot gun, a
// mechanic change (docs/trilogy-design.md "Ammo").
//   enabled          1: with a weapon drawn, squeeze the left grip on the gun's receiver (over and just ahead of
//                    the right hand) and pull it back and away in one fast stroke, letting go: the heat is gone
//   ventCooldownS    seconds between vents
//   ventMinHeat      the gun's heat (as a fraction of ventMaxHeat) under which there's nothing to vent
//   ventMaxHeat      the heat at which ME1's guns overheat (BioWeaponRanged.m_fCurrentHeat's scale: 1.0 [verify];
//                    the log says what heat each overheat happened at)
//   ventSpeedMS      the hand's speed at the release, relative to the gun (m/s)
//   ventTravelM      how far back along the gun the hand must have come (m)
//   ventHoldMaxS     a squeeze held longer is a grip, not a rack
//   effect           1: the game's own cool-down effect (BioWeaponRanged.DoCoolDownEffect) plays on a vent
//   hapticAmplitude  0..1 (0.5 as designed; 0: none); both hands pulse on a vent
//   zoneBackM, zoneFrontM, zoneAboveM, zoneBelowM, zoneSideM: the receiver zone in the gun's frame, meters from
//                    the right hand (core/ik/Vent Zone)
//   animate          1: the visible rack (research/45 section 6): a part of the gun's own model follows the hand back
//                    while it holds the receiver of a hot gun, and snaps forward when it lets go
//   pistolPart, shotgunPart, assaultRiflePart, sniperRiflePart: which bone of the model is that part: auto (the type's
//                    own choice, ik::vent::AutoPartList), none, or bone names (the first the model has)
//   partTravelUnits  how far it may go back (model units; 0 or auto: the part's own, ik::vent::PartTravel)
//   partReturnHz, partDamping: the spring that snaps it forward
struct Vent {
    bool enabled = true;
    double cooldownS = 4.0;
    double minHeat = 0.3;
    double maxHeat = 1.0;
    double speedMin = 1.0;
    double travel = 0.05;
    double holdMax = 1.5;
    bool effect = true;
    double hapticAmplitude = 0.5;
    ik::vent::Zone zone;
    bool animate = true;
    std::array<std::string, 4> parts{"auto", "auto", "auto", "auto"};  // by weapon type (pistol, shotgun, assault, sniper)
    double partTravelUnits = 0.0;  // 0: auto
    double partReturnHz = 9.0;
    double partDamping = 0.5;
};
// The [Vent] key of each type's part, as above.
char const* VentPartKey(int weaponType);
Vent GetVent();

// [Reload] (the sequels: ME2 and ME3 reload thermal clips; ME1 has heat and the vent instead; research/le2-vrik.md "The reload
// by hand"): the LEFT hand takes a clip at the pouch (a body slot, the left hip, on the holsters' body frame and scale) and
// pushes it into the gun's receiver ([Vent]'s zone*: one receiver for the vent and the reload). The game's own reload then runs.
//   enabled          0 (the default since 2026-11-16, the owner: off until its gesture is redesigned with the owner; an
//                    older file's 1 moves to 0 once, marker enabledMoved): the reload by hand; the game's R and its automatic
//                    reload stay either way
//   pouch            right, up, forward, radius: meters from the eyes in the body's frame at a 1.65 m eye height
//   seatedPouch      the same, fixed meters from the neutral head when seated
//   holdTimeoutS     a clip held this long without reaching the receiver is dropped
//   maxStepM         a hand step larger than this in one tick (the gun's frame) is a jump: leave the receiver and come back
//   hapticAmplitude  0..1 (0.5 as designed, 0 = none)
//   onEmpty          1 (the default, 2026-11-29): an empty magazine reloads itself as soon as the gun is in the right hand
//                    (the game's own reload; the game alone reloads an empty gun only at a trigger pull, and VR has no
//                    reload button: ME2's Lazarus tutorial waits for a reload); 0 = only at the trigger, as the game does
//   bButton          1 (the default, the owner 2026-11-29): B reloads on foot in VR (the game's own reload, called by the mod;
//                    B is kept from the game on foot, its melee the physical stroke; Y is squad placement's); 0 = none
struct Reload {
    bool enabled = false;
    bool onEmpty = true;
    bool bButton = true;
    ik::body_slots::Slot pouch{"pouch", ik::body_slots::Weapon::None, {-0.20, -0.60, 0.02}, 0.13};
    ik::body_slots::Slot seatedPouch{"seatedPouch", ik::body_slots::Weapon::None, {-0.28, -0.42, 0.18}, 0.20};
    double holdTimeoutS = 8.0;
    double maxStepM = 0.20;
    double hapticAmplitude = 0.5;
};
Reload GetReload();

// [Hud] (research/41): the player's status on the left wrist (wristStatus, wristWidthM, wristOffset) and the weapon
// panel on the gun (gunStatus, gunWidthM, gunBackM, gunUpM), their bands by hand (wristCrop, gunCrop). The host reads
// the same section for its quads; the mod uses gunStatus and the gun anchor's offsets.
vr::hud_pieces::Settings GetHud();

// [Mako] (research/44): the Mako in VR (game/mako).
//   handAim          1: the cannon and machine gun fire where the right controller points (the shot's direction
//                    rewritten in BioPlayerController.GetAdjustedAimFor, toward what the controller's ray hits)
//   turret           1: the turret model turns to it, through the game's own SetDesiredTurretAimPoint
//   turretSeam       where that call is made: 1 the mod's tick (after the world tick), 2 after the vehicle's own
//                    Tick (inside the world tick), 4 the pose stage; add them (default 3; the log says which one the game lets stand)
//   reticle          1: the controller's ray goes to the host as the aim ray (its hand reticle in the Mako)
//   vignette         1: the comfort vignette ([Comfort] vignette, vignetteWhen) also while the Mako turns or moves
//   moveSpeed        Unreal units a second from which the Mako counts as moving (vignetteWhen = move)
//   turnRate         degrees a second of yaw from which it counts as turning
//   aimRangeM        how far the controller's ray is traced for the aim point (meters)
//   calibratedLine   1: a saved pistol calibration's line stands in for the controller's aim pose, as on foot
struct Mako {
    bool handAim = true;
    bool turret = true;
    int turretSeam = 3;
    bool reticle = true;
    bool vignette = true;
    float moveSpeed = 150.0f;
    float turnRate = 20.0f;
    float aimRangeM = 200.0f;
    bool calibratedLine = true;
    // Riding in the cockpit the head aims the turret (the owner, 2026-11-18: the hands drive), unless the auto-turret switch on the
    // stick's base gives it to the gunner; autoTurret: that switch's state at the start (game/CockpitPanel keeps it after).
    bool headAim = true;
    bool autoTurret = false;
    // The thrusters (the user, 2026-11-03): their fuel burns this fast while they fire (0.4: 2.5 times as long; 1: the game's).
    // While the jump jets fire the Mako is held at the attitude the stick asks for (level when it isn't held): thrusterPitchDeg at a
    // full forward or back tilt, thrusterRollDeg at a full left or right one (0: always level that way), turning at most
    // thrusterRateDeg a second; thrusterStabilize = 0: none of it. The booster is the game's own (the user, 2026-11-04).
    float thrusterBurnScale = 0.4f;
    bool thrusterStabilize = true;
    float thrusterPitchDeg = 20.0f;
    float thrusterRollDeg = 15.0f;
    float thrusterRateDeg = 60.0f;
    // Steering with the throttle at zero spins the Mako on the spot at up to this many degrees a second (the user, 2026-11-03:
    // the tank simulation's own turn in place drove both tracks forward and pivoted); 0: the game's pivot.
    float spinRateDeg = 60.0f;
    vr::mako_controls::Settings controlSettings;  // the physical lever and stick (research/46)
    // The gunner (research/47 "The gunner"): gunner, gunnerRangeM, gunnerHandbackS, gunnerCannon.
    vr::mako_gunner::Settings gunner;
};
Mako GetMako();

// [Cockpit] (research/47 "Riding in the Mako", docs/mako-cockpit-goal.md): the cockpit around the player in the Mako.
//   enabled       1: entering the Mako runs the cockpit's script (the parts, the screens, the ride); leaving it clears them
//   script        that script, from the ASI folder: `mevr cockpit` lines without those two words (tools/cockpit/place.py --script)
//   followCamera  1: while riding, the game's chase camera (the centre screen) keeps its angle to the Mako as it turns
//   seated        1: Shepard sits in the cockpit's chair under the player, the hands on the controls while held (research/47)
struct Cockpit {
    bool enabled = true;
    std::string script = "cockpit\\cockpit.txt";
    bool followCamera = true;
    bool seated = true;
    vr::cockpit_hazard::Settings hazard;  // hazard, hazardBelow, hazardPeriodS, hazardWash (the red alarm lights)
    // showTurret = 1 (research/47 "The cannon over the cabin"): riding in the cockpit, the Mako's own turret (its base, the cannon and
    // the machine gun) stays visible to the eyes over the cabin, and its shots start at the firing gun's muzzle (the game's start is
    // the camera's, at the eye's height). The cockpit's eye sits under the turret (place.py's ride line, 0.25 m over the origin).
    bool turret = true;
};
Cockpit GetCockpit();

// [Spectator] (research/49): the spectator camera for promotional stills and video (core/vr/Spectator.hpp's Settings:
// enabled, width, height, fovDeg, camera = head|free, smoothS, format = float|rgba8, rate, post, near, far, mirror,
// layers, viewActor, hideHead). Off by default.
vr::spectator::Settings GetSpectator();

// [Galaxy] (research/51): the galaxy map as a hologram (hologram, distanceM, belowM).
vr::galaxy_map::Settings GetGalaxy();
// [WorldUi] (research/53): the game's full-screen screens in the room.
vr::world_ui::Settings GetWorldUi();

// [Game] (research/47 "Why the Mako wouldn't let Shepard out"): the game's own behaviour around VR.
//   pauseUnfocused  1: the game freezes the world while its window has no focus, as ME1 does; 0 (the default since
//                   2026-11-05, the owner's dev setting): it runs on (game/FocusPause)
//   cameraCollision 1: the game's camera collision in first person too; 0 (the default, 2026-11-11): off while the view is
//                   head-tracked on foot (game/CameraCollision: it dropped the view to Shepard's knees beside walls)
//   hints           0 (the default, 2026-11-30, the owner's "Hide tutorial prompts"): ME2's and ME3's tutorial hints hidden
//                   (game/TutorialHints: they name the pad's buttons); 1: as the game's own Gameplay option says
struct Game {
    bool pauseUnfocused = false;
    bool cameraCollision = false;
    bool hints = false;
};
Game GetGame();

} // namespace mevr::game::hand_calibration

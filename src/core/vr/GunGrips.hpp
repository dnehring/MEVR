// SPDX-License-Identifier: MIT
#pragma once

// A mounted gun swung by the player's hands on its grips (research/le3-mounted-guns.md section 8; the owner, 2026-11-25: "first
// person experiences where we are physically operating the turrets"). Game-independent and unit-tested (tests/GunGripsTests.cpp);
// ME3's adapter is game/MountedGun. Two parts:
//   - Grips: a grip squeeze at a handle grabs it; while one or both handles are held the gun turns about its pivot so the held
//     handles follow the hands (a rigid turn: the hand's azimuth around the pivot is the gun's yaw, its elevation the pitch, with
//     the sign of where the handle sits: behind the pivot a raised hand lowers the muzzle), clamped to the gun's own limits and
//     slewed at a heavy gun's rate; let go, the gun stays where it points. The trigger of a hand on a handle fires.
//   - Seat: where the player's view stands at the gun (the game's camera placed so the tracked head lands at the gunner's eyes,
//     at the player's own eye height over the gun's floor, facing the gun as the player faced when he took it), kept in the gun's
//     base frame so a moving base carries it.
// Unreal units and axes (x forward, y right, z up; yaw + turns right, pitch + up), angles in degrees here.

#include "core/vr/GunSeat.hpp"

#include <array>
#include <cstdint>

namespace mevr::vr::gun_grips {

using Vec = gun_seat::Vec;

// The pad mapping's grip latch (vr::mako_controls' kGripOn/Off: the same squeeze everywhere) and the trigger's.
inline constexpr float kGripOn = 0.6f;
inline constexpr float kGripOff = 0.4f;
inline constexpr float kTriggerOn = 0.6f;
inline constexpr float kTriggerOff = 0.4f;
// A hand tracked again within this long keeps its handle.
inline constexpr double kTrackingGraceS = 0.5;
// A hand nearer than this (flat) to the pivot's vertical axis gives no yaw (its azimuth is noise).
inline constexpr double kMinFlatM = 0.08;

inline constexpr int kLeft = 0;
inline constexpr int kRight = 1;

struct Settings {
    double grabRadiusM = 0.14;    // a grip this close to a handle can take it
    double yawClampDeg = 0.0;     // half the gun's yaw range about its base facing (the game's YawClamp); 0: all round
    double pitchUpDeg = 35.0;     // how far the muzzle rises / drops from level (the game's MaxPitchAngle for both, when known)
    double pitchDownDeg = 35.0;
    double slewDegS = 240.0;      // the gun's fastest turn (a heavy gun lags a fast hand a little)
    double followS = 0.04;        // the turn's smoothing time constant
    bool eitherHandFires = true;  // the trigger of either hand on a handle fires; false: only the right hand's
};

struct Hand {
    bool tracked = false;
    Vec grip;              // the controller's grip pose in the world
    float squeeze = 0.0f;  // 0..1
    float trigger = 0.0f;  // 0..1
};

struct Input {
    double deltaSeconds = 0.0;
    bool active = false;        // first person at the gun with grip operation on: else every hold ends, nothing fires
    double unitsPerMeter = 100.0;
    Vec pivot;                  // the gun's turn centre in the world (the look-at control's bone: the pitch axis, the handles' frame)
    // Where the gun yaws about, if not the pivot (ME3's guns: the Shield bone; the Gun bone orbits it 10.7 cm out, so a hand's
    // azimuth about the moving Gun bone was measured about the wrong axis and fed back into the yaw a little; section 12).
    bool hasYawCentre = false;
    Vec yawCentre;
    double baseYawDeg = 0.0;    // the gun's centre facing (its actor's yaw): the yaw clamp is about it
    std::array<Vec, 2> handles{};  // each handle in the gun's aim frame relative to the pivot (x along the barrel, y right, z up)
    int handleCount = 2;
    std::array<Hand, 2> hands{};
};

enum class Event : std::uint8_t { None, Near, Grabbed, Released };

struct Output {
    double yawDeg = 0.0;    // the gun's aim relative to its base facing
    double pitchDeg = 0.0;  // ...and from level
    std::array<int, 2> holds{-1, -1};      // which handle each hand holds (-1: none)
    std::array<bool, 2> atHandle{};        // each hand within reach of a handle it does not hold (never `near`: a Windows.h macro)
    std::array<Event, 2> events{};         // this step, per hand (for the haptics and the log)
    std::array<Vec, 2> handleWorld{};      // where the handles are now (after this step's turn)
    bool held = false;      // any handle held
    bool fire = false;      // a holding hand's trigger is pulled
    double targetYawDeg = 0.0;   // where the hands want it (before the slew)
    double targetPitchDeg = 0.0;
};

// The world point of a gun-frame offset `local` for a gun turned to `yawDeg` (world) and `pitchDeg`: FRotationMatrix's axes
// (forward (cp cy, cp sy, sp), right (-sy, cy, 0), up (-sp cy, -sp sy, cp)).
Vec ToWorld(Vec const& pivot, double yawDeg, double pitchDeg, Vec const& local);
// The inverse: a world point in the gun's frame.
Vec ToLocal(Vec const& pivot, double yawDeg, double pitchDeg, Vec const& world);
// The world direction of the barrel at that aim.
Vec Forward(double yawDeg, double pitchDeg);
// `deg` to (-180, 180].
double Wrap(double deg);

class Grips {
public:
    Output Step(Input const& in, Settings const& settings);
    // The gun's current aim (relative to its base facing): where a first hold starts from (no jerk at the grab).
    void Seed(double yawDeg, double pitchDeg);
    // The hands already closed on the handles (the walk-up grab, section 12): each tracked hand whose squeeze is still on
    // (kGripOff) holds `handleOf[hand]` (-1: none) from where it is now, as if it had just grabbed it there: no squeeze edge
    // needed, nothing moves. The number of hands that now hold.
    int Adopt(Input const& in, std::array<int, 2> const& handleOf);
    void Reset();
    double Yaw() const { return yaw_; }
    double Pitch() const { return pitch_; }

private:
    struct Hold {
        int handle = -1;
        double yaw0 = 0.0;     // the gun's aim when this hand took hold
        double pitch0 = 0.0;
        double azimuth0 = 0.0; // the hand around the pivot then (world yaw)
        double elevation0 = 0.0;
        double sign = -1.0;    // -1: the handle behind the pivot (a raised hand lowers the muzzle)
        bool yawValid = true;
        double lostS = 0.0;    // untracked for this long
        double lastYaw = 0.0;  // this hand's last wanted aim (kept while untracked or on the axis)
        double lastPitch = 0.0;
    };
    std::array<Hold, 2> holds_{};
    std::array<bool, 2> squeezed_{};  // the latch
    std::array<bool, 2> near_{};
    std::array<bool, 2> trigger_{};
    double yaw_ = 0.0;
    double pitch_ = 0.0;
};

// ---- The seat: where the game's camera stands so the head lands at the gunner's eyes --------------------------------------

struct SeatInput {
    Vec eye;                    // the gunner's eyes in the world (only x and y count)
    double floorZ = 0.0;        // the floor the gunner stands on
    double eyeHeightM = 1.65;   // the player's own eye height over the floor now (the headset's floor sample)
    double unitsPerMeter = 100.0;
    double headYawDeg = 0.0;    // the head's yaw in the view relative to the camera (the renderer's head look, + right)
    Vec headOffset;             // the renderer's head translation from the camera along the camera's axes (x forward, y right, z up), units
    double gunYawDeg = 0.0;     // the gun actor's yaw and place now (the frame the seat is kept in)
    Vec gunLocation;
    double faceYawDeg = 0.0;    // where the head should face (world yaw): the gun's centre facing
};

// The seat, in the gun actor's frame: the camera's place and yaw relative to it.
struct Seat {
    Vec cameraLocal;           // the camera's offset from the gun actor, in the actor's yaw frame
    double cameraYawLocalDeg = 0.0;
    double cameraPitchDeg = 0.0;  // the camera's pitch (0: level, the seat; the walk-up hold keeps the on-foot camera's)
};
// At the seat's start: the camera put so the head (headOffset from the camera, turned headYawDeg from it) is at `eye` and the
// floor plus eyeHeightM, and faces faceYawDeg.
Seat PlaceSeat(SeatInput const& in);
// Each tick: the camera's world place and yaw for a gun actor at `gunLocation` facing `gunYawDeg` (a moving base carries it).
struct Camera {
    Vec location;
    double yawDeg = 0.0;
    double pitchDeg = 0.0;
};
Camera SeatCamera(Seat const& seat, Vec const& gunLocation, double gunYawDeg);

// ---- Walk up and grip (section 12; the owner, 2026-11-25: "walk up to the turret and grip it with both hands and can
// immediately use it") ---------------------------------------------------------------------------------------------------------

// The camera that puts the renderer's head at `eye`: the renderer builds the head on the camera plus `offset` along the camera's
// axes (forward, right, up; FRotationMatrix's, roll 0), so the camera is the eye less that offset. The walk-up hold: the eyes on
// foot at the grab (with the floor lock's correction, which the vehicle's view doesn't get) and that frame's offsets give the
// camera that shows the same eyes in the gun.
Vec CameraForEye(Vec const& eye, double yawDeg, double pitchDeg, Vec const& offset);
// The inverse of SeatCamera: a world camera kept in a gun actor's frame (the walk-up hold: fixed in the world for a static gun,
// carried by its base if it moves).
Seat HoldSeat(Vec const& cameraWorld, double cameraYawDeg, double cameraPitchDeg, Vec const& gunLocation, double gunYawDeg);

struct WalkUpSettings {
    double grabRadiusM = 0.14;  // a squeeze this close to a handle closes the hand on it
    double keepRadiusM = 0.30;  // a closed hand carried further than this off its handle (on foot the gun doesn't follow) lets go
};

struct WalkUpInput {
    double deltaSeconds = 0.0;
    bool active = false;          // on foot, head-tracked, controllers, our menu closed, the setting on, an unmanned gun near
    double unitsPerMeter = 100.0;
    std::array<Vec, 2> handles{};  // the gun's grips in the world (0 its left, 1 its right)
    int handleCount = 2;
    std::array<Hand, 2> hands{};
};

struct WalkUpOutput {
    std::array<int, 2> closed{-1, -1};   // the handle each hand has closed on (-1: none)
    std::array<bool, 2> atHandle{};      // within reach of a handle it hasn't closed on
    std::array<Event, 2> events{};       // Near, Grabbed (closed on one), Released
    bool man = false;                    // this step both hands closed on the two grips: man the gun (once)
};

// Walking up to an unmanned gun on foot: a hand closes on a grip with a squeeze there (a squeeze held while arriving doesn't
// count, as Grips'); both grips closed is the gun's: `man` once, then nothing until Reset (the caller resets when the gun is
// left or another gun is near). Each hand takes the nearest grip the other hand hasn't closed on.
class WalkUp {
public:
    WalkUpOutput Step(WalkUpInput const& in, WalkUpSettings const& settings);
    void Reset();
    std::array<int, 2> Closed() const { return {closed_[0], closed_[1]}; }

private:
    std::array<int, 2> closed_{-1, -1};
    std::array<bool, 2> squeezed_{};
    std::array<bool, 2> near_{};
    bool manned_ = false;
};

// Letting go to leave (section 12, [MountedGun] releaseLeaves): after the gun has been held, both hands off it for `afterS`
// leaves it, where the gun allows it; a gun that keeps the player (bAllowedToLeave false: the moving guns) is only let go.
struct LeaveSettings {
    bool releaseLeaves = true;
    double afterS = 0.5;
};
enum class LeaveStep : std::uint8_t { Holding, Counting, Leave, LockedIn, Idle };
class LeaveTimer {
public:
    // `held`: any hand holds a grip this tick. `allowed`: the gun lets the player leave. Leave (once) or LockedIn (once) when
    // the hands have been off for afterS; Idle before the first hold and after the answer, until Reset.
    LeaveStep Step(double deltaSeconds, bool held, bool allowed, LeaveSettings const& settings);
    void Reset();
    double ReleasedS() const { return releasedS_; }

private:
    bool everHeld_ = false;
    bool answered_ = false;
    double releasedS_ = 0.0;
};

// The view handed back to the game on foot after a walk-up gun is left (section 12): the held camera written until the pawn
// has been placed so the game's own on-foot camera stands where the held one does (flat; the floor lock gives the height), then
// let go at once; if the place can't be reached (the pawn wouldn't go there), eased from the held camera to the game's.
struct HandBackSettings {
    double matchM = 0.03;        // the game's camera this close (flat) and...
    double matchDeg = 1.5;       // ...this close in yaw: the same view, let go
    double settleS = 0.25;       // the pawn still this long (the exit animation over) before it is placed
    double settleMaxS = 2.5;     // ...or after this long
    int tries = 3;               // placements before the ease
    double tryGapS = 0.15;
    double easeS = 0.35;
    double maxS = 5.0;           // the hold never outlasts this
    // On foot, the game's camera this long to come under the held view by itself before anything is placed (the shut-down: the
    // pawn wasn't moved, but ME3's camera blends from the gun's third-person camera to the on-foot one for about half a second;
    // placing the pawn by a mid-blend camera moved Shepard 1.4 m). 0: place as soon as the pawn has settled.
    double matchWaitS = 0.0;
};
struct HandBackInput {
    double deltaSeconds = 0.0;
    bool onFoot = false;          // game mode 0 with the player's own pawn again
    bool pawnStill = false;       // the pawn moved under a unit this tick
    bool scene = false;           // a conversation, cutscene or movie runs: its camera is the picture
    double unitsPerMeter = 100.0;
    Vec held;                     // the held camera (world)
    double heldYawDeg = 0.0;
    double heldPitchDeg = 0.0;
    bool gameValid = false;       // the game's own camera this tick (before the hold wrote over it)
    Vec game;
    double gameYawDeg = 0.0;
    double gamePitchDeg = 0.0;
};
struct HandBackOutput {
    bool write = false;           // write `camera` over the game's this tick
    Camera camera;
    bool place = false;           // move the pawn by (moveX, moveY) and turn the controller by turnDeg now
    double moveX = 0.0, moveY = 0.0, turnDeg = 0.0;
    bool done = false;            // handed back (once): stop writing
    bool eased = false;           // ...by the ease, not a match
    bool timedOut = false;
    bool toScene = false;         // ...because a scene took the camera
};
class HandBack {
public:
    void Start();
    bool Active() const { return active_; }
    HandBackOutput Step(HandBackInput const& in, HandBackSettings const& settings);
    void Reset() { *this = HandBack{}; }

private:
    bool active_ = false;
    double t_ = 0.0;
    double stillS_ = 0.0;
    double onFootS_ = 0.0;
    int tries_ = 0;
    double sinceTryS_ = 1e9;
    double easeT_ = -1.0;  // >= 0 while easing
    double matchedS_ = 0.0;
};

// ---- The body never leaves (section 13; the owner, 2026-11-25: "it behaves as if my skeleton never left"; "letting go with both
// hands would trigger the turret to 'shut down'") ------------------------------------------------------------------------------

// While a gun is manned the game's controller possesses the gun and Shepard is its Driver (DriverEnter: hard-attached to the
// gun's Socket_Synch, its AnimTree's 'Driving' blend at the authored gunner pose). The body pipeline (arm IK to the controllers,
// the body follow, the legs, the body scale, the fingers, hand contact) poses that driver exactly as on foot, in the seat's view
// frame, whenever this says so; otherwise the old rule hides him (no authored Shepard in first person, research/76).
struct BodyInput {
    bool setting = true;           // [MountedGun] body
    bool seated = false;           // a gun manned (the controller's pawn is the gun)
    bool firstPerson = false;      // the view stands at the gun (a walk-up hold or a placed seat)
    bool driver = false;           // the gun's Driver is a pawn with a skeleton the body pipeline can pose
    bool frame = false;            // the seat's view frame is fresh
    double driverFromEyesM = 0.0;  // flat: the driver's place (the pawn's location) from the view's eyes
};
struct BodySettings {
    double maxApartM = 1.0;    // the driver further than this from the eyes (a script's possession from 20 m away) isn't posed
    bool hideFallback = true;  // [MountedGun] hideBody: where it isn't posed in first person, the driver is hidden
};
enum class BodyWhy : std::uint8_t { Posed, Off, NotSeated, NotFirstPerson, NoDriver, NoFrame, TooFar };
struct BodyDecision {
    bool posed = false;   // the body pipeline poses the driver this tick
    bool hidden = false;  // the driver's meshes hidden instead
    BodyWhy why = BodyWhy::NotSeated;
};
BodyDecision DecideBody(BodyInput const& in, BodySettings const& settings);
char const* Describe(BodyWhy why);

// The turret shut down (both grips let go for LeaveSettings::afterS on a gun that lets the player leave): the game's own forced
// exit (SFXGameModeVehicle.ExitVehicle's: DriverLeave(true) once bAllowedToLeave is checked here), with no exit animation; the
// pawn left where it stands (the exit's animation ended as it starts); the view held only until the game's camera, blending from
// the gun's to the on-foot one, stands under it (matchWaitS), then let go at once: no wait for an exit animation (settleS 0), no
// placement by a camera still on its way.
HandBackSettings ShutDownHandBack();

// ---- The owner's answers (section 14, 2026-11-25): walk up manually, the hands on the handles --------------------------------

// The game's A on a mounted gun (SFXVehicle_MountedGun.Used: custom action 13, which walks Shepard to the gun, then DriverEnter)
// never walks Shepard in VR on foot: within the walk-up's reach A mans the gun where the player stands, the walk-up's way (its
// TryToDrive, as both grips would); further away it is refused (the refusal buzz and a log line: walk up to it).
struct UseInput {
    bool ours = false;        // the mod's own call (the console's `mevr mountgun enter`, the grab's grabRoute = use): the game's route
    bool vrOnFoot = false;    // on foot with a head-tracked view of the player's own (no held view, no menu)
    bool walkUpOn = false;    // [MountedGun] grabToMan, firstPerson and grips: the walk-up exists to man it with
    bool manned = false;      // the gun has a driver already (Used does nothing then)
    double gripsFromEyesM = -1.0;  // flat: the eyes to the nearer of the gun's two grips; < 0 the grips weren't found
};
struct UseSettings {
    bool fromAfar = false;    // [MountedGun] useFromAfar: 1 keeps the game's old walk-to-gun
    double reachM = 0.9;      // [MountedGun] useReachM: the grips this near the eyes (flat) are within the hands' reach
};
enum class UseStep : std::uint8_t {
    Game,     // the game's own route runs (not VR on foot, the setting, the mod's call, no grips to man it by)
    ManHere,  // the walk-up's manning where the player stands; the game's walk ended as it started
    Refuse,   // too far: the walk ended as it started, the refusal buzz
};
UseStep DecideUse(UseInput const& in, UseSettings const& settings);
char const* Describe(UseStep step);

// The guns that keep the player (section 15; the owner, 2026-11-25: "for moving shuttle scenes we would expect to not be able to
// leave"): a gun the game won't let go of (bAllowedToLeave 0: both moving guns), or one on a moving base (hard-attached to a base
// that isn't static, or measured moving while manned), is never left by letting go: the hands off it, it stops firing and holds
// where it points; the player stays on it (the game's own exits refuse, the left stick moves nobody) until the level takes him off.
struct KeepInput {
    bool allowedToLeave = true;  // SFXVehicle_MountedGun.bAllowedToLeave
    bool movableBase = false;    // hard-attached (bHardAttach) to a Base that isn't bStatic: a shuttle, a matinee's InterpActor
    bool measuredMoving = false; // the base was measured moving while manned (over 30 u/s)
};
enum class Keep : std::uint8_t { Free, NotAllowed, MovingBase };
Keep KeepsPlayer(KeepInput const& in);
char const* Describe(Keep keep);

} // namespace mevr::vr::gun_grips

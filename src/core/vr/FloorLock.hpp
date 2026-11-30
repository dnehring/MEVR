// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/Floor.hpp"

#include <cstdint>
#include <optional>

namespace mevr::vr::floor_lock {

// What a held world view stands on (a conversation or a scripted moment shown in the world, first person; research/69 item 50,
// the owner's rule of 2026-11-30): "my height matches whatever my actual height is ... if I was just controlling my regular
// body". While the view stands at Shepard its height is the floor lock's on foot, every frame: the floor under his cylinder plus
// the player's live STAGE eye (Correct below, with the held floor in PawnSample::floorZ); the hold gives only the place on the
// floor and the facing. The mod's per-game adapters (game/ConversationWorld, game/SequelConversationWorld) say which, each tick.
enum class HeldStand : std::uint8_t {
    None = 0,     // no held view, or one that keeps its own height: Shepard seated (the seat's), the 3D screen, a flat screen
    Shepard = 1,  // the view stands at Shepard's pawn: the floor under his cylinder (Location.z - CollisionHeight)
    Apart = 2,    // the view walks apart from him (a walk-in by the view, "the view left him"): the floor under the player's place
};
char const* Name(HeldStand stand);
// The adapters' facts, in one place: no stand while not shown in the world or while seated; apart while the view walks alone.
struct HeldFacts {
    bool shown = false;   // the mod holds the world view (a conversation or a moment in the world, its hold published)
    bool seated = false;  // Shepard sits and the view sits with him (the seat sets the eye: StepSeat, the sequels' seat)
    bool apart = false;   // the view walks apart from his pawn (ME1's gC.detached; the sequels' moment away from him)
};
HeldStand StandFor(HeldFacts const& facts);

// Copied on the game thread through reflection; no engine pointers cross into the renderer.
struct PawnSample {
    bool onFoot = false;
    bool pawn = false;
    bool cover = true;       // failed reflection stands down
    bool cameraOwned = false;
    bool floorValid = false;
    double floorZ = 0.0;     // Actor.Location.z - CylinderComponent.CollisionHeight
    std::uint64_t timeMs = 0;
    // Extended size-checked payload, no new HostServices callback. Never the measured seated height.
    bool seated = false;
    // A native traversal move plays (ME2's vault: game/Traversal's Moving()): the pawn's place steps while the game's
    // camera stays smooth, so the host holds its correction (MoveHold). In the padding after `seated`: the size is the same.
    bool traversalMove = false;
    // A held world view (HeldStand, as a byte) and whether its height is the floor lock's (false: the mod's broken run `mevr convo
    // eyeheight old`, the stand still published for the measure). With a stand, floorZ/floorValid are that view's floor. In the
    // padding after traversalMove: the size is the same (static_assert below).
    std::uint8_t heldStand = 0;
    bool heldLock = false;
    double standingEyeM = 0.0; // calibrated standing eye, else frozen standing Shepard; 0 while learning
};
static_assert(sizeof(PawnSample) == 40, "PawnSample crosses into the host by size (HostServices::floorLockSampleSize)");

struct Context {
    bool enabled = true;
    bool world = false;
    bool view = false;      // a head-tracked view of the world is drawn (host_view::State::valid), held or not
    bool firstPerson = false;
    bool cutscene = false;
    bool screen = false;
    bool frontEnd = false;
    bool galaxyCamera = false;
    bool menu = false;
    PawnSample pawn;
    double heightOffsetM = 0.0; // manual view delta, applied after the standing/seated height solve
};

bool Applies(Context const& context);
// The held view's lock: the mod says a held view stands at Shepard or apart from him (PawnSample::heldStand) with the rule on
// (heldLock), a world view is drawn, no menu. It takes precedence over Applies (the held floor is the view's).
bool HeldApplies(Context const& context);
bool Fresh(std::uint64_t sampleMs, std::uint64_t nowMs);
bool ValidFloor(floor::State const& sample, std::uint64_t nowMs);

struct Result {
    bool active = false;
    double correction = 0.0;
    double centreZ = 0.0;
    bool held = false;      // active through HeldApplies (a held view), not the on-foot lock
};
// rawCameraZ is BEFORE any common or per-eye translation. commonWorldZ includes ALL framing/lean terms.
Result Correct(Context const& context, floor::State const& sample, std::uint64_t nowMs,
    double rawCameraZ, double commonWorldZ, double unitsPerMeter, std::optional<double> seatedEyeM = std::nullopt);

// The mod's half of the held rule: the held place's height (the camera the host draws from, before the head's own common offsets
// `commonZ`) that puts the drawn centre where Correct does, floorZ + unitsPerMeter * eyeM. The host's correction is then only
// the head's movement since the mod's tick, and a stand-down (a seat) starts from the right height. nullopt for an eye outside
// 0.2..2.7 m (as ValidFloor) or a value that isn't finite.
std::optional<double> HeldBaseZ(double floorZ, double eyeM, double unitsPerMeter, double commonZ);

// The measure of the held view's height (research/69 item 50): each frame drawn the centre's height over the held floor against
// the player's eye (its error, metres), its largest error and every step of the error over `jumpM` in one frame; the floor's
// own steps (a ride, a teleport under a dip) apart. The host feeds it the frames it corrects or would (the broken run).
struct HeldFrame {
    HeldStand stand = HeldStand::None;  // None: no held view this frame (ends a stretch)
    bool lock = false;
    double centreZ = 0.0;
    double floorZ = 0.0;
    double eyeM = 0.0;
    double unitsPerMeter = 100.0;
    std::uint64_t ms = 0;
};
struct HeldNote {
    bool began = false;
    bool ended = false;
    bool jump = false;         // the error stepped over jumpM in this frame
    bool floorStep = false;    // the floor stepped over jumpM in this frame (the view follows: a ride, a teleport)
    bool eyeStep = false;      // the eyes' height over the floor stepped over jumpM in this frame (with the player's eye, or not)
    bool standChanged = false; // Shepard <-> Apart within a stretch
    double errorM = 0.0;       // this frame's: (centreZ - floorZ) / unitsPerMeter - eyeM
    double stepM = 0.0;        // the error's step from the frame before
    double floorStepM = 0.0;   // the floor's step from the frame before
    double overFloorM = 0.0;   // (centreZ - floorZ) / unitsPerMeter
    double overStepM = 0.0;    // the eyes' height over the floor: its step from the frame before
};
struct HeldStretch {
    std::uint64_t frames = 0;
    std::uint64_t lockedFrames = 0;
    double maxErrorM = 0.0;    // signed, the largest |error|
    std::uint64_t maxAtMs = 0;
    unsigned jumps = 0;
    double maxStepM = 0.0;
    unsigned floorSteps = 0;
    double maxFloorStepM = 0.0;
    unsigned eyeSteps = 0;     // frames whose eyes-over-floor stepped over jumpM (a jump of the drawn view relative to its floor)
    double maxEyeStepM = 0.0;
    std::uint64_t beganMs = 0;
};
class HeldWatch {
public:
    explicit HeldWatch(double jumpM = 0.03) : jumpM_(jumpM) {}
    HeldNote Feed(HeldFrame const& frame);
    HeldStretch const& Stretch() const { return stretch_; }   // the stretch going on, or the last one after `ended`
    bool On() const { return on_; }
private:
    double jumpM_;
    bool on_ = false;
    HeldStand stand_ = HeldStand::None;
    double lastErrorM_ = 0.0;
    double lastFloorZ_ = 0.0;
    double lastOverM_ = 0.0;
    HeldStretch stretch_;
};

// While a native traversal move plays (PawnSample::traversalMove) the pawn's floor is held where it stood relative to the
// game's camera on the tick before the move began, and the eye is solved from that (the headset's live eye height still
// counts): the animation steps the pawn's place (0.8-0.9 m at a time in ME2's vault) while the game's camera rides smoothly on
// its bone, so a correction solved from the pawn's floor would move the eye in those steps and away from Shepard's head (arm
// IK then took the view for third person: gotchas/floor-lock-through-a-traversal-move). When the move ends the game's camera
// is still settling (ME2's vault: 52 units high, at rest 0.8 s later), so the hold lasts until the pawn's floor is back within
// `releaseM` of the held one (the eye then joins the fresh solve with a step of at most that), and past `waitS` it eases there
// at `easeMS`. No move, no change (ME1). `eligible`: the lock is enabled in an ordinary first-person world with a pawn (the
// move itself may fail other gates, e.g. its camera mode); not eligible releases at once.
struct MoveHoldSettings {
    double releaseM = 0.02;
    double waitS = 1.5;
    double easeMS = 0.5;
};
struct MoveInput {
    Result fresh;               // Correct's result this frame
    bool moving = false;        // PawnSample::traversalMove
    bool eligible = false;
    double rawCameraZ = 0.0;
    double commonWorldZ = 0.0;
    double floorZ = 0.0;        // the pawn's floor Correct used (Context::pawn.floorZ)
    double unitsPerMeter = 100.0;
    std::uint64_t nowMs = 0;
};
class MoveHold {
public:
    enum class Phase { None, Moving, Settling };
    Result Step(MoveInput const& in, MoveHoldSettings const& settings = {});
    Phase State() const { return phase_; }
    bool Holding() const { return phase_ != Phase::None; }
    double Held() const { return correction_; }          // the correction last answered while holding
    double FloorGap() const { return gap_; }             // the held floor below the game's camera (units, negative)
    double SettleGap() const { return settleGap_; }      // while settling: the fresh floor's distance from the held one
    bool Eased() const { return eased_; }                // the settle went past waitS and eased
    std::uint64_t EndedMs() const { return endedMs_; }   // the move's end (Settling)
    void Reset() { *this = {}; }
private:
    Phase phase_ = Phase::None;
    bool haveLast_ = false;
    double gap_ = 0.0;         // floorZ - rawCameraZ, held (outside a move: the last active one)
    double eye_ = 0.0;         // fresh centreZ - floorZ: the eye's height over the floor, live while the fresh solve is active
    double correction_ = 0.0;
    double settleGap_ = 0.0;
    bool eased_ = false;
    bool wasMoving_ = false;
    std::uint64_t endedMs_ = 0;
    std::uint64_t lastMs_ = 0;
};

// A standing reference settles once per skeleton. Neither kind of crouch can contribute; the live eye is never a target.
class StandingReference {
public:
    void Feed(std::uintptr_t skeleton, bool physicalCrouch, bool gameCrouch, bool holstered,
        double stageEyeM, double shepardEyeM, double dt, bool seated = false);
    // Shepard's standing eye height saved from an earlier run for this skeleton's mesh: Shepard() answers it at once, while
    // Feed still measures; Measured() is this run's own value once settled (it then replaces the saved one). A seed for
    // another skeleton than the next Feed's is dropped with the rest. Outside 0.8..2.5 m: ignored.
    void Seed(std::uintptr_t skeleton, double shepardEyeM);
    std::optional<double> Player() const { return player_; }
    std::optional<double> Shepard() const { return shepard_; }
    std::optional<double> Measured() const { return measured_; }
    bool Seeded() const { return seeded_; }
private:
    std::uintptr_t skeleton_ = 0;
    bool seeded_ = false;
    std::optional<double> measured_;
    double quietSeconds_ = 0.0;
    double seconds_ = 0.0;
    double playerSum_ = 0.0;
    double shepardSum_ = 0.0;
    std::optional<double> player_;
    std::optional<double> shepard_;
};

} // namespace mevr::vr::floor_lock

// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <array>
#include <cstdint>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Vaulting and climbing in VR (research/le2-le3-vr-traversal.md, the owner's design; research/le2-traversal.md, ME2's first
// gate). The game owns the move: its admission, the pawn, collision, root motion, timing and events. What VR adds, all here and
// game-independent (pure, unit-tested in tests/TraversalTests.cpp):
//   - the press rule: a fresh press of the action button commits one native action; proximity, walking, looking, a held
//     button, the press that only took cover and a press begun in a menu never do (PressTracker, Judge);
//   - the record of one move: when it was asked for, began, ended, and when movement and aim came back; how far and how high
//     the pawn went; what the game's camera did meanwhile (pitch, roll, the bob against the pawn's path) (MoveRecord);
//   - the presentation: a level view that follows the move's translation without the animation's pitch, roll or bob
//     (LevelView), and the comfort mask over it (MaskAmount: none, the vignette, a brief blink);
//   - the world-space cue at the interaction point ("Vault", "Climb up"): its place and the struct the mod sends the host.
// The game adapters (game/Traversal for ME2) read the game and call these; angles are degrees, places Unreal units (Z up)
// unless a field says tracking space (OpenXR metres, Y up).
namespace mevr::vr::traversal {

// What the native action is. ME2: a mantle over low cover (CustomAction 10, "vault") or a climb onto higher cover (9).
enum class Kind : std::uint8_t {
    None = 0,
    Vault = 1,
    ClimbUp = 2,
    LadderUp = 3,
    LadderDown = 4,
    JumpDown = 5,
    Evade = 6,
    Ladder = 7, // approach cue; the native action may select up, down or jump-down
    // research/81 section 3.3: the moves a later lane observes (ME1's mount and fall, ME3's gap jump). No adapter reports them yet.
    MountUp = 8,   // ME1: climb onto a ledge (BioActiveMount)
    DropDown = 9,  // ME1: drop off a ledge (BioActiveFall)
    GapJump = 10,  // ME3: a jump between two SFXNav_JumpNodes (custom actions 28, 29)
    LadderGrip = 11, // the climb driver's cue: a grip on the ladder climbs it (game/TraversalClimb; "Ladder" is the double A's)
};
// A ladder move (up, down, the short jump down at a ladder's head): what the climb's rules drive.
bool IsLadder(Kind kind);
char const* Label(Kind kind);  // the cue's word: "Vault", "Climb up" ("" for None)
char const* Name(Kind kind);   // the logs': "vault", "climb up", "none"

// ---- Settings: [Traversal] in the settings file ---------------------------------------------------------------------------------
// The game's own camera and no mask by default; the cue and the step to the vault on (the owner's answer "C", 2026-11-19): other
// new player-facing defaults wait for the owner.
enum class View : std::uint8_t {
    Game = 0,   // the game's camera as it animates through the move (today's)
    Level = 1,  // the move's translation only: level, no bob (LevelView)
};
enum class Mask : std::uint8_t {
    None = 0,
    Vignette = 1,  // the comfort vignette's edges while the move runs (HostServices v17 setVignette)
    Blink = 2,     // a brief fade to black over the fastest part of the move (the cue's host draws it)
};
char const* Name(View view);
char const* Name(Mask mask);
std::optional<View> ParseView(std::string_view text);
std::optional<Mask> ParseMask(std::string_view text);

struct Settings {
    bool enabled = true;            // the module (measurements and logs); 0 stands it down entirely
    bool cue = true;                // the world-space cue at the interaction point (on since the owner's "C", 2026-11-19)
    View view = View::Game;
    Mask mask = Mask::None;
    float vignetteStrength = 0.85f; // the vignette's amount while the move runs (0..1)
    float blinkInS = 0.06f;         // the blink's fade to black after the move begins
    float blinkHoldS = 0.35f;       // ... black for this long (at most until the move ends)
    float blinkOutS = 0.15f;        // ... and back
    float settleS = 0.25f;          // the level view's hand-back to the game's camera after the move
    float levelTauS = 0.0f;         // the level view's height filter (0: none; LevelView)
    float cueHeightDeg = 2.6f;      // the cue's angular height where it stands
    float cueRangeM = 3.0f;         // the cue shows only within this distance of the head
    float doubleTapS = 0.45f;       // the double A: the second press within this of the first
    float reachM = 1.5f;            // slots within this of the pawn are candidates (the game's own distance rule decides)
    bool commit = true;             // the double tap commits the game's vault (0: measure and cue only)
    bool trace = false;             // a line per camera update while a move runs (traversal: trace)
    // ME2's admission as the player stands (research/le2-traversal.md "The vault Freedom's Progress requires", 2026-11-18): the
    // game asked with the head's facing (the pawn turned to the slot at the commit), not the pawn's (`facing = head | pawn`),
    // and with the weapon away as if drawn (CanPerformMantle needs the combat action state; nothing is drawn).
    bool headFacing = true;
    bool holstered = true;
    // The step to the vault (StepSettings below; the owner's "C", 2026-11-19): a double A within stepReachM of a slot, the head within
    // stepFacingDeg of its direction, walks Shepard to it first.
    bool stepTo = true;
    float stepReachM = 1.5f;
    float stepFacingDeg = 75.0f;  // 60 until 2026-12-21 (the owner: "a wider area to do climbing")
};

// ---- The press rule ------------------------------------------------------------------------------------------------------------
// The binding is ME2's conventional double A (the owner, 2026-11-14: "The conventional button is double a"). In VR the player never
// snaps into cover (the owner: "We won't snap to cover for VR, it's not a realistic experience"), so the double A is a double tap
// standing next to the obstacle, facing it: the second press commits one native vault; a single A does nothing of ours. What the
// mod knows of the right controller's A and the game each tick.
struct PressInput {
    double nowS = 0.0;
    bool down = false;        // the action button (the right controller's A)
    bool focused = true;      // the session has input focus (the game hears the pad)
    bool menuOpen = false;    // a menu over the game (ours, the renderer's, or the game's GUI modes)
    bool onFoot = true;       // the game's on-foot mode
    bool eligible = false;    // the game admits a vault or climb from where the pawn stands (its own CanPerformMantle/Climb)
    bool useFirst = false;    // something A would use is selected (the game's Use runs first)
    bool traversing = false;  // a native traversal runs
    bool authoredSeated = false; // authored shuttle/dialogue restriction, not physically seated play
};

// Why a press is (or isn't) one that may commit a traversal.
enum class PressWhy : std::uint8_t {
    Fresh,            // went down focused, no menu, on foot, next to an eligible obstacle: may be the first or second of a double tap
    NotEligible,      // nothing to vault or climb from here
    UseFirst,         // A uses the selected object first
    FromMenu,         // went down while a menu was open or the session unfocused
    DuringTraversal,  // went down while a move ran
    NotOnFoot,
    AuthoredSeated,
};
char const* Name(PressWhy why);

// What a press is in the double tap.
enum class Tap : std::uint8_t {
    None,    // no press went down this tick
    First,   // a press that may begin a double tap (or a lone press: nothing of ours)
    Double,  // the second fresh press within doubleTapS of a clean first one: commit one vault
    Other,   // a press that is neither (not fresh: Last().why says why)
};
char const* Name(Tap tap);

struct Press {
    bool valid = false;        // a press has been seen
    std::uint32_t serial = 0;  // counts the presses (1, 2, ...)
    double atS = 0.0;          // when it went down
    double upS = -1.0;         // when it was let go (-1 while held)
    PressWhy why = PressWhy::NotOnFoot;
    Tap tap = Tap::None;
    bool clean = false;        // not from a menu, on foot, no move running (a first tap may be one away from the obstacle)
    std::uint32_t commits = 0; // native traversals begun on this press
};

class PressTracker {
public:
    // One tick: the tap that went down this tick (Tap::None if none; then Last() is the press). The verdict is taken from the state
    // before this tick (the game may already have acted on the press this tick): `in` is this tick's state, the previous Step's is
    // "before". A second press counts as a double tap within `doubleTapS` of the first going down; a third starts again.
    Tap Step(PressInput const& in, double doubleTapS = 0.45);
    Press const& Last() const { return last_; }
    Press const& Previous() const { return previous_; }
    bool Down() const { return down_; }
    // A move began on the last press (Judge counts them).
    void NoteCommit();
    void Reset();

private:
    Press last_{};
    Press previous_{};
    PressInput before_{};
    bool haveBefore_ = false;
    bool down_ = false;
};

// A native traversal began at `nowS`: whether the rules would have committed it, and on which press. Allowed on the second press of a
// double tap, its first commit, within `windowS` of it going down (the game reads the pad within a tick or two of the mod seeing it).
// The mod's own commits are judged too, so a move the game began by itself (its own in-cover A when cover isn't blocked, a script)
// shows up as what it is.
enum class CommitWhy : std::uint8_t {
    Allowed,       // the second press of a double tap, its first commit
    NoPress,       // no press within the window: the game began it on its own (a script, a held button, a repeat)
    NotFresh,      // a press, but not one that may commit (Last().why says which)
    SingleTap,     // a fresh press but not a double tap (the game's own in-cover A)
    Repeated,      // the press already committed one: one action per press
};
char const* Name(CommitWhy why);
struct Commit {
    CommitWhy why = CommitWhy::NoPress;
    std::uint32_t press = 0;  // the press's serial (0: none)
    double sincePressS = 0.0;
};
Commit Judge(PressTracker& presses, double nowS, double windowS = 0.25);

// Native observation, separate from the press policy and native request return value.
enum class ActionPhase { Idle, Requested, Started, Completed, Interrupted, EndedUnknown, NoStartObserved, Cancelled };
char const* Name(ActionPhase phase);
class ActionLifecycle {
public:
    bool Request(std::uint64_t generation, double now);
    void Observe(std::uint64_t generation, std::uintptr_t action, Kind kind, double now);
    // End/interrupt callbacks may be nested: an interrupt arriving after the common end overrides completion.
    void End(std::uint64_t generation, std::uintptr_t action, bool interrupted, double now);
    void Cancel();
    bool Busy() const { return phase == ActionPhase::Requested || phase == ActionPhase::Started; }
    ActionPhase phase = ActionPhase::Idle;
    std::uint64_t serial = 0, generation = 0;
    std::uintptr_t action = 0;
    Kind kind = Kind::None;
    double requestedAt = 0, startedAt = 0, endedAt = 0;
};

// ---- The record of one move ------------------------------------------------------------------------------------------------------
struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};
Vec3 operator+(Vec3 a, Vec3 b);
Vec3 operator-(Vec3 a, Vec3 b);
Vec3 operator*(Vec3 a, double s);
double Length(Vec3 v);
double LengthXY(Vec3 v);

// One camera update while the move runs (and after it, until the view settles).
struct Sample {
    double t = 0.0;            // seconds since the move began
    Vec3 pawn{};               // the pawn's Location (ME2 moves it in steps: the root motion extracted in chunks)
    double pawnYaw = 0.0;      // degrees
    Vec3 camera{};             // the game's camera (the POV) as the game left it
    double pitch = 0.0;        // ... its rotation, degrees, signed
    double yaw = 0.0;
    double roll = 0.0;
    bool collision = true;     // the pawn blocks actors (Actor.bBlockActors: the mantle's SetCollision turns it off)
    std::uint8_t physics = 0;  // the pawn's EPhysics
    bool running = true;       // the custom action still runs (false: its blend-out)
};

struct Summary {
    Kind kind = Kind::None;
    unsigned samples = 0;
    double seconds = 0.0;             // began -> the custom action ended
    double settledS = -1.0;           // the custom action's end -> the camera came to rest (-1: not seen)
    double horizontalM = 0.0;         // the pawn's travel, began -> the last sample, flat
    double riseM = 0.0;               // the pawn's highest point above where it began
    double dropM = 0.0;               // where it ended against where it began (+ up)
    double yawTurnDeg = 0.0;          // the pawn's facing, began -> the last sample
    double pawnStepM = 0.0;           // the pawn's largest move in one update (its root motion's steps)
    double pitchMinDeg = 0.0, pitchMaxDeg = 0.0;  // the game's camera
    double rollMinDeg = 0.0, rollMaxDeg = 0.0;
    double pitchStartDeg = 0.0;
    double cameraTravelM = 0.0;       // the camera, began -> the last sample, flat
    double cameraRiseM = 0.0;         // its highest point above where it began
    double cameraDropM = 0.0;         // its last height against where it began
    double cameraPeakSpeedMS = 0.0;   // its fastest (over 2 updates), m/s
    double cameraPeakVerticalMS = 0.0;
    double cameraBobM = 0.0;          // its height against its own 0.3 s average, peak to peak (what an animated bob would add)
    double maxStepM = 0.0;            // its largest move in one update (a jump: a teleport, a cut)
    double collisionOffS = 0.0;       // how long the pawn didn't block actors
};

class MoveRecord {
public:
    void Begin(Kind kind);
    void Add(Sample const& sample);
    // The custom action ended at `t` (seconds since the move began); samples after it are its blend-out.
    void End(double t);
    bool Active() const { return active_; }
    // The camera has moved less than `speedMS` for the last `forS` (its blend-out over).
    bool Settled(double speedMS = 0.05, double forS = 0.2) const;
    Summary Finish();
    Summary Current() const;
    double unitsPerMeter = 100.0;

private:
    bool active_ = false;
    Kind kind_ = Kind::None;
    double endT_ = -1.0;
    std::vector<Sample> samples_;
};

// ---- The level view ----------------------------------------------------------------------------------------------------------------
// The game's camera through the move, held level ([Traversal] view = level): its place and yaw each update, the pitch it had when the
// move began (0 on foot without the stick's pitch) and no roll; with tauS > 0 ([Traversal] levelTauS) its height goes through a
// critically damped filter of that time constant (an animation's bob, a few hertz, damped; a filter also lags: 2 tauS times the
// vertical speed, 0.06 s x 1.2 m/s = 7 cm at tauS 0.03). ME2's own camera was measured level, smooth and without bob through a vault
// (research/le2-traversal.md), so the hold changes nothing there and the filter is off by default; it is the guard for a move or
// stance whose camera pitches or bobs. When the move ends it hands back to the game's camera over `settleS` (smoothstep).
struct Pose {
    Vec3 location{};
    double pitch = 0.0;
    double yaw = 0.0;
    double roll = 0.0;
};
class LevelView {
public:
    void Begin(Pose const& camera);
    // During the move: the view for this camera update, `dt` after the last (tauS 0: no height filter).
    Pose During(Pose const& game, double dt, double tauS = 0.0);
    void End();
    // After the move ended `sinceEndS` ago: between the last During pose and the game's; nullopt once handed back.
    std::optional<Pose> After(Pose const& game, double sinceEndS, double settleS);
    bool Started() const { return started_; }
    void Reset() { *this = LevelView{}; }

private:
    bool started_ = false;
    Pose start_{};
    double z_ = 0.0;       // the filtered height
    double vz_ = 0.0;      // ... and its rate
    Pose last_{};          // the last During
    Pose ended_{};         // the view at the end
    bool haveEnded_ = false;
};
// Degrees, signed, in (-180, 180].
double SignedDegrees(double degrees);

// LE3 authored yaw never becomes a permanent forced turn. Hold the pre-action heading
// while native traversal owns the camera, then keep its accumulated correction as a view
// basis offset. Ordinary player turns after recovery pass through one-for-one. This does
// not rotate/move the pawn or the tracked head; the host must compensate movement too.
class AuthoredYaw {
public:
    void Begin(double nativeYaw);
    double Update(double nativeYaw, bool actionOwned);
    double Offset() const { return offset_; }
    bool Holding() const { return holding_; }
    void Reset() { *this = AuthoredYaw{}; }
private:
    double offset_ = 0.0;
    double held_ = 0.0;
    bool holding_ = false;
};

// HostServices v41, separate from the cue. Fixed-width POD; accepted publication is required
// before applying the POV yaw correction. Positive yawOffsetUU is UE/right-positive;
// the Halcyon movement correction therefore uses -yawOffsetUU. No pointers cross this ABI.
inline constexpr std::uint32_t kPresentationVersion = 1;
inline constexpr std::uint32_t kPresentationActive = 1u;
inline constexpr std::uint32_t kPresentationActionOwned = 2u;
struct Presentation {
    std::uint32_t size = sizeof(Presentation);
    std::uint32_t version = kPresentationVersion;
    std::uint32_t flags = 0;
    std::int32_t yawOffsetUU = 0;
    std::uint32_t recenters = 0;
    std::uint32_t sessions = 0;
    std::uint64_t sceneGeneration = 0;
    std::uint64_t timeMs = 0;
};
static_assert(sizeof(Presentation) == 40);
static_assert(offsetof(Presentation, yawOffsetUU) == 12);
static_assert(offsetof(Presentation, sceneGeneration) == 24);
static_assert(offsetof(Presentation, timeMs) == 32);
// Invalid/old/future publications are not a zero-angle replacement for an active offset:
// the host must refuse walking until a valid current sample, or an explicit clear, arrives.
bool PresentationFresh(Presentation const&, std::uint64_t nowMs, std::uint32_t recenters,
    std::uint32_t sessions);

// ---- The comfort mask ----------------------------------------------------------------------------------------------------------------
// How dark (0..1) for the mask at `sinceStartS` into a move still running (`running`) or ended `sinceEndS` ago. Vignette: the strength
// while it runs (the host fades it); blink: black after blinkInS, for blinkHoldS at most, back over blinkOutS (a blink masks a move
// already in progress: the native move, its collision and triggers, run unchanged under it).
float MaskAmount(Mask mask, Settings const& s, bool running, double sinceStartS, double sinceEndS);

// ---- The cue -------------------------------------------------------------------------------------------------------------------------
// The world-space cue at the interaction point: the top of the cover between the slot the player holds and its target on the far
// side. The mod sends it each tick (HostServices v40 setTraversal); the host draws a small label there facing the eyes, and the blink.
struct Cue {
    std::uint32_t size = sizeof(Cue);  // the publisher's struct size: host and mod must match
    bool visible = false;      // show the label
    Kind kind = Kind::None;
    XrVector3f position{};     // tracking space (metres): the label's centre
    bool exitValid = false;
    XrVector3f exit{};         // tracking space: where the move lands (the target slot), for the label's arrow
    float heightDeg = 2.6f;    // the label's angular height ([Traversal] cueHeightDeg)
    float blink = 0.0f;        // 0..1: black over both eyes (the blink mask)
    std::uint32_t serial = 0;  // changes with the target (another slot or link)
    std::uint64_t sequence = 0;  // set by Publish
    std::uint64_t timeMs = 0;    // GetTickCount64 when published
};
void Publish(Cue const& cue);
// The latest cue; size 0 and nothing visible if none was published within `maxAgeMs` (the mod stopped).
Cue Latest(std::uint64_t maxAgeMs = 300);
void Reset();

// The interaction point (Unreal units): halfway between the held slot and its target, on the cover's top `coverTopZ` (a trace's hit;
// without one, `fallbackRise` above the slot), raised `raise` over it.
Vec3 CuePoint(Vec3 slot, std::optional<Vec3> target, std::optional<double> coverTopZ, double raise = 18.0, double fallbackRise = 60.0);

// The label's quad in tracking space: at `position`, upright, facing `head` (yaw only), `heightDeg` tall from there (between 4 and
// 20 cm), `aspect` wide. False if degenerate (the label at the head).
struct Quad {
    XrPosef pose{};
    float width = 0.0f;
    float height = 0.0f;
};
bool PlaceCue(XrVector3f const& position, XrVector3f const& head, float heightDeg, float aspect, Quad& out);

// When the cue shows: the game admits a vault or climb from where the pawn stands, on foot, the session focused, no menu, A not taken
// by Use first, no move running, the point within range of the head.
struct CueInput {
    bool enabled = false;      // [Traversal] cue
    bool onFoot = false;
    bool focused = true;
    bool menuOpen = false;
    bool eligible = false;
    bool useFirst = false;
    bool traversing = false;
    double distanceM = 0.0;    // from the head
    double rangeM = 3.0;
};
bool CueShows(CueInput const& in);

// ---- The step to the vault ---------------------------------------------------------------------------------------------------------
// The owner's answer "C" (2026-11-19: widen the vault's reach and turn the cue on): the game admits a mantle only within 50 units of
// the slot from the pawn's centre, facing within 45 degrees (ME2's CanPerformMantle), and the pawn can sit 0.4 m from the view, so a
// double A at a barrier the player stands at was refused. A double A within reach of a slot, roughly facing it, walks Shepard to it
// with the game's own walk (the left stick the mod feeds the game's input for a moment), then makes the vault call; the player's own
// stick or a stall ends it. research/le2-traversal.md "The step to the vault".
struct StepSettings {
    bool enabled = true;       // [Traversal] stepTo
    double reachM = 1.5;       // [Traversal] stepReachM: the slot (its stretch of the ledge) within this of where the player stands (flat)
    double facingDeg = 75.0;   // [Traversal] stepFacingDeg: the head within this of the slot's direction (60 until 2026-12-21)
    double alongLedgeM = 1.5;  // the walk to the slot itself may be this much longer than reachM (along its stretch of the ledge)
    double stallS = 1.0;       // nothing nearer for this long ends the step
    double progressM = 0.03;   // nearer by this counts as progress
    double maxS = 4.0;         // at most this long
    double ownStick = 0.3;     // the player's left stick past this takes over
    double slowWithinM = 0.8;  // the push eases below full within this of the slot
    double slowestPush = 0.35; // ... down to this (the game's linear stick: a walk, not a crawl)
};

// Whether a double A from `from` (where the player stands: the view's place, else the pawn's) with the head's yaw `headYawDeg` may
// step to a slot at `slot` whose direction (into the cover) is `slotYawDeg`.
struct StepReach {
    bool ok = false;
    double distanceM = 0.0;  // flat, from `from` to the slot
    double ledgeM = 0.0;     // flat, from `from` to the slot's stretch of the ledge (MayStepAlong; the slot itself for MayStepTo)
    double offDeg = 0.0;     // the head's yaw from the slot's direction (0..180)
    char const* why = "";    // when not ok: "too far", "facing away", "off"
};
StepReach MayStepTo(Vec3 from, double headYawDeg, Vec3 slot, double slotYawDeg, StepSettings const& s, double unitsPerMeter = 100.0);
// The same with the slot's stretch of the ledge (`spanFrom`..`spanTo`, LedgeSpans): within reachM of the stretch, and the walk to
// the slot itself at most reachM + alongLedgeM. The player may stand anywhere along a climbable ledge: Shepard walks to its slot.
StepReach MayStepAlong(Vec3 from, double headYawDeg, Vec3 slot, double slotYawDeg, Vec3 spanFrom, Vec3 spanTo, StepSettings const& s,
    double unitsPerMeter = 100.0);

// The left stick (forward, right: -1..1) that walks the pawn at `pawn` toward `target` in a view whose yaw is `cameraYawDeg` (the
// game's camera: its stick is relative to it). Full push, easing to slowestPush within slowWithinM.
struct Stick {
    float up = 0.0f;
    float right = 0.0f;
};
Stick StickToward(Vec3 pawn, Vec3 target, double cameraYawDeg, StepSettings const& s, double unitsPerMeter = 100.0);

// One step to a slot: Start, then Step each tick until it returns an end. Ends: the game admits the vault from where the pawn now
// stands (Admitted: make the call), the player's stick took over, nothing nearer for stallS, longer than maxS, or Cancel.
enum class StepEnd : std::uint8_t { None, Admitted, OwnStick, Stalled, TooLong, Cancelled };
char const* Name(StepEnd end);
class StepWalk {
public:
    void Start(double nowS, double distanceM);
    // `distanceM` the pawn from the slot (flat), `admitted` the game's answer from where it stands now, `ownStick` the player's left
    // stick's push (0..1).
    StepEnd Step(double nowS, double distanceM, bool admitted, double ownStick, StepSettings const& s);
    void Cancel() { active_ = false; }
    bool Active() const { return active_; }
    double Elapsed(double nowS) const { return active_ || startS_ > 0.0 ? nowS - startS_ : 0.0; }
    double Walked() const { return startDistance_ - best_; }

private:
    bool active_ = false;
    double startS_ = 0.0;
    double startDistance_ = 0.0;
    double best_ = 0.0;
    double progressS_ = 0.0;
};

// ---- Climbing a ladder (research/81 section 3.2, the owner's decisions of 2026-11-21) ------------------------------------------------
// The game's ladder action runs (its admission, path, collision, triggers and end); the player's hand starts it. How the climb is
// presented, one build behind `[Traversal] climb` (D1):
//   dip    a hand closes on a rung or rail, the game's climb starts, the view dips to black, the climb runs faster under the black
//          (the pawn's time dilation `dipPace`), the view comes back at the other end (the default, the owner's "(d)");
//   paced  hand over hand: the climb's middle stage paced by the held hand's pull (ClimbPace; the option, "(a)");
//   ride   a grip starts the game's climb at its own speed, the body rides it ("(b)");
//   use    the game's own start only (the stick into the ladder), nothing of ours ("(c)", the old behaviour).
enum class Climb : std::uint8_t { Dip = 0, Paced = 1, Ride = 2, Use = 3 };
char const* Name(Climb climb);
std::optional<Climb> ParseClimb(std::string_view text);
// D4: letting go of every rung mid-ladder (paced): hang there (the default), the game's own let-go (a fall going up), or ride on.
enum class LetGo : std::uint8_t { Hang = 0, Fall = 1, Ride = 2 };
char const* Name(LetGo letGo);
std::optional<LetGo> ParseLetGo(std::string_view text);

// `[Traversal]`'s climb keys (separate from Settings: the vault's struct keeps its layout).
struct ClimbSettings {
    Climb climb = Climb::Dip;     // D1 (the owner, 2026-11-21: "(d) grip, then a dip" by default)
    double dipPace = 6.0;         // the pawn's time dilation under the dip's black
    double dipMaxS = 2.5;         // the black at most this long, then the view comes back wherever the pawn is
    double fadeS = 0.15;          // the dip's fade to black and back
    double climbReachM = 1.0;     // the pawn within this (flat) of the approach node for a grab to count
    double grabM = 0.15;          // the palm within this of the ladder's face (in front or behind; 2026-12-03: 0.08 of a guessed rung missed)
    double rungSpacingM = 0.30;   // [verify] against the ladder meshes
    double firstRungM = 0.25;     // the lowest rung over the bottom floor
    double widthM = 0.45;         // the ladder's width between its rails
    double faceM = 0.45;          // the ladder's face from the bottom node toward the top (0: unknown: half the nodes' flat distance)
    double reachLowM = 0.3;       // the grab zone from below: the face from this over the floor ...
    double reachHighM = 2.2;      // ... to this
    double topReachM = 1.0;       // from the landing: the face's top this far down
    // From the landing the rails also count above it, as real ladders' grab bars do (the owner, 2026-11-27: "Both": the head and
    // the rails above the landing): up to this over the landing. A grab only: never a hand-contact collider (nothing is drawn).
    double railAboveM = 1.0;
    double maxPace = 1.5;         // paced: the climb at most this many times the game's speed
    double holdPace = 0.02;       // ... and this while nothing pulls (a hang: never 0, the game's timers must keep their order)
    double paceTauS = 0.12;       // ... the pace controller's time constant
    double hangS = 8.0;           // paced, let go: after this long the climb rides on the way it was going (never a fall unasked)
    LetGo letGo = LetGo::Hang;    // D4
    bool refuseWalkIn = true;     // D2: the game's stick-into-a-ladder and sprint-into-a-ladder starts refused in VR on foot
    bool holster = true;          // D5: the weapon put away at the grab (the game's holster)
    bool combat = true;           // 3.2.1 item 7: climbing allowed in combat
};

// A ladder's geometry from the game's two nodes (Unreal units, Z up). The bottom node stands on the lower floor in front of the
// ladder, the top node on the landing beyond its head (ME3: 1.45 m flat beyond the bottom, median). The face is the vertical
// rectangle the rungs are on.
struct Route {
    Kind kind = Kind::None;     // the approach's move: LadderUp from the bottom, LadderDown (or JumpDown) from the top
    Vec3 bottom{};              // the lower node
    Vec3 top{};                 // the upper node
    Vec3 up{0.0, 0.0, 1.0};
    Vec3 toLadder{1.0, 0.0, 0.0}; // flat unit direction from the bottom node toward the top node (into the ladder)
    double faceDistance = 0.0;  // the face from the bottom node along toLadder (units)
    double bottomFloor = 0.0;   // the floors' heights (Z) at the bottom and on the landing: the node's height less `nodeAboveFloor`
    double topFloor = 0.0;      // ... until the adapter traces them (game/WorldTrace)
    double width = 45.0;        // units
    double rungSpacing = 30.0;
    double firstRung = 25.0;
    double unitsPerMeter = 100.0;
    bool fromTop = false;       // the approach is the top node (a climb down)
    bool Valid() const;
    double Height() const { return topFloor - bottomFloor; }
    Vec3 FaceCentre(double z) const;  // the face's centre line at height z
};
// The route of a pair of nodes: `approach` is the node the pawn stands at, `exit` the other one (LadderDest). A navigation node
// stands `nodeAboveFloor` units over its floor ([verify] ME3's: the adapter traces the floors and overwrites them).
Route LadderRoute(Vec3 approach, Vec3 exit, ClimbSettings const& s, double unitsPerMeter = 100.0, double nodeAboveFloor = 0.0);
// A segment of the ladder: a rung (horizontal, across the face) or a rail (vertical, at one side).
struct Segment {
    Vec3 a{};
    Vec3 b{};
    bool rail = false;
    int index = -1;  // the rung's number from the bottom (rails: 0 left, 1 right)
};
int RungCount(Route const& route);
Segment RungAt(Route const& route, int index);
Segment RailAt(Route const& route, int side);  // side 0: left (seen from the climber), 1: right
// A rail's line continued above the landing, from the top floor `above` units up (the grab from the top; not in Segments).
Segment RailAbove(Route const& route, int side, double above);
// The rungs and rails within `within` (units) of `point` (every one with within <= 0).
std::vector<Segment> Segments(Route const& route, Vec3 point, double within);
struct Nearest {
    bool found = false;
    Segment segment{};
    Vec3 closest{};
    double distance = 0.0;  // units
};
Nearest NearestSegment(Route const& route, Vec3 point);
// Whether a palm at `palm` may grab: within grabM of the ladder's face (anywhere between its rails, or on them; the rungs'
// heights are guessed, so no rung is needed), or from the top on a rail above the landing, inside the grab zone (from below: reachLow..reachHigh over the
// bottom floor; from the top: the face's top topReach), and the pawn at `pawn` within climbReachM (flat) of the approach node.
struct GrabZone {
    bool inReach = false;   // the pawn is near enough and the palm in the zone's height
    bool onRung = false;    // ... and within grabM of a rung or rail
    Nearest nearest{};
    char const* why = "";   // why not, for the log
};
GrabZone InGrabZone(Route const& route, Vec3 palm, Vec3 pawn, ClimbSettings const& s);

// The hands on a ladder. Per hand each tick: its palm in the world (units), its controller's height in the room (metres, up), the
// grip's value (0..1). A grip closing (past 0.6, open again under 0.35: scene actions' hysteresis) in the grab zone holds the rung
// it is on; letting go frees it. `pull`: how far the holding hands' controllers went down since the last tick (metres; the larger
// of two holding hands; a hand pushed up gives a negative pull: a climb down).
struct ClimbHand {
    bool tracked = false;
    Vec3 palm{};
    double heightM = 0.0;
    float grip = 0.0f;
};
struct ClimbHandsResult {
    std::array<bool, 2> entered{};   // the palm came within grabM of a rung (the light tick)
    std::array<bool, 2> grabbed{};   // the grip closed on a rung (the firm click)
    std::array<bool, 2> released{};
    std::array<bool, 2> refused{};   // the grip closed in the zone's height but on no rung
    int holding = -1;                // the hand that pulls (-1 none; the last to grab when both hold)
    double pullM = 0.0;
    char const* why = "";            // a refused grab's reason
};
class ClimbHands {
public:
    struct Hand {
        bool holding = false;
        bool closed = false;         // the grip's hysteresis state
        bool onRung = false;         // within grabM of a rung (for the tick on entry)
        Segment segment{};
        Vec3 point{};                // the world point it holds (the pin)
        double heightM = 0.0;        // its controller's height last tick
        double gripAtS = 0.0;
    };
    // `armed`: grabs count (a climb may start, or one runs: paced); otherwise only the grips' states are followed.
    ClimbHandsResult Step(std::array<ClimbHand, 2> const& hands, Route const& route, Vec3 pawn, bool armed, double nowS,
        ClimbSettings const& s);
    Hand const& operator[](int side) const { return hands_[static_cast<std::size_t>(side)]; }
    bool Holding() const { return hands_[0].holding || hands_[1].holding; }
    void ReleaseAll();
    void Reset() { *this = ClimbHands{}; }

private:
    std::array<Hand, 2> hands_{};
    int last_ = -1;
};

// The paced climb's time dilation (paced): a position controller that keeps the height the game has climbed on the height the
// hands have pulled, scaled from the game's native climbing speed. Returns the pawn's time dilation for the next tick: holdPace
// while the game is ahead of the pull, at most maxPace. Ride: 1.
double ClimbPace(double pulledM, double climbedM, double nativeSpeedMS, ClimbSettings const& s);

// Where a climb stands (the adapter's stage of the game's procedural move: Sync 0, Start 1, Loop 2, End 3; -1 no action).
enum class ClimbPhase : std::uint8_t { Approach, Mounting, Climbing, Hanging, TopOut, Done, Ended };
char const* Name(ClimbPhase phase);
struct ClimbFacts {
    bool actionRuns = false;  // the game's ladder action is the pawn's current one
    int stage = -1;           // its MoveStage
    bool holding = false;     // a hand holds a rung (paced)
    bool ended = false;       // the action ended this tick (its end, or an interruption)
    bool interrupted = false;
    bool settled = false;     // after the end: the floor lock's hold released (the camera came to rest)
};
ClimbPhase Advance(ClimbPhase phase, ClimbFacts const& facts, Climb climb);

// The dip (climb = dip): to black over fadeS as the climb starts, black while it runs (at most dipMaxS), back over fadeS once it
// has ended and settled; an interruption (the action stopped before its end) fades back at once.
class Dip {
public:
    void Start(double nowS);
    // Each tick: the black's opacity (0..1). `running` the game's climb runs, `settled` it ended and the view came to rest.
    float Update(double nowS, bool running, bool settled, bool interrupted, ClimbSettings const& s);
    bool Active() const { return active_; }
    bool Capped() const { return capped_; }
    double BlackS() const { return blackS_; }  // how long it was fully black (the last dip)
    void Reset() { *this = Dip{}; }

private:
    bool active_ = false;
    bool out_ = false;       // fading back
    bool capped_ = false;
    double startS_ = 0.0;
    double outS_ = 0.0;
    double blackAtS_ = -1.0;
    double blackS_ = 0.0;
    float last_ = 0.0f;
};

// ---- ME3's double A at cover (lane BETA7, research/81 section 9.5) ------------------------------------------------------------------
// ME3 offers its vault (custom action 31) and climb up (33) at cover only (SFXGameModeDefault.TryCoverAction, read from the game's
// script 2026-11-27): the climb first, when BioPlayerController.CanPerformClimb admits it, then the mantle, when the mantle's own
// test does (CanPerformMantleSlow, which the mantle action's CanDoCustomAction asks). In VR nobody is in the game's cover, so the
// mod asks the same tests, in the same order, for the cover the game's own FindCover finds. Unknown answers count as no.
struct CoverAnswers {
    std::optional<bool> climb;   // BioPlayerController.CanPerformClimb(FindCover's answer)
    std::optional<bool> mantle;  // BioPawn.CanDoCustomAction(31): the mantle action's CanPerformMantleSlow
};
// ClimbUp, Vault or None, in ME3's order.
Kind ChooseCoverMove(CoverAnswers const& answers);
// A cover slot's move by its flags, in the same order (bCanClimbUp before bCanMantle): what the cue says before the game is asked.
Kind CoverSlotKind(bool canMantle, bool canClimbUp);

// The slot a double A acts on (Unreal units): the game's own (FindCover's, `fromGame`) when it vaults or climbs within reach, else
// the nearest slot of the level's cover list that does (so the step can walk to a slot FindCover doesn't see from here yet).
struct SlotCandidate {
    Vec3 at{};
    Kind kind = Kind::None;  // CoverSlotKind of its flags
    bool enabled = true;     // the slot's bEnabled
    bool fromGame = false;   // FindCover's answer
    bool hasSpan = false;    // its stretch of the ledge (LedgeSpans) counts for the reach, not only its point
    Vec3 spanFrom{}, spanTo{};
};
// Index into `candidates`, -1 for none. Within reachM (flat) of `pawn` and `maxRiseUnits` up or down; a slot with a span is as near as
// the nearest point of its stretch of the ledge.
int PickSlot(Vec3 pawn, std::vector<SlotCandidate> const& candidates, double reachM, double unitsPerMeter = 100.0,
    double maxRiseUnits = 120.0);

// ---- The ledge between slots (2026-12-21, the owner: "a wider area to do climbing") ----------------------------------------------
// A cover link's slots are points along its cover, often metres apart, and the game climbs or vaults from
// anywhere between two that allow it. So each slot owns its stretch of the ledge: from halfway to its neighbour on one side to
// halfway to its neighbour on the other, where that neighbour allows the same move, is enabled, within maxGapM (flat), within
// maxRiseUnits of its height and facing within maxTurnDeg of it (not round a corner). A slot with no such neighbour: its point.
struct LedgeSlot {
    Vec3 at{};
    double yawDeg = 0.0;  // its direction into the cover
    Kind kind = Kind::None;
    bool enabled = true;
};
struct LedgeSpan {
    Vec3 from{}, to{};
};
struct LedgeRules {
    double maxGapM = 4.0;
    double maxRiseUnits = 60.0;
    double maxTurnDeg = 45.0;
};
// One span per slot, in the link's slot order.
std::vector<LedgeSpan> LedgeSpans(std::vector<LedgeSlot> const& slots, LedgeRules const& rules = {}, double unitsPerMeter = 100.0);
// Flat distance from `p` to the segment a..b.
double DistanceToSpanXY(Vec3 p, Vec3 a, Vec3 b);

// What a double A does on ME3 (one decision, in this order): next to a ladder, the ladder (the grip's with `[Traversal] climb`
// other than use: game/TraversalClimb starts it and the double A leaves it, so the two never start the same ladder; with use the
// double A asks the game's ladder, the old way); then the cover move the game admits from here; then the step to the slot; else
// nothing. The step and the cover move want the head-tracked view (as ME2's).
enum class DoubleTap : std::uint8_t {
    Nothing,
    Ladder,        // the game's ladder (TryUseLadder), climb = use
    LadderByGrip,  // a ladder near and a climb setting other than use: the grip climbs it, the double A does nothing
    CoverMove,     // ClimbCover or MantleCover, the game admits it from here
    Step,          // walk to the slot first (StepWalk), then the cover move
};
char const* Name(DoubleTap what);
struct DoubleTapFacts {
    bool ladderNear = false;  // a ladder the game would offer (its FindLadderNode, or the climb driver's discovery)
    Climb climb = Climb::Dip;
    Kind admitted = Kind::None;  // ChooseCoverMove of the game's answers from here
    bool stepOk = false;         // MayStepTo(...).ok for the slot
    bool headTracked = false;
};
DoubleTap DecideDoubleTap(DoubleTapFacts const& facts);

} // namespace mevr::vr::traversal

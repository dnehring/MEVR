// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Biotics by gesture (research/88, the owner's design of 2026-11-23): one "Biotics" tile on the power wheel; with it
// equipped every biotic power the player has a gesture for is cast by that gesture of the left hand, no tile to pick.
// The motions are made with the left TRIGGER held (the biotic focus; the owner: "otherwise the risk of a miscast is
// high") and the hand otherwise open:
//   Lift    the hand low, palm up, raised fast;
//   Push    the hand pushed along its own ray (the push the wheel already has: StepPush in core/vr/PowerWheel);
//   Pull    the arm out, the hand yanked back toward the body (the push's inverse);
//   Slam    the hand high, palm down, brought down fast (the lift's inverse);
// and, without the trigger:
//   Shield  the grip alone squeezed with the hand still on the chest (held a moment; the trigger never with it).
// The fist layer (the owner, 2026-11-23): the same four motions with the grip closed too (trigger and grip held through
// the motion) cast a second set, FistLift, FistPush, FistPull, FistSlam (no palm rule: a fist's palm faces anywhere).
// Which power each gesture casts is per game and assignable (ME1 has Lift and no Pull or Slam, ME2 and ME3 Pull and Slam
// and no Lift): [PowerWheel] bioticLift / bioticPush / bioticPull / bioticShield / bioticSlam = auto | none | <label>. This
// is the game-independent part: the detectors and the assignment. game/PowerWheel casts. Unit-tested in
// tests/BioticGestureTests.cpp.
// Tech by gesture (the owner, 2026-12-01: "the same approach that we use with biotics now to be applied for tech"; research/88
// section 15): a second tile, Tech, with the same motions casting the player's tech powers ([PowerWheel] techLift ...
// techFistSlam), by what the hand does: a zap pushed at them, a fireball punched, their shields drained in, a drone raised
// from the palm, a turret set down, armour at the chest. One tile is equipped at a time; the detectors are the same.
//
// Conventions: tracking space (metres, +Y up, OpenXR's), the left hand's GRIP pose. The left grip's +X is the palm's
// normal, pointing out of the palm (OpenXR's grip space: "away from the palm in the left hand").
namespace mevr::vr::biotics {

enum class Gesture : std::uint8_t { None, Lift, Push, Pull, Shield, Slam, FistLift, FistPush, FistPull, FistSlam };
// Lift, Push, Pull, Shield, Slam, FistLift, FistPush, FistPull, FistSlam: Index(gesture) 0..8.
inline constexpr int kGestures = 9;
int Index(Gesture gesture);          // -1 for None
Gesture FromIndex(int index);
char const* Name(Gesture gesture);   // "lift", "push", "pull", "shield", "slam", "fistlift", "fistpush", "fistpull", "fistslam"
// Which set the gestures cast: the Biotics tile's or the Tech tile's (the same motions; research/88 section 15).
enum class Kind : std::uint8_t { Biotics = 0, Tech = 1 };
inline constexpr int kKinds = 2;
char const* KindName(Kind kind);     // "biotics", "tech" (the logs, the console)
char const* KindTitle(Kind kind);    // "Biotics", "Tech" (the tile, the card)
// The setting's key: "bioticLift" ... for the biotics, "techLift" ... for tech.
char const* Key(Gesture gesture, Kind kind = Kind::Biotics);
char const* HowTo(Gesture gesture);  // one line for the log, the console and the how-to card
// The motions need the trigger (with Settings::requireTrigger); the shield has its own grip.
bool NeedsFocus(Gesture gesture);
bool IsFist(Gesture gesture);
// The fist layer's twin of an open-hand motion (Lift -> FistLift ...); the gesture itself for the shield and None.
Gesture Fisted(Gesture gesture);

struct Settings {
    bool on = true;             // [PowerWheel] biotics: the wheel offers the Biotics tile (on by default: the owner, 2026-11-23)
    bool requireTrigger = true; // [PowerWheel] bioticTrigger: the motions only with the left trigger held (the focus)
    // Let go partway, like a ball thrown (the owner, 2026-11-26: "I would start the drag and then almost let go halfway through
    // the cast"; research/88 section 13): a motion still casts when the trigger was held as it began (for at least focusMinS) and
    // let go at most focusGraceS before the motion is recognized; the same for a fist opened partway through a fist's motion.
    // A push of 30-40 cm is recognized 0-40 ms after its half-way point. 0: hold it through, as before.
    float focusGraceS = 0.25f;
    float focusMinS = 0.1f;
    // Lift: the hand starts at least liftLowM below the eyes with the palm up (its normal within acos(liftPalmUp) of up), and
    // rises liftSpeedMS or faster over the last 0.15 s, at least liftTravelM above where it was low, the palm still up.
    float liftLowM = 0.30f;
    float liftPalmUp = 0.55f;
    float liftSpeedMS = 1.0f;
    float liftTravelM = 0.15f;
    // Slam, the lift's inverse: the hand at most slamHighM below the eyes (or above them) with the palm down (its normal
    // within acos(liftPalmUp) of down), brought down slamSpeedMS or faster over the last 0.15 s, at least slamTravelM below
    // where it was high, the palm still down.
    float slamHighM = 0.10f;
    float slamSpeedMS = 1.4f;
    float slamTravelM = 0.25f;
    // The lift's and the slam's main direction (the owner, 2026-11-25: a punch that rose came out as the fist lift's Stasis,
    // one that fell as the fist slam): over the last 0.15 s the hand rose (fell) at least liftUpright times as far as it moved
    // across (flat). A motion mostly forward is a push or a punch, whatever it does up or down on the way.
    float liftUpright = 1.0f;
    // Pull: the hand at least pullReachM ahead of the eyes (as seen flat) when it starts, then moved toward the body (flat)
    // at pullSpeedMS or faster over the last 0.12 s, at least pullTravelM of it.
    float pullReachM = 0.35f;
    float pullSpeedMS = 1.4f;
    float pullTravelM = 0.15f;
    // The arm's return: after a push, a pull, a lift or a slam, the other motions don't cast for switchS (a push's hand
    // coming back is no pull, a lift's coming down no slam).
    float switchS = 0.5f;
    // Shield: the grip alone on the chest (the owner, 2026-11-25: a push made from the chest came out as Barrier, or was held
    // back by its cast). The chest point under and ahead of the eyes (the self-cast chest's); the grip squeezed (past 0.6,
    // from under 0.3) with the hand in it (or within shieldWindowS after it left: 0, none, by default) and held there, still
    // (under shieldStillMS), for shieldHoldS, the trigger untouched all along and for shieldFocusClearS before (requireTrigger:
    // a grip squeezed with the trigger held, or the trigger coming within the hold, is a fist for the fist layer). Only then is
    // the chest point the shield's: its tick and its target show (Step::shieldOffered).
    float shieldBelowM = 0.28f;
    float shieldAheadM = 0.14f;
    float shieldRadiusM = 0.12f;
    float shieldWindowS = 0.0f;
    float shieldHoldS = 0.15f;
    float shieldFocusClearS = 0.4f;
    float shieldStillMS = 0.8f;
    // Between two casts by gesture: the motions (push, pull, lift, slam, the fist layer's) among themselves, the shield on its
    // own (a shield never holds back a push, nor a push the shield).
    float cooldownS = 0.6f;
};

struct Input {
    double time = 0.0;          // seconds, a steady clock
    bool tracked = false;       // the left grip pose is valid
    XrPosef hand{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};  // the left GRIP pose
    XrPosef head{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    float grip = 0.0f;          // the left squeeze 0..1
    // The left trigger is held as the biotic focus (game/PowerWheel decides who a pull belongs to when it goes down: the
    // biotics' with the hand free, the squad's weapon wheel with the hand on the gun's foregrip).
    bool focus = false;
    // The grip is ours to read (the shield's squeeze, the fist layer's fist): nothing else took this squeeze (ME1's grenade at
    // the left chest, the gun's foregrip, the vent, the radio).
    bool gripFree = true;
    // The push, as StepPush decided it this tick (the push keeps its own detector and settings), and how far it is toward
    // firing (Push::progress, the wind-up's).
    bool pushFired = false;
    float pushProgress = 0.0f;
    // The gestures with a power assigned, a bit per Index(gesture) (game/PowerWheel's assignment; all by default). One without
    // is reported (Step::unassigned) but spends nothing: no cooldown, no arm's return, no wind-up (the owner's ME2 session,
    // 2026-11-29: a Vanguard's fist drawn back to punch was a fist pull with nothing on it, and its return gate held the
    // punch, the Charge, back 0.37 s later).
    std::uint16_t live = (1u << kGestures) - 1u;
};

struct Sample {
    double time = 0.0;
    XrVector3f hand{};
    float below = 0.0f;   // metres below the eyes
    float ahead = 0.0f;   // metres ahead of the eyes along the head's flat forward
    float palmUp = 0.0f;  // the palm's normal . up
    bool focus = false;
    float grip = 0.0f;
    bool gripFree = true;
};

struct State {
    std::array<Sample, 32> samples{};
    int count = 0;              // newest last, at most samples.size()
    bool liftArmed = true;      // re-arms when the hand stops rising (open or a fist)
    bool slamArmed = true;      // re-arms when the hand stops falling
    bool pullArmed = true;      // re-arms when the hand stops coming in
    double lastCast = -1e9;     // any gesture's
    Gesture last = Gesture::None;
    double lastMotion = -1e9;   // the last push, pull, lift or slam (the switch gate)
    bool inShield = false;
    double shieldLeft = -1e9;   // when the hand last left the chest point
    bool gripDown = false;      // latched with hysteresis
    double lastFocus = -1e9;    // when the trigger was last held
    bool focusOn = false;       // held last tick
    double focusSince = -1e9;   // when the latest hold of the trigger began
    bool fistOn = false;        // the fist layer's fist last tick: the grip past 0.6, free, with the focus
    double fistSince = -1e9;    // when the latest such fist began
    double lastFist = -1e9;     // when the hand was last such a fist
    double lastShield = -1e9;   // the shield's last cast (its own cooldown)
    bool shieldOffered = false; // last tick's Step::shieldOffered
    bool shieldPending = false; // squeezed on the chest, waiting out shieldHoldS
    double shieldSqueezedAt = -1e9;
};

struct Step {
    Gesture fired = Gesture::None;
    Gesture refused = Gesture::None;  // a motion that matched but the cooldown or the switch gate held it (logged)
    Gesture unfocused = Gesture::None;  // a motion that matched without the trigger held (logged: the trigger's hint)
    Gesture unassigned = Gesture::None; // a motion that matched, focused, with no power on it (Input::live): nothing spent
    // The chest point is the shield's now (the hand in it, the trigger off for shieldFocusClearS): its target shows. Entered:
    // it became so this tick (the tick in the hand), never while a push is made from the chest with the trigger held.
    bool shieldOffered = false;
    bool shieldEntered = false;
    // A squeeze on the chest that didn't become the shield, and why ("the trigger came: a fist" ...); null when none.
    char const* shieldDropped = nullptr;
    // The wind-up (research/88 section 13): the motion furthest on its way to casting, 0..1 of its thresholds, among those that
    // would cast now (the focus held or within its grace, the hand's shape right, not held back by the cooldown or the arm's
    // return); the shield's hold too. None and 0 when no motion is under way.
    Gesture building = Gesture::None;
    float progress = 0.0f;
    // The gesture fired on the grace: the trigger (or a fist's grip) let go `releasedS` before it was recognized.
    bool graced = false;
    float releasedS = 0.0f;
    bool inShield = false;
    float shieldDistanceM = 1e9f;
    float palmUp = 0.0f;
    float below = 0.0f;
    float ahead = 0.0f;
};

// The chest point the shield uses, in tracking space.
XrVector3f ShieldCentre(XrPosef const& head, Settings const& settings);
// The palm's normal (out of the palm) of a LEFT grip pose.
XrVector3f LeftPalmNormal(XrPosef const& grip);

// One tick. At most one gesture fires a tick (the shield first, then the push, the pull, the slam, the lift).
Step StepGestures(State& state, Input const& input, Settings const& settings);

// ---- What the hand shows: the glow and the wrist's ring (the owner, 2026-11-23) --------------------------------------
// The glow is the timer: an ember while the powers cool down, brightening as they recharge, full when ready, a flare and a
// haptic tick the moment one is ready again. The ring around the left wrist gives the exact fill: one ring where the game
// shares one cooldown between all powers (ME2, ME3), a segment per gesture with a power where each power has its own (ME1).
struct Slot {
    bool present = false;       // a power is assigned to the gesture
    bool enabled = false;       // the game would cast it (not counting the cooldown)
    float cooldown = 0.0f;      // what is left of its cooldown, 1 just cast .. 0 ready
};
struct LookInput {
    double time = 0.0;
    bool primed = false;        // the left trigger is the biotic focus (game/PowerWheel: held, the hand free)
    bool shared = false;        // one cooldown for every power (ME2, ME3)
    std::array<Slot, kGestures> slots{};
};
struct LookState {
    std::array<bool, kGestures> wasReady{};
    // Cooling since it was last ready: only then is "ready" an edge (a power the game disables and enables again, ready all
    // along, gave a stray tick on ME2: the peer session's run of 2026-11-23).
    std::array<bool, kGestures> cooled{};
    bool seen = false;
    double flareAt = -1e9;
    float glow = 0.0f;          // eased
    double lastTime = 0.0;
};
inline constexpr int kRingMax = kGestures;
struct Look {
    float glow = 0.0f;          // 0..1 the hand's light (0 while not primed; an ember 0.18 cooling, 1 ready)
    float flare = 0.0f;         // 0..1 the moment one became ready (decays over 0.35 s)
    int ring = 0;               // segments shown (0 none: not primed)
    std::array<float, kRingMax> fill{};    // 0..1 each segment's recharge (1 ready)
    std::array<bool, kRingMax> ready{};
    std::array<int, kRingMax> gesture{};   // the gesture index each segment stands for (-1 the shared ring)
    std::uint32_t readyNow = 0; // bit per gesture: became ready this tick (the haptic tick)
};
Look StepLook(LookState& state, LookInput const& input);

// ---- Which power each gesture casts ----------------------------------------------------------------------------------
// The games' power labels: ME1's 2DA labels (TK_Lift ...), ME2's base names (Throw, Pull, Slam ...), ME3's PowerName (Throw,
// Pull, Barrier, Singularity ...).
enum class Game : std::uint8_t { LE1 = 1, LE2 = 2, LE3 = 3 };
// The labels `auto` tries for a gesture on a game, in order: the first the player has learned wins. `kind`: the Biotics tile's
// lists or the Tech tile's.
std::vector<char const*> const& AutoCandidates(Game game, Gesture gesture, Kind kind = Kind::Biotics);
// The order `auto` fills the gestures in: the open hand's first, then the fist's; the fist slam before the fist lift (ME3's
// Nova takes the slam, so Shockwave, which a Vanguard also has, goes to the lift; on ME2, without Nova, Shockwave slams).
inline constexpr std::array<Gesture, kGestures> kResolveOrder{Gesture::Push, Gesture::Pull, Gesture::Lift, Gesture::Slam,
    Gesture::Shield, Gesture::FistPush, Gesture::FistPull, Gesture::FistSlam, Gesture::FistLift};

// One gesture's assignment: `setting` is "auto", "none" or a label (any power of the player's, biotic or not). `roster` is
// the player's learned powers' labels; `taken` the labels other gestures already took (auto never takes one twice; an
// explicit label may). Returns the roster index, -1 for none.
int Resolve(std::string_view setting, Game game, Gesture gesture, std::vector<std::string> const& roster,
    std::vector<std::string> const& taken, Kind kind = Kind::Biotics);

// All of them, in gesture order: explicit labels first, then auto in kResolveOrder.
struct Assignment {
    std::array<int, kGestures> index{-1, -1, -1, -1, -1, -1, -1, -1, -1};  // into the roster
    bool Any() const;
};
Assignment ResolveAll(std::array<std::string, kGestures> const& settings, Game game, std::vector<std::string> const& roster,
    Kind kind = Kind::Biotics);

}  // namespace mevr::vr::biotics

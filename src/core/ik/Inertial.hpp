// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"

#include <cstdint>
#include <span>
#include <vector>

// A pose that never jumps (lane POSE1, 2026-11-29; the owner: "characters would almost have discrete animation frames and they
// wouldn't transition"): inertialization, the technique of David Bollo's GDC 2018 talk ("Inertialization: High-Performance
// Animation Transitions in Gears of War"). Each call compares the game's new animated pose with the one drawn last call; where a
// bone moves faster than a body plausibly moves (a camera cut's re-stage, a new line's start pose, a gesture's pop), the pose is
// drawn from the new one plus an offset per bone that starts at the difference (and the drawn motion's velocity) and decays to
// nothing, critically damped, over about `blendS`. Between pops the game's pose is drawn as it is: the authored gestures, the
// look-at chain and the lip sync keep playing; only the discontinuities are absorbed.
//
// The offsets live in each bone's parent space (a local rotation and translation), so bone lengths hold through a blend and a
// bone left out (`blended` false: the face's bones, so lip sync never lags) keeps the animation's own local transform on its
// blended parent. Engine-agnostic (component space in, component space out); tested offline (tests/InertialTests.cpp). Shared by
// every game: the sequels' scene people (engine/ScenePose) first, ME1's adapter may take it later.
namespace mevr::ik::inertial {

// How a pop is absorbed (one key, [Cinematics] worldPoseBlendKind, an A/B of the owner's 2026-11-29):
//  - Inertial (Bollo): the game's new pose plus an offset that decays, critically damped (the offset starts at the drawn pose
//    and its velocity).
//  - Dead (dead blending, Daniel Holden 2023): the drawn pose carried on along its own velocity (the velocity decaying with a
//    half-life of deadDecayS), blended toward the game's new pose by a smoothstep over blendS.
enum class Method : std::uint8_t { Inertial, Dead };
char const* Name(Method method);

struct Settings {
    Method method = Method::Inertial;
    double deadDecayS = 0.15;        // dead blending: the carried velocity's half-life
    double blendS = 0.4;             // an offset decays to about 5 % of where it began in this long (critically damped)
    // A pop: a blended bone's component-space place moved more than max(minJumpUnits, speedUnitsPerS * dt) since the last
    // animated pose, or its local rotation turned more than max(minTurnDeg, turnDegPerS * dt).
    double speedUnitsPerS = 400.0;   // 4 m/s: faster than a hand's quick gesture, far slower than a frame's pop
    double minJumpUnits = 3.0;
    double turnDegPerS = 900.0;
    double minTurnDeg = 8.0;
    double maxDtS = 0.12;            // a longer gap between calls (a hitch, a pause, a mesh not drawn for a while) is not judged
    double maxVelocityUnitsPerS = 150.0;  // the drawn motion's velocity carried into an offset, at most (no overshoot)
    double maxTurnVelocityDegPerS = 180.0;
    // A big pop takes longer than blendS: the blend's time is stretched so no bone glides faster than this (the inertial offset's
    // fastest is about 1.74 x0 / T, dead blending's 1.5 x0 / T): the property "no drawn part faster than a body", by construction.
    double glideUnitsPerS = 250.0;
    double maxBlendS = 2.0;          // ... but never longer than this
    // A gap wider than this between the pose drawn and the game's new one is no body's motion (a ragdoll, a broken machine's parts,
    // a teleport of the mesh: the catwalk's sabotaged mech jumped 65 m): the game's pose is taken as it is, no blend.
    double maxGapUnits = 300.0;
};

// The root lock (lane POSE1's data: ME2's line animations start some people's bodies metres off their pawns, Jacob's pelvis 2.41 m
// away at a line's first frame, then walk them back to it at 3 m/s in the mesh's own space: the owner's "walking backward and then
// stood up back to his position", where the flat game had moved the actor to the stage's mark and cut). While the animation's
// pelvis, after jumping more than `jumpUnits` in one call, stands away from where it was before (horizontally), the whole pose is
// drawn shifted back by the difference: the person keeps their place, the legs play in place. Released once the animation's
// pelvis is back within `releaseUnits` of that anchor (the walk-in arrived), or after a long gap.
struct RootLockLimits {
    bool on = true;
    double jumpUnits = 30.0;
    double releaseUnits = 5.0;
    double maxDtS = 0.12;
};
struct RootLock {
    bool have = false;
    bool locked = false;
    Vec3 anchor;       // the pelvis's horizontal place kept (component space)
    Vec3 last;         // the animation's pelvis last call
    std::uint64_t locks = 0;
    double maxShiftUnits = 0.0;
};
// The shift (component space, horizontal) to add to every bone this call: zero unless locked.
Vec3 StepRootLock(RootLock& state, Vec3 pelvis, double dtS, RootLockLimits const& limits = {});

// One bone's offset (parent space): its translation and its rotation (an axis times an angle, radians), with their rates.
struct BoneOffset {
    Vec3 move;
    Vec3 moveRate;
    Vec3 turn;
    Vec3 turnRate;
};

struct State {
    int bones = 0;
    bool primed = false;              // a pose seen since the reset
    std::vector<Vec3> animatedAt;     // the last animated pose's component-space places (the pop test)
    std::vector<Quat> animatedTurn;   // ... its local rotations
    std::vector<Transform> drawn;     // the last drawn pose, parent space
    std::vector<Vec3> drawnAt;        // ... its component-space places
    double blendS = 0.4;              // the blend under way's time (settings.blendS, stretched for a big pop)
    std::vector<Transform> drawnBefore;  // the one before it (the drawn motion's velocity)
    double drawnDtS = 0.0;            // the time between those two
    std::vector<BoneOffset> offsets;
    // Dead blending: the pose drawn at the pop (parent space) and its velocities, and the time since.
    Method method = Method::Inertial;   // the method of the blend under way
    std::vector<Transform> deadBase;
    std::vector<Vec3> deadMove;
    std::vector<Vec3> deadTurn;
    double deadS = 0.0;
    bool blending = false;
    double blendingS = 0.0;           // since the last pop
    std::uint64_t pops = 0;
    // Scratch (kept to spare an allocation per call).
    std::vector<Transform> local;
    std::vector<Transform> drawnLocal;
    std::vector<Transform> drawnComponent;
};

struct Step {
    bool judged = false;      // the call's gap was short enough to look for a pop
    bool popped = false;      // a pop began (or renewed) a blend this call
    int popBone = -1;         // the bone that moved most against its limit
    double popUnits = 0.0;    // how far it moved in component space
    double popDeg = 0.0;      // how far its local rotation turned
    bool wrote = false;       // `pose` holds the drawn pose (else the game's, untouched)
    double offsetUnits = 0.0; // the largest place offset drawn this call (component space, from the game's pose)
    double offsetDeg = 0.0;   // the largest local rotation offset
    int offsetBone = -1;      // ... its bone
    bool ended = false;       // a blend ran out this call
    double blendS = 0.0;      // at a pop: the blend's time chosen (stretched for a big one)
    bool refused = false;     // a pop too wide to blend (maxGapUnits): the game's pose taken
    double gapUnits = 0.0;    // at a pop: the widest gap between the pose drawn and the game's (judged bones)
};

// Starts over (another mesh, a level change): the next call only records.
void Reset(State& state);
// One call. `pose`: the engine's new component-space pose (in), the pose to draw (out, only when Step::wrote). `parents`: each
// bone's parent index (-1: a root), parents before children. `blended`: per bone, false to keep the animation's own local
// transform (the face). `dtS`: since the last call (0 or less: the same frame again; nothing decays, nothing is judged).
// `judged`: per bone, whether its motion counts in the pop test (empty: the blended ones; IK helper bones that jump by design left
// out).
Step Advance(State& state, std::span<Transform> pose, std::span<int const> parents, std::span<std::uint8_t const> blended,
    double dtS, Settings const& settings, std::span<std::uint8_t const> judged = {});

// The critically damped decay of one offset component (x, its rate v) over `dtS` toward 0, `omega` = 4.74 / blendS (the offset at
// 5 % after blendS when it started at rest). Exact for any dt.
void Decay(double& x, double& v, double omega, double dtS);
double OmegaFor(double blendS);
// A rotation as an axis times its angle (radians; the shortest way) and back.
Vec3 LogOf(Quat q);
Quat ExpOf(Vec3 v);

} // namespace mevr::ik::inertial

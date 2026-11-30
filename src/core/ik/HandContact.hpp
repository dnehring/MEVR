// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Ik.hpp"
#include "core/ik/Rigid.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Hand contact with other characters (research/73, the owner 2026-11-18: "I can't have my hand go through other characters";
// the design they chose: the drawn hand stops at the person's body and slides along it while the controller goes on, with a
// haptic pulse; nobody is pushed). Each person near the player is a set of capsules built from their own skeleton's bones
// (PartsFor: by bone name tokens, any rig's naming), and each hand's final arm-IK goal is a sphere pushed out of them
// (PushOut) right before the arm is solved (engine/BonePose). Engine-agnostic; tested offline (tests/HandContactTests.cpp).
namespace mevr::ik::hand_contact {

// A body part: what it is decides its thickness. Gun and Wall are what else a hand can touch (the held gun, a surface of the
// world; research/73 section 5): never a bone's part. Rung, Rail and Ledge are the world's shaped colliders (research/81
// section 3.3, the owner's D7 (a) of 2026-11-21: "first the shapes the game knows"): a ladder's rungs and rails, a cover's
// top edge; Wall is traced geometry.
enum class Part : std::uint8_t { None, Spine, Collar, Neck, Head, UpperArm, Forearm, Hand, Thigh, Shin, Foot, Gun, Wall, Rung, Rail,
    Ledge,
    Body };  // Body: a shape fitted to a person's own model (core/ik/ContactShapes, research/104), whichever bone carries it
// A part of the world (not of a person, nor the held gun).
bool IsWorld(Part part);
char const* PartName(Part part);
// The part a bone's name says it starts (LeftShoulder starts the upper arm, LeftElbow the forearm), or None: a bone the
// colliders never use (fingers, face, props, IK and camera helpers, twist bones, the root).
Part Classify(std::string_view boneName);
// A part's radius in metres (an adult human's; the krogan's and the elcor's are [verify]).
double RadiusMeters(Part part);

// One capsule of a skeleton: the segment from bone `from` to bone `to`, or (extendMeters > 0) from `to` on along
// `from` -> `to` by that much (the head above the neck bone, the hand past the wrist).
struct BonePart {
    Part part = Part::None;
    int from = -1;
    int to = -1;
    double extendMeters = 0.0;
};
// The capsules a skeleton has (names and parents as its RefSkeleton has them). A bone the colliders don't use (Classify's
// None) is passed over to its parent, so a twist bone between the shoulder and the elbow doesn't break the upper arm.
std::vector<BonePart> PartsFor(std::vector<std::string> const& names, std::vector<int> const& parents);

struct Capsule {
    Vec3 a;
    Vec3 b;
    double radius = 0.0;
    Part part = Part::None;
};
// The capsule of `part` with the bones at `positions` (any one space; `unitsPerMeter` of it). Nullopt if a bone is out of
// range or not finite, or the segment is implausible (under 1 cm or over 1 m).
std::optional<Capsule> CapsuleOf(BonePart const& part, std::span<Vec3 const> positions, double unitsPerMeter);

// The closest point to `p` on the segment a-b.
Vec3 ClosestOnSegment(Vec3 p, Vec3 a, Vec3 b);

struct Result {
    Vec3 point;              // the hand's point, outside every capsule (by `handRadius`)
    bool touching = false;   // the hand reached a capsule
    double depth = 0.0;      // how deep the hand went in (the largest overlap at the controller's point; same units)
    int capsule = -1;        // the capsule it went deepest into
    Vec3 normal;             // the way that capsule pushed it (unit), when touching
};
// The hand, a sphere of `handRadius` at `point`, pushed out of the capsules, sliding along them (each overlap removed along
// the line from the capsule's axis; a few passes for capsules that overlap each other). `previous` is the point this
// returned last time (same space) if the hand was in contact then: a hand pushed past a capsule's axis stays on the side
// it came from instead of popping through to the far side.
Result PushOut(Vec3 point, double handRadius, std::span<Capsule const> capsules, std::optional<Vec3> previous = std::nullopt);

// The closest points of the segments p0-p1 and q0-q1: `s` and `t` how far along each (0..1), `onP` and `onQ` the points.
struct SegmentPair {
    double s = 0.0;
    double t = 0.0;
    Vec3 onP;
    Vec3 onQ;
};
SegmentPair ClosestBetweenSegments(Vec3 p0, Vec3 p1, Vec3 q0, Vec3 q1);

// ---- The gun in the hand (research/73 section 5, the owner's "Alyx-like" collision, 2026-11-24) ----------------------------
// The held gun as a capsule along its bore, from `a` (beside the hand) to `b` (the muzzle), `radius` thick.
struct Gun {
    Vec3 a;
    Vec3 b;
    double radius = 0.0;
};

// A surface of the world in the way (game/hand_contact's traces along the arm and the gun): the plane through `point` with
// `normal` (unit) pointing out of it, toward the player. A trace only shows what lies beyond the surface on its own line, so a
// wall holds off only those parts: the palm (the arm's trace reached the hand through it), and the gun from `gunFrom` along it
// (0 at `a`, 1 at the muzzle; past 1: none of it). So a gun pointed down into a table comes up as far as its muzzle went in,
// and the hand beside the table is never lifted to the table's plane.
struct Wall {
    Vec3 point;
    Vec3 normal;
    bool palm = false;
    double gunFrom = 2.0;
};

// The palm alone (the free hand, with no gun: research/104 section 4) pushed out of the walls that hold the palm: each such wall's
// plane, moved out by `radius`, is a floor the palm's centre does not go below; two passes, so a corner of two walls leaves it clear
// of both. `depth` is how far the wanted point went in at the deepest (same units as `radius`), `wall` that wall's index.
struct WallsResult {
    Vec3 point;
    bool touching = false;
    double depth = 0.0;
    int wall = -1;
    Vec3 normal;  // the deepest wall's normal (unit)
};
WallsResult PushOutOfWalls(Vec3 point, double radius, std::span<Wall const> walls);

// Where the hand and its gun were put (PushOutHeld's), kept for the next call's side.
struct Held {
    Vec3 palm;
    std::optional<Gun> gun;
};

struct HeldResult {
    Vec3 delta;             // how far the hand, and the gun on it, were moved (add it to the wrist)
    bool touching = false;  // something held them off
    double depth = 0.0;     // the deepest overlap at the wanted place (the haptics' measure)
    int capsule = -1;       // the deepest touch was this capsule...
    int wall = -1;          // ...or this wall
    bool byGun = false;     // ...made by the gun, not the palm
    Vec3 normal;            // the way the deepest touch pushed (unit), when touching
    Held placed;            // where the palm and the gun ended up
};

// The palm (a sphere of `palmRadius` at `palm`) and the gun on it (if any) are one rigid thing: moved by one translation out of
// the capsules (people) and the walls, sliding along them, as PushOut moves a hand. `previous` (the last call's `placed`, while
// touching) keeps the side of a capsule each came from, so a barrel pushed past someone's arm stays on the near side.
HeldResult PushOutHeld(Vec3 palm, double palmRadius, std::optional<Gun> const& gun, std::span<Capsule const> capsules,
    std::span<Wall const> walls, std::optional<Held> const& previous = std::nullopt);

// The gun's capsule for a hand bone at `wrist` with `rotation`, holding a gun whose barrel (unit) and muzzle (from the hand bone)
// are `barrelInHand` and `muzzleInHand` in the bone's axes, times `handScale`: the bore line from the point beside the wrist to
// the muzzle. Nullopt for a muzzle under `minLength` ahead of the wrist along the bore, or anything not finite.
std::optional<Gun> GunOnHand(Vec3 wrist, Quat rotation, Vec3 barrelInHand, Vec3 muzzleInHand, double handScale, double radius,
    double minLength);

// A world part's capsule from a segment the game's data gives (a rung, a rail, a ledge), in the same space and units as the
// segment; `radiusMeters` 0: the part's own (a rung 2 cm, a rail 2.5 cm, a ledge 4 cm). Nullopt for a degenerate segment.
std::optional<Capsule> WorldCapsule(Part part, Vec3 a, Vec3 b, double unitsPerMeter, double radiusMeters = 0.0);

// A hand that holds something (a rung): its drawn hand stays at `point` (the goal's palm there) while the grip lasts, the
// controller untouched, as with people. `PinnedWrist`: the wrist goal that puts the palm (the wrist plus `palmOffset`) on the pin,
// blended by `weight` (0 the goal as it was, 1 on the pin). The writer applies it before the push-out (engine/BonePose).
struct Pin {
    bool active = false;
    Vec3 point;
    double weight = 1.0;
};
Vec3 PinnedWrist(Vec3 wrist, Vec3 palmOffset, Pin const& pin);

// The pulse while touching (core of the haptics; game/HandContact plays it): the overlap as a share of the hand's radius
// to an amplitude between `minAmplitude` and `maxAmplitude`.
double PressAmplitude(double depth, double handRadius, double minAmplitude = 0.15, double maxAmplitude = 0.6);

} // namespace mevr::ik::hand_contact

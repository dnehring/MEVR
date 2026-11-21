// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"

// One seated body for the Mako and every seat on the three games (research/76 section 12; the owner, 2026-11-21: "We would want
// to leverage how we're sitting in the Mako"): Shepard's hips on the seat directly under the player's real head, the head bone a
// few cm behind the eyes, the legs to the floor by leg IK, the arms the controllers, the spine and head following the player's
// head. Only the seat's height and place come from the game (where the game seats him: the Mako's H-point, or the place and height
// of his hips in the game's sit), never the game's sitting pose (the owner's rule: Shepard's authored animation never plays in
// first person, research/76).
//
// Used by game/CockpitProbe (the Mako's hips: SlideBack) and by the writer (engine/BonePose) through ik::TorsoGoal::seated (a
// game's seat: PlaceHips) and engine::bone_pose::Leg::seated (SeatedLeg). Engine-agnostic; tested offline
// (tests/SeatedBodyTests.cpp). Component space: any units, `up` the body's up.
namespace mevr::ik::seated_body {

// Shepard's head bone sits at the skull's base: the eyes are about this far ahead of it (research/47 "Shepard in the seat": the
// cockpit's eye was inside the back of his head until the hips slid back for it).
inline constexpr double kHeadBoneBehindEyeM = 0.10;
// The Mako's seat: the furthest the body slides back of the H-point to put the head bone there.
inline constexpr double kSlideBackM = 0.25;
// A game's seat: how far the spine's reach to the player's head may be off before the hips move on the seat (metres). Within it
// the hips stay where the game seated him and the spine alone leans; past it they move just enough.
inline constexpr double kReachToleranceM = 0.01;

// The Mako's hips (game/CockpitProbe's PlaceDriver), along the seat's forward from the cockpit's eye (units): the hips' target
// at the H-point (`hPoint`), slid back until the head bone (at `head` while the hips are at `hips`, as posed) sits `behind`
// units behind the eye (the origin), at most `maxSlide` back of the H-point and never ahead of it.
double SlideBack(double hPoint, double hips, double head, double behind, double maxSlide);

// A game's seat: where the body goes so the spine reaches the player's head from the seat.
struct HipsInput {
    Vec3 bottom;      // the bottom spine joint, with the body where the game seated him (the seat's place and height)
    Vec3 reference;   // the head bone (or the reference point the spine leans to the goal) in the same pose
    Vec3 goal;        // where it should be: the player's head pivot (ik::HeadPivot: the head bone a few cm behind the eyes)
    Vec3 up{0.0, 0.0, 1.0};
    Vec3 forward{1.0, 0.0, 0.0};  // the body's facing: the hips go behind the head this way when the head is right over them
    double tolerance = 0.0;       // units (kReachToleranceM at the body's scale)
    double maxRise = 0.0;         // how far the hips may come up off the seat for a head above the spine's reach (units, >= 0)
};
struct HipsResult {
    bool ok = false;      // false: no spine (reference on the bottom) or inputs not finite; `move` zero
    Vec3 move;            // add to the whole body (the body bone's subtree): along the seat (flat) plus the rise
    double flat = 0.0;    // the flat part's length (units)
    double rise = 0.0;    // off the seat along `up` (units)
    double reach = 0.0;   // the spine's length, bottom to reference
    double gap = 0.0;     // |goal - bottom| - reach after the move (units; + the goal beyond the reach)
};
// The hips stay at the seat's height and move along it only as far as the spine needs: the bottom spine joint goes to the point
// nearest where the seat holds it from which `goal` is within `tolerance` of the spine's reach (the reference's distance from the
// bottom). A head right over the seat leaves the hips there; a head lower than the reach (leaning or ducking) takes the hips back
// along the line from the head (`forward` when it is straight over them), so the spine leans forward to it; a head ahead of
// the reach takes them under it; a head higher than the whole spine lifts them up to `maxRise` off the seat.
HipsResult PlaceHips(HipsInput const& in);

// A seated leg's goal (two-bone IK: the ankle to `ankle`, the knee bending toward `knee`).
enum class LegShape {
    Chair,    // the shin straight down to the floor, the thigh from the hip to the knee (a chair's sit; a high seat tilts it down)
    Folded,   // the seat lower than the shin: the knee up over the hip, the foot on the floor ahead (a low seat, the floor)
    Hanging,  // the floor out of reach: the leg hangs nearly straight, the foot a little ahead (a bar stool)
};
char const* LegShapeName(LegShape shape);
struct LegInput {
    Vec3 hip;               // the hip joint as posed (the body on its seat)
    double thigh = 0.0;     // hip to knee (units)
    double shin = 0.0;      // knee to ankle
    double ankleUp = 0.0;   // where the ankle goes along `up` (the floor's height plus the ankle bone's height above it)
    Vec3 forward{1.0, 0.0, 0.0};  // the hips' facing (horizontal)
    Vec3 up{0.0, 0.0, 1.0};
};
struct LegGoal {
    bool ok = false;
    Vec3 ankle;
    Vec3 knee;
    LegShape shape = LegShape::Chair;
};
LegGoal SeatedLeg(LegInput const& in);

} // namespace mevr::ik::seated_body

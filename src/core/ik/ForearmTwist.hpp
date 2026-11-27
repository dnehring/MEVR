// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"

#include <array>
#include <limits>
#include <numbers>
#include <optional>
#include <span>

// The forearm's twist (research/14 "The forearm's twist", 2026-11-26; the owner: "when we twist [our wrists] palms up, the
// wrist area almost twists, and so it makes his wrist impossibly small", on all three games).
//
// Arm IK (core/ik/ArmPose) gives the hand bone the controller's rotation and carries every other bone below the elbow rigidly
// with the forearm. A hand turned palms up from the animation's pose then rolls entirely at the wrist joint, and the skin
// weighted between the forearm's twist bones and the hand wrings to a point (the candy wrapper). A real forearm takes that
// roll along its length (the radius turning over the ulna) and the wrist joint almost none.
//
// So the roll arm IK adds between the forearm and the hand, about the forearm's axis, is spread along the forearm's twist
// bones: the k-th of n twist bones from the elbow (k = 1..n) takes k / n of `nearWrist` (0.9) of it, the wrist joint what is
// left. ME's rig (all three games, the same 110 bones): <Side>ElbowTwist1 at the elbow, <Side>ElbowTwist2 half way, both
// children of <Side>Elbow beside the hand; their skin runs from the elbow to the middle (Twist1, weight centre 0.45 along
// the forearm) and over the wrist half (Twist2, 0.86-0.99 of the skin from 0.8 to the wrist), so they take 0.45 and 0.9.
//
// The roll is measured anatomically, so a turn of half a circle never flips: each hand's thumb side (its anatomical +Y,
// core/ik/HandFrame) against the forearm's neutral (thumb toward the inside of the elbow's bend, the hammer grip), as a
// signed angle about the forearm (0 neutral, about +-90 degrees fully turned either way, +-180 the thumb toward the point
// of the elbow, which no arm reaches). The added roll is the controller's hand's angle less the animated hand's; the
// controller's is unwrapped against the last tick's (up to kMaxUnwrapped), so turning past the half circle stays
// continuous. Only the twist bones' rotations change: the hand keeps the controller's rotation, the forearm, its place and
// everything on the hand stay.
// Engine-agnostic; tested offline (tests/ForearmTwistTests.cpp).
namespace mevr::ik::forearm_twist {

inline constexpr int kMaxBones = 4;
// The share of the added roll the twist bone nearest the wrist takes (ME's ElbowTwist2 skins the wrist half of the forearm).
inline constexpr double kNearWristShare = 0.9;
// The largest roll spread (radians): past it the wrist joint takes the rest. Three quarters of a turn: no arm gets there.
inline constexpr double kMaxSpread = 1.5 * std::numbers::pi;
// The controller's hand's angle is unwrapped against the last tick's only within this (radians from the neutral: half a turn
// and about 29 degrees past it, the thumb beyond the point of the elbow); past it the angle wraps back. The IK's elbow is not
// the player's, so near half a turn the angle can cross back and forth, and unbounded continuity wound a sweep up to 468
// degrees on ME2 (the first run, 2026-11-26).
inline constexpr double kMaxUnwrapped = std::numbers::pi + 0.5;
// A bend whose sine is under this (about 6 degrees) gives no neutral: the arm is too straight to say where the elbow bends.
inline constexpr double kMinBendSine = 0.1;

// The twist bones of one forearm (children of the forearm beside the hand, ik::FindArmChain): skeleton indices.
struct Bones {
    std::array<int, kMaxBones> index{-1, -1, -1, -1};
    int count = 0;
};

// What the writer gives for one arm.
struct Input {
    bool on = true;  // false: measured, nothing turned
    double nearWrist = kNearWristShare;  // 0..1
    // Each twist bone's share by its order from the elbow (0..1; not finite: Share's rule), e.g. a skeleton's own measured ones.
    std::array<double, kMaxBones> shares{std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN()};
    bool hasThumb = false;
    Vec3 thumbInHand;  // the hand's thumb side in its bone's axes (AnatomyInHand * +Y): without it nothing is measured
    // The last tick's controller hand's angle (radians, unwrapped; not finite: none) and the forearm's neutral in the forearm
    // bone's axes (for an arm straight in both the animation and the solve).
    double previous = std::numeric_limits<double>::quiet_NaN();
    bool hasNeutral = false;
    Vec3 neutralInForearm;
};

struct Result {
    bool measured = false;
    bool applied = false;    // the twist bones were turned
    char const* why = nullptr;  // why not measured or not applied
    double animated = 0.0;   // radians: the animated hand's angle on its forearm
    double hand = 0.0;       // radians: the controller's hand's (unwrapped: the next tick's `previous`)
    double added = 0.0;      // hand - animated: the roll arm IK adds between the forearm and the hand
    int bones = 0;
    std::array<double, kMaxBones> share{};  // each twist bone's share, ordered from the elbow
    std::array<double, kMaxBones> turned{};  // radians each twist bone turned
    double atWrist = 0.0;    // radians of the added roll left at the wrist joint (added less the nearest bone's turn)
    // The animation's own twist, in the animated forearm's axes about its axis (TwistAngle): the hand's and each twist bone's
    // (radians, bind offsets included). Their changes against each other across animations are the authored shares.
    double animatedHandTwist = 0.0;
    std::array<double, kMaxBones> animatedBoneTwist{};
    bool hasNeutral = false;
    Vec3 neutralInForearm;
};

// The twist angle of `q` about the unit `axis` (swing-twist decomposition: q = swing * twist, twist about the axis), radians
// in (-pi, pi]. 0 for a pure swing.
double TwistAngle(Quat q, Vec3 axis);
// The signed angle (radians, (-pi, pi]) taking `from` to `to` about the unit `axis`, both made perpendicular to it; NaN if
// either is (nearly) along the axis.
double SignedAngleAbout(Vec3 from, Vec3 to, Vec3 axis);
// `angle` plus the whole turns that bring it nearest `previous` (not finite: `angle` as it is).
double Unwrap(double angle, double previous);
// The share of the k-th (0 = nearest the elbow) of `count` twist bones: (k + 1) / count of `nearWrist`.
double Share(int k, int count, double nearWrist);
// The rotation of `angle` radians about the unit `axis`.
Quat AboutAxis(Vec3 axis, double angle);

// The forearm's neutral, in the forearm bone's axes: the direction from the forearm's axis toward the shoulder, made
// perpendicular to it (the thumb's side in the hammer grip). Nullopt for an arm bent less than kMinBendSine.
std::optional<Vec3> NeutralInForearm(Vec3 shoulder, Transform const& forearm, Vec3 wrist);

// One arm before and after the solve: the shoulder's place, the forearm and hand bones (component space).
struct Arm {
    Vec3 shoulder;
    Transform forearm;
    Transform hand;
};

// Spreads the roll the solve adds between the forearm and the hand along `twist` (the solved twist bones, ordered from the
// elbow, turned in place about the solved forearm's axis; their places are kept). Writes nothing unless measured.
// `animatedTwist`: the same bones as animated (the same order; may be empty), for Result's animated twists.
Result Spread(Arm const& animated, Arm const& solved, std::span<Transform> twist, Input const& input,
    std::span<Transform const> animatedTwist = {});

// Orders a forearm's twist bones from the elbow to the wrist by their place along the forearm in `pose` (ties by index):
// the ordered indices, fewer than given if any is out of range.
Bones Ordered(Bones const& bones, std::span<Transform const> pose, Vec3 elbow, Vec3 wrist);

} // namespace mevr::ik::forearm_twist

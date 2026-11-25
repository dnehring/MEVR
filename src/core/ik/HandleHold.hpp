// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"

// A drawn hand closed on a handle: the fist's middle on the handle's grip point, the hand turned onto the handle's axis, and the
// ease from the hand on its controller to the hand on the handle and back. One mechanism for every handle the player's hands
// hold: ME1's Mako cockpit (the throttle lever, the stick, the extraction handle: research/47 "The hands on the handles";
// game/ArmIk DriveSeated), the controller's own handle in the fist on foot ([Hands] fistOnGrip, research/25 section 19) and ME3's
// mounted guns' grips (research/le3-mounted-guns.md section 14; game/MountedGun publishes, game/ArmIk places).
// Engine-agnostic, component or world space alike; tested offline (tests/GunGripsTests.cpp HandleHoldRules).
namespace mevr::ik::handle_hold {

// Where a closed fist's middle sits in the hand bone: this share of the way from the wrist to the middle knuckle, and this share
// of that length toward the palm (a fist around a 4 cm handle).
inline constexpr double kFistAlongKnuckle = 0.8;
inline constexpr double kFistPalmward = 0.35;

// The fist's middle in the hand bone's own space, from the middle knuckle there and the palm's normal (unit, palm side).
Vec3 FistInHand(Vec3 knuckleInHand, Vec3 palmNormalInHand);
// The hand bone's place that puts that fist's middle on `handle`, the hand turned `handBone` (same space as `handle`).
Vec3 WristForFist(Vec3 handle, Quat handBone, Vec3 fistInHand);

// The hand bone's rotation turned the least way onto a handle with `axis` (the knuckles along it, the thumb side up it, keeping
// how far round the handle the hand is): the hand as drawn (`handBone`, HandFromGrip's result) taken back to its grip frame
// through the hand's anatomy, ik::AlignGripToAxis, and back (the Mako's sequence: the drawn grip aligned, no trim after).
Quat HandBoneOnAxis(Quat handBone, Quat anatomyInHand, Vec3 axis);

struct Pose {
    Vec3 wrist;
    Quat rotation;
};
// `free` (the hand on its controller) toward `held` (on the handle) by `weight` 0..1: the place straight, the turn the short way.
Pose Mix(Pose const& free, Pose const& held, double weight);

// The ease between the two: a clock running toward 1 while the hand holds and back toward 0 while it doesn't, eased in and out
// (smoothstep), so the drawn hand glides onto the handle at the grab and back to the controller at the release, never a jump: the
// largest step a tick is 1.5 x dt / seconds of the whole way. A reversal half way goes back from where it is.
struct BlendSettings {
    double inS = 0.25;   // the controller to the handle
    double outS = 0.25;  // the handle back to the controller
};
class Blend {
public:
    // The weight this tick.
    double Step(double deltaSeconds, bool holding, BlendSettings const& settings);
    double Weight() const;
    void Reset() { clock_ = 0.0; }

private:
    double clock_ = 0.0;  // 0..1, linear
};

} // namespace mevr::ik::handle_hold

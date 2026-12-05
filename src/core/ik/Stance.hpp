// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"

#include <span>
#include <vector>

// A stance under the game's aim (tools/motion/README.md "Aim stances"): a generated clip plays the legs and hips while the
// upper body keeps the game's aim, so the gun points where the AI aims and stays in her hand. Game-independent; the engine
// stage (engine/ClipPose) calls it after the clip's local rotations are in. Tested offline (tests/StanceTests.cpp).
namespace mevr::ik::stance {

// A bone turned about component space's up (Z) by `radians` after its parent's pose is composed (UE's yaw sense: + turns X,
// ahead, toward Y, her right): the bladed stance's hips, a share of it in the lower back.
struct Turn {
    int bone = -1;
    double radians = 0.0;
};

// The rotation about `axis` (unit) by `radians`.
Quat AxisAngle(Vec3 axis, double radians);

// The turn about up (radians, + toward her right, in (-pi, pi]) that lays the line from bone `fromLeft` to `fromRight` in pose
// `a` onto the line from `toLeft` to `toRight` in pose `b`, both seen from above (0 if either line is vertical or a bone is
// missing). The stance's hips are laid on the game's shoulders: the game's armed poses turn the body up to 90 degrees from the
// pawn's facing toward the aim, and hips that kept the pawn's facing twisted her waist that far (2026-12-05 in the game).
double YawBetween(std::span<Transform const> a, int fromLeft, int fromRight, std::span<Transform const> b, int toLeft, int toRight);

// A bone given a component-space rotation (an arm put on the gun).
struct Override {
    int bone = -1;
    Quat rotation;
};

// The body's component-space pose from local transforms (`local`, the clip's rotations already in) in parent order (a parent
// before its children): each bone in `turns` turned about up at its place, each bone in `keep` given the rotation it had in
// `game` (the game's composed pose: the upper body on the game's aim; its place follows its new parent), each in `set` the
// rotation given, the rest composed.
void Compose(std::span<Transform const> game, std::span<int const> parents, std::span<Transform const> local,
             std::span<int const> keep, std::span<Turn const> turns, std::vector<Transform>& out,
             std::span<Override const> set = {});

// One arm: the upper arm's bone (at the shoulder joint), the forearm's (at the elbow) and the hand's (at the wrist).
struct Arm {
    int shoulder = -1;
    int elbow = -1;
    int wrist = -1;
};

// The arms put back on the game's gun from a body of our own (the owner, 2026-12-05: the game's armed upper body on an upright
// stance hunched her shoulders, "very strange and unnatural"): each hand keeps the game's rotation (the gun's aim) at the game's
// place moved by as much as `anchor` (the upper chest) moved from the game's pose to `posed`, so the gun travels with her chest
// and both hands keep their grip on it; each arm reaches it from its shoulder in `posed` by two-bone IK, the elbow bending
// toward where the game's was (moved alike), the bone lengths the game's. Appends the shoulder, elbow and wrist rotations to
// `set`; returns the worst distance (game units) a hand fell short of its place (0: both reached).
double Grip(std::span<Transform const> game, std::span<Transform const> posed, std::span<Arm const> arms, int anchor,
            std::vector<Override>& set);

} // namespace mevr::ik::stance

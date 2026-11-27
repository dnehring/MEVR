// SPDX-License-Identifier: MIT
// Offline tests for the forearm's twist (core/ik/ForearmTwist, research/14 "The forearm's twist", 2026-11-26): the roll arm IK
// adds between the forearm and the hand is spread along the forearm's twist bones (ME's <Side>ElbowTwist1/2), the hand keeps
// the goal's rotation exactly, nothing else moves, and a turn past half a circle stays continuous.

#include "core/ik/ArmPose.hpp"
#include "core/ik/ForearmTwist.hpp"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/ForearmTwistTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace mevr::ik;
namespace ft = mevr::ik::forearm_twist;

constexpr double kDeg = std::numbers::pi / 180.0;

bool Near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}
bool NearV(Vec3 a, Vec3 b, double tolerance = 1e-6) {
    return Length(a - b) <= tolerance;
}
bool NearQ(Quat a, Quat b, double tolerance = 1e-9) {
    return AngleBetween(a, b) <= tolerance;
}
bool NearT(Transform const& a, Transform const& b, double tolerance) {
    return NearQ(a.rotation, b.rotation, tolerance) && NearV(a.translation, b.translation, tolerance) && Near(a.scale, b.scale, tolerance);
}
Quat AxisAngleOf(Vec3 axis, double radians) {
    return ft::AboutAxis(Normalize(axis), radians);
}

// ME's arm in miniature (UE-like axes, centimetres): the upper arm with two twist bones, the forearm (elbow) with
// ElbowTwist1 at the elbow and ElbowTwist2 half way, both beside the hand, and a finger on the hand.
struct Rig {
    std::vector<std::string> names;
    std::vector<int> parents;
    std::vector<Transform> pose;
    ArmChain chain;
    Vec3 shoulder, elbow, wrist;
};

enum Bone { kRoot, kSpine, kShoulder, kElbow, kWrist, kFinger, kElbowTwist1, kElbowTwist2, kShoulderTwist1, kShoulderTwist2, kCount };

Rig MakeRig(int side) {
    double const y = side == 1 ? 1.0 : -1.0;
    Rig rig;
    rig.shoulder = {0, 18 * y, 145};
    rig.elbow = {5, 20 * y, 117};
    rig.wrist = {25, 20 * y, 105};
    std::string const s = side == 1 ? "Right" : "Left";
    rig.names = {"God", "Chest", s + "Shoulder", s + "Elbow", s + "Wrist", s + "IndexFinger", s + "ElbowTwist1", s + "ElbowTwist2",
        s + "ShoulderTwist1", s + "ShoulderTwist2"};
    rig.parents = {-1, 0, 1, 2, 3, 4, 3, 3, 2, 2};
    // Each bone's X along its segment, rolled arbitrarily (the bones' axes needn't be anatomical).
    Quat const upper = AxisAngleOf(rig.elbow - rig.shoulder, 33 * kDeg) * FromTo({1, 0, 0}, rig.elbow - rig.shoulder);
    Quat const fore = ft::AboutAxis(Normalize(rig.wrist - rig.elbow), -50 * kDeg) * FromTo({1, 0, 0}, rig.wrist - rig.elbow);
    // The hand: the thumb (its +Y) toward the inside of the elbow's bend (the neutral), turned 20 degrees off it.
    Vec3 const axis = Normalize(rig.wrist - rig.elbow);
    Vec3 const back = rig.shoulder - rig.elbow;
    Vec3 const neutral = Normalize(back - axis * Dot(back, axis));
    Quat const hand = ft::AboutAxis(axis, 20 * kDeg) * FromAxes(axis, neutral, Cross(axis, neutral));
    rig.pose.assign(kCount, Transform{});
    rig.pose[kRoot] = {{}, {0, 0, 0}, 1.0};
    rig.pose[kSpine] = {{}, {0, 0, 140}, 1.0};
    rig.pose[kShoulder] = {upper, rig.shoulder, 1.0};
    rig.pose[kElbow] = {fore, rig.elbow, 1.0};
    rig.pose[kWrist] = {hand, rig.wrist, 1.0};
    rig.pose[kFinger] = {hand * ft::AboutAxis({0, 0, 1}, 20 * kDeg), rig.wrist + Rotate(hand, {8, 1, 0}), 1.0};
    // The animation's twist bones: their own authored roll (12 and 7 degrees off the forearm), on the forearm's axis.
    rig.pose[kElbowTwist1] = {ft::AboutAxis(axis, 12 * kDeg) * fore, rig.elbow, 1.0};
    rig.pose[kElbowTwist2] = {ft::AboutAxis(axis, 7 * kDeg) * fore, (rig.elbow + rig.wrist) * 0.5, 1.0};
    rig.pose[kShoulderTwist1] = {upper, rig.shoulder, 1.0};
    rig.pose[kShoulderTwist2] = {upper, rig.shoulder + (rig.elbow - rig.shoulder) * 0.25, 1.0};
    auto const chain = FindArmChain(rig.names, rig.parents, side);
    if (chain) {
        rig.chain = *chain;
    }
    return rig;
}

// The thumb side's angle from the neutral about the forearm, as the writer measures it, in a solved pose.
double ThumbAngle(std::vector<Transform> const& pose) {
    auto const neutral = ft::NeutralInForearm(pose[kShoulder].translation, pose[kElbow], pose[kWrist].translation);
    if (!neutral) {
        return std::nan("");
    }
    Vec3 const axis = Normalize(pose[kWrist].translation - pose[kElbow].translation);
    return ft::SignedAngleAbout(Rotate(pose[kElbow].rotation, *neutral), Rotate(pose[kWrist].rotation, {0, 1, 0}), axis);
}

}  // namespace

int RunForearmTwistTests();

int RunForearmTwistTests() {
    gFailures = 0;
    std::printf("forearm twist tests\n");

    // The twist of a rotation about an axis: a pure twist is itself, a pure swing none, a swing after a twist the twist.
    {
        Vec3 const axis = Normalize(Vec3{1, 2, -0.5});
        Quat const twist = ft::AboutAxis(axis, 70 * kDeg);
        Vec3 const across = Normalize(Cross(axis, Vec3{0, 0, 1}));
        Quat const swing = ft::AboutAxis(across, 40 * kDeg);
        CHECK(Near(ft::TwistAngle(twist, axis), 70 * kDeg, 1e-9));
        CHECK(Near(ft::TwistAngle(swing, axis), 0.0, 1e-9));
        CHECK(Near(ft::TwistAngle(swing * twist, axis), 70 * kDeg, 1e-9));
        CHECK(Near(ft::TwistAngle(Quat{-twist.x, -twist.y, -twist.z, -twist.w}, axis), 70 * kDeg, 1e-9));  // either sign of q
        CHECK(Near(ft::TwistAngle(ft::AboutAxis(axis, -170 * kDeg), axis), -170 * kDeg, 1e-9));
    }
    // A signed angle about an axis, and none for a direction along it.
    {
        Vec3 const axis{0, 0, 1};
        CHECK(Near(ft::SignedAngleAbout({1, 0, 5}, {0, 1, -3}, axis), 90 * kDeg, 1e-9));
        CHECK(Near(ft::SignedAngleAbout({1, 0, 0}, {-1, -0.0001, 0}, axis), -180 * kDeg, 1e-3));
        CHECK(std::isnan(ft::SignedAngleAbout({0, 0, 1}, {1, 0, 0}, axis)));
        // Rotating the start by the angle about the axis lands on the end (the angle's sign is the rotation's).
        Vec3 const from{1, 0.3, 0}, to{-0.2, -1, 0.4};
        double const angle = ft::SignedAngleAbout(from, to, axis);
        Vec3 const turned = Rotate(ft::AboutAxis(axis, angle), from);
        CHECK(NearV(Normalize(Vec3{turned.x, turned.y, 0}), Normalize(Vec3{to.x, to.y, 0}), 1e-9));
    }
    // Whole turns toward the last tick's angle.
    {
        CHECK(Near(ft::Unwrap(-170 * kDeg, 175 * kDeg), 190 * kDeg, 1e-9));
        CHECK(Near(ft::Unwrap(170 * kDeg, -175 * kDeg), -190 * kDeg, 1e-9));
        CHECK(Near(ft::Unwrap(30 * kDeg, 400 * kDeg), 390 * kDeg, 1e-9));
        CHECK(Near(ft::Unwrap(30 * kDeg, std::nan("")), 30 * kDeg, 0.0));
    }
    // The shares: two twist bones take 0.45 and 0.9 of the roll (ME's), one bone 0.9.
    {
        CHECK(Near(ft::Share(0, 2, ft::kNearWristShare), 0.45, 1e-12));
        CHECK(Near(ft::Share(1, 2, ft::kNearWristShare), 0.9, 1e-12));
        CHECK(Near(ft::Share(0, 1, ft::kNearWristShare), 0.9, 1e-12));
        CHECK(Near(ft::Share(2, 2, 0.9), 0.0, 0.0) && Near(ft::Share(0, 2, 2.0), 0.5, 1e-12));
    }

    for (int side : {1, 0}) {
        Rig const rig = MakeRig(side);
        // The chain finds the forearm's twist bones, not the upper arm's.
        CHECK(rig.chain.upper == kShoulder && rig.chain.fore == kElbow && rig.chain.hand == kWrist);
        CHECK(rig.chain.foreTwist.count == 2 && rig.chain.foreTwist.index[0] == kElbowTwist1 && rig.chain.foreTwist.index[1] == kElbowTwist2);
        // Ordered by place along the forearm.
        ft::Bones reversed;
        reversed.index = {kElbowTwist2, kElbowTwist1, -1, -1};
        reversed.count = 2;
        ft::Bones const ordered = ft::Ordered(reversed, rig.pose, rig.elbow, rig.wrist);
        CHECK(ordered.count == 2 && ordered.index[0] == kElbowTwist1 && ordered.index[1] == kElbowTwist2);
        // The neutral of a bent arm points from the forearm toward the shoulder; a straight arm has none.
        auto const neutral = ft::NeutralInForearm(rig.shoulder, rig.pose[kElbow], rig.wrist);
        CHECK(neutral.has_value());
        if (neutral) {
            Vec3 const inComponent = Rotate(rig.pose[kElbow].rotation, *neutral);
            CHECK(Near(Dot(inComponent, Normalize(rig.wrist - rig.elbow)), 0.0, 1e-9) && Dot(inComponent, rig.shoulder - rig.elbow) > 0.0);
        }
        Transform straight = rig.pose[kElbow];
        CHECK(!ft::NeutralInForearm(rig.shoulder, straight, rig.elbow + Normalize(rig.elbow - rig.shoulder) * 20.0).has_value());
        CHECK(Near(ThumbAngle(rig.pose), 20 * kDeg, 1e-9));

        BodyFrame const body;
        ArmGoal goal;
        goal.wrist = rig.wrist + Vec3{8, side == 1 ? -4.0 : 4.0, 10};
        // Where the solve puts the forearm (the hand's rotation doesn't move the arm): a goal turned palm up from there.
        std::vector<Transform> probe = rig.pose;
        CHECK(PoseArm(probe, rig.parents, rig.chain, side, body, goal).ok);
        Vec3 const axis = Normalize(probe[kWrist].translation - probe[kElbow].translation);
        Vec3 const n = Rotate(probe[kElbow].rotation, *ft::NeutralInForearm(rig.shoulder, rig.pose[kElbow], rig.wrist));
        Quat const neutralHand = FromAxes(axis, n, Cross(axis, n));
        // Flexed 25 degrees (about the thumb side) and turned 150 degrees from the neutral.
        goal.hasRotation = true;
        goal.rotation = Normalize(ft::AboutAxis(axis, 150 * kDeg) * neutralHand * ft::AboutAxis({0, 1, 0}, 25 * kDeg));

        // Off (the old rule): measured, and the twist bones are carried rigidly with the forearm.
        std::vector<Transform> rigid = rig.pose;
        goal.twist.on = false;
        ArmResult const old = PoseArm(rigid, rig.parents, rig.chain, side, body, goal);
        goal.twist.on = true;
        CHECK(old.ok && old.twist.measured && !old.twist.applied && Near(old.twist.added, 130 * kDeg, 1e-6) && !old.twist.hasAngles);
        CHECK(AngleBetween(Relative(rigid[kElbowTwist2], rigid[kElbow]).rotation, Relative(rig.pose[kElbowTwist2], rig.pose[kElbow]).rotation) < 1e-9);

        // With it: measured and spread.
        std::vector<Transform> pose = rig.pose;
        goal.twist.hasThumb = true;
        goal.twist.thumbInHand = {0, 1, 0};
        ArmResult const result = PoseArm(pose, rig.parents, rig.chain, side, body, goal);
        CHECK(result.ok && result.twist.measured && result.twist.applied && result.twist.bones == 2 && result.twist.hasAngles);
        CHECK(Near(result.twist.animated, 20 * kDeg, 1e-9));
        CHECK(Near(result.twist.hand, 150 * kDeg, 1e-6));
        CHECK(Near(result.twist.added, 130 * kDeg, 1e-6));
        CHECK(Near(result.twist.turned[0], 0.45 * 130 * kDeg, 1e-6) && Near(result.twist.turned[1], 0.9 * 130 * kDeg, 1e-6));
        CHECK(Near(result.twist.atWrist, 0.1 * 130 * kDeg, 1e-6));
        // The hand has the goal's rotation exactly; every bone but the two twist bones is as the rigid solve left it.
        CHECK(NearQ(pose[kWrist].rotation, goal.rotation) && NearV(pose[kWrist].translation, goal.wrist));
        for (int i = 0; i < kCount; ++i) {
            if (i != kElbowTwist1 && i != kElbowTwist2) {
                CHECK(NearQ(pose[i].rotation, rigid[i].rotation, 1e-12) && NearV(pose[i].translation, rigid[i].translation, 1e-9));
            }
        }
        // The twist bones stay where they were and turn about the forearm by their shares.
        for (int k : {0, 1}) {
            int const bone = k == 0 ? kElbowTwist1 : kElbowTwist2;
            CHECK(NearV(pose[bone].translation, rigid[bone].translation, 1e-9));
            Quat const expected = ft::AboutAxis(axis, result.twist.turned[k]) * rigid[bone].rotation;
            CHECK(NearQ(pose[bone].rotation, expected, 1e-9));
        }
        // What the wrist joint is left with: the hand's twist on ElbowTwist2 changed by a tenth of the roll from the animation's.
        auto const onBone = [&](std::vector<Transform> const& p, int bone) {
            return ft::TwistAngle(Conjugate(p[bone].rotation) * p[kWrist].rotation, Rotate(Conjugate(p[bone].rotation), axis));
        };
        double const animatedOn2 = ft::TwistAngle(Conjugate(rig.pose[kElbowTwist2].rotation) * rig.pose[kWrist].rotation,
            Rotate(Conjugate(rig.pose[kElbowTwist2].rotation), Normalize(rig.wrist - rig.elbow)));
        double const rigidChange = ft::Unwrap(onBone(rigid, kElbowTwist2) - animatedOn2, 0.0);
        double const spreadChange = ft::Unwrap(onBone(pose, kElbowTwist2) - animatedOn2, 0.0);
        std::printf("  %s arm: hand turned %.0f deg on the forearm: the wrist joint's roll %.1f deg rigid, %.1f deg spread\n",
            side == 1 ? "right" : "left", result.twist.added / kDeg, rigidChange / kDeg, spreadChange / kDeg);
        CHECK(std::abs(spreadChange) < 0.25 * std::abs(rigidChange));
        // The finger on the hand, the shoulder's twist bones: as before.
        CHECK(NearT(Relative(pose[kFinger], pose[kWrist]), Relative(rig.pose[kFinger], rig.pose[kWrist]), 1e-9));
        CHECK(NearQ(Relative(pose[kShoulderTwist2], pose[kShoulder]).rotation, Relative(rig.pose[kShoulderTwist2], rig.pose[kShoulder]).rotation, 1e-9));

        // Off: measured, nothing turned (the pose the rigid solve gives).
        std::vector<Transform> off = rig.pose;
        goal.twist.on = false;
        ArmResult const offResult = PoseArm(off, rig.parents, rig.chain, side, body, goal);
        CHECK(offResult.ok && offResult.twist.measured && !offResult.twist.applied && Near(offResult.twist.added, 130 * kDeg, 1e-6));
        for (int i = 0; i < kCount; ++i) {
            CHECK(NearQ(off[i].rotation, rigid[i].rotation, 1e-12));
        }
        goal.twist.on = true;

        // Turning past half a circle: continuous with the last tick's roll up to kMaxUnwrapped; without it the roll jumps a turn.
        double previous = std::nan("");
        double lastTurned = 0.0;
        double worstStep = 0.0;
        for (int degrees = 0; degrees <= 200; degrees += 10) {
            std::vector<Transform> sweep = rig.pose;
            goal.rotation = Normalize(ft::AboutAxis(axis, degrees * kDeg) * neutralHand);
            goal.twist.previous = previous;
            ArmResult const r = PoseArm(sweep, rig.parents, rig.chain, side, body, goal);
            CHECK(r.ok && r.twist.applied);
            CHECK(Near(r.twist.added, (degrees - 20) * kDeg, 1e-6));
            if (degrees > 0) {
                worstStep = std::max(worstStep, std::abs(r.twist.turned[1] - lastTurned));
            }
            lastTurned = r.twist.turned[1];
            previous = r.twist.added;
            CHECK(NearQ(sweep[kWrist].rotation, goal.rotation));
        }
        CHECK(Near(worstStep, 0.9 * 10 * kDeg, 1e-6));
        // Past half a turn and 29 degrees the roll wraps back instead of winding on (the IK's elbow isn't the player's).
        std::vector<Transform> past = rig.pose;
        goal.rotation = Normalize(ft::AboutAxis(axis, 240 * kDeg) * neutralHand);  // 220 added
        goal.twist.previous = previous;
        ArmResult const wrapped = PoseArm(past, rig.parents, rig.chain, side, body, goal);
        CHECK(wrapped.ok && Near(wrapped.twist.added, -140 * kDeg, 1e-6));
        goal.rotation = Normalize(ft::AboutAxis(axis, 210 * kDeg) * neutralHand);  // 190 added, from nothing: -170
        goal.twist.previous = std::nan("");
        std::vector<Transform> fresh = rig.pose;
        ArmResult const unwound = PoseArm(fresh, rig.parents, rig.chain, side, body, goal);
        CHECK(unwound.ok && Near(unwound.twist.added, -170 * kDeg, 1e-6));

        // A straight arm in the solve and the animation: the roll is still measured and spread (no neutral needed), only the
        // diagnostic angles are missing.
        {
            Rig straightRig = rig;
            Vec3 const down = Normalize(rig.elbow - rig.shoulder);
            straightRig.pose[kWrist].translation = rig.elbow + down * Length(rig.wrist - rig.elbow);
            ArmGoal far = goal;
            far.wrist = rig.shoulder + down * 200.0;  // out of reach: a straight arm
            far.twist.previous = std::nan("");
            std::vector<Transform> p = straightRig.pose;
            ArmResult const straightResult = PoseArm(p, rig.parents, rig.chain, side, body, far);
            CHECK(straightResult.ok && straightResult.twist.measured && straightResult.twist.applied && !straightResult.twist.hasAngles);
            CHECK(NearQ(p[kWrist].rotation, far.rotation));
        }
        // A bend of the wrist alone (about the thumb side) adds no roll.
        {
            std::vector<Transform> bent = rig.pose;
            ArmGoal flexed = goal;
            Quat const animatedOnForearm = Conjugate(rig.pose[kElbow].rotation) * rig.pose[kWrist].rotation;
            flexed.rotation = Normalize(probe[kElbow].rotation * animatedOnForearm * ft::AboutAxis({0, 1, 0}, 40 * kDeg));
            flexed.twist.previous = std::nan("");
            ArmResult const flex = PoseArm(bent, rig.parents, rig.chain, side, body, flexed);
            CHECK(flex.ok && flex.twist.measured && std::abs(flex.twist.added) < 1e-6);
        }
    }

    // A leg has no twist bones (FindLegChain): nothing changes there.
    {
        std::vector<std::string> const names{"God", "Pelvis", "RightHip", "RightKnee", "RightAnkle", "RightHipTwist1"};
        std::vector<int> const parents{-1, 0, 1, 2, 3, 2};
        auto const leg = FindLegChain(names, parents, 1);
        CHECK(leg.has_value() && leg->foreTwist.count == 0);
    }

    std::printf("forearm twist tests: %s (%d failure(s))\n", gFailures == 0 ? "ok" : "FAILED", gFailures);
    return gFailures;
}

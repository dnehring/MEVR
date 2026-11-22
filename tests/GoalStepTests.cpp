// SPDX-License-Identifier: MIT
// Offline tests for arm IK's goals across a root-motion step (core/ik/GoalStep, research/le2-vrik.md "Arm IK across root-motion
// steps"): what counts as a step, when the rule applies, and that a solve in the goals' frame moved back lands the hand with the
// camera after the actor's step.

#include "core/ik/ArmPose.hpp"
#include "core/ik/GoalStep.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/GoalStepTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

bool Near(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}

bool Near(mevr::ik::Vec3 a, mevr::ik::Vec3 b, double eps = 1e-6) {
    return Near(a.x, b.x, eps) && Near(a.y, b.y, eps) && Near(a.z, b.z, eps);
}

namespace ik = mevr::ik;

// A mesh frame: the origin moved, no turn.
ik::Affine At(ik::Vec3 origin) {
    ik::Affine a;
    a.m[3][0] = origin.x;
    a.m[3][1] = origin.y;
    a.m[3][2] = origin.z;
    return a;
}

ik::StepInput Vault(double anchorMoveX) {
    ik::StepInput in;
    in.rule = ik::StepRule::Camera;
    in.viewOnAnchor = true;
    in.anchorKnown = true;
    in.anchorThen = {0, 0, 160};
    in.anchorNow = {anchorMoveX, 0, 160};
    return in;
}

void TestOrdinaryFrames() {
    // Walking or standing: the camera's bone stands still in component space (the idle animation's sway: a unit or so), the
    // component moves a frame's worth (not seen at the write on ME2, but counted).
    for (ik::StepRule rule : {ik::StepRule::Off, ik::StepRule::Camera}) {
        ik::StepInput in = Vault(0.4);
        in.rule = rule;
        in.componentThen = At({100, 200, 50});
        in.componentNow = At({112, 200, 50});
        ik::Step const step = ik::FindStep(in);
        CHECK(!step.seen);
        CHECK(!step.toNow);
        CHECK(Near(step.componentUnits, 12.0));
    }
}

void TestCameraRule() {
    // The vault's forward step (measured: the camera's bone 86-113 units back along x in the pose written before the actor steps).
    ik::StepInput in = Vault(-110);
    ik::Step const step = ik::FindStep(in);
    CHECK(step.seen);
    CHECK(step.toNow.has_value());
    if (step.toNow) {
        CHECK(Near(step.toNow->translation, {-110, 0, 0}));
        // A goal at the camera's bone + (30, 20, -40) then is there now too: after the actor steps 110 on, it is where it was in the
        // world, with the camera.
        ik::Vec3 const goalThen{30, 20, 120};
        ik::Vec3 const goalNow = ik::Apply(*step.toNow, goalThen);
        CHECK(Near(goalNow - in.anchorNow, goalThen - in.anchorThen));
        ik::Affine const before = At({0, 0, 0});
        ik::Affine const stepped = At({110, 0, 0});
        CHECK(Near(ik::TransformPoint(stepped, goalNow), ik::TransformPoint(before, goalThen)));
    }
    // Off: the step is seen (logged), nothing changes.
    in.rule = ik::StepRule::Off;
    ik::Step const off = ik::FindStep(in);
    CHECK(off.seen);
    CHECK(!off.toNow);
}

void TestHeldViewAndUnknownAnchor() {
    // A held view (a conversation shown in the world, a scripted walk): an animation's jump of the bone doesn't move the camera.
    ik::StepInput in = Vault(-60);
    in.viewOnAnchor = false;
    ik::Step const held = ik::FindStep(in);
    CHECK(held.seen);
    CHECK(!held.toNow);
    // Another bone at that index (a new skeleton): nothing to follow.
    in = Vault(-60);
    in.anchorKnown = false;
    ik::Step const unknown = ik::FindStep(in);
    CHECK(!unknown.seen);
    CHECK(!unknown.toNow);
    // A teleport moves the component alone: the camera goes with the pawn, the goals ride the component as before.
    in = Vault(0.0);
    in.componentNow = At({500, 300, 0});
    ik::Step const teleport = ik::FindStep(in);
    CHECK(!teleport.seen);
    CHECK(!teleport.toNow);
    CHECK(Near(teleport.componentUnits, std::sqrt(500.0 * 500.0 + 300.0 * 300.0)));
}

void TestThreshold() {
    ik::StepInput in = Vault(-40);
    in.units = 50.0;
    CHECK(!ik::FindStep(in).toNow);
    in.anchorNow = {-60, 0, 160};
    CHECK(ik::FindStep(in).toNow.has_value());
    in.units = -1.0;  // unusable: the default 1
    in.anchorNow = {-1.5, 0, 160};
    CHECK(ik::FindStep(in).toNow.has_value());
    in.anchorNow = {-0.5, 0, 160};
    CHECK(!ik::FindStep(in).seen);
    in.anchorNow = {std::nan(""), 0, 160};
    CHECK(!ik::FindStep(in).toNow);
}

// The writer's loop: the animated pose moved into the goals' frame, solved there, the result moved back.
void TestSolveInTheGoalsFrame() {
    std::vector<int> const parents{-1, 0, 1, 2};
    std::vector<ik::Transform> pose(4);
    pose[0].translation = {-110, 0, 0};    // the body, composed 110 units back for the actor's coming step
    pose[1].translation = {-110, 20, 140};  // the shoulder
    pose[2].translation = {-110, 48, 140};  // the elbow
    pose[3].translation = {-110, 74, 140};  // the wrist
    ik::ArmChain chain{1, 2, 3};
    ik::BodyFrame body;
    ik::Transform const toNow{{}, {-110, 0, 0}, 1.0};
    ik::ArmGoal goal;
    goal.wrist = {30, 25, 120};  // computed against the pose before the step (its shoulder at (0, 20, 140))
    ik::Transform const back = ik::Inverse(toNow);
    for (ik::Transform& bone : pose) {
        bone = ik::Compose(bone, back);
    }
    ik::ArmResult const result = ik::PoseArm(pose, parents, chain, 1, body, goal);
    CHECK(result.ok);
    for (ik::Transform& bone : pose) {
        bone = ik::Compose(bone, toNow);
    }
    // The wrist where the goal was against the shoulder, with the skeleton: 110 units back in component space.
    CHECK(Near(pose[3].translation, {-80, 25, 120}, 1e-3));
    CHECK(Near(pose[1].translation, {-110, 20, 140}, 1e-9));
}

// ---- The goals in the frame the mesh is drawn in (GoalsInNextFrame, research/84) ----

// A mesh frame: the origin and a yaw (degrees) about +Z.
ik::Affine Frame(ik::Vec3 origin, double yawDegrees) {
    double const a = yawDegrees * 3.14159265358979323846 / 180.0;
    ik::Affine m = At(origin);
    m.m[0][0] = std::cos(a);
    m.m[0][1] = std::sin(a);
    m.m[1][0] = -std::sin(a);
    m.m[1][1] = std::cos(a);
    return m;
}

ik::Quat Yaw(double degrees) {
    double const h = degrees * 3.14159265358979323846 / 360.0;
    return {0.0, 0.0, std::sin(h), std::cos(h)};
}

// One player, tick by tick: the pawn walks and turns at constant rates, the view hangs on the camera bone (its place swings with
// the mesh, its axes turn only by the view's own turn), a hand held still in the view. The goals of tick k, computed in its
// component space, are drawn through tick k+1's mesh. Returns the largest drawn error (units) over the ticks, with or without
// the prediction. `easeZ`: the mesh alone moves down that much a tick (UE3's step-up smoothing; the view stands).
double Drawn(double speed, double turnDegrees, double viewTurnDegrees, double easeZ, bool predict, int ticks = 30) {
    ik::Vec3 const cameraBone{8.0, 3.0, 160.0};   // component space, off the actor's origin
    ik::Vec3 const handInView{35.0, -18.0, -40.0};  // the controller in the view's axes (units)
    auto mesh = [&](int k) { return Frame({speed * k, 0.0, 40.0 - easeZ * k}, 30.0 + turnDegrees * k); };
    auto head = [&](int k) {
        ik::Affine const m = Frame({speed * k, 0.0, 40.0}, 30.0 + turnDegrees * k);  // the floor-locked view ignores the easing
        return ik::TransformPoint(m, cameraBone);
    };
    auto view = [&](int k) { return Yaw(viewTurnDegrees * k); };
    auto hand = [&](int k) { return head(k) + ik::Rotate(view(k), handInView); };
    double worst = 0.0;
    for (int k = 1; k < ticks; ++k) {
        auto const toComponent = ik::InverseAffine(mesh(k));
        if (!toComponent) return 1e9;
        ik::Vec3 goal = ik::TransformPoint(*toComponent, hand(k));
        ik::Quat q = ik::Normalize(ik::Conjugate(*ik::RotationOf(mesh(k))) * view(k));  // the hand's rotation: the view's
        if (predict) {
            ik::NextFrameInput in;
            in.componentBefore = mesh(k - 1);
            in.componentNow = mesh(k);
            in.headBefore = head(k - 1);
            in.headNow = head(k);
            in.viewBefore = view(k - 1);
            in.viewNow = view(k);
            auto const x = ik::GoalsInNextFrame(in);
            if (!x) return 1e9;
            goal = ik::Apply(*x, goal);
            q = ik::Normalize(x->rotation * q);
        }
        ik::Vec3 const drawn = ik::TransformPoint(mesh(k + 1), goal);
        worst = (std::max)(worst, ik::Length(drawn - hand(k + 1)));
        // The drawn hand's rotation against the view's at k+1 (degrees, as units of 0.1 so a 1-degree miss counts as 0.1 unit).
        ik::Quat const drawnWorld = ik::Normalize(*ik::RotationOf(mesh(k + 1)) * q);
        worst = (std::max)(worst, ik::AngleBetween(drawnWorld, view(k + 1)) * 180.0 / 3.14159265358979323846 * 0.1);
    }
    return worst;
}

void TestNextFrame() {
    // Walking straight: the view rides the mesh, nothing to predict (0 either way).
    CHECK(Drawn(3.0, 0.0, 0.0, 0.0, false) < 1e-6);
    CHECK(Drawn(3.0, 0.0, 0.0, 0.0, true) < 1e-6);
    // The pawn turning 5 degrees a tick (ME1's strafe start at 137 fps) while the view doesn't: without the prediction the hand
    // is drawn turned with the mesh about the camera bone (the measured 0.68 cm a degree at Shepard's 38 cm), with it exact.
    double const turning = Drawn(3.0, 5.0, 0.0, 0.0, false);
    CHECK(turning > 3.0);
    CHECK(Drawn(3.0, 5.0, 0.0, 0.0, true) < 1e-6);
    // The view turning too (the stick's own turn), with and without the pawn: exact with the prediction.
    CHECK(Drawn(3.0, 5.0, 4.0, 0.0, false) > 0.5);
    CHECK(Drawn(3.0, 5.0, 4.0, 0.0, true) < 1e-6);
    CHECK(Drawn(0.0, 0.0, 4.0, 0.0, false) > 2.0);  // 39 units from the head about the vertical: 2.7
    CHECK(Drawn(0.0, 0.0, 4.0, 0.0, true) < 1e-6);
    // The mesh eased down under a standing view (a step-up's smoothing): one tick's easing without, none with.
    CHECK(Near(Drawn(0.0, 0.0, 0.0, 1.5, false), 1.5, 1e-6));
    CHECK(Drawn(0.0, 0.0, 0.0, 1.5, true) < 1e-6);
    // A hitch: the pawn turns at 270 degrees a second; a 30 ms tick turned it 8.1 degrees, the next (9 ms) turns 2.43. Repeating
    // the hitch's turn draws the hand off by the difference; the next tick's share (9 over 30) draws it exact.
    {
        ik::Vec3 const cameraBone{8.0, 3.0, 160.0};
        ik::Vec3 const handInView{35.0, -18.0, -40.0};
        ik::Affine const m0 = Frame({0, 0, 40}, 30.0);
        ik::Affine const m1 = Frame({0, 0, 40}, 30.0 + 8.1);
        ik::Affine const m2 = Frame({0, 0, 40}, 30.0 + 8.1 + 2.43);
        ik::Vec3 const w1 = ik::TransformPoint(m1, cameraBone) + handInView;
        ik::Vec3 const w2 = ik::TransformPoint(m2, cameraBone) + handInView;
        ik::NextFrameInput in;
        in.componentBefore = m0;
        in.componentNow = m1;
        in.headBefore = ik::TransformPoint(m0, cameraBone);
        in.headNow = ik::TransformPoint(m1, cameraBone);
        ik::Vec3 const g = ik::TransformPoint(*ik::InverseAffine(m1), w1);
        auto const repeated = ik::GoalsInNextFrame(in);
        in.scale = ik::NextTickShare(0.030, 0.009);
        CHECK(Near(in.scale, 0.3));
        auto const shared = ik::GoalsInNextFrame(in);
        CHECK(repeated && shared);
        if (repeated && shared) {
            CHECK(ik::Length(ik::TransformPoint(m2, ik::Apply(*repeated, g)) - w2) > 2.0);
            CHECK(ik::Length(ik::TransformPoint(m2, ik::Apply(*shared, g)) - w2) < 1e-6);
        }
        CHECK(Near(ik::NextTickShare(0.0, 0.009), 1.0) && Near(ik::NextTickShare(0.001, 0.1), 4.0));
    }
    // The turn's last tick: ME3's run turns 6.6 degrees a tick and stops 1.1 short of where it wants to face. The repeated turn
    // overshoots (about 4 units); the turn toward the DesiredRotation (NextYawTurn) draws it exact.
    {
        ik::Vec3 const cameraBone{8.0, 3.0, 160.0};
        ik::Vec3 const handInView{35.0, -18.0, -40.0};
        ik::Affine const m0 = Frame({0, 0, 40}, 30.0);
        ik::Affine const m1 = Frame({0, 0, 40}, 36.6);
        ik::Affine const m2 = Frame({0, 0, 40}, 37.7);
        ik::Vec3 const w2 = ik::TransformPoint(m2, cameraBone) + handInView;
        ik::NextFrameInput in;
        in.componentBefore = m0;
        in.componentNow = m1;
        in.headBefore = ik::TransformPoint(m0, cameraBone);
        in.headNow = ik::TransformPoint(m1, cameraBone);
        ik::Vec3 const g = ik::TransformPoint(*ik::InverseAffine(m1), ik::TransformPoint(m1, cameraBone) + handInView);
        auto const repeated = ik::GoalsInNextFrame(in);
        auto const yaw = ik::NextYawTurn(6.6, 1.1, 1.0);
        CHECK(yaw && Near(*yaw, 1.1));
        in.nextYawRadians = *yaw * 3.14159265358979323846 / 180.0;
        auto const ended = ik::GoalsInNextFrame(in);
        CHECK(repeated && ended);
        if (repeated && ended) {
            CHECK(ik::Length(ik::TransformPoint(m2, ik::Apply(*repeated, g)) - w2) > 3.0);
            CHECK(ik::Length(ik::TransformPoint(m2, ik::Apply(*ended, g)) - w2) < 1e-6);
        }
        CHECK(!ik::NextYawTurn(6.6, 0.0, 1.0).has_value());        // nothing left: no evidence (ME2 keeps it on the facing), repeated
        CHECK(Near(*ik::NextYawTurn(6.6, 40.0, 0.5), 3.3));         // turning on: the rate times the share
        CHECK(Near(*ik::NextYawTurn(-6.6, 40.0, 1.0), 6.6));        // turning back: toward it, at the rate
        CHECK(!ik::NextYawTurn(0.0, 40.0, 1.0).has_value());        // a turn that begins: not known
        CHECK(Near(*ik::NextYawTurn(1.1, 0.0, 1.0, 1.1), 0.0));      // nothing left after a tick that had some: ended
        CHECK(!ik::NextYawTurn(3.6, 0.0, 1.0, 0.0).has_value());    // nothing left either tick (ME2): repeated
    }
    // A teleport, a cut or a snap turn: no prediction.
    ik::NextFrameInput in;
    in.componentBefore = Frame({0, 0, 0}, 0);
    in.componentNow = Frame({500, 0, 0}, 0);
    in.headNow = {500, 0, 160};
    CHECK(!ik::GoalsInNextFrame(in).has_value());
    in.componentNow = Frame({0, 0, 0}, 45);
    in.headNow = {};
    CHECK(!ik::GoalsInNextFrame(in).has_value());
    in.componentNow = Frame({0, 0, 0}, 0);
    in.viewNow = Yaw(45);
    CHECK(!ik::GoalsInNextFrame(in).has_value());
    // Standing still: the identity.
    in.viewNow = {};
    auto const still = ik::GoalsInNextFrame(in);
    CHECK(still.has_value() && Near(ik::Apply(*still, {12, 34, 56}), {12, 34, 56}) && ik::AngleBetween(still->rotation, {}) < 1e-9);
}

} // namespace

int RunGoalStepTests() {
    gFailures = 0;
    TestOrdinaryFrames();
    TestCameraRule();
    TestHeldViewAndUnknownAnchor();
    TestThreshold();
    TestSolveInTheGoalsFrame();
    TestNextFrame();
    std::printf("goal step tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}

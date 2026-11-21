// SPDX-License-Identifier: MIT
// The player's base pose (core/ik/BasePose; research/76 sections 3 and 9): a still pose under the solvers instead of the
// animation's. On a skeleton laid out as LE1's Shepard (God > Root > LowerBack > Chest > Chest2; Root > Pelvis > hips;
// God > Camera; Prop01 under the right wrist), a run's chest bob put through Apply and the torso solve no longer moves the
// chest against the head; God, Camera and Root stay bit for bit; with the legs' weight 0 the legs keep the input.

#include "core/ik/BasePose.hpp"
#include "core/ik/Ik.hpp"
#include "core/ik/Rigid.hpp"
#include "core/ik/TorsoPose.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/BasePoseTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace mevr::ik;
namespace bp = mevr::ik::base_pose;

Quat AxisAngle(Vec3 axis, double degrees) {
    Vec3 const a = Normalize(axis, {0, 0, 1});
    double const half = degrees * std::numbers::pi / 360.0;
    return {a.x * std::sin(half), a.y * std::sin(half), a.z * std::sin(half), std::cos(half)};
}

bool Same(Transform const& a, Transform const& b) {
    return a.translation.x == b.translation.x && a.translation.y == b.translation.y && a.translation.z == b.translation.z &&
        a.rotation.x == b.rotation.x && a.rotation.y == b.rotation.y && a.rotation.z == b.rotation.z && a.rotation.w == b.rotation.w &&
        a.scale == b.scale;
}

struct Rig {
    enum Bone : int {
        God, Root, LowerBack, Chest, Chest2, Neck, Head, LeftCollar, LeftShoulder, LeftElbow, LeftWrist, LeftIndex, RightCollar,
        RightShoulder, RightElbow, RightWrist, RightIndex, Prop01, Pelvis, LeftHip, LeftKnee, LeftAnkle, RightHip, RightKnee,
        RightAnkle, Camera, Count
    };
    std::vector<std::string> names{"God", "Root", "LowerBack", "Chest", "Chest2", "Neck", "Head", "LeftCollar", "LeftShoulder",
        "LeftElbow", "LeftWrist", "LeftIndexFinger1", "RightCollar", "RightShoulder", "RightElbow", "RightWrist", "RightIndexFinger1",
        "Prop01", "Pelvis", "LeftHip", "LeftKnee", "LeftAnkle", "RightHip", "RightKnee", "RightAnkle", "Camera"};
    std::vector<int> parents{-1, God, Root, LowerBack, Chest, Chest2, Neck, Chest2, LeftCollar, LeftShoulder, LeftElbow, LeftWrist,
        Chest2, RightCollar, RightShoulder, RightElbow, RightWrist, RightWrist, Root, Pelvis, LeftHip, LeftKnee, Pelvis, RightHip,
        RightKnee, God};
    // The standing pose's places (component units, +X forward, +Y right, +Z up, the floor at 0).
    std::vector<Vec3> at{{0, 0, 88}, {0.6, 0.7, 100.9}, {-0.8, 0.7, 104}, {-1.4, 0.6, 116}, {-2.1, 0.4, 140}, {-0.6, 0.2, 153},
        {1.6, 0.1, 165.8}, {-2.7, -2.8, 148.3}, {-2.7, -18.7, 145}, {-2.7, -21, 116}, {-2.7, -22, 90}, {2, -22, 84},
        {-2.7, 3.3, 148.4}, {-2.7, 18.7, 145}, {-2.7, 21, 116}, {-2.7, 22, 90}, {2, 22, 84}, {3, 22, 87}, {0.6, 0.7, 100.9},
        {2.7, -10.5, 99.3}, {-0.2, -9.9, 55.2}, {-7, -9.3, 11.1}, {4, 11.6, 99.4}, {0.4, 10.8, 55.2}, {-7.3, 9.9, 11.05},
        {10, 0, 160}};
    std::vector<Transform> Stand() const {
        std::vector<Transform> pose(Count);
        for (int i = 0; i < Count; ++i) {
            pose[static_cast<std::size_t>(i)].translation = at[static_cast<std::size_t>(i)];
        }
        return pose;
    }
    bp::Skeleton Skeleton() const {
        bp::Skeleton s;
        s.names = names;
        s.parents = parents;
        s.body = Root;
        s.arms = {ArmChain{LeftShoulder, LeftElbow, LeftWrist}, ArmChain{RightShoulder, RightElbow, RightWrist}};
        s.legs = {ArmChain{LeftHip, LeftKnee, LeftAnkle}, ArmChain{RightHip, RightKnee, RightAnkle}};
        s.keep = {God, Camera};
        return s;
    }
};

// A pose with bone `bone` (and its subtree) turned about its own joint and moved by `move` (component space).
void Turn(std::vector<Transform>& pose, std::vector<int> const& parents, int bone, Quat q, Vec3 move = {}) {
    Vec3 const pivot = pose[static_cast<std::size_t>(bone)].translation;
    for (std::size_t i = static_cast<std::size_t>(bone); i < pose.size(); ++i) {
        bool below = static_cast<int>(i) == bone;
        for (int b = parents[i]; !below && b >= 0; b = parents[static_cast<std::size_t>(b)]) {
            below = b == bone;
        }
        if (!below) continue;
        pose[i].translation = pivot + Rotate(q, pose[i].translation - pivot) + move;
        pose[i].rotation = Normalize(q * pose[i].rotation);
    }
}

// The run's frame at phase `t` (0..1): Root bobs up and down, the chest leans and bobs on the spine, the legs swing.
std::vector<Transform> RunFrame(Rig const& rig, double t) {
    std::vector<Transform> pose = rig.Stand();
    double const s = std::sin(2.0 * std::numbers::pi * t);
    Turn(pose, rig.parents, Rig::Root, AxisAngle({1, 0, 0}, 3.0 * s), {0, 0, 9.0 * std::abs(s)});
    Turn(pose, rig.parents, Rig::LowerBack, AxisAngle({0, 1, 0}, 12.0 + 6.0 * s));
    Turn(pose, rig.parents, Rig::Chest2, AxisAngle({0, 0, 1}, 8.0 * s));
    Turn(pose, rig.parents, Rig::Neck, AxisAngle({0, 1, 0}, 10.0 * s));
    Turn(pose, rig.parents, Rig::LeftHip, AxisAngle({0, 1, 0}, 30.0 * s));
    Turn(pose, rig.parents, Rig::RightHip, AxisAngle({0, 1, 0}, -30.0 * s));
    return pose;
}

// The chest's place in the head bone's frame.
Vec3 ChestInHead(std::vector<Transform> const& pose) {
    return Apply(Inverse(pose[Rig::Head]), pose[Rig::Chest2].translation);
}

void TestClassify() {
    Rig const rig;
    std::vector<bp::Group> const g = bp::Classify(rig.Skeleton());
    CHECK(g.size() == Rig::Count);
    if (g.size() != Rig::Count) return;
    CHECK(g[Rig::God] == bp::Group::None);
    CHECK(g[Rig::Camera] == bp::Group::None);
    CHECK(g[Rig::Root] == bp::Group::Root);
    CHECK(g[Rig::Pelvis] == bp::Group::Hips);
    CHECK(g[Rig::LeftHip] == bp::Group::Legs && g[Rig::RightAnkle] == bp::Group::Legs);
    CHECK(g[Rig::LowerBack] == bp::Group::Upper && g[Rig::Head] == bp::Group::Upper && g[Rig::LeftCollar] == bp::Group::Upper);
    CHECK(g[Rig::LeftShoulder] == bp::Group::Arms && g[Rig::RightWrist] == bp::Group::Arms);
    CHECK(g[Rig::RightIndex] == bp::Group::Grip && g[Rig::Prop01] == bp::Group::Grip && g[Rig::LeftIndex] == bp::Group::Grip);
    CHECK(bp::IsGunBone("LHIK") && bp::IsGunBone("Prop02") && !bp::IsGunBone("Pelvis"));
    // An invalid body: nothing.
    bp::Skeleton bad = rig.Skeleton();
    bad.body = 99;
    CHECK(bp::Classify(bad).empty());
}

void TestRunUnderTheBase() {
    Rig const rig;
    std::vector<bp::Group> const groups = bp::Classify(rig.Skeleton());
    bp::Base const base = bp::Capture(rig.Stand(), rig.parents);
    CHECK(!base.Empty());
    // The torso solve as first person on foot leans the head to a still pivot (an absolute goal 1.5 units forward).
    TorsoChain chain;
    chain.spine = {Rig::LowerBack, Rig::Chest, Rig::Chest2};
    chain.collars = {Rig::LeftCollar, Rig::RightCollar};
    ArmChain const left{Rig::LeftShoulder, Rig::LeftElbow, Rig::LeftWrist};
    ArmChain const right{Rig::RightShoulder, Rig::RightElbow, Rig::RightWrist};
    BodyFrame const body;
    TorsoGoal goal;
    goal.head = {1.5, 0.1, 165.8};
    goal.reference = {Rig::Head, -1};
    goal.forward = {1, 0, 0};
    double withBase = 0.0;
    double without = 0.0;
    Vec3 firstWith;
    Vec3 firstWithout;
    for (int k = 0; k <= 20; ++k) {
        double const t = k / 20.0;
        std::vector<Transform> const run = RunFrame(rig, t);
        std::vector<Transform> a = run;
        bp::Weights w;
        w.legs = 0.0;  // moving: the legs the animation's (MovingLegs::Animation)
        bp::Result const r = bp::Apply(a, rig.parents, groups, base, w);
        CHECK(r.ok && r.bones > 0);
        // Camera, God and Root bit for bit; the legs with the input.
        CHECK(Same(a[Rig::God], run[Rig::God]) && Same(a[Rig::Camera], run[Rig::Camera]) && Same(a[Rig::Root], run[Rig::Root]));
        CHECK(Same(a[Rig::Pelvis], run[Rig::Pelvis]) && Same(a[Rig::LeftKnee], run[Rig::LeftKnee]) &&
            Same(a[Rig::RightAnkle], run[Rig::RightAnkle]));
        std::vector<Transform> b = run;
        TorsoResult const ra = PoseTorso(a, rig.parents, chain, left, right, body, goal);
        TorsoResult const rb = PoseTorso(b, rig.parents, chain, left, right, body, goal);
        CHECK(ra.ok && rb.ok);
        Vec3 const ca = ChestInHead(a);
        Vec3 const cb = ChestInHead(b);
        if (k == 0) {
            firstWith = ca;
            firstWithout = cb;
        }
        withBase = std::max(withBase, Length(ca - firstWith));
        without = std::max(without, Length(cb - firstWithout));
    }
    char* report = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&report, &length, "MEVR_BASE_POSE_REPORT") == 0 && report != nullptr) {
        std::printf("base pose: the run's chest against the head moves %.2f units with the base, %.2f without\n", withBase, without);
    }
    std::free(report);
    CHECK(withBase < 0.5);  // under 0.5 cm at 100 units per metre
    CHECK(without > 1.5);   // the broken run: the neck's nod shows
}

void TestFloorAndLegs() {
    Rig const rig;
    std::vector<bp::Group> const groups = bp::Classify(rig.Skeleton());
    bp::Base const base = bp::Capture(rig.Stand(), rig.parents);
    // The game's crouch: Root down 40 units, the knees bent (the animated feet stay on the floor).
    std::vector<Transform> crouch = rig.Stand();
    Turn(crouch, rig.parents, Rig::Root, {0, 0, 0, 1}, {0, 0, -40});
    for (int s : {0, 1}) {
        int const hip = s == 0 ? Rig::LeftHip : Rig::RightHip;
        int const ankle = s == 0 ? Rig::LeftAnkle : Rig::RightAnkle;
        crouch[static_cast<std::size_t>(ankle)].translation.z = 11.0;
        (void)hip;
    }
    double animFloor = 1e9;
    for (std::size_t i = 0; i < crouch.size(); ++i) {
        if (groups[i] != bp::Group::None) animFloor = std::min(animFloor, crouch[i].translation.z);
    }
    std::vector<Transform> a = crouch;
    bp::Result const r = bp::Apply(a, rig.parents, groups, base, {});
    CHECK(r.ok);
    double newFloor = 1e9;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (groups[i] != bp::Group::None) newFloor = std::min(newFloor, a[i].translation.z);
    }
    CHECK(std::abs(newFloor - animFloor) < 1e-6);
    CHECK(r.floorShift > 30.0);  // the base's straight legs lifted the body back onto its feet
    CHECK(Same(a[Rig::Camera], crouch[Rig::Camera]) && Same(a[Rig::God], crouch[Rig::God]));
    // Weights 0: nothing moves.
    std::vector<Transform> z = crouch;
    bp::Result const r0 = bp::Apply(z, rig.parents, groups, base, {0.0, 0.0, 0.0});
    CHECK(r0.ok && r0.bones == 0 && r0.firstBone < 0);
    for (std::size_t i = 0; i < z.size(); ++i) {
        CHECK(Same(z[i], crouch[i]));
    }
    // The grip's weight 0 with the upper 1: the fingers and the gun's bone keep their animated place in the hand.
    std::vector<Transform> reload = rig.Stand();
    Turn(reload, rig.parents, Rig::Prop01, AxisAngle({0, 1, 0}, 40.0), {0, 0, 5});
    Turn(reload, rig.parents, Rig::Chest, AxisAngle({0, 1, 0}, 15.0));
    std::vector<Transform> g = reload;
    bp::Apply(g, rig.parents, groups, base, {1.0, 1.0, 0.0});
    Transform const want = Relative(reload[Rig::Prop01], reload[Rig::RightWrist]);
    Transform const got = Relative(g[Rig::Prop01], g[Rig::RightWrist]);
    CHECK(Length(want.translation - got.translation) < 1e-6 && AngleBetween(want.rotation, got.rotation) < 1e-6);
    // Mismatched sizes: refused.
    std::vector<Transform> small(3);
    CHECK(!bp::Apply(small, rig.parents, groups, base, {}).ok);
}

void TestWeightsAndText() {
    using bp::MovingLegs;
    CHECK(bp::LegsWeight(0.0, MovingLegs::Animation) == 1.0);
    CHECK(bp::LegsWeight(15.0, MovingLegs::Animation) == 1.0);
    CHECK(std::abs(bp::LegsWeight(37.5, MovingLegs::Animation) - 0.5) < 1e-9);
    CHECK(bp::LegsWeight(60.0, MovingLegs::Animation) == 0.0);
    CHECK(bp::LegsWeight(400.0, MovingLegs::Animation) == 0.0);
    CHECK(bp::LegsWeight(400.0, MovingLegs::Base) == 1.0);
    CHECK(bp::LegsWeight(400.0, MovingLegs::Steps) == 1.0);
    CHECK(std::string(bp::MovingLegsName(MovingLegs::Steps)) == "steps");
    CHECK(bp::StepWeight(0.0, 1.0, 0.1) == 0.4 || std::abs(bp::StepWeight(0.0, 1.0, 0.1) - 0.4) < 1e-9);
    CHECK(bp::StepWeight(std::nan(""), 0.3, 0.1) == 0.3);
    Rig const rig;
    std::vector<Transform> pose = RunFrame(rig, 0.3);
    bp::Base const base = bp::Capture(pose, rig.parents);
    std::string const text = bp::Format(base, rig.names);
    auto const back = bp::Parse(text, rig.names, rig.parents);
    CHECK(back.has_value());
    if (back) {
        for (std::size_t i = 0; i < pose.size(); ++i) {
            CHECK(back->valid[i] == base.valid[i]);
            if (base.valid[i]) {
                CHECK(Length(back->relative[i].translation - base.relative[i].translation) < 1e-9);
                CHECK(AngleBetween(back->relative[i].rotation, base.relative[i].rotation) < 1e-6);
            }
        }
    }
    // Too few bones known: refused.
    CHECK(!bp::Parse("Root 0 0 0 0 0 0 1 1\n", rig.names, rig.parents).has_value());
    // Another skeleton's names: refused.
    std::vector<std::string> other(rig.names.size(), "Nobody");
    CHECK(!bp::Parse(text, other, rig.parents).has_value());
}

// A seat's frame (research/76 sections 11 and 12): the standing base everywhere, the seat's capture only for the root's place; with
// rootPlace 1 the body stays where it sat whatever the animation's root does (a get-up underneath it).
void TestSeatedFrame() {
    Rig const rig;
    std::vector<bp::Group> const groups = bp::Classify(rig.Skeleton());
    bp::Base const standing = bp::Capture(rig.Stand(), rig.parents);
    // The game's sit: Root down 45 units and back 20, the hips bent 90 degrees, the knees back down, the chest slumped.
    std::vector<Transform> sit = rig.Stand();
    Turn(sit, rig.parents, Rig::Root, {0, 0, 0, 1}, {-20, 0, -45});
    Turn(sit, rig.parents, Rig::LeftHip, AxisAngle({0, 1, 0}, -90.0));
    Turn(sit, rig.parents, Rig::RightHip, AxisAngle({0, 1, 0}, -90.0));
    Turn(sit, rig.parents, Rig::LeftKnee, AxisAngle({0, 1, 0}, 90.0));
    Turn(sit, rig.parents, Rig::RightKnee, AxisAngle({0, 1, 0}, 90.0));
    Turn(sit, rig.parents, Rig::LowerBack, AxisAngle({0, 1, 0}, 25.0));
    bp::Base const seat = bp::Capture(sit, rig.parents);
    bp::Base const seated = bp::Seated(standing, seat, groups);
    CHECK(!seated.Empty());
    if (seated.Empty()) return;
    // Only the root's place is the seat's (research/76 section 12): its turn, the hips and the legs stay the standing base's.
    {
        Transform const root = seated.relative[static_cast<std::size_t>(Rig::Root)];
        Transform const want = seat.relative[static_cast<std::size_t>(Rig::Root)];
        Transform const turn = standing.relative[static_cast<std::size_t>(Rig::Root)];
        CHECK(root.translation.x == want.translation.x && root.translation.y == want.translation.y && root.translation.z == want.translation.z);
        CHECK(root.rotation.x == turn.rotation.x && root.rotation.y == turn.rotation.y && root.rotation.z == turn.rotation.z &&
            root.rotation.w == turn.rotation.w && root.scale == turn.scale);
    }
    for (int b : {Rig::Pelvis, Rig::LeftHip, Rig::LeftKnee, Rig::RightAnkle, Rig::LowerBack, Rig::Chest2, Rig::Head, Rig::LeftShoulder,
             Rig::RightIndex}) {
        CHECK(Same(seated.relative[static_cast<std::size_t>(b)], standing.relative[static_cast<std::size_t>(b)]));
    }
    CHECK(bp::Seated(standing, bp::Base{}, groups).Empty());
    // Under it the animation gets up (Root back up 45 units): with rootPlace 1 and the feet not put on the floor (leg IK sits the
    // legs), the hips stay in the seat, the chest upright (the standing base's) over them.
    std::vector<Transform> up = rig.Stand();
    Turn(up, rig.parents, Rig::Root, {0, 0, 0, 1}, {-5, 0, -5});
    bp::Weights w;
    w.rootPlace = 1.0;
    w.feetOnFloor = false;
    std::vector<Transform> a = up;
    bp::Result const r = bp::Apply(a, rig.parents, groups, seated, w);
    CHECK(r.ok && r.floorShift == 0.0);
    CHECK(Length(a[Rig::Pelvis].translation - sit[Rig::Pelvis].translation) < 1.0);  // where it sat
    // The standing base's legs hang straight under the seat until leg IK sits them (engine/bone_pose Leg::seated).
    CHECK(a[Rig::LeftAnkle].translation.z < sit[Rig::LeftAnkle].translation.z - 30.0);
    Vec3 const back = a[Rig::Chest2].translation - a[Rig::LowerBack].translation;
    CHECK(back.z > 0.0 && std::abs(back.x) < 2.0);  // upright: the standing base's spine, not the slump
    CHECK(Same(a[Rig::Camera], up[Rig::Camera]) && Same(a[Rig::God], up[Rig::God]));
}

} // namespace

int RunBasePoseTests() {
    gFailures = 0;
    TestClassify();
    TestRunUnderTheBase();
    TestFloorAndLegs();
    TestWeightsAndText();
    TestSeatedFrame();
    return gFailures;
}

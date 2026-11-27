// SPDX-License-Identifier: MIT
// One seated body for the Mako and every seat (core/ik/SeatedBody; research/76 section 12; the owner, 2026-11-21: "We would want
// to leverage how we're sitting in the Mako"). The Mako's hips slide exactly as before (SlideBack against PlaceDriver's own
// formula). A game's seat on a skeleton laid out as LE1's Shepard (tests/BasePoseTests.cpp's rig): the standing base with only
// the body's root at the seat's place and height (base_pose::Seated), the torso's seated rule (TorsoGoal::seated) and the seated
// legs (SeatedLeg through PoseArm), for seat heights from 0.3 to 0.6 m, a seated player leaning every way and a standing one:
// the hips on the seat under the head, the head bone within a few cm of the head's pivot (so within ~0.13 m of the eyes), the
// feet on the floor or the knees folded where it is close.

#include "core/ik/ArmPose.hpp"
#include "core/ik/BasePose.hpp"
#include "core/ik/BodyFollow.hpp"
#include "core/ik/Rigid.hpp"
#include "core/ik/SeatedBody.hpp"
#include "core/ik/TorsoPose.hpp"
#include "plugin/FirewalkerDriver.hpp"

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
        std::printf("FAIL tests/SeatedBodyTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace mevr::ik;
namespace bp = mevr::ik::base_pose;
namespace sb = mevr::ik::seated_body;

constexpr double kUpm = 100.0;  // units per metre

bool Report() {
    char* report = nullptr;
    std::size_t length = 0;
    bool const on = _dupenv_s(&report, &length, "MEVR_SEATED_BODY_REPORT") == 0 && report != nullptr;
    std::free(report);
    return on;
}

// LE1's Shepard as tests/BasePoseTests.cpp lays him out (God > Root > LowerBack > Chest > Chest2 > Neck > Head; Root > Pelvis >
// hips; God > Camera), standing on the floor at 0, +X forward, +Z up.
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

Quat AxisAngle(Vec3 axis, double degrees) {
    Vec3 const a = Normalize(axis, {0, 0, 1});
    double const half = degrees * std::numbers::pi / 360.0;
    return {a.x * std::sin(half), a.y * std::sin(half), a.z * std::sin(half), std::cos(half)};
}

// `bone` and its subtree turned about its joint and moved.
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

// PlaceDriver's own slide before it moved into the core (game/CockpitProbe, 2026-11-03 to 2026-11-21).
double OldSlide(double hipTargetX, double localX, double headX, double upm) {
    double const byHead = -0.10 * upm - headX + localX;
    return std::clamp(byHead, hipTargetX - 0.25 * upm, hipTargetX);
}

void TestMakoSlideUnchanged() {
    int checked = 0;
    for (double upm : {50.0, 100.0, 118.5}) {
        for (double hip = -40.0; hip <= 10.0; hip += 3.7) {
            for (double head = -15.0; head <= 25.0; head += 2.9) {
                for (double target = -35.0; target <= 5.0; target += 6.1) {
                    double const old = OldSlide(target, hip, head, upm);
                    double const now = sb::SlideBack(target, hip, head, sb::kHeadBoneBehindEyeM * upm, sb::kSlideBackM * upm);
                    CHECK(old == now);  // bit for bit: the Mako shows what it showed
                    ++checked;
                }
            }
        }
    }
    CHECK(checked > 1000);
}

void TestPlaceHips() {
    double const reach = 60.0;
    sb::HipsInput in;
    in.bottom = {0, 0, 58};
    in.reference = {0, 0, 58 + reach};
    in.tolerance = sb::kReachToleranceM * kUpm;
    in.maxRise = 0.0;
    // The head right over the seat: the hips stay.
    in.goal = {0, 0, 58 + reach};
    sb::HipsResult r = sb::PlaceHips(in);
    CHECK(r.ok && Length(r.move) < 1e-9 && std::abs(r.reach - reach) < 1e-9);
    // Leaning 30 degrees forward or to the side, the head on the spine's arc: the hips stay, the spine leans.
    for (Vec3 dir : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{-0.6, 0.8, 0}}) {
        double const a = 30.0 * std::numbers::pi / 180.0;
        in.goal = in.bottom + dir * (reach * std::sin(a)) + Vec3{0, 0, reach * std::cos(a)};
        r = sb::PlaceHips(in);
        CHECK(r.ok && Length(r.move) < 1e-9);
    }
    // The head 0.3 m forward at the upright height (the player scooted): the hips come under it, within the tolerance.
    in.goal = {30, 0, 58 + reach};
    r = sb::PlaceHips(in);
    CHECK(r.ok && r.move.x > 15.0 && std::abs(r.move.z) < 1e-9 && std::abs(r.gap) <= in.tolerance + 1e-6);
    // Ducked 15 cm straight down: the hips go back (behind the facing), so the spine leans forward down to it.
    in.goal = {0, 0, 58 + reach - 15};
    r = sb::PlaceHips(in);
    CHECK(r.ok && r.move.x < -20.0 && std::abs(r.gap) <= in.tolerance + 1e-6);
    // Above the whole spine (the player stood up): up off the seat, as far as allowed.
    in.goal = {0, 0, 58 + reach + 25};
    in.maxRise = 40.0;
    r = sb::PlaceHips(in);
    CHECK(r.ok && std::abs(r.rise - 25.0) < 1e-9 && std::abs(r.gap) < 1e-6);
    in.maxRise = 10.0;
    r = sb::PlaceHips(in);
    CHECK(r.ok && std::abs(r.rise - 10.0) < 1e-9 && std::abs(r.gap - 15.0) < 1e-6);
    // Degenerate: no spine.
    in.reference = in.bottom;
    CHECK(!sb::PlaceHips(in).ok);
}

void TestSeatedLegShapes() {
    double const thigh = 44.2;
    double const shin = 44.6;
    double const ankleUp = 9.0;  // the floor at 0, the ankle bone 9 units over it
    for (double seatM : {0.30, 0.35, 0.40, 0.45, 0.50, 0.55, 0.60}) {
        sb::LegInput in;
        in.hip = {0, -10, seatM * kUpm};
        in.thigh = thigh;
        in.shin = shin;
        in.ankleUp = ankleUp;
        sb::LegGoal const g = sb::SeatedLeg(in);
        CHECK(g.ok && g.shape != sb::LegShape::Hanging);
        CHECK(std::abs(g.ankle.z - ankleUp) < 1e-6);                   // the foot on the floor
        CHECK(std::abs(Length(g.knee - in.hip) - thigh) < 1e-6);       // a knee the leg can make
        CHECK(std::abs(Length(g.ankle - g.knee) - shin) < 1e-6);
        CHECK(g.knee.x > 10.0 && g.ankle.x > 0.0);                     // ahead of the hips
        CHECK(std::abs(g.knee.y - in.hip.y) < 1e-9 && std::abs(g.ankle.y - in.hip.y) < 1e-9);
        CHECK(g.shape == (seatM * kUpm - ankleUp >= shin ? sb::LegShape::Chair : sb::LegShape::Folded));
        if (Report()) {
            std::printf("seated body: seat %.2f m: %s leg, knee (%.1f %.1f) ankle (%.1f %.1f)\n", seatM, sb::LegShapeName(g.shape),
                g.knee.x, g.knee.z, g.ankle.x, g.ankle.z);
        }
    }
    // The floor close (sitting on it, the hips 12 cm up): folded, the knee up over the hips, the foot on the floor.
    sb::LegInput low;
    low.hip = {0, 0, 12};
    low.thigh = thigh;
    low.shin = shin;
    low.ankleUp = ankleUp;
    sb::LegGoal const f = sb::SeatedLeg(low);
    CHECK(f.ok && f.shape == sb::LegShape::Folded && f.knee.z > low.hip.z + 20.0 && std::abs(f.ankle.z - ankleUp) < 1e-6);
    // A bar stool, the floor out of reach: hanging, nearly straight, a little ahead.
    sb::LegInput high = low;
    high.hip = {0, 0, 110};
    sb::LegGoal const h = sb::SeatedLeg(high);
    CHECK(h.ok && h.shape == sb::LegShape::Hanging && h.ankle.z > ankleUp && h.ankle.x > 0.0 && Length(h.ankle - high.hip) < thigh + shin);
    // Turned: along the facing given.
    sb::LegInput turned = low;
    turned.hip = {0, 0, 50};
    turned.forward = {0, 1, 0};
    sb::LegGoal const t = sb::SeatedLeg(turned);
    CHECK(t.ok && t.knee.y > 10.0 && std::abs(t.knee.x) < 1e-9);
    sb::LegInput bad = low;
    bad.thigh = 0.0;
    CHECK(!sb::SeatedLeg(bad).ok);
}

// The whole seated body on the rig: the seat's frame from a game's sit (only its root's place), the torso's seated rule, the legs.
struct SeatRun {
    double headToGoal = 0.0;  // the head bone from the head's pivot (units)
    double headToEyes = 0.0;  // the head bone from the eyes the pivot stands for (units)
    double hipsFromSeat = 0.0;  // the hips' flat distance from where the game seated him (units)
    double hipsRise = 0.0;      // the hips above the seat (units)
    double ankleZ[2] = {};
    double reachBefore = 0.0;  // the spine's reach (the bottom joint to the head bone) before and after the solve
    double reachAfter = 0.0;
    double goalFromBottom = 0.0;
    bool ok = false;
};

SeatRun RunSeat(double seatM, Vec3 eyes, double facingDeg) {
    Rig const rig;
    std::vector<bp::Group> const groups = bp::Classify(rig.Skeleton());
    bp::Base const standing = bp::Capture(rig.Stand(), rig.parents);
    // The game's sit: the root down to the seat and back, turned half round (an authored sit turns the pawn onto the couch), the
    // hips and knees bent, the chest slumped: none of it may show but the root's place.
    std::vector<Transform> sit = rig.Stand();
    double const down = rig.at[Rig::Root].z - (seatM * kUpm + 2.0);
    Turn(sit, rig.parents, Rig::Root, AxisAngle({0, 0, 1}, 180.0), {-12, 3, -down});
    Turn(sit, rig.parents, Rig::LeftHip, AxisAngle({0, 1, 0}, -90.0));
    Turn(sit, rig.parents, Rig::RightHip, AxisAngle({0, 1, 0}, -90.0));
    Turn(sit, rig.parents, Rig::LowerBack, AxisAngle({0, 1, 0}, 25.0));
    bp::Base const seat = bp::Capture(sit, rig.parents);
    bp::Base const seated = bp::Seated(standing, seat, groups);
    SeatRun out;
    if (seated.Empty()) return out;
    // Underneath, the animation (the sit going on; its feet on the floor).
    std::vector<Transform> pose = sit;
    bp::Weights w;
    w.rootPlace = 1.0;
    w.feetOnFloor = false;
    bp::Result const applied = bp::Apply(pose, rig.parents, groups, seated, w);
    if (!applied.ok) return out;
    Vec3 const seatHips = (pose[Rig::LeftHip].translation + pose[Rig::RightHip].translation) * 0.5;
    // The torso: the head bone to the head's pivot (ik::HeadPivot of eyes looking ahead along the facing).
    double const yaw = facingDeg * std::numbers::pi / 180.0;
    Vec3 const facing{std::cos(yaw), std::sin(yaw), 0.0};
    NeckModel const neck;
    Vec3 const pivot = eyes - facing * (neck.back * kUpm) - Vec3{0, 0, neck.down * kUpm};
    TorsoChain chain;
    chain.spine = {Rig::LowerBack, Rig::Chest, Rig::Chest2};
    chain.collars = {Rig::LeftCollar, Rig::RightCollar};
    ArmChain const left{Rig::LeftShoulder, Rig::LeftElbow, Rig::LeftWrist};
    ArmChain const right{Rig::RightShoulder, Rig::RightElbow, Rig::RightWrist};
    BodyFrame body;
    TorsoGoal goal;
    goal.head = pivot;
    goal.reference = {Rig::Head, -1};
    goal.forward = facing;
    goal.body = Rig::Root;
    goal.bodyTurns = true;
    goal.maxTwistDegrees = 30.0;
    goal.seated = true;
    goal.seatTolerance = sb::kReachToleranceM * kUpm;
    goal.maxBendDegrees = kHeadDriveBendDegrees;
    // The rise the legs allow (engine/bone_pose's rule): straightening to 0.95 of their length with the feet on the floor at 0.
    double const legLength = Length(pose[Rig::LeftKnee].translation - pose[Rig::LeftHip].translation) +
                             Length(pose[Rig::LeftAnkle].translation - pose[Rig::LeftKnee].translation);
    goal.seatMaxRise = std::max(0.0, legLength * 0.95 - (seatHips.z - 9.0));
    out.reachBefore = Length(pose[Rig::Head].translation - pose[Rig::LowerBack].translation);
    TorsoResult const torso = PoseTorso(pose, rig.parents, chain, left, right, body, goal);
    out.reachAfter = Length(pose[Rig::Head].translation - pose[Rig::LowerBack].translation);
    out.goalFromBottom = Length(pivot - pose[Rig::LowerBack].translation);
    if (!torso.ok) return out;
    // The legs: from the hips on the seat to the floor along the hips' facing.
    for (int side : {0, 1}) {
        ArmChain const leg = side == 0 ? ArmChain{Rig::LeftHip, Rig::LeftKnee, Rig::LeftAnkle} : ArmChain{Rig::RightHip, Rig::RightKnee, Rig::RightAnkle};
        sb::LegInput in;
        in.hip = pose[static_cast<std::size_t>(leg.upper)].translation;
        in.thigh = Length(pose[static_cast<std::size_t>(leg.fore)].translation - in.hip);
        in.shin = Length(pose[static_cast<std::size_t>(leg.hand)].translation - pose[static_cast<std::size_t>(leg.fore)].translation);
        in.ankleUp = 9.0;
        in.forward = torso.hipsFacing;
        sb::LegGoal const g = sb::SeatedLeg(in);
        if (!g.ok) return out;
        ArmGoal a;
        a.wrist = g.ankle;
        a.hasPole = true;
        a.pole = g.knee - in.hip;
        ArmResult const posed = PoseArm(pose, rig.parents, leg, side, body, a);
        if (!posed.ok) return out;
        out.ankleZ[side] = pose[static_cast<std::size_t>(leg.hand)].translation.z;
    }
    Vec3 const head = pose[Rig::Head].translation;
    Vec3 const hips = (pose[Rig::LeftHip].translation + pose[Rig::RightHip].translation) * 0.5;
    out.headToGoal = Length(head - pivot);
    out.headToEyes = Length(head - eyes);
    Vec3 const flat = hips - seatHips;
    out.hipsFromSeat = std::hypot(flat.x, flat.y);
    out.hipsRise = hips.z - seatHips.z;
    out.ok = true;
    if (Report()) {
        std::printf("seated body: seat %.2f m, eyes (%.0f %.0f %.0f), facing %.0f: head bone %.1f from the pivot, %.1f from the eyes; "
                    "hips %.1f along the seat, %.1f up; ankles %.1f %.1f; reach %.1f -> %.1f, goal %.1f\n",
            seatM, eyes.x, eyes.y, eyes.z, facingDeg, out.headToGoal, out.headToEyes, out.hipsFromSeat, out.hipsRise, out.ankleZ[0],
            out.ankleZ[1], out.reachBefore, out.reachAfter, out.goalFromBottom);
    }
    return out;
}

void TestSeatedOnTheRig() {
    for (double seatM : {0.30, 0.40, 0.45, 0.50, 0.60}) {
        // Where his eyes sit upright on this seat (the standing pose's eyes over its hips, moved down onto the seat).
        double const hipsZ = seatM * kUpm + 2.0 - 1.6;
        double const upright = hipsZ + (165.8 + 10.0 - 99.35);
        for (double facing : {0.0, 90.0, -150.0}) {
            double const yaw = facing * std::numbers::pi / 180.0;
            Vec3 const fwd{std::cos(yaw), std::sin(yaw), 0.0};
            Vec3 const side{-fwd.y, fwd.x, 0.0};
            Vec3 const seatAt{-12.0 + 0.6, 3.0 + 0.7, 0.0};  // the seat's place (the sit's root, flat)
            // A seated player: upright, leaning forward 25 cm and down, to the side, back; ducking; and a standing one.
            // (How far the hips may go along the seat: a lean on the spine's arc none; a head lower than the upright spine reaches
            // takes them back so the spine leans down to it.)
            struct Case {
                Vec3 eyes;
                bool standing;
                double maxFlatM;
            };
            Case const cases[] = {
                {seatAt + fwd * 9.0 + Vec3{0, 0, upright}, false, 0.05},
                {seatAt + fwd * 30.0 + Vec3{0, 0, upright - 8.0}, false, 0.10},
                {seatAt + side * 20.0 + fwd * 9.0 + Vec3{0, 0, upright - 4.0}, false, 0.10},
                {seatAt - fwd * 6.0 + Vec3{0, 0, upright - 2.0}, false, 0.10},
                {seatAt + fwd * 9.0 + Vec3{0, 0, upright - 15.0}, false, 0.45},
                {seatAt + fwd * 8.0 + Vec3{0, 0, 160.0}, true, 1.0},
            };
            for (Case const& c : cases) {
                SeatRun const r = RunSeat(seatM, c.eyes, facing);
                CHECK(r.ok);
                if (!r.ok) continue;
                CHECK(r.headToGoal < 0.015 * kUpm);  // the head bone at the head's pivot (the reach's tolerance)
                CHECK(r.headToEyes < 0.15 * kUpm);   // so a few cm behind and under the eyes, whatever the lean
                CHECK(std::abs(r.ankleZ[0] - 9.0) < 1.0 && std::abs(r.ankleZ[1] - 9.0) < 1.0);  // the feet on the floor
                if (!c.standing) {
                    CHECK(r.hipsRise < 1.0);                // a seated player's hips stay at the seat's height
                    CHECK(r.hipsFromSeat < c.maxFlatM * kUpm);  // and on the seat, moved only as far as the spine needs
                } else {
                    CHECK(r.hipsRise > 10.0);  // standing up: the hips came up off the seat, the legs straightening
                }
            }
        }
    }
}

// The controller pose that acquires a modeled control must put the rendered
// hand on the same grip after recentering, leaning or changing world scale.
void TestFirewalkerGripRegistration() {
    using namespace mevr;
    ME2VR::EngineProbe::HammerheadBasis cabin{{{0,.8f,.6f},{-1,0,0},{0,-.6f,.8f}}};
    cabin.authoredEye[0] = 948;
    cabin.authoredEye[1] = -231;
    cabin.authoredEye[2] = 375;
    vr::host_view::State view;
    view.head.orientation.w = 1;
    view.head.position = {.07f, .13f, -.04f};
    view.offsetRight = 7;
    view.offsetUp = 13;
    view.offsetForward = 4;
    for (float scale : {50.f, 100.f}) {
        view.unitsPerMeter = scale;
        for (float trim : {-24.f, 0.f, 24.f}) {
            cabin.eyeShiftWorldZ = trim;
            auto const grips = host::firewalker_hotas::GripPositions(cabin, view);
            auto const driver = host::firewalker_driver::MakeFrame(cabin, view);
            for (int hand : {0, 1}) {
                auto const w = engine::ToWorld(driver.tracking, hand == 0 ? grips.leverBase : grips.stickBase);
                auto const& rendered = driver.grip[hand];
                CHECK(std::hypot(w.x-rendered[0], w.y-rendered[1], w.z-rendered[2]) < .01);
                auto const& axis = driver.tangent[hand];
                CHECK(std::abs(std::hypot(axis[0], axis[1], axis[2]) - 1.0) < .001);
            }
            CHECK(driver.eye[2] == cabin.authoredEye[2]);
        }
    }
}

void TestFirewalkerRecordedGrabs() {
    using namespace mevr;
    ME2VR::EngineProbe::HammerheadBasis basis{{{1,0,0},{0,1,0},{0,0,1}}};
    vr::host_view::State view;
    view.head.orientation.w = 1;
    view.unitsPerMeter = 100;
    auto const seat = host::firewalker_hotas::GripPositions(basis, view);
    for (bool swapped : {false, true}) {
        host::firewalker_hotas::Grips grips;
        vr::controllers::State hands;
        hands.active = true;
        hands.gunInLeft = swapped;
        auto& throttle = swapped ? hands.right : hands.left;
        auto& stick = swapped ? hands.left : hands.right;
        throttle.grip.orientation.w = stick.grip.orientation.w = 1;
        throttle.gripValid = stick.gripValid = true;
        // Poses from the zero-thumbstick in-game driving replay, before the
        // grip points were refined using the Mako handle centre lines.
        throttle.grip.position = {-.30738f, -.40217f, -.43571f};
        stick.grip.position = {.33873f, -.36205f, -.37845f};
        std::uint64_t time = 0;
        auto const step = [&] { return grips.Sample(hands, &seat, 0, time += 20, {}); };
        step();
        step();
        throttle.squeeze = stick.squeeze = 1;
        auto out = step();
        CHECK(out.leverHeld && out.stickHeld);
        // The recorded hands hold still for a second after squeezing.
        for (int i = 0; i < 50; ++i) step();
        throttle.grip.position.z -= .07f;
        stick.grip.position.x += .09f;
        for (int i = 0; i < 20; ++i) out = step();
        CHECK(out.throttle > .90f && out.steer > .3f);
        throttle.squeeze = stick.squeeze = 0;
        out = step();
        CHECK(!out.leverHeld && !out.stickHeld);
    }
}

}  // namespace

int RunSeatedBodyTests() {
    gFailures = 0;
    TestMakoSlideUnchanged();
    TestPlaceHips();
    TestSeatedLegShapes();
    TestSeatedOnTheRig();
    TestFirewalkerGripRegistration();
    TestFirewalkerRecordedGrabs();
    return gFailures;
}

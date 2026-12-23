// SPDX-License-Identifier: MIT
// A machine's arms on the player's hands (core/ik/MechArms, research/135 section 4) on a small rig laid out as the Atlas's: bones
// that run along their own -Y, a claw on the left hand, a cannon on the right forearm beside the line from elbow to wrist.

#include "core/ik/MechArms.hpp"

#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/MechArmsTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace mevr::ik;
namespace ma = mevr::ik::mech_arms;

bool Close(Vec3 a, Vec3 b, double by) { return Length(a - b) <= by; }
double Degrees(Vec3 a, Vec3 b) { return std::acos(std::fmin(1.0, std::fmax(-1.0, Dot(Normalize(a), Normalize(b))))) * 180.0 / std::numbers::pi; }
Quat About(Vec3 axis, double degrees) {
    double const h = degrees * std::numbers::pi / 360.0;
    Vec3 const a = Normalize(axis);
    return {a.x * std::sin(h), a.y * std::sin(h), a.z * std::sin(h), std::cos(h)};
}

struct Rig {
    std::vector<Transform> pose;
    std::vector<int> parents;
};
// 0 spine; left 1 shoulder, 2 elbow, 3 hand, 4 and 5 its two claws, 6 and 7 their tips; right 8 shoulder, 9 elbow, 10 wrist,
// 11 cannon; 12 a leg.
Rig Atlas() {
    Rig r;
    auto add = [&](int parent, Vec3 at, Vec3 along) {
        r.parents.push_back(parent);
        r.pose.push_back({FromTo({0, -1, 0}, Normalize(along)), at, 1.0});
    };
    add(-1, {7, 0, 232}, {0, 0, 1});
    add(0, {-5, -100.7, 272.4}, {-32, 0, -58.5});
    add(1, {-37, -101.5, 213.9}, {51, -9.5, -62.4});
    add(2, {13.9, -111, 151.5}, {21, 0, -11});
    add(3, {20, -107.3, 148.3}, {15, 14, -8});
    add(3, {20, -115.1, 148.3}, {15, -14, -8});
    add(4, {34.9, -93.2, 140.4}, {15, 0, -8});
    add(5, {34.8, -129.3, 140.3}, {15, 0, -8});
    add(0, {-5, 100.7, 272.4}, {-32, 0, -58.5});
    add(8, {-36.8, 100.7, 213.8}, {109, 0, -50});
    add(9, {72.3, 100.7, 163.8}, {109, 0, -50});
    add(9, {22.3, 97.5, 170.4}, {109, 4, -47});
    add(0, {1.3, 55.8, 172.2}, {0, 0, -1});
    return r;
}
ma::Bones Claw() {
    ma::Bones b;
    b.chain.upper = 1; b.chain.fore = 2; b.chain.hand = 3;
    b.tool = 3;
    b.side = 0;
    return b;
}
ma::Bones Cannon() {
    ma::Bones b;
    b.chain.upper = 8; b.chain.fore = 9; b.chain.hand = 10;
    b.tool = 11;
    b.muzzle = {2, -74, -13.8};
    b.side = 1;
    b.cannon = true;
    return b;
}

void Measured() {
    Rig const r = Atlas();
    auto const claw = ma::Measure(r.pose, Claw());
    auto const cannon = ma::Measure(r.pose, Cannon());
    CHECK(claw && cannon);
    CHECK(std::abs(claw->Reach() - 148.0) < 2.0);
    CHECK(std::abs(cannon->Reach() - 187.0) < 2.0);
    ma::Bones bad = Claw();
    bad.tool = 99;
    CHECK(!ma::Measure(r.pose, bad));
    bad = Claw();
    bad.chain.hand = bad.chain.fore;  // no forearm
    CHECK(!ma::Measure(r.pose, bad));
}

void HandMapping() {
    Vec3 const seat{45, 7, 316};
    // Out in front the machine's hand lies in the direction of the player's, `scale` times as far.
    Vec3 const right = ma::HandSeen(seat, seat + Vec3{50, 22, -22}, 2.2, 1);
    CHECK(Close(right, seat + Vec3{110, 48.4, -48.4}, 1e-6));
    Vec3 const left = ma::HandSeen(seat, seat + Vec3{50, -22, -22}, 2.2, 0);
    CHECK(Close(left, seat + Vec3{110, -48.4, -48.4}, 1e-6));
    // It crosses the middle there, as the player's does.
    CHECK(ma::HandSeen(seat, seat + Vec3{50, 10, 0}, 2.2, 0).y > seat.y);
    // Hanging beside the seat it stays outside of the cockpit, further out untouched, and nothing jumps on the way ahead.
    CHECK(Close(ma::HandSeen(seat, seat + Vec3{2, 24, -62}, 2.2, 1), seat + Vec3{4.4, 90, -136.4}, 1e-6));
    CHECK(Close(ma::HandSeen(seat, seat + Vec3{2, -60, -62}, 2.2, 0), seat + Vec3{4.4, -132, -136.4}, 1e-6));
    double last = ma::HandSeen(seat, seat + Vec3{0, 0, 0}, 2.2, 1).y;
    for (double x = 0.5; x <= 60.0; x += 0.5) {
        double const y = ma::HandSeen(seat, seat + Vec3{x, 0, 0}, 2.2, 1).y;
        CHECK(std::abs(y - last) < 3.0);
        last = y;
    }
    CHECK(std::abs(last - seat.y) < 1e-6);
    // Past the reach the hand stays on it, the same way out.
    Vec3 const shoulder{28, 100, 272};
    Vec3 const held = ma::WithinReach(shoulder, shoulder + Vec3{400, 0, 0}, 187.0);
    CHECK(held.x - shoulder.x < 187.0 && held.x - shoulder.x > 180.0 && std::abs(held.y - 100.0) < 1e-6);
    CHECK(Close(ma::WithinReach(shoulder, shoulder + Vec3{50, 0, 0}, 187.0), shoulder + Vec3{50, 0, 0}, 1e-6));
}

void SeatStays() {
    ma::Seat seat;
    CHECK(Close(seat.Step({1, 2, 3}), {1, 2, 3}, 1e-9));
    CHECK(Close(seat.Step({1.2, 2, 3}), {1, 2, 3}, 1e-9));     // a lean
    CHECK(Close(seat.Step({1.35, 2, 3}), {1.1, 2, 3}, 1e-9));  // further: taken along
    CHECK(Close(seat.Step({3, 2, 3}), {3, 2, 3}, 1e-9));       // a recenter
}

void CannonAims() {
    Rig const rest = Atlas();
    auto const arm = *ma::Measure(rest.pose, Cannon());
    Vec3 const shoulder = rest.pose[8].translation;
    for (double yaw : {-60.0, -20.0, 0.0, 35.0, 70.0}) {
        for (double pitch : {-40.0, 0.0, 45.0}) {
            Rig r = Atlas();
            Quat const hand = About({0, 0, 1}, yaw) * About({0, 1, 0}, -pitch);
            Vec3 const ahead = Rotate(hand, {1, 0, 0});
            CHECK((ahead.z > 0.0) == (pitch > 0.0) || pitch == 0.0);
            ma::Goal goal;
            goal.hand = shoulder + Vec3{120, 10, -20};
            goal.controller = hand;
            Vec3 const target = Vec3{40, 0, 320} + ahead * 3000.0;  // what the eyes' ray hits, 30 m out
            goal.target = target;
            ma::Posed const p = ma::Pose(r.pose, r.parents, arm, goal);
            CHECK(p.ok);
            // The barrel's line passes the target within 2 cm at 30 m, from the muzzle where the arm holds it.
            Vec3 const line = target - p.muzzle;
            CHECK(Length(line - p.direction * Dot(line, p.direction)) < 2.0);
            // Every bone keeps its length, the elbow stays outside, nothing else moved.
            CHECK(std::abs(Length(r.pose[9].translation - r.pose[8].translation) - arm.upper) < 1e-6);
            CHECK(std::abs(Length(r.pose[10].translation - r.pose[9].translation) - arm.fore) < 1e-6);
            CHECK(r.pose[9].translation.y >= shoulder.y - 1e-6);
            for (int i : {0, 1, 2, 3, 12}) CHECK(Close(r.pose[static_cast<std::size_t>(i)].translation, rest.pose[static_cast<std::size_t>(i)].translation, 1e-9));
            CHECK(Close(r.pose[8].translation, shoulder, 1e-6));
        }
    }
    // The hand level and straight ahead, no target: the barrel straight ahead.
    Rig r = Atlas();
    ma::Goal goal;
    goal.hand = shoulder + Vec3{100, 0, -30};
    ma::Posed const p = ma::Pose(r.pose, r.parents, arm, goal);
    CHECK(p.ok && Degrees(p.direction, {1, 0, 0}) < 0.01);
    // A target at the end of the barrel (a wall in the face) leaves it along the hand.
    goal.target = p.muzzle + Vec3{-20, 5, 0};
    r = Atlas();
    CHECK(Degrees(ma::Pose(r.pose, r.parents, arm, goal).direction, {1, 0, 0}) < 0.01);
    // Rolling the hand rolls the gun about its barrel.
    Rig a = Atlas(), b = Atlas();
    goal.target.reset();
    ma::Pose(a.pose, a.parents, arm, goal);
    goal.controller = About({1, 0, 0}, 40.0);
    ma::Posed const rolled = ma::Pose(b.pose, b.parents, arm, goal);
    CHECK(Degrees(rolled.direction, {1, 0, 0}) < 0.01);
    CHECK(std::abs(AngleBetween(a.pose[11].rotation, b.pose[11].rotation) * 180.0 / std::numbers::pi - 40.0) < 0.1);
    // Posing a posed arm again changes nothing (the drawn copy takes its pose from the machine's own mesh, posed before it).
    Rig again = b;
    ma::Pose(again.pose, again.parents, arm, goal);
    for (std::size_t i = 0; i < again.pose.size(); ++i) CHECK(Close(again.pose[i].translation, b.pose[i].translation, 1e-6));
}

void ClawFollows() {
    Rig const rest = Atlas();
    auto const arm = *ma::Measure(rest.pose, Claw());
    Rig r = Atlas();
    ma::Goal goal;
    goal.hand = rest.pose[1].translation + Vec3{90, 20, 10};
    goal.controller = About({0, 1, 0}, -30.0);  // up
    ma::Posed const p = ma::Pose(r.pose, r.parents, arm, goal);
    CHECK(p.ok);
    CHECK(Close(p.wrist, goal.hand, 0.1));
    CHECK(Degrees(p.direction, Rotate(goal.controller, {1, 0, 0})) < 0.1);
    CHECK(p.elbow.y < rest.pose[1].translation.y);  // outside
    // Closing brings the two tips together and nothing else.
    double const open = Length(r.pose[6].translation - r.pose[7].translation);
    Rig closed = r;
    std::vector<int> const fingers{4, 5};
    ma::CloseClaw(closed.pose, closed.parents, arm, fingers, 1.0);
    CHECK(Length(closed.pose[6].translation - closed.pose[7].translation) < open - 10.0);
    CHECK(Close(closed.pose[3].translation, r.pose[3].translation, 1e-9));
    CHECK(Close(closed.pose[4].translation, r.pose[4].translation, 1e-9));
    ma::CloseClaw(r.pose, r.parents, arm, fingers, 0.0);
    CHECK(std::abs(Length(r.pose[6].translation - r.pose[7].translation) - open) < 1e-9);
}

void ConeAndLag() {
    CHECK(Degrees(ma::WithinCone({1, 0.2, 0.1}, 80), {1, 0.2, 0.1}) < 1e-3);
    CHECK(std::abs(Degrees(ma::WithinCone({-1, 1, 0}, 80), {1, 0, 0}) - 80.0) < 1e-3);
    CHECK(ma::WithinCone({-1, 1, 0}, 80).y > 0.0);
    CHECK(std::isfinite(ma::WithinCone({-1, 0, 0}, 80).z));
    ma::Lag lag;
    CHECK(Close(lag.Step({{1, 2, 3}, {}}, 0.011, 0.08).position, {1, 2, 3}, 1e-9));
    // One time constant later the hand is 63% there, whatever the frame rate.
    for (int hz : {45, 90, 120}) {
        ma::Lag l;
        l.Step({{0, 0, 0}, {}}, 0.01, 0.1);
        ma::Lag::Sample s;
        for (int i = 0; i < hz / 10; ++i) s = l.Step({{1, 0, 0}, About({0, 0, 1}, 90.0)}, 1.0 / hz, 0.1);
        CHECK(std::abs(s.position.x - (1.0 - std::exp(-(hz / 10) / (hz * 0.1)))) < 1e-9);
        CHECK(std::abs(Norm(s.rotation) - 1.0) < 1e-9);
    }
    CHECK(Close(lag.Step({{9, 9, 9}, {}}, 1.0, 0.08).position, {9, 9, 9}, 1e-9));  // a hitch: no glide across it
}

}  // namespace

int RunMechArmsTests() {
    gFailures = 0;
    Measured();
    HandMapping();
    SeatStays();
    CannonAims();
    ClawFollows();
    ConeAndLag();
    std::printf("mech arms: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}

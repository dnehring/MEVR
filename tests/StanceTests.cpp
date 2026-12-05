// SPDX-License-Identifier: MIT
// Offline tests for a stance under the game's aim (core/ik/Stance, tools/motion/README.md "Aim stances"): the legs and hips
// the clip's, the hips turned about up, the upper body kept on the game's rotation while its place follows the new pose.

#include "core/ik/Stance.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/StanceTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using mevr::ik::Quat;
using mevr::ik::Transform;
using mevr::ik::Vec3;
namespace st = mevr::ik::stance;
constexpr double kPi = 3.14159265358979323846;

bool Near(Vec3 a, Vec3 b, double tol = 1e-6) {
    return std::abs(a.x - b.x) < tol && std::abs(a.y - b.y) < tol && std::abs(a.z - b.z) < tol;
}
bool Same(Quat a, Quat b) {
    return mevr::ik::AngleBetween(a, b) < 1e-6;
}

// Root, Pelvis (hips) with a leg, and the lower back (a sibling of the pelvis, as on ME's skeletons) with the chest and an arm.
std::vector<int> const kParents = {-1, 0, 1, 0, 3, 4};
enum { kRoot, kPelvis, kLeg, kLowerBack, kChest, kArm };

std::vector<Transform> Locals(double chestYaw) {
    std::vector<Transform> l(6);
    l[kPelvis].translation = {0.0, 0.0, 100.0};
    l[kLeg].translation = {0.0, 10.0, -50.0};
    l[kLowerBack].translation = {0.0, 0.0, 100.0};
    l[kChest].translation = {0.0, 0.0, 30.0};
    l[kChest].rotation = st::AxisAngle({0.0, 0.0, 1.0}, chestYaw);  // the game's aim turns the chest
    l[kArm].translation = {20.0, 0.0, 0.0};
    l[kArm].rotation = st::AxisAngle({0.0, 1.0, 0.0}, 0.3);
    return l;
}

void TestStance() {
    std::vector<Transform> const gameLocal = Locals(0.5);
    std::vector<Transform> game;
    st::Compose(gameLocal, kParents, gameLocal, {}, {}, game);
    CHECK(Near(game[kLeg].translation, {0.0, 10.0, 50.0}));

    // The axis-angle: +90 degrees about up takes ahead (X) to her right (Y), UE's yaw sense.
    CHECK(Near(mevr::ik::Rotate(st::AxisAngle({0.0, 0.0, 1.0}, kPi / 2.0), {1.0, 0.0, 0.0}), {0.0, 1.0, 0.0}));

    // The clip leans the lower back 10 degrees; the chest is kept: its rotation (and so the arm's) stays the game's, its place
    // moves with the lean.
    std::vector<Transform> clip = gameLocal;
    clip[kLowerBack].rotation = st::AxisAngle({1.0, 0.0, 0.0}, 10.0 * kPi / 180.0);
    int const keep[] = {kChest};
    std::vector<Transform> out;
    st::Compose(game, kParents, clip, keep, {}, out);
    CHECK(Same(out[kChest].rotation, game[kChest].rotation));
    CHECK(Same(out[kArm].rotation, game[kArm].rotation));
    CHECK(!Near(out[kChest].translation, game[kChest].translation, 1.0));
    // The arm keeps its offset from the chest in the game's frame: the gun moves with the chest, never turns.
    Vec3 const gameArm = game[kArm].translation - game[kChest].translation;
    Vec3 const outArm = out[kArm].translation - out[kChest].translation;
    CHECK(Near(gameArm, outArm));

    // The bladed hips: the pelvis turned 25 degrees toward her right swings the leg round it; the upper body is untouched.
    double const a = 25.0 * kPi / 180.0;
    st::Turn const turns[] = {{kPelvis, a}};
    st::Compose(game, kParents, gameLocal, keep, turns, out);
    CHECK(Near(out[kLeg].translation, {-10.0 * std::sin(a), 10.0 * std::cos(a), 50.0}));
    CHECK(Near(out[kPelvis].translation, game[kPelvis].translation));
    CHECK(Same(out[kChest].rotation, game[kChest].rotation) && Near(out[kArm].translation, game[kArm].translation));
    // A turn of the lower back swings the leaned chest's place round the lower back's axis, its rotation still the game's.
    st::Turn const twist[] = {{kLowerBack, a}};
    std::vector<Transform> leaned, leanTurned;
    st::Compose(game, kParents, clip, keep, {}, leaned);
    st::Compose(game, kParents, clip, keep, twist, leanTurned);
    CHECK(Same(leanTurned[kChest].rotation, game[kChest].rotation));
    Vec3 const base{0.0, 0.0, 100.0};
    CHECK(Near(leanTurned[kChest].translation - base,
               mevr::ik::Rotate(st::AxisAngle({0.0, 0.0, 1.0}, a), leaned[kChest].translation - base)));
    // Laying one line on another from above: a left-right line along Y onto one along X is a quarter turn to her left
    // (turning Y onto X), whatever the heights; a vertical line gives no turn.
    std::vector<Transform> lineA(2), lineB(2);
    lineA[0].translation = {0.0, -10.0, 0.0};
    lineA[1].translation = {0.0, 10.0, 5.0};
    lineB[0].translation = {-10.0, 0.0, 90.0};
    lineB[1].translation = {10.0, 0.0, 90.0};
    double const y = st::YawBetween(lineA, 0, 1, lineB, 0, 1);
    CHECK(std::abs(y + kPi / 2.0) < 1e-9);
    CHECK(Near(mevr::ik::Rotate(st::AxisAngle({0.0, 0.0, 1.0}, y), {0.0, 1.0, 0.0}), {1.0, 0.0, 0.0}));
    lineB[1].translation = {-10.0, 0.0, 120.0};
    CHECK(st::YawBetween(lineA, 0, 1, lineB, 0, 1) == 0.0);
    CHECK(st::YawBetween(lineA, 0, 5, lineB, 0, 1) == 0.0);
    // No keep and no turn: exactly the locals composed (the clip as it always played).
    st::Compose(game, kParents, gameLocal, {}, {}, out);
    for (int i = 0; i < 6; ++i) CHECK(Same(out[i].rotation, game[i].rotation) && Near(out[i].translation, game[i].translation));
}

// The arms put back on the game's gun from an upright chest of our own: a chest with two arms and a finger on the right hand.
void TestGrip() {
    std::vector<int> const parents = {-1, 0, 1, 2, 3, 1, 5, 6, 7};
    enum { kRootG, kChestG, kLS, kLE, kLW, kRS, kRE, kRW, kFinger };
    std::vector<Transform> l(9);
    l[kChestG].translation = {0.0, 0.0, 140.0};
    l[kLS].translation = {0.0, -20.0, 0.0};
    l[kLE].translation = {25.0, 0.0, 0.0};
    l[kLW].translation = {25.0, 0.0, 0.0};
    l[kRS].translation = {0.0, 20.0, 0.0};
    l[kRE].translation = {25.0, 0.0, 0.0};
    l[kRW].translation = {25.0, 0.0, 0.0};
    l[kFinger].translation = {5.0, 0.0, 0.0};
    // The game's: the chest hunched forward 20 degrees, each elbow bent 90 degrees inward, the hands turned on the gun.
    std::vector<Transform> gl = l;
    gl[kChestG].rotation = st::AxisAngle({0.0, 1.0, 0.0}, 20.0 * kPi / 180.0);
    gl[kLE].rotation = st::AxisAngle({0.0, 0.0, 1.0}, kPi / 2.0);
    gl[kRE].rotation = st::AxisAngle({0.0, 0.0, 1.0}, -kPi / 2.0);
    gl[kRW].rotation = st::AxisAngle({1.0, 0.0, 0.0}, 0.4);
    std::vector<Transform> game;
    st::Compose(gl, parents, gl, {}, {}, game);
    // Ours: the chest upright and 5 cm back, the arms still the game's locals (unplayed).
    std::vector<Transform> pl = gl;
    pl[kChestG].rotation = Quat{};
    pl[kChestG].translation = {-5.0, 0.0, 140.0};
    std::vector<Transform> posed;
    st::Compose(game, parents, pl, {}, {}, posed);
    st::Arm const arms[] = {{kLS, kLE, kLW}, {kRS, kRE, kRW}};
    std::vector<st::Override> set;
    double const miss = st::Grip(game, posed, arms, kChestG, set);
    CHECK(miss < 1e-6);
    CHECK(set.size() == 6);
    std::vector<Transform> out;
    st::Compose(game, parents, pl, {}, {}, out, set);
    Vec3 const delta = posed[kChestG].translation - game[kChestG].translation;
    // Each hand at the game's place moved with the chest, turned as the game's (the gun's aim kept); the grip between them kept.
    CHECK(Near(out[kLW].translation, game[kLW].translation + delta, 1e-6));
    CHECK(Near(out[kRW].translation, game[kRW].translation + delta, 1e-6));
    CHECK(Same(out[kRW].rotation, game[kRW].rotation) && Same(out[kLW].rotation, game[kLW].rotation));
    CHECK(Near(out[kRW].translation - out[kLW].translation, game[kRW].translation - game[kLW].translation, 1e-6));
    // The shoulders where our chest put them; the arm's bones their own lengths; the finger rides on the hand.
    CHECK(Near(out[kLS].translation, posed[kLS].translation));
    CHECK(std::abs(mevr::ik::Length(out[kLE].translation - out[kLS].translation) - 25.0) < 1e-6);
    CHECK(std::abs(mevr::ik::Length(out[kLW].translation - out[kLE].translation) - 25.0) < 1e-6);
    CHECK(Near(out[kFinger].translation - out[kRW].translation, game[kFinger].translation - game[kRW].translation, 1e-6));
    // Out of reach (the chest a metre back): the hands fall short by the distance reported.
    pl[kChestG].translation = {-100.0, 0.0, 140.0};
    st::Compose(game, parents, pl, {}, {}, posed);
    set.clear();
    CHECK(st::Grip(game, posed, arms, -1, set) > 10.0);
}

} // namespace

int RunStanceTests() {
    TestStance();
    TestGrip();
    std::printf("stance tests: %d failure(s)\n", gFailures);
    return gFailures;
}

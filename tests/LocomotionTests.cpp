// SPDX-License-Identifier: MIT
// Offline tests for picking a generated run from how the game moves a character (core/ik/Locomotion, tools/motion/README.md
// "The movement driver"): speed and curvature measured from places, the nearest gait with hysteresis, the rate.

#include "core/ik/Locomotion.hpp"

#include <cmath>
#include <cstdio>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/LocomotionTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace lm = mevr::ik::locomotion;
constexpr double kPi = 3.14159265358979323846;

// A body run round a circle at `speedMS`, to her left (+) or right (-) of radius `radiusM`, sampled at 60 Hz for `seconds`.
lm::Motion RunCircle(lm::Sampler& s, double speedMS, double radiusM, double seconds) {
    double const r = std::abs(radiusM) * 100.0;
    double const side = radiusM > 0.0 ? -1.0 : 1.0;  // UE yaw: a left turn lowers it
    double const dt = 1.0 / 60.0;
    double yaw = 0.0, x = 0.0, y = 0.0;
    lm::Motion m;
    for (int i = 0; i < static_cast<int>(seconds / dt); ++i) {
        double const units = speedMS * 100.0 * dt;
        yaw += side * units / r * 0.5;
        x += std::cos(yaw) * units;
        y += std::sin(yaw) * units;
        yaw += side * units / r * 0.5;
        m = s.Update(x, y, dt);
    }
    return m;
}

void TestSampler() {
    lm::Sampler left;
    lm::Motion const l = RunCircle(left, 3.0, 3.0, 2.0);
    CHECK(std::abs(l.speedMS - 3.0) < 0.02);
    CHECK(std::abs(l.curvature - 1.0 / 3.0) < 0.01);
    lm::Sampler right;
    lm::Motion const r = RunCircle(right, 2.4, -1.5, 2.0);
    CHECK(std::abs(r.speedMS - 2.4) < 0.02);
    CHECK(std::abs(r.curvature + 1.0 / 1.5) < 0.02);
    // Straight, then standing: no curvature from a heading that is noise.
    lm::Sampler line;
    lm::Motion m;
    for (int i = 0; i < 60; ++i) m = line.Update(i * 5.0, 0.0, 1.0 / 60.0);
    CHECK(std::abs(m.speedMS - 3.0) < 0.05 && std::abs(m.curvature) < 1e-9);
    for (int i = 0; i < 60; ++i) m = line.Update(295.0, 0.0, 1.0 / 60.0);
    CHECK(m.speedMS < 0.05 && m.curvature == 0.0);
    // A teleport starts again; a step of no time changes nothing.
    m = line.Update(5000.0, 0.0, 1.0 / 60.0);
    CHECK(m.speedMS == 0.0);
    lm::Motion const same = line.Update(9000.0, 0.0, 0.0);
    CHECK(same.speedMS == 0.0);
}

// The grid of the ME2 set: a jog and a run, straight and on 6, 3 and 1.5 m arcs each way.
std::vector<lm::Gait> Grid() {
    std::vector<lm::Gait> g;
    for (double pace : {2.4, 3.3}) {
        for (double k : {0.0, 1.0 / 6.0, -1.0 / 6.0, 1.0 / 3.0, -1.0 / 3.0, 1.0 / 1.5, -1.0 / 1.5}) g.push_back({pace, k});
    }
    return g;
}

void TestChooser() {
    lm::Chooser c(Grid());
    double const dt = 1.0 / 60.0;
    // Standing, and walking (the follow AI's 1.3 m/s bursts): nothing, the game animates a walk.
    CHECK(c.Update({0.5, 0.0}, dt) == -1);
    for (int i = 0; i < 60; ++i) CHECK(c.Update({1.3, 0.0}, dt) == -1);
    // Running straight at 3.3: the straight run once it has lasted the start's dwell (a body just setting off has no
    // heading yet), at rate 1.
    CHECK(c.Update({3.3, 0.0}, dt) == -1);
    int started = -1;
    for (int i = 0; i < 9; ++i) started = c.Update({3.3, 0.0}, dt);
    CHECK(started == 7);
    CHECK(std::abs(c.Rate({3.3, 0.0}) - 1.0) < 1e-9);
    // A tight left at once: kept until it has been best for the dwell, then the run's 1.5 m left arc.
    int now = c.Update({3.3, 0.6}, dt);
    CHECK(now == 7);
    for (int i = 0; i < 40; ++i) now = c.Update({3.3, 0.6}, dt);
    CHECK(now == 7 + 5);
    // A curvature between the 3 m and 6 m arcs, near the 3 m: the margin keeps the 1.5 m arc only if it is close enough;
    // here it is not, so it moves on after the dwell.
    for (int i = 0; i < 40; ++i) now = c.Update({3.3, 0.3}, dt);
    CHECK(now == 7 + 3);
    // Flicker: alternating each tick between two neighbours never switches.
    for (int i = 0; i < 200; ++i) now = c.Update({3.3, (i % 2) ? 0.25 : 0.33}, dt);
    CHECK(now == 7 + 3);
    // Slower: the jog, the rate following the speed within its limits.
    for (int i = 0; i < 40; ++i) now = c.Update({2.0, 0.0}, dt);
    CHECK(now == 0);
    CHECK(std::abs(c.Rate({2.0, 0.0}) - 2.0 / 2.4) < 1e-9);
    CHECK(std::abs(c.Rate({0.9, 0.0}) - 0.6) < 1e-9);
    // Below the stop speed only once held: a single slow tick (an AI corner) keeps the run.
    CHECK(c.Update({0.3, 0.0}, dt) == 0);
    CHECK(c.Update({2.0, 0.0}, dt) == 0);
    for (int i = 0; i < 20; ++i) now = c.Update({0.3, 0.0}, dt);
    CHECK(now == -1);
    CHECK(c.Rate({0.3, 0.0}) == 1.0);
    // Between start and stop: stays released (hysteresis).
    for (int i = 0; i < 60; ++i) CHECK(c.Update({1.4, 0.0}, dt) == -1);
}

} // namespace

int RunLocomotionTests() {
    TestSampler();
    TestChooser();
    std::printf("locomotion tests: %d failure(s)\n", gFailures);
    return gFailures;
}

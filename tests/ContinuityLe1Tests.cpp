// SPDX-License-Identifier: MIT
// Offline tests for what ME1's continuity adapter (game/ConversationContinuityLe1.inc, lane ME1CONT) takes from the shared core
// (core/vr/SceneContinuity): a placement the game makes in the player's sight drawn at a walking pace (cw::StepPlaceGlide), the
// view's cone of the out-of-sight test (cw::InViewCone), and the facing rule as ME1 runs it: a facing the stage re-asserts every tick
// is turned to without a last one-tick snap (ME1's own eased turn stopped a degree short), one within worldTurnKeepDeg is kept.

#include "core/vr/SceneContinuity.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/ContinuityLe1Tests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace cw = mevr::vr::conversation_world;

double Flat(cw::Vec3 const& a, cw::Vec3 const& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

void TestPlaceGlide() {
    cw::PlaceGlideLimits limits;  // 140 units/s
    // Nothing asked: nothing moves.
    cw::PlaceGlide g;
    cw::PlaceGlideStep s = cw::StepPlaceGlide(g, {0, 0, 0}, std::nullopt, false, 1.0 / 30.0, limits);
    CHECK(!g.on && s.place.x == 0.0 && !s.arrived);
    // A 0.6 m placement in view: a glide, at most 140 units/s, the height in proportion; never past the goal.
    cw::Vec3 shown{0, 0, 0};
    s = cw::StepPlaceGlide(g, shown, cw::Vec3{60, 0, 6}, false, 1.0 / 30.0, limits);
    CHECK(g.on && !s.atOnce && !s.arrived);
    CHECK(std::abs(s.place.x - 140.0 / 30.0) < 1e-9 && std::abs(s.place.z - 6.0 * (140.0 / 30.0) / 60.0) < 1e-9);
    int ticks = 1;
    double worst = Flat(s.place, shown);
    shown = s.place;
    while (g.on && ticks < 100) {
        s = cw::StepPlaceGlide(g, shown, std::nullopt, false, 1.0 / 30.0, limits);
        worst = std::max(worst, Flat(s.place, shown));
        shown = s.place;
        ++ticks;
    }
    CHECK(s.arrived && shown.x == 60.0 && shown.z == 6.0);
    CHECK(worst <= 140.0 / 30.0 + 1e-9);  // never faster than the pace: the property's 10 cm a tick at 30 fps is never reached
    CHECK(ticks >= 12 && ticks <= 14);     // 0.6 m at 1.4 m/s: about 0.43 s
    // A newer placement replaces the goal mid-glide.
    g = {};
    shown = {0, 0, 0};
    s = cw::StepPlaceGlide(g, shown, cw::Vec3{100, 0, 0}, false, 0.1, limits);
    s = cw::StepPlaceGlide(g, s.place, cw::Vec3{0, 100, 0}, false, 0.1, limits);
    CHECK(g.on && g.goal.y == 100.0 && s.place.y > 0.0);
    // Out of the player's sight: at once.
    g = {};
    s = cw::StepPlaceGlide(g, {0, 0, 0}, cw::Vec3{80, 0, 0}, true, 1.0 / 30.0, limits);
    CHECK(s.atOnce && s.arrived && s.place.x == 80.0 && !g.on);
    // A glide that goes out of sight half way ends at once.
    g = {};
    s = cw::StepPlaceGlide(g, {0, 0, 0}, cw::Vec3{80, 0, 0}, false, 1.0 / 30.0, limits);
    s = cw::StepPlaceGlide(g, s.place, std::nullopt, true, 1.0 / 30.0, limits);
    CHECK(s.atOnce && s.place.x == 80.0);
    // A goal within the arrival: taken (no endless last step).
    g = {};
    s = cw::StepPlaceGlide(g, {0, 0, 0}, cw::Vec3{1.5, 0, 0}, false, 1.0 / 30.0, limits);
    CHECK(s.arrived && s.place.x == 1.5);
    // No time: no step (a second call in the same frame).
    g = {};
    s = cw::StepPlaceGlide(g, {0, 0, 0}, cw::Vec3{50, 0, 0}, false, 0.0, limits);
    CHECK(g.on && s.place.x == 0.0 && !s.arrived);
}

void TestInViewCone() {
    // OpenXR's head frame: -Z ahead, +X right, +Y up.
    CHECK(cw::InViewCone({0, 0, -1}, 70.0));
    CHECK(cw::InViewCone({std::sin(60.0 * 3.14159265358979323846 / 180.0), 0, -std::cos(60.0 * 3.14159265358979323846 / 180.0)}, 70.0));
    CHECK(!cw::InViewCone({std::sin(80.0 * 3.14159265358979323846 / 180.0), 0, -std::cos(80.0 * 3.14159265358979323846 / 180.0)}, 70.0));
    CHECK(!cw::InViewCone({1, 0, 0}, 70.0));   // beside
    CHECK(!cw::InViewCone({0, 0, 1}, 70.0));   // behind
    CHECK(!cw::InViewCone({0, 0, 0}, 70.0));   // at the eyes: no direction
    CHECK(cw::InViewCone({0, 0.5, -1}, 70.0)); // above, ahead
}

void TestFacingAsMe1Runs() {
    cw::FacingLimits limits;
    limits.outOfSightWaitS = 0.0;  // no view known (ME1 without the re-stage): an at-once facing is eased
    double const dt = 1.0 / 30.0;
    // The stage sets a facing 90 degrees off at once and re-asserts it every tick (ME1's keep-in-place writes the facing drawn back
    // each tick; the stage writes its own again): the facing drawn turns at no more than the rate, and lands on the goal without a
    // last tick's snap (ME1's own eased turn let go of its goal a degree short, and the re-asserted facing came in one tick).
    cw::FacingState s;
    cw::FacingFacts f;
    f.dtS = dt;
    f.actualYawDeg = 0.0;
    cw::StepSceneFacing(s, f, limits);
    double shown = 0.0;
    double worst = 0.0;
    bool eased = false;
    for (int i = 1; i < 300; ++i) {
        f.nowS = i * dt;
        f.actualYawDeg = 90.0;  // the stage's word, every tick
        cw::FacingStep const step = cw::StepSceneFacing(s, f, limits);
        eased = eased || step.event == cw::FacingEvent::Eased;
        worst = std::max(worst, std::abs(std::remainder(step.yawDeg - shown, 360.0)));
        shown = step.yawDeg;
    }
    CHECK(eased);
    CHECK(std::abs(shown - 90.0) < 0.06);
    CHECK(worst <= limits.turnDegPerS * dt + 1e-6);
    // A facing within worldTurnKeepDeg is kept: nothing turns.
    cw::FacingState k;
    f = {};
    f.dtS = 1.0 / 120.0;  // (at 120 fps the "gradual" test is 3 degrees: a 6-degree word is the scene's, not the game's turn)
    f.actualYawDeg = 40.0;
    cw::StepSceneFacing(k, f, limits);
    f.nowS = 0.1;
    f.actualYawDeg = 46.0;
    cw::FacingStep const kept = cw::StepSceneFacing(k, f, limits);
    CHECK(kept.event == cw::FacingEvent::Kept && std::abs(kept.yawDeg - 40.0) < 1e-6 && kept.write);
}

} // namespace

int RunContinuityLe1Tests() {
    gFailures = 0;
    TestPlaceGlide();
    TestInViewCone();
    TestFacingAsMe1Runs();
    return gFailures;
}

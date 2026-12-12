// SPDX-License-Identifier: MIT
// Offline tests for continuity in first-person scenes (core/vr/SceneContinuity, lane POSE1): the pose-jump property (what moved
// faster than a body could in one tick, a walk excused) and the facing (a facing the scene sets at once is kept, held or turned to
// at a natural rate, never drawn at once; ME1's re-face for the player and its way home on top).

#include "core/vr/SceneContinuity.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/SceneContinuityTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace cw = mevr::vr::conversation_world;

double Off(double a, double b) {
    double d = std::remainder(a - b, 360.0);
    return std::abs(d);
}

void TestMotion() {
    cw::MotionSample a;
    a.yawDeg = 10.0;
    a.place = {100.0, 0.0, 0.0};
    a.hasPelvis = a.hasHead = true;
    a.pelvis = {0.0, 0.0, 95.0};
    a.head = {5.0, 0.0, 165.0};
    double const dt = 1.0 / 90.0;
    cw::MotionSample b = a;
    // An honest tick: a turn of 2 degrees, a 1.5 unit step, the head 1 unit: nothing.
    b.yawDeg = 12.0;
    b.place.x += 1.5;
    b.head.x += 1.0;
    CHECK(!cw::JudgeMotion(a, b, dt, false).Any());
    // The cut's facing: 74 degrees in a tick.
    b = a;
    b.yawDeg = 84.0;
    cw::MotionJump const yaw = cw::JudgeMotion(a, b, dt, false);
    CHECK(yaw.judged && (yaw.parts & cw::kMotionYaw) && !(yaw.parts & cw::kMotionPelvis));
    CHECK(cw::Describe(yaw) == "yaw 74 deg");
    // The wrap at 180: 170 to -170 is a turn of 20.
    b = a;
    a.yawDeg = 170.0;
    b.yawDeg = -170.0;
    CHECK(cw::JudgeMotion(a, b, dt, false).parts == cw::kMotionYaw);
    a.yawDeg = 10.0;
    // A line's start pose: the pelvis 12 cm and the head 15 cm against the pawn in one tick.
    b = a;
    b.pelvis.x -= 12.0;
    b.head.x -= 15.0;
    cw::MotionJump const pose = cw::JudgeMotion(a, b, dt, false);
    CHECK((pose.parts & cw::kMotionPelvis) && (pose.parts & cw::kMotionHead) && !(pose.parts & cw::kMotionYaw));
    CHECK(cw::Describe(pose) == "pelvis 12 cm, head 15 cm");
    // A real walk: its place and turning are its own; a pop of the bones is still one.
    b = a;
    b.place.x += 30.0;
    b.yawDeg = 40.0;
    CHECK(!cw::JudgeMotion(a, b, dt, true).Any());
    b.head.z += 20.0;
    CHECK(cw::JudgeMotion(a, b, dt, true).parts == cw::kMotionHead);
    // A slow tick (a third of a second's hitch): not judged.
    b = a;
    b.yawDeg = 80.0;
    CHECK(!cw::JudgeMotion(a, b, 0.3, false).judged);
    // At the fake headset's 32 fps a fast hand-speed head move (2.5 m/s, 7.8 cm a tick) is no jump; 15 cm is.
    b = a;
    b.head.x += 7.8;
    CHECK(!cw::JudgeMotion(a, b, 1.0 / 32.0, false).Any());
    b.head.x += 7.2;
    CHECK(cw::JudgeMotion(a, b, 1.0 / 32.0, false).parts == cw::kMotionHead);
}

// Runs the facing for `seconds` at 90 ticks a second: the game's facing each tick is `sceneWants` (the scene's word stays set) or,
// without one, the turn we drew and wrote back (as the adapter writes it), kept in `actual`. Returns the drawn yaw; the largest
// drawn change in a tick in `maxStep`.
double Run(cw::FacingState& s, std::optional<double> sceneWants, double& actual, double seconds, double& now, cw::FacingLimits const& limits,
    double& maxStep, std::optional<double> bearing = std::nullopt) {
    double const dt = 1.0 / 90.0;
    double drawn = s.shownYaw;
    for (int i = 0; i < static_cast<int>(seconds * 90.0); ++i) {
        cw::FacingFacts f;
        f.actualYawDeg = sceneWants ? *sceneWants : actual;
        f.dtS = dt;
        f.nowS = now;
        f.playerBearingDeg = bearing;
        cw::FacingStep const step = cw::StepSceneFacing(s, f, limits);
        maxStep = std::max(maxStep, Off(step.yawDeg, drawn));
        drawn = step.yawDeg;
        actual = step.yawDeg;  // we write it
        now += dt;
    }
    return drawn;
}

void TestFacing() {
    cw::FacingLimits const limits;
    cw::FacingState s;
    double now = 0.0;
    // The first look takes the game's facing.
    cw::FacingFacts f;
    f.actualYawDeg = 30.0;
    f.dtS = 1.0 / 90.0;
    cw::FacingStep first = cw::StepSceneFacing(s, f, limits);
    CHECK(!first.write && first.yawDeg == 30.0);
    // A cut re-aims him 6 degrees: kept (dropped), never drawn.
    f.actualYawDeg = 36.0;
    cw::FacingStep const kept = cw::StepSceneFacing(s, f, limits);
    CHECK(kept.event == cw::FacingEvent::Kept && kept.write && Off(kept.yawDeg, 30.0) < 0.01);
    // A cut turns him 90 degrees: eased there at about 60 deg/s, never more than a step of rate x dt.
    double actual = 120.0;
    double maxStep = 0.0;
    double const after1 = Run(s, 120.0, actual, 1.0, now, limits, maxStep);
    CHECK(maxStep <= 60.0 / 90.0 + 1e-6);
    CHECK(Off(after1, 30.0) > 40.0 && Off(after1, 120.0) > 1.0);  // on its way after a second
    double const after3 = Run(s, 120.0, actual, 2.5, now, limits, maxStep);
    CHECK(Off(after3, 120.0) < 1.5);  // there
    // The scene's word let go (we wrote ours): it stays there.
    double const after4 = Run(s, std::nullopt, actual, 1.0, now, limits, maxStep);
    CHECK(Off(after4, 120.0) < 1.5);
    // A turn the game makes gradually (1 degree a tick) is followed as it is.
    cw::FacingState g;
    cw::FacingFacts gf;
    gf.dtS = 1.0 / 90.0;
    gf.actualYawDeg = 0.0;
    cw::StepSceneFacing(g, gf, limits);
    gf.actualYawDeg = 1.0;
    cw::FacingStep const followed = cw::StepSceneFacing(g, gf, limits);
    CHECK(followed.event == cw::FacingEvent::Followed && !followed.write);
    // A walk's own turning: the walk's, whatever the size.
    gf.own = true;
    gf.actualYawDeg = 150.0;
    CHECK(!cw::StepSceneFacing(g, gf, limits).write);
}

void TestFacingHeldAndReface() {
    cw::FacingLimits const limits;
    // Jacob faces the player (bearing 0, his facing 0); the scene's next shot turns him to 160: away from the player he speaks to.
    cw::FacingState s;
    cw::FacingFacts f;
    f.dtS = 1.0 / 90.0;
    f.actualYawDeg = 0.0;
    f.playerBearingDeg = 0.0;
    cw::StepSceneFacing(s, f, limits);
    f.actualYawDeg = 160.0;
    f.nowS = 0.1;
    cw::FacingStep const held = cw::StepSceneFacing(s, f, limits);
    CHECK(held.event == cw::FacingEvent::Held && held.write && Off(held.yawDeg, 0.0) < 0.01);
    // Without the player engaged the same turn is eased.
    cw::FacingState t;
    cw::FacingFacts tf;
    tf.dtS = 1.0 / 90.0;
    tf.actualYawDeg = 0.0;
    cw::StepSceneFacing(t, tf, limits);
    tf.actualYawDeg = 160.0;
    CHECK(cw::StepSceneFacing(t, tf, limits).event == cw::FacingEvent::Eased);
    // ME1's re-face: someone facing 0 with the player at 120 (past the 80 the look-at covers) for a second turns to 40 off him.
    cw::FacingState r;
    double now = 0.0, actual = 0.0, maxStep = 0.0;
    cw::FacingFacts rf;
    rf.dtS = 1.0 / 90.0;
    rf.actualYawDeg = 0.0;
    cw::StepSceneFacing(r, rf, limits);
    double const turned = Run(r, std::nullopt, actual, 4.0, now, limits, maxStep, 120.0);
    CHECK(Off(turned, 80.0) < 2.0);
    CHECK(maxStep <= 60.0 / 90.0 + 1e-6);
    // ... and home 3 s after its last line with him (no bearing any more).
    double const home = Run(r, std::nullopt, actual, 6.0, now, limits, maxStep);
    CHECK(Off(home, 0.0) < 2.0);
    // Re-face populates goalYawDeg with the attention target (not empty/shownYaw).
    {
        cw::FacingState rg;
        cw::FacingFacts rgf;
        rgf.dtS = 0.05;
        rgf.actualYawDeg = 0.0;
        rgf.playerBearingDeg = 120.0;
        cw::StepSceneFacing(rg, rgf, limits);
        cw::FacingStep began;
        for (int i = 0; i < 25; ++i) {
            rgf.nowS += rgf.dtS;
            rgf.actualYawDeg = rg.shownYaw;
            began = cw::StepSceneFacing(rg, rgf, limits);
            if (began.event == cw::FacingEvent::Reface) break;
        }
        CHECK(began.event == cw::FacingEvent::Reface && began.goalYawDeg && Off(*began.goalYawDeg, 80.0) < 1e-6);
    }
    // ignoreGradual prevents both sub-threshold (+3 deg/tick) and sub-0.05 deg/tick pawn physics drift from ratcheting shownYaw
    // away, while still writing shownYaw back and allowing StepAttention re-face and Home return.
    {
        cw::FacingState ig;
        cw::FacingFacts igf;
        igf.dtS = 1.0 / 90.0;
        igf.actualYawDeg = -3.0;
        cw::StepSceneFacing(ig, igf, limits);
        for (int i = 0; i < 40; ++i) {
            igf.nowS += igf.dtS;
            igf.actualYawDeg = ig.shownYaw + 3.0;  // <= max(2, 360*dt) = 4.0 deg
            igf.ignoreGradual = true;
            cw::FacingStep const st = cw::StepSceneFacing(ig, igf, limits);
            CHECK(st.event == cw::FacingEvent::None && st.write && Off(st.yawDeg, -3.0) < 1e-6);
        }
        CHECK(Off(ig.shownYaw, -3.0) < 1e-6);
        // Even 0.04 deg/tick drift (below 0.05 write epsilon) stays anchored at -3.0 and writes back once accumulated > 0.05.
        double drifted = -3.0;
        bool wroteBack = false;
        for (int i = 0; i < 5; ++i) {
            igf.nowS += igf.dtS;
            drifted += 0.04;
            igf.actualYawDeg = drifted;
            igf.ignoreGradual = true;
            cw::FacingStep const st = cw::StepSceneFacing(ig, igf, limits);
            CHECK(st.event == cw::FacingEvent::None && Off(st.yawDeg, -3.0) < 1e-6);
            if (st.write) {
                wroteBack = true;
                drifted = st.yawDeg;
            }
        }
        CHECK(wroteBack && Off(ig.shownYaw, -3.0) < 1e-6);
        // Re-face toward the player (at 120 deg) and return Home still work cleanly under ignoreGradual = true.
        bool refaced = false;
        for (int i = 0; i < 360; ++i) {
            igf.nowS += igf.dtS;
            igf.actualYawDeg = ig.shownYaw;
            igf.playerBearingDeg = 120.0;
            igf.ignoreGradual = true;
            cw::FacingStep const st = cw::StepSceneFacing(ig, igf, limits);
            if (st.event == cw::FacingEvent::Reface) refaced = true;
        }
        CHECK(refaced && Off(ig.shownYaw, 80.0) < 2.0);
        bool homed = false;
        for (int i = 0; i < 540; ++i) {
            igf.nowS += igf.dtS;
            igf.actualYawDeg = ig.shownYaw;
            igf.playerBearingDeg.reset();
            igf.ignoreGradual = true;
            cw::FacingStep const st = cw::StepSceneFacing(ig, igf, limits);
            if (st.event == cw::FacingEvent::Home) homed = true;
        }
        CHECK(homed && Off(ig.shownYaw, -3.0) < 2.0);
    }
    // keepDeg 0 and hold off: every facing set at once is eased (ME1's rule without the continuity's drop).
    cw::FacingLimits me1;
    me1.keepDeg = 0.0;
    cw::FacingState m;
    cw::FacingFacts mf;
    mf.dtS = 1.0 / 90.0;
    mf.actualYawDeg = 0.0;
    cw::StepSceneFacing(m, mf, me1);
    mf.actualYawDeg = 6.0;
    CHECK(cw::StepSceneFacing(m, mf, me1).event == cw::FacingEvent::Eased);
    CHECK(std::string(cw::Name(cw::FacingEvent::Held)) == "held");
}

void TestCameraCheat() {
    cw::CheatLimits const limits;
    // Jacob faces 0; the new shot's camera stands at bearing 90 from him; the re-stage turns him to 30 (60 off the lens, was 90):
    // a turn of 30 toward the lens, the place nudged 0.2 m: a cheat.
    cw::CheatVerdict const lens = cw::JudgeCameraCheat({0.0, 30.0, 90.0, 20.0, std::nullopt}, limits);
    CHECK(lens.cheat && Off(lens.oldOffDeg, 90.0) < 1e-6 && Off(lens.newOffDeg, 60.0) < 1e-6);
    // The same turn with a 1.5 m move: a real re-stage.
    CHECK(!cw::JudgeCameraCheat({0.0, 30.0, 90.0, 150.0, std::nullopt}, limits).cheat);
    // Turned away from the lens: no cheat.
    CHECK(!cw::JudgeCameraCheat({0.0, -30.0, 90.0, 0.0, std::nullopt}, limits).cheat);
    // Toward the lens but also toward the one he talks to (at 45): a real turn to someone.
    cw::CheatVerdict const partner = cw::JudgeCameraCheat({0.0, 30.0, 90.0, 0.0, 45.0}, limits);
    CHECK(!partner.cheat && partner.partnerGainDeg > 10.0);
    // The switch off: never a cheat.
    cw::CheatLimits off;
    off.on = false;
    CHECK(!cw::JudgeCameraCheat({0.0, 30.0, 90.0, 0.0, std::nullopt}, off).cheat);
    // In the facing: a cheat is dropped (the facing drawn stays).
    cw::FacingLimits const fl;
    cw::FacingState s;
    cw::FacingFacts f;
    f.dtS = 1.0 / 90.0;
    f.actualYawDeg = 0.0;
    cw::StepSceneFacing(s, f, fl);
    f.actualYawDeg = 30.0;
    f.cameraBearingDeg = 90.0;
    cw::FacingStep const step = cw::StepSceneFacing(s, f, fl);
    CHECK(step.event == cw::FacingEvent::Cheat && step.cheat.cheat && Off(step.yawDeg, 0.0) < 0.01 && step.write);
}

void TestOutOfSight() {
    cw::FacingLimits const fl;
    double const dt = 1.0 / 90.0;
    // A real re-stage (90 degrees, no camera given) while he is out of sight: at once.
    cw::FacingState a;
    cw::FacingFacts f;
    f.dtS = dt;
    f.actualYawDeg = 0.0;
    cw::StepSceneFacing(a, f, fl);
    f.actualYawDeg = 90.0;
    f.outOfSight = true;
    cw::FacingStep const unseen = cw::StepSceneFacing(a, f, fl);
    CHECK(unseen.event == cw::FacingEvent::Unseen && !unseen.write && Off(unseen.yawDeg, 90.0) < 0.01);
    // In sight: it waits (the facing drawn stays), and goes at once when he leaves the view.
    cw::FacingState b;
    f.outOfSight = false;
    f.actualYawDeg = 0.0;
    f.nowS = 0.0;
    cw::StepSceneFacing(b, f, fl);
    f.actualYawDeg = 90.0;
    cw::FacingStep const deferred = cw::StepSceneFacing(b, f, fl);
    CHECK(deferred.event == cw::FacingEvent::Deferred && Off(deferred.yawDeg, 0.0) < 0.01);
    double now = 0.0;
    bool any = false;
    for (int i = 0; i < 90; ++i) {  // a second in view: still waiting (the scene repeats its word)
        now += dt;
        f.nowS = now;
        cw::FacingStep const st = cw::StepSceneFacing(b, f, fl);
        any = any || st.event != cw::FacingEvent::None;
        CHECK(Off(st.yawDeg, 0.0) < 0.01);
    }
    CHECK(!any);
    f.outOfSight = true;
    now += dt;
    f.nowS = now;
    cw::FacingStep const went = cw::StepSceneFacing(b, f, fl);
    CHECK(went.event == cw::FacingEvent::Unseen && went.waitedS > 0.9 && Off(went.yawDeg, 90.0) < 0.01);
    // Seen the whole time: after the wait it turns in view at the natural rate.
    cw::FacingState c;
    f.outOfSight = false;
    f.actualYawDeg = 0.0;
    f.nowS = 0.0;
    cw::StepSceneFacing(c, f, fl);
    f.actualYawDeg = 90.0;
    cw::StepSceneFacing(c, f, fl);
    cw::FacingStep timedOut;
    now = 0.0;
    double maxStep = 0.0, drawn = 0.0;
    for (int i = 0; i < 90 * 6; ++i) {
        now += dt;
        f.nowS = now;
        cw::FacingStep const st = cw::StepSceneFacing(c, f, fl);
        if (st.timedOut) timedOut = st;
        maxStep = std::max(maxStep, Off(st.yawDeg, drawn));
        drawn = st.yawDeg;
    }
    CHECK(timedOut.timedOut && timedOut.event == cw::FacingEvent::Eased && timedOut.waitedS >= fl.outOfSightWaitS - 0.02);
    CHECK(Off(drawn, 90.0) < 1.5 && maxStep <= 60.0 / 90.0 + 1e-6);
    // A scene re-staging every 2.5 s while he stays in sight: each newer word replaces the one waited on, but the wait runs from the
    // first (Jacob's catwalk: four deferred words, none ever turned to, before this).
    cw::FacingState e;
    f.outOfSight = false;
    f.actualYawDeg = 0.0;
    f.nowS = 0.0;
    cw::StepSceneFacing(e, f, fl);
    bool turned = false;
    now = 0.0;
    for (int i = 0; i < 90 * 5; ++i) {
        now += dt;
        f.nowS = now;
        f.actualYawDeg = now < 2.5 ? 50.0 : 90.0;  // a new word at 2.5 s
        cw::FacingStep const st = cw::StepSceneFacing(e, f, fl);
        turned = turned || st.timedOut;
        if (st.timedOut) CHECK(now < fl.outOfSightWaitS + 0.05);  // 3 s from the first word, not from the second
    }
    CHECK(turned);
    // A newer word of the scene's near the facing drawn drops the wait.
    cw::FacingState d;
    f.actualYawDeg = 0.0;
    f.nowS = 0.0;
    cw::StepSceneFacing(d, f, fl);
    f.actualYawDeg = 90.0;
    cw::StepSceneFacing(d, f, fl);
    f.actualYawDeg = 5.0;  // back near the facing drawn: kept, the wait dropped
    f.nowS = 0.5;
    CHECK(cw::StepSceneFacing(d, f, fl).event == cw::FacingEvent::Kept && !d.pending);
}

} // namespace

int RunSceneContinuityTests() {
    gFailures = 0;
    TestMotion();
    TestFacing();
    TestFacingHeldAndReface();
    TestCameraCheat();
    TestOutOfSight();
    return gFailures;
}

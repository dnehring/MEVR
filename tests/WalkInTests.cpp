// SPDX-License-Identifier: MIT
// Offline tests for the walk-ins (core/vr/WalkIn, research/110): a line's walk-in is carried to the scene's mark when the walk is
// about as long as the way there (never through a wall, never past the player), stood until it arrives otherwise, and played as the
// game made it when nobody sees it; a carry's place and facing follow the walk's progress, which never goes back.

#include "core/vr/WalkIn.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/WalkInTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace cw = mevr::vr::conversation_world;

bool Near(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}

// ME2 Lazarus, procer_vixen_intro_d roughly: Miranda's walk-in is 6.4 m long; the stage's node for her 6.0 m away along +Y.
cw::LineWalkInFacts Miranda() {
    cw::LineWalkInFacts f;
    f.standsAt = {0.0, 0.0, 0.0};
    f.mark = cw::Vec3{0.0, 600.0, 0.0};
    f.walkFrom = {-640.0, 0.0, 0.0};  // the walk comes from -X toward where she stands
    f.walkTo = {0.0, 0.0, 0.0};
    return f;
}

void TestCarry() {
    cw::LineWalkInVerdict const v = cw::JudgeLineWalkIn(Miranda());
    CHECK(v.way == cw::LineWalkInWay::Carry);
    CHECK(v.why == cw::LineWalkInWhy::Mark);
    CHECK(Near(v.walkUnits, 640.0));
    CHECK(Near(v.wayUnits, 600.0));
    CHECK(Near(v.ratio, 600.0 / 640.0));
    // The walk heads +X (bearing 0); the way +Y (bearing 90): turned +90 degrees onto it.
    CHECK(Near(v.turnDeg, 90.0));
    cw::LineWalkInFacts f = Miranda();
    f.mark = cw::Vec3{0.0, -600.0, 0.0};
    CHECK(Near(cw::JudgeLineWalkIn(f).turnDeg, -90.0));
    f.mark = cw::Vec3{-600.0, 1.0, 0.0};  // straight back: the half turn, either sign
    CHECK(Near(std::abs(cw::JudgeLineWalkIn(f).turnDeg), 180.0, 0.2));
}

void TestNotCarried() {
    cw::LineWalkInLimits const l;
    // No mark (where the walk ends is where it stands): stood while seen.
    cw::LineWalkInFacts f = Miranda();
    f.mark.reset();
    cw::LineWalkInVerdict v = cw::JudgeLineWalkIn(f, l);
    CHECK(v.way == cw::LineWalkInWay::Stand && v.why == cw::LineWalkInWhy::NoMark);
    // A mark within markUnits is no mark.
    f.mark = cw::Vec3{30.0, 0.0, 0.0};
    v = cw::JudgeLineWalkIn(f, l);
    CHECK(v.way == cw::LineWalkInWay::Stand && v.why == cw::LineWalkInWhy::NoMark && v.wayUnits == 0.0);
    // ... played as made when nobody sees the person nor where the walk starts.
    f.personSeen = false;
    f.startSeen = false;
    CHECK(cw::JudgeLineWalkIn(f, l).way == cw::LineWalkInWay::Authored);
    f.startSeen = true;
    CHECK(cw::JudgeLineWalkIn(f, l).way == cw::LineWalkInWay::Stand);  // its start in sight: the jump would show
    // A wall, the player on the way, no pawn.
    f = Miranda();
    f.blocked = true;
    v = cw::JudgeLineWalkIn(f, l);
    CHECK(v.way == cw::LineWalkInWay::Stand && v.why == cw::LineWalkInWhy::Blocked);
    f = Miranda();
    f.passesPlayer = true;
    CHECK(cw::JudgeLineWalkIn(f, l).why == cw::LineWalkInWhy::PastPlayer);
    f = Miranda();
    f.pawn = false;
    CHECK(cw::JudgeLineWalkIn(f, l).why == cw::LineWalkInWhy::NotPawn);
    // The way much shorter or much longer than the walk (Jacob's 2.5 m walk to a node 6 m off; a 6.4 m walk to a node 1 m off).
    f = Miranda();
    f.walkFrom = {-250.0, 0.0, 0.0};
    v = cw::JudgeLineWalkIn(f, l);
    CHECK(v.way == cw::LineWalkInWay::Stand && v.why == cw::LineWalkInWhy::WayLong && Near(v.ratio, 2.4));
    f = Miranda();
    f.mark = cw::Vec3{0.0, 100.0, 0.0};
    v = cw::JudgeLineWalkIn(f, l);
    CHECK(v.why == cw::LineWalkInWhy::WayShort);
    // A step (shorter than minWalkUnits) never carries.
    f = Miranda();
    f.walkFrom = {-30.0, 0.0, 0.0};
    v = cw::JudgeLineWalkIn(f, l);
    CHECK(v.why == cw::LineWalkInWhy::WayLong && v.ratio == std::numeric_limits<double>::infinity());
    // The edges are carried.
    f = Miranda();
    f.walkFrom = {-1000.0, 0.0, 0.0};  // 0.6
    CHECK(cw::JudgeLineWalkIn(f, l).way == cw::LineWalkInWay::Carry);
    f.walkFrom = {-375.0, 0.0, 0.0};  // 1.6
    CHECK(cw::JudgeLineWalkIn(f, l).way == cw::LineWalkInWay::Carry);
    // An adapter that doesn't carry (ME1): what a carry would take is stood.
    cw::LineWalkInLimits noCarry;
    noCarry.carry = false;
    v = cw::JudgeLineWalkIn(Miranda(), noCarry);
    CHECK(v.way == cw::LineWalkInWay::Stand && v.why == cw::LineWalkInWhy::NoCarry);
    // Off: nothing judged.
    cw::LineWalkInLimits off;
    off.on = false;
    v = cw::JudgeLineWalkIn(Miranda(), off);
    CHECK(v.why == cw::LineWalkInWhy::Off && v.way == cw::LineWalkInWay::Stand);
    // Authored off: a stand stays a stand.
    cw::LineWalkInLimits noAuthored;
    noAuthored.authored = false;
    CHECK(!cw::StandBecomesAuthored(false, false, noAuthored));
    CHECK(cw::StandBecomesAuthored(false, false, l));
    CHECK(!cw::StandBecomesAuthored(true, false, l));
    CHECK(!cw::StandBecomesAuthored(false, true, l));
}

void TestProgress() {
    CHECK(Near(cw::WalkProgress(400.0, 400.0, 0.0), 0.0));
    CHECK(Near(cw::WalkProgress(400.0, 100.0, 0.0), 0.75));
    CHECK(Near(cw::WalkProgress(400.0, 300.0, 0.75), 0.75));  // never back
    CHECK(Near(cw::WalkProgress(400.0, 600.0, 0.0), 0.0));    // farther than it started: 0
    CHECK(Near(cw::WalkProgress(0.5, 0.2, 0.0), 1.0));        // no walk: there
}

void TestCarryPlaceAndYaw() {
    cw::Vec3 const from{0.0, 0.0, 10.0};
    cw::Vec3 const to{0.0, 600.0, 30.0};
    cw::Vec3 const a = cw::CarryPlace(from, to, 0.0);
    cw::Vec3 const m = cw::CarryPlace(from, to, 0.5);
    cw::Vec3 const b = cw::CarryPlace(from, to, 1.2);  // clamped
    CHECK(Near(a.y, 0.0) && Near(a.z, 10.0));
    CHECK(Near(m.y, 300.0) && Near(m.z, 20.0));
    CHECK(Near(b.y, 600.0) && Near(b.z, 30.0));
    // Turned onto the way over the first 15 %, then to the mark's facing over the last quarter.
    CHECK(Near(cw::CarryYaw(10.0, 90.0, std::nullopt, 0.0), 10.0));
    CHECK(Near(cw::CarryYaw(10.0, 90.0, std::nullopt, 0.15), 100.0));
    CHECK(Near(cw::CarryYaw(10.0, 90.0, std::nullopt, 1.0), 100.0));
    CHECK(Near(cw::CarryYaw(10.0, 90.0, 180.0, 0.5), 100.0));
    CHECK(Near(cw::CarryYaw(10.0, 90.0, 180.0, 1.0), 180.0));
    // The end facing the short way round: 100 to -170 is +90 (to 190), not -270.
    CHECK(Near(cw::CarryYaw(10.0, 90.0, -170.0, 1.0), 190.0));
    double const mid = cw::CarryYaw(10.0, 90.0, -170.0, 0.875);
    CHECK(mid > 100.0 && mid < 190.0);
}

void TestTally() {
    cw::LineWalkInTally t;
    cw::LineWalkInVerdict carry = cw::JudgeLineWalkIn(Miranda());
    t.Count(carry);
    cw::LineWalkInFacts f = Miranda();
    f.walkFrom = {-900.0, 0.0, 0.0};
    t.Count(cw::JudgeLineWalkIn(f));
    f = Miranda();
    f.blocked = true;
    t.Count(cw::JudgeLineWalkIn(f));
    f = Miranda();
    f.mark.reset();
    f.personSeen = f.startSeen = false;
    t.Count(cw::JudgeLineWalkIn(f));
    CHECK(t.walks == 4 && t.carried == 2 && t.stood == 1 && t.authored == 1);
    CHECK(t.blocked == 1 && t.noMark == 1);
    CHECK(Near(t.carriedUnits, 1200.0));
    CHECK(Near(t.minRatio, 600.0 / 900.0) && Near(t.maxRatio, 600.0 / 640.0));
    t.Ended(true, 4.0);
    t.Ended(false, 120.0);
    CHECK(t.arrived == 1 && t.cutShort == 1 && Near(t.maxArrivalUnits, 120.0));
}

} // namespace

int RunWalkInTests() {
    gFailures = 0;
    TestCarry();
    TestNotCarried();
    TestProgress();
    TestCarryPlaceAndYaw();
    TestTally();
    std::printf("walk-in tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}

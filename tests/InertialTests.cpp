// SPDX-License-Identifier: MIT
// Offline tests for the pose that never jumps (core/ik/Inertial, lane POSE1): the decay, the pop test, the blend that starts at
// the drawn pose and ends at the game's, bones left out (the face), bone lengths kept, and a long gap that drops the blend.

#include "core/Json.hpp"
#include "core/ik/Inertial.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/InertialTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace in = mevr::ik::inertial;
using mevr::ik::Quat;
using mevr::ik::Transform;
using mevr::ik::Vec3;

bool Near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}

Quat AboutZ(double deg) {
    double const r = deg * 3.14159265358979323846 / 180.0;
    return {0.0, 0.0, std::sin(r * 0.5), std::cos(r * 0.5)};
}

// A three-bone chain: root at the origin, a spine 50 units up, a head 20 above it (the head's child a "face" bone 5 forward).
struct Body {
    std::vector<int> parents{-1, 0, 1, 2};
    std::vector<std::uint8_t> blended{1, 1, 1, 0};
    std::vector<Transform> local{
        {Quat{}, Vec3{0, 0, 0}, 1.0}, {Quat{}, Vec3{0, 0, 50}, 1.0}, {Quat{}, Vec3{0, 0, 20}, 1.0}, {Quat{}, Vec3{5, 0, 0}, 1.0}};
    std::vector<Transform> Component() const {
        std::vector<Transform> c(local.size());
        for (std::size_t i = 0; i < local.size(); ++i) {
            c[i] = parents[i] < 0 ? local[i] : mevr::ik::Compose(local[i], c[static_cast<std::size_t>(parents[i])]);
        }
        return c;
    }
};

void TestDecay() {
    double const w = in::OmegaFor(0.4);
    double x = 10.0, v = 0.0;
    in::Decay(x, v, w, 0.4);
    CHECK(Near(x, 0.5, 0.05));  // 5 % after blendS from rest
    // Exact for any step: one step of 0.2 s equals two of 0.1 s.
    double a = 10.0, av = 3.0, b = 10.0, bv = 3.0;
    in::Decay(a, av, w, 0.2);
    in::Decay(b, bv, w, 0.1);
    in::Decay(b, bv, w, 0.1);
    CHECK(Near(a, b, 1e-9) && Near(av, bv, 1e-9));
    // Critically damped: from rest it never crosses zero.
    double c = 10.0, cv = 0.0;
    bool crossed = false;
    for (int i = 0; i < 200; ++i) {
        in::Decay(c, cv, w, 0.011);
        crossed = crossed || c < -1e-9;
    }
    CHECK(!crossed);
    // The log and exp of a rotation round-trip.
    Quat const q = AboutZ(70.0);
    Vec3 const l = in::LogOf(q);
    CHECK(Near(l.z, 70.0 * 3.14159265358979323846 / 180.0, 1e-9));
    Quat const back = in::ExpOf(l);
    CHECK(Near(back.z, q.z, 1e-9) && Near(back.w, q.w, 1e-9));
}

void TestNoPopNoWrite() {
    Body body;
    in::State s;
    in::Settings const set;
    // A slow gesture: the spine sways 0.5 units a frame at 90 fps (45 units/s): never a pop, never written.
    for (int f = 0; f < 60; ++f) {
        body.local[1].translation.x = 0.5 * f;
        std::vector<Transform> pose = body.Component();
        in::Step const st = in::Advance(s, pose, body.parents, body.blended, 1.0 / 90.0, set);
        CHECK(!st.popped && !st.wrote);
    }
}

void TestPopBlendsFromDrawn() {
    Body body;
    in::State s;
    in::Settings set;
    set.blendS = 0.4;
    double const dt = 1.0 / 90.0;
    for (int f = 0; f < 5; ++f) {
        std::vector<Transform> pose = body.Component();
        in::Advance(s, pose, body.parents, body.blended, dt, set);
    }
    // A new line's start pose: the spine 30 units forward and the head turned 80 degrees at once.
    body.local[1].translation.x = 30.0;
    body.local[2].rotation = AboutZ(80.0);
    std::vector<Transform> pose = body.Component();
    in::Step const first = in::Advance(s, pose, body.parents, body.blended, dt, set);
    CHECK(first.popped && first.wrote);
    // Drawn where it was a frame ago (within the frame's decay), not where the game jumped to.
    CHECK(Near(pose[1].translation.x, 0.0, 1.5));
    CHECK(mevr::ik::AngleBetween(pose[2].rotation, Quat{}) * 57.3 < 6.0);
    // The face bone keeps its own local offset from the drawn head: its place follows the head, 5 units off it.
    CHECK(Near(mevr::ik::Length(pose[3].translation - pose[2].translation), 5.0, 1e-6));
    // Bone lengths hold through the blend (the spine-to-head 20 units).
    CHECK(Near(mevr::ik::Length(pose[2].translation - pose[1].translation), 20.0, 1e-6));
    // It goes on to the game's pose, never past it, and ends.
    double last = pose[1].translation.x;
    bool monotone = true, ended = false;
    int frames = 0;
    for (; frames < 200 && !ended; ++frames) {
        std::vector<Transform> p = body.Component();
        in::Step const st = in::Advance(s, p, body.parents, body.blended, dt, set);
        CHECK(!st.popped);  // the game's pose holds still now: no new pop
        double const x = st.wrote ? p[1].translation.x : 30.0;
        monotone = monotone && x >= last - 1e-6 && x <= 30.0 + 1e-6;
        last = x;
        ended = st.ended;
    }
    CHECK(monotone);
    CHECK(ended);
    CHECK(frames * dt < 3.0 * set.blendS + 0.05);
    // Halfway through the blend time most of the way is covered.
    in::State s2;
    Body b2;
    for (int f = 0; f < 3; ++f) {
        std::vector<Transform> p = b2.Component();
        in::Advance(s2, p, b2.parents, b2.blended, dt, set);
    }
    b2.local[1].translation.x = 30.0;
    double atHalf = 0.0;
    for (int f = 0; f <= 18; ++f) {
        std::vector<Transform> p = b2.Component();
        in::Step const st = in::Advance(s2, p, b2.parents, b2.blended, dt, set);
        if (f == 18) atHalf = st.wrote ? p[1].translation.x : 30.0;
    }
    CHECK(atHalf > 15.0 && atHalf < 30.0);
}

void TestPopDuringBlendIsSeamless() {
    Body body;
    in::State s;
    in::Settings const set;
    double const dt = 1.0 / 90.0;
    for (int f = 0; f < 3; ++f) {
        std::vector<Transform> p = body.Component();
        in::Advance(s, p, body.parents, body.blended, dt, set);
    }
    body.local[1].translation.x = 30.0;
    double drawn = 0.0;
    for (int f = 0; f < 10; ++f) {
        std::vector<Transform> p = body.Component();
        in::Advance(s, p, body.parents, body.blended, dt, set);
        drawn = p[1].translation.x;
    }
    // A second pop mid-blend: the next frame starts from what was drawn, not from either game pose.
    body.local[1].translation.x = -20.0;
    std::vector<Transform> p = body.Component();
    in::Step const st = in::Advance(s, p, body.parents, body.blended, dt, set);
    CHECK(st.popped && st.wrote);
    CHECK(Near(p[1].translation.x, drawn, 3.0));
}

void TestLongGapAndNewSkeleton() {
    Body body;
    in::State s;
    in::Settings const set;
    std::vector<Transform> p = body.Component();
    in::Advance(s, p, body.parents, body.blended, 1.0 / 90.0, set);
    body.local[1].translation.x = 30.0;
    p = body.Component();
    // Half a second unseen (the mesh not drawn): no judgement, the game's pose as it is.
    in::Step const gap = in::Advance(s, p, body.parents, body.blended, 0.5, set);
    CHECK(!gap.judged && !gap.wrote);
    CHECK(Near(p[1].translation.x, 30.0, 1e-9));
    // Another bone count: starts over.
    std::vector<int> parents{-1, 0};
    std::vector<std::uint8_t> blended{1, 1};
    std::vector<Transform> two{{Quat{}, Vec3{}, 1.0}, {Quat{}, Vec3{0, 0, 50}, 1.0}};
    in::Step const fresh = in::Advance(s, two, parents, blended, 1.0 / 90.0, set);
    CHECK(!fresh.judged && !fresh.wrote && s.bones == 2);
    // Mismatched inputs: nothing.
    std::vector<std::uint8_t> shortMask{1};
    in::Step const bad = in::Advance(s, two, parents, shortMask, 1.0 / 90.0, set);
    CHECK(!bad.wrote);
}

void TestVelocityCarried() {
    // A hand moving at 100 units/s when the pop comes: the next frame's drawn place goes on in that direction a little.
    Body body;
    in::State s;
    in::Settings const set;
    double const dt = 1.0 / 90.0;
    for (int f = 0; f < 10; ++f) {
        body.local[1].translation.y = 100.0 * dt * f;
        std::vector<Transform> p = body.Component();
        in::Advance(s, p, body.parents, body.blended, dt, set);
    }
    double const before = 100.0 * dt * 9;
    body.local[1].translation.y = -40.0;  // the pop
    std::vector<Transform> p = body.Component();
    in::Advance(s, p, body.parents, body.blended, dt, set);
    CHECK(p[1].translation.y > before - 0.2);  // not snapped back toward -40 in the first frame
}

void TestDeadBlend() {
    // Dead blending (Holden 2023): the same pop absorbed by carrying the drawn pose on and blending to the game's over blendS.
    Body body;
    in::State s;
    in::Settings set;
    set.method = in::Method::Dead;
    set.blendS = 0.4;
    set.glideUnitsPerS = 250.0;  // (this pop's 0.4 s unstretched: the method's own behaviour)
    double const dt = 1.0 / 90.0;
    for (int f = 0; f < 10; ++f) {
        body.local[1].translation.y = 100.0 * dt * f;  // moving at 100 units/s
        std::vector<Transform> p = body.Component();
        in::Advance(s, p, body.parents, body.blended, dt, set);
    }
    double const before = 100.0 * dt * 9;
    body.local[1].translation.y = -40.0;
    body.local[2].rotation = AboutZ(80.0);
    std::vector<Transform> p = body.Component();
    in::Step const first = in::Advance(s, p, body.parents, body.blended, dt, set);
    CHECK(first.popped && first.wrote);
    CHECK(p[1].translation.y > before - 0.5);  // carried on, not snapped toward -40
    CHECK(Near(mevr::ik::Length(p[2].translation - p[1].translation), 20.0, 1e-6));  // bone lengths hold
    CHECK(Near(mevr::ik::Length(p[3].translation - p[2].translation), 5.0, 1e-6));   // the face rides the head
    // At blendS it is the game's pose, and the blend ends there.
    bool ended = false;
    int frames = 1;
    double last = 0.0;
    for (; frames < 200 && !ended; ++frames) {
        std::vector<Transform> q = body.Component();
        in::Step const st = in::Advance(s, q, body.parents, body.blended, dt, set);
        ended = st.ended;
        last = q[1].translation.y;
    }
    CHECK(ended && Near(frames * dt, set.blendS, 2.5 * dt));
    CHECK(Near(last, -40.0, 1e-6));
    CHECK(std::string(in::Name(in::Method::Dead)) == "dead" && std::string(in::Name(in::Method::Inertial)) == "inertial");
}

void TestAnchorKeptOnTurn() {
    // The debriefing (the owner's report 2026-12-10): a body held 6.4 m ahead of its pawn; the pawn turns 170 degrees in place. The
    // held body stays where it is in the world (it turns where it stands); a placement still carries it.
    auto yawed = [](double deg, double x, double y) {
        double const a = deg * 3.14159265358979323846 / 180.0;
        mevr::ik::Affine m;
        m.m[0][0] = std::cos(a); m.m[0][1] = std::sin(a);
        m.m[1][0] = -std::sin(a); m.m[1][1] = std::cos(a);
        m.m[3][0] = x; m.m[3][1] = y;
        return m;
    };
    Vec3 const anchor{641.8, 0.9, 0.0};
    mevr::ik::Affine const before = yawed(273.8, -99.1, 1382.1);
    Vec3 const worldBefore = mevr::ik::TransformPoint(before, anchor);
    // Turned in place, step by step as the game did (4 degrees a call): the anchor's world place never moves.
    Vec3 a = anchor;
    mevr::ik::Affine last = before;
    for (int i = 1; i <= 43; ++i) {
        mevr::ik::Affine const now = yawed(273.8 + 4.0 * i, -99.1, 1382.1);
        a = in::KeepAnchorOnTurn(a, last, now);
        last = now;
        Vec3 const w = mevr::ik::TransformPoint(now, a);
        CHECK(Near(w.x, worldBefore.x, 1e-6) && Near(w.y, worldBefore.y, 1e-6));
    }
    CHECK(Near(a.z, 0.0, 1e-12));
    // Placed 8 m away, not turned: the anchor stays the same in the component (the body goes with its pawn).
    Vec3 const placed = in::KeepAnchorOnTurn(anchor, before, yawed(273.8, 700.0, 1382.1));
    CHECK(Near(placed.x, anchor.x, 1e-9) && Near(placed.y, anchor.y, 1e-9));
}

void TestGlideAndRootLock() {
    // A line's start pose 2.4 m off (Jacob's 241 cm): the blend's time stretched so nothing glides faster than glideUnitsPerS.
    for (in::Method method : {in::Method::Inertial, in::Method::Dead}) {
        Body body;
        in::State s;
        in::Settings set;
        set.method = method;
        double const dt = 1.0 / 90.0;
        for (int f = 0; f < 3; ++f) {
            std::vector<Transform> p = body.Component();
            in::Advance(s, p, body.parents, body.blended, dt, set);
        }
        body.local[1].translation.x = -240.0;
        double last = 0.0, fastest = 0.0, chosen = 0.0;
        for (int f = 0; f < 700; ++f) {
            std::vector<Transform> p = body.Component();
            in::Step const st = in::Advance(s, p, body.parents, body.blended, dt, set);
            if (st.popped) chosen = st.blendS;
            double const x = st.wrote ? p[1].translation.x : -240.0;
            fastest = std::max(fastest, std::abs(x - last) / dt);
            last = x;
        }
        CHECK(chosen > 1.4);                          // stretched from 0.4
        CHECK(fastest <= set.glideUnitsPerS * 1.1);   // never faster than a body (about)
        CHECK(Near(last, -240.0, 1e-3));              // and there in the end
    }
    // No body moves 6.5 m in a frame (the catwalk's sabotaged mech, 65 m): the game's pose taken, nothing blended.
    {
        Body body;
        in::State s;
        in::Settings const set;
        double const dt = 1.0 / 90.0;
        for (int f = 0; f < 3; ++f) {
            std::vector<Transform> p = body.Component();
            in::Advance(s, p, body.parents, body.blended, dt, set);
        }
        body.local[1].translation.x = 650.0;
        std::vector<Transform> p = body.Component();
        in::Step const st = in::Advance(s, p, body.parents, body.blended, dt, set);
        CHECK(st.refused && !st.wrote && Near(p[1].translation.x, 650.0, 1e-9) && !s.blending);
        // A pop of 2.9 m is still a body's: blended, its time capped at maxBlendS.
        body.local[1].translation.x = 360.0;
        p = body.Component();
        in::Step const capped = in::Advance(s, p, body.parents, body.blended, dt, set);
        CHECK(capped.popped && !capped.refused && capped.blendS <= set.maxBlendS + 1e-9 && capped.blendS > 1.9);
        // A helper bone left out of the test (judged 0) neither pops nor stretches the blend.
        std::vector<std::uint8_t> judged{1, 1, 0, 0};
        in::State h;
        Body hb;
        for (int f = 0; f < 3; ++f) {
            std::vector<Transform> q = hb.Component();
            in::Advance(h, q, hb.parents, hb.blended, dt, set, judged);
        }
        hb.local[2].translation.x = 150.0;  // the "head" (judged out here) jumps
        std::vector<Transform> q = hb.Component();
        CHECK(!in::Advance(h, q, hb.parents, hb.blended, dt, set, judged).popped);
    }
    // The root lock: the pelvis jumps 240 units at a line's start and walks back at 300 units/s: drawn where it stood throughout.
    in::RootLock lock;
    in::RootLockLimits const limits;
    double const dt = 1.0 / 32.0;
    Vec3 pelvis{3.0, 1.0, 95.0};
    CHECK(mevr::ik::Length(in::StepRootLock(lock, pelvis, dt, limits)) == 0.0);  // the first call: nothing
    pelvis.x = 4.0;  // the animation's own small drift: followed
    CHECK(mevr::ik::Length(in::StepRootLock(lock, pelvis, dt, limits)) == 0.0);
    pelvis.x = -236.0;  // the line's start
    Vec3 shift = in::StepRootLock(lock, pelvis, dt, limits);
    CHECK(lock.locked && Near(pelvis.x + shift.x, 4.0, 1e-9) && Near(pelvis.y + shift.y, 1.0, 1e-9) && shift.z == 0.0);
    bool held = true;
    while (pelvis.x < 0.0) {  // the walk back: held at its place while locked (released within 5 units of it)
        pelvis.x = std::min(4.0, pelvis.x + 300.0 * dt);
        shift = in::StepRootLock(lock, pelvis, dt, limits);
        held = held && (!lock.locked ? std::abs(pelvis.x - 4.0) <= limits.releaseUnits : Near(pelvis.x + shift.x, 4.0, 1e-9));
    }
    pelvis.x = 4.0;
    shift = in::StepRootLock(lock, pelvis, dt, limits);
    CHECK(held && !lock.locked && mevr::ik::Length(shift) == 0.0 && lock.locks == 1);
    // Off: nothing.
    in::RootLock off;
    in::RootLockLimits none;
    none.on = false;
    in::StepRootLock(off, {0, 0, 0}, dt, none);
    CHECK(mevr::ik::Length(in::StepRootLock(off, {-240.0, 0, 0}, dt, none)) == 0.0);
}

// The on-the-spot guard (research/110 section 12): a body under the lock whose animation steps (the pelvis walking, a foot moving)
// while it goes nowhere in the world is held after engageS; a body that travels with its walk (a carry) never is; the hold ends when it
// travels, the steps stop or the lock lets go; a sway (the pelvis moving, the feet planted) is never held; a walk's double support
// between steps keeps the hold; the lock A/B (not allowed) never holds but still reads as on the spot; the lock's own jump is no
// step; a teleport no travel.
void TestSpotGuard() {
    double const dt = 1.0 / 32.0;
    double const walk = 120.0;  // a walk-in's pelvis, units/s
    double const foot = 240.0;  // its swinging foot
    in::SpotGuardLimits const limits;
    auto step = [dt](in::SpotGuard& g, double pelvis, double feet, Vec3 at, bool locked = true, bool allowed = true) {
        return in::StepSpotGuard(g, pelvis, feet, at, dt, locked, allowed);
    };
    // Pinned (the walk not judged yet): held at the first call that steps (no step shown).
    {
        in::SpotGuard g;
        Vec3 const still{100.0, 50.0, 0.0};
        step(g, 0.0, 0.0, still);
        step(g, 240.0 / dt, 240.0 / dt, still);  // the line's start: a 240-unit jump, no step
        CHECK(!g.walks && !g.steps && !g.holding);
        CHECK(step(g, walk, foot, still) && g.inPlace);
        // The walk stops: let go after settleS, not at once.
        bool kept = true;
        double t = 0.0;
        while (t < limits.settleS - dt - 1e-9) {
            kept = kept && step(g, 0.0, 0.0, still);
            t += dt;
        }
        CHECK(kept);
        step(g, 0.0, 0.0, still);
        step(g, 0.0, 0.0, still);
        CHECK(!g.holding && !g.inPlace);
    }
    // A sway: the pelvis moving at a walk's pace with both feet planted (a weight shift, a gesture) is no step: never held, never on
    // the spot.
    {
        in::SpotGuard g;
        Vec3 const still{};
        bool ever = false;
        bool onSpot = false;
        for (int i = 0; i < 96; ++i) {
            ever = step(g, i % 16 < 8 ? 40.0 : 25.0, 3.0, still) || ever;
            onSpot = onSpot || g.inPlace;
        }
        CHECK(!ever && !onSpot && g.walks && !g.steps);
    }
    // A slow start (Miranda's E5: the pelvis at 18 units/s, a foot lifting): held all the same.
    {
        in::SpotGuard g;
        Vec3 const still{};
        step(g, 0.0, 0.0, still);
        for (int i = 0; i < 6; ++i) step(g, 18.0, 60.0, still);
        CHECK(g.holding);
    }
    // A walk's steps: a foot swings 0.3 s, then both stand 0.15 s (double support): the hold never lets go between steps.
    {
        in::SpotGuard g;
        Vec3 const still{};
        step(g, 0.0, 0.0, still);
        bool kept = true;
        for (int i = 0; i < 96; ++i) {
            bool const held = step(g, walk, (i % 15) < 10 ? foot : 0.0, still);
            if (i >= 8) kept = kept && held;
        }
        CHECK(kept);
    }
    // A carry (the body travels with its walk): never held, never on the spot. Then it stalls: held soon after. Then it moves again:
    // let go.
    {
        in::SpotGuard g;
        Vec3 at{0.0, 0.0, 0.0};
        bool ever = false;
        bool onSpot = false;
        for (int i = 0; i < 64; ++i) {
            at.x += walk * dt;
            ever = step(g, walk, foot, at) || ever;
            onSpot = onSpot || g.inPlace;
        }
        CHECK(!ever && !onSpot);
        int stalled = 0;
        while (!step(g, walk, foot, at) && stalled < 64) ++stalled;
        CHECK(stalled > 0 && stalled * dt < 0.4);
        int moving = 0;
        bool held = true;
        while (held && moving < 64) {
            at.x += walk * dt;
            held = step(g, walk, foot, at);
            ++moving;
        }
        CHECK(!held && moving * dt < 0.3);
    }
    // The lock lets go: the hold ends with it, and nothing reads as on the spot after.
    {
        in::SpotGuard g;
        Vec3 const still{};
        bool ever = false;
        for (int i = 0; i < 32; ++i) {
            bool const held = step(g, walk, foot, still, i < 16);
            ever = ever || held;
        }
        CHECK(!g.holding && !g.inPlace && ever);  // held while locked, let go with the lock
        for (int i = 0; i < 32; ++i) CHECK(!step(g, walk, foot, still, false));
    }
    // The lock A/B (not allowed): never held, the legs read as on the spot.
    {
        in::SpotGuard g;
        Vec3 const still{};
        bool ever = false;
        for (int i = 0; i < 32; ++i) ever = step(g, walk, foot, still, true, false) || ever;
        CHECK(!ever && g.inPlace);
    }
    // A teleport (the mesh placed metres away in one call) is no travel: the walk still reads as on the spot and is held.
    {
        in::SpotGuard g;
        Vec3 at{};
        for (int i = 0; i < 8; ++i) step(g, walk, foot, at);
        CHECK(g.holding);
        at.x += 400.0;
        CHECK(step(g, walk, foot, at) && g.worldSpeed < 1.0);
    }
}

// The shared continuity vector (tests/continuity-vector.json, lane CENSUS2; research/103 section 9): tools/pose-census.py's port of
// the layer drew these pelvises, one bone through StepRootLock then Advance at the defaults, tick by tick (the first call dt 0).
// The C++ it ports must draw the same within 0.01 units, with the same events ("lock", "blend", "refused", "lock+blend"), as
// engine/ScenePose calls it: the lock's shift added to the pose, then the blend.
void TestSharedVector() {
    std::filesystem::path const file = std::filesystem::path(__FILE__).parent_path() / "continuity-vector.json";
    std::ifstream stream(file, std::ios::binary);
    std::string const text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    std::optional<mevr::json::Value> const doc = mevr::json::Parse(text);
    CHECK(doc.has_value());
    if (!doc) {
        std::printf("  (the vector: %s can't be read)\n", file.string().c_str());
        return;
    }
    std::vector<mevr::json::Value> const& cases = doc->Get("cases").Items();
    CHECK(cases.size() == 3);
    std::vector<int> const parents{-1};
    std::vector<std::uint8_t> const blended{1};
    for (mevr::json::Value const& c : cases) {
        std::vector<mevr::json::Value> const& pelvis = c.Get("pelvis").Items();
        std::vector<mevr::json::Value> const& drawn = c.Get("drawn").Items();
        std::vector<mevr::json::Value> const& events = c.Get("events").Items();
        CHECK(!pelvis.empty() && drawn.size() == pelvis.size() && events.size() == pelvis.size());
        if (pelvis.empty() || drawn.size() != pelvis.size() || events.size() != pelvis.size()) continue;
        double const tick = c.Number("dt");
        in::RootLock lock;
        in::RootLockLimits const limits;
        in::State state;
        in::Settings const settings;
        double worst = 0.0;
        std::size_t worstAt = 0;
        std::size_t eventsWrong = 0;
        std::string firstWrong;
        for (std::size_t i = 0; i < pelvis.size(); ++i) {
            auto const& p = pelvis[i].Items();
            auto const& d = drawn[i].Items();
            if (p.size() != 3 || d.size() != 3) {
                ++eventsWrong;
                continue;
            }
            double const dt = i == 0 ? 0.0 : tick;
            Vec3 const animated{p[0].AsNumber(), p[1].AsNumber(), p[2].AsNumber()};
            std::uint64_t const locksBefore = lock.locks;
            Vec3 const shift = in::StepRootLock(lock, animated, dt, limits);
            bool const began = lock.locks != locksBefore;
            std::vector<Transform> pose(1);
            pose[0].translation = animated + shift;
            in::Step const step = in::Advance(state, pose, parents, blended, dt, settings);
            std::string event = began ? "lock" : "";
            if (step.refused || step.popped) event += std::string(began ? "+" : "") + (step.refused ? "refused" : "blend");
            Vec3 const& at = pose[0].translation;
            for (double const off : {std::abs(at.x - d[0].AsNumber()), std::abs(at.y - d[1].AsNumber()), std::abs(at.z - d[2].AsNumber())}) {
                if (off > worst) {
                    worst = off;
                    worstAt = i;
                }
            }
            if (event != events[i].AsString()) {
                if (eventsWrong++ == 0) firstWrong = "tick " + std::to_string(i) + ": \"" + event + "\" against \"" + events[i].AsString() + "\"";
            }
        }
        std::string const name = c.String("name");
        std::printf("continuity vector \"%s\": %zu ticks, worst %.4f units (tick %zu), %zu event(s) differ%s%s\n", name.c_str(), pelvis.size(),
            worst, worstAt, eventsWrong, eventsWrong ? ", first " : "", firstWrong.c_str());
        CHECK(worst <= 0.01);
        CHECK(eventsWrong == 0);
    }
}

} // namespace

int RunInertialTests() {
    gFailures = 0;
    TestDecay();
    TestNoPopNoWrite();
    TestPopBlendsFromDrawn();
    TestPopDuringBlendIsSeamless();
    TestLongGapAndNewSkeleton();
    TestVelocityCarried();
    TestDeadBlend();
    TestGlideAndRootLock();
    TestAnchorKeptOnTurn();
    TestSpotGuard();
    TestSharedVector();
    return gFailures;
}

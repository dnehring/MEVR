// SPDX-License-Identifier: MIT
// The bolt's way round cover (core/vr/PowerArc, research/86 section 10.10): the straight line when it is clear, the gentlest
// clear bend round a pillar (on the side the push leans toward), round or over cover just in front of a crouched target, none
// through a wall nothing passes, the trace budget kept, and something steered along the arc converging onto it, never through
// the pillar, and reaching the target.

#include "core/vr/PowerArc.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/PowerArcTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace arc = mevr::vr::power_arc;
using arc::Vec;

double Distance(Vec a, Vec b) {
    double const x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

// An axis-aligned box of the level (Unreal-like units: 100 a metre, Z up).
struct Box {
    Vec lo, hi;
};

// Does the segment meet the box grown by `margin` (the slab test)?
bool Meets(Box const& box, Vec a, Vec b, double margin) {
    double t0 = 0.0, t1 = 1.0;
    double const from[3] = {a.x, a.y, a.z};
    double const d[3] = {b.x - a.x, b.y - a.y, b.z - a.z};
    double const lo[3] = {box.lo.x - margin, box.lo.y - margin, box.lo.z - margin};
    double const hi[3] = {box.hi.x + margin, box.hi.y + margin, box.hi.z + margin};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d[i]) < 1e-12) {
            if (from[i] < lo[i] || from[i] > hi[i]) return false;
            continue;
        }
        double u0 = (lo[i] - from[i]) / d[i];
        double u1 = (hi[i] - from[i]) / d[i];
        if (u0 > u1) std::swap(u0, u1);
        t0 = std::max(t0, u0);
        t1 = std::min(t1, u1);
        if (t0 > t1) return false;
    }
    return true;
}

arc::ClearFn ClearOf(std::vector<Box> boxes, int* calls = nullptr) {
    return [boxes, calls](Vec const& a, Vec const& b) {
        if (calls != nullptr) ++*calls;
        for (Box const& box : boxes) {
            if (Meets(box, a, b, 10.0)) return false;  // the projectile's own radius, as the game adapter's extent
        }
        return true;
    };
}

// The curve sampled finely never meets the box.
bool CurveClear(arc::Arc const& a, Box const& box) {
    Vec previous = a.start;
    for (int i = 1; i <= 200; ++i) {
        Vec const p = arc::PointAt(a, i / 200.0);
        if (Meets(box, previous, p, 0.0)) return false;
        previous = p;
    }
    return true;
}

arc::Settings Units() {
    arc::Settings s;
    s.unitsPerMeter = 100.0;
    return s;
}

Vec const kUp{0.0, 0.0, 1.0};
Vec const kStart{0.0, 0.0, 150.0};
Vec const kEnd{1000.0, 0.0, 150.0};

void TestStraightWhenClear() {
    int calls = 0;
    arc::Search const s = arc::Find(kStart, kEnd, kUp, Units(), ClearOf({}, &calls));
    CHECK(s.arc.has_value());
    CHECK(s.arc && !s.arc->curved());
    CHECK(s.traces == 1 && calls == 1);
    CHECK(s.arc && std::fabs(arc::LengthOf(*s.arc) - 1000.0) < 0.5);
    CHECK(s.arc && std::fabs(arc::ParamAt(*s.arc, 250.0) - 0.25) < 0.01);
}

void TestRoundAPillar() {
    Box const pillar{{450.0, -100.0, 0.0}, {550.0, 100.0, 300.0}};  // 2 m wide, 3 m high, halfway
    arc::Search const right = arc::Find(kStart, kEnd, kUp, Units(), ClearOf({pillar}), {0.0, 1.0, 0.0});
    CHECK(right.arc.has_value());
    if (right.arc) {
        CHECK(right.arc->curved());
        CHECK(right.arc->side == arc::Side::Right);       // the push leans right (+Y is right in Unreal's left-handed world)
        CHECK(right.arc->control.y > 0.0);
        CHECK(right.arc->bend > 0.2f && right.arc->bend < 0.5f);  // the gentlest that clears, not the widest
        CHECK(CurveClear(*right.arc, pillar));
    }
    arc::Search const left = arc::Find(kStart, kEnd, kUp, Units(), ClearOf({pillar}), {0.0, -1.0, 0.0});
    CHECK(left.arc && left.arc->side == arc::Side::Left && left.arc->control.y < 0.0);
    // No lean: still found (left first), and never more than the budget.
    arc::Search const none = arc::Find(kStart, kEnd, kUp, Units(), ClearOf({pillar}));
    CHECK(none.arc && none.arc->curved() && none.traces <= Units().maxTraces);
}

void TestCoverInFrontOfTheTarget() {
    // A crouched target (its chest 1 m up) behind a 1.4 m wall 1-1.5 m in front of it, 3 m wide.
    Box const wall{{850.0, -150.0, 0.0}, {900.0, 150.0, 140.0}};
    Vec const target{1000.0, 0.0, 100.0};
    arc::Search const s = arc::Find(kStart, target, kUp, Units(), ClearOf({wall}));
    CHECK(s.arc.has_value());
    if (s.arc) {
        CHECK(s.arc->curved());
        CHECK(CurveClear(*s.arc, wall));
    }
    // Without the arcs over it, round a side.
    arc::Settings noOver = Units();
    noOver.over = false;
    arc::Search const side = arc::Find(kStart, target, kUp, noOver, ClearOf({wall}));
    CHECK(side.arc && (side.arc->side == arc::Side::Left || side.arc->side == arc::Side::Right));
    CHECK(side.arc && CurveClear(*side.arc, wall));
}

void TestNoWayThroughAWall() {
    Box const wall{{450.0, -5000.0, -5000.0}, {550.0, 5000.0, 5000.0}};
    arc::Search const s = arc::Find(kStart, kEnd, kUp, Units(), ClearOf({wall}));
    CHECK(!s.arc.has_value());
    CHECK(s.traces <= Units().maxTraces);
    arc::Settings tight = Units();
    tight.maxTraces = 40;
    arc::Search const bounded = arc::Find(kStart, kEnd, kUp, tight, ClearOf({wall}));
    CHECK(!bounded.arc && bounded.traces <= 40 && bounded.gaveUp);
    // Off: the straight line only, whatever is in the way.
    arc::Settings off = Units();
    off.on = false;
    Box const pillar{{450.0, -100.0, 0.0}, {550.0, 100.0, 300.0}};
    arc::Search const o = arc::Find(kStart, kEnd, kUp, off, ClearOf({pillar}));
    CHECK(!o.arc && o.traces == 1);
}

void TestMaxBendKeepsLongShotsSane() {
    arc::Settings s = Units();
    s.maxBendM = 3.0f;
    Vec const far{3000.0, 0.0, 150.0};
    Vec const c = arc::ControlFor(kStart, far, kUp, arc::Side::Left, 0.85f, false);
    CHECK(std::fabs(c.y + 0.85 * 3000.0) < 1.0);  // ControlFor itself is uncapped ...
    Box const pillar{{1450.0, -100.0, 0.0}, {1550.0, 100.0, 300.0}};
    arc::Search const found = arc::Find(kStart, far, kUp, s, ClearOf({pillar}));
    CHECK(found.arc && std::fabs(found.arc->control.y) <= 300.0 + 1.0);  // ... the search is not
}

void TestSteerAlongTheArc() {
    Box const pillar{{450.0, -100.0, 0.0}, {550.0, 100.0, 300.0}};
    arc::Search const s = arc::Find(kStart, kEnd, kUp, Units(), ClearOf({pillar}), {0.0, 1.0, 0.0});
    CHECK(s.arc.has_value());
    if (!s.arc) return;
    arc::Flight flight;
    Vec at{kStart.x, kStart.y - 30.0, kStart.z - 20.0};  // spawned off the palm (the game's own start)
    double const speed = 2000.0, dt = 1.0 / 90.0;
    double worstAfter = 0.0;
    bool hitPillar = false;
    int steps = 0;
    for (; steps < 400 && !flight.done; ++steps) {
        Vec const v = arc::Steer(*s.arc, flight, at, speed, dt);
        Vec const next{at.x + v.x * dt, at.y + v.y * dt, at.z + v.z * dt};
        hitPillar = hitPillar || Meets(pillar, at, next, 0.0);
        at = next;
        if (steps >= 6) {
            double nearest = 1e300;
            for (int i = 0; i <= 400; ++i) nearest = std::min(nearest, Distance(arc::PointAt(*s.arc, i / 400.0), at));
            worstAfter = std::max(worstAfter, nearest);
        }
    }
    CHECK(flight.done);
    CHECK(!hitPillar);
    CHECK(worstAfter < 8.0);                       // on the curve once it has caught up
    CHECK(steps > 30 && steps < 70);               // about 11.5 m at 20 m/s: 0.55-0.6 s
    Vec const last = arc::Steer(*s.arc, flight, at, speed, dt);
    Vec const lastAt{at.x + last.x * dt, at.y + last.y * dt, at.z + last.z * dt};
    CHECK(Distance(lastAt, kEnd) < Distance(at, kEnd) || Distance(at, kEnd) < 25.0);  // past the end: straight at it
}

}  // namespace

int RunPowerArcTests() {
    TestStraightWhenClear();
    TestRoundAPillar();
    TestCoverInFrontOfTheTarget();
    TestNoWayThroughAWall();
    TestMaxBendKeepsLongShotsSane();
    TestSteerAlongTheArc();
    std::printf("power arc tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}

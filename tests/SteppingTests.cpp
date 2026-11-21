// SPDX-License-Identifier: MIT
// Procedural stepping legs (core/ik/Stepping, research/79): a stick walk at 1.4 m/s gives regular alternating steps at that
// speed with the planted feet still; standing still stays planted; a 0.3 m real step gives one step a foot; a turn on the spot
// shuffles; the feet never cross; a run at full speed keeps up; the feet land on the floor under them.

#include "core/ik/Stepping.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/SteppingTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace mevr::ik;
namespace st = mevr::ik::stepping;

constexpr double kDt = 1.0 / 90.0;
constexpr double kUpm = 100.0;

bool Report() {
    char* report = nullptr;
    std::size_t length = 0;
    bool const on = _dupenv_s(&report, &length, "MEVR_STEPPING_REPORT") == 0 && report != nullptr;
    std::free(report);
    return on;
}

double Flat(Vec3 v) {
    return std::hypot(v.x, v.y);
}

struct Run {
    st::Stepper stepper;
    st::Inputs in;
    // Per foot: the times each swing started.
    std::vector<double> lifts[2];
    int slides = 0;           // ticks a planted foot moved
    int crossings = 0;        // ticks the left foot was not to the right foot's left
    double maxPlantedFromBody = 0.0;
    double maxFloorError = 0.0;  // a planted foot's height against the floor under it
    double t = 0.0;
    std::uint64_t seenSteps[2] = {};

    explicit Run(st::Settings s = {}) : stepper(s) {
        in.deltaSeconds = kDt;
        in.legLength = 90.0;
        in.rest = {Vec3{0.0, -12.0, 0.0}, Vec3{0.0, 12.0, 0.0}};
    }
    void Tick(Vec3 body, double yaw, st::FloorAt floor = {}) {
        st::Output before = stepper.Last();
        in.body = body;
        in.yaw = yaw;
        in.floor = floor;
        st::Output const& out = stepper.Step(in);
        t += kDt;
        if (out.resets > before.resets && Report()) {
            Vec3 const l = st::ToBody(before.feet[0].at - body, yaw);
            Vec3 const r = st::ToBody(before.feet[1].at - body, yaw);
            std::printf("  reset at %.3f s: before left (%.1f, %.1f) %s %.2f, right (%.1f, %.1f) %s %.2f, speed %.0f\n", t, l.x, l.y,
                st::PhaseName(before.feet[0].phase), before.feet[0].swing, r.x, r.y, st::PhaseName(before.feet[1].phase),
                before.feet[1].swing, out.speed);
        }
        for (int side : {0, 1}) {
            st::Foot const& f = out.feet[static_cast<std::size_t>(side)];
            st::Foot const& b = before.feet[static_cast<std::size_t>(side)];
            if (out.stepsBy[static_cast<std::size_t>(side)] > seenSteps[side]) {
                lifts[side].push_back(t);
                seenSteps[side] = out.stepsBy[static_cast<std::size_t>(side)];
            }
            if (before.valid && f.phase == st::Phase::Planted && b.phase == st::Phase::Planted && Flat(f.at - b.at) > 1e-6 &&
                out.resets == before.resets) {
                ++slides;
            }
            if (f.phase == st::Phase::Planted) {
                maxPlantedFromBody = std::max(maxPlantedFromBody, Flat(f.at - body));
                double const z = floor ? floor(f.at).value_or(body.z) : body.z;
                maxFloorError = std::max(maxFloorError, std::abs(f.at.z - z));
            }
        }
        double const l = st::ToBody(out.feet[0].at - body, yaw).y;
        double const r = st::ToBody(out.feet[1].at - body, yaw).y;
        if (!(l < r)) {
            if (crossings < 3 && Report()) {
                std::printf("  crossing at %.3f s: left %.1f (%s) right %.1f (%s), mode %s, speed %.0f\n", t, l,
                    st::PhaseName(out.feet[0].phase), r, st::PhaseName(out.feet[1].phase), st::ModeName(out.mode), out.speed);
            }
            ++crossings;
        }
    }
};

double Mean(std::vector<double> const& v) {
    double s = 0.0;
    for (double x : v) s += x;
    return v.empty() ? 0.0 : s / static_cast<double>(v.size());
}

// Every lift time of both feet, merged and sorted, with the foot.
struct Lift {
    double t;
    int side;
};
std::vector<Lift> Merged(Run const& run, double after) {
    std::vector<Lift> out;
    for (int side : {0, 1}) {
        for (double t : run.lifts[side]) {
            if (t >= after) out.push_back({t, side});
        }
    }
    std::sort(out.begin(), out.end(), [](Lift const& a, Lift const& b) { return a.t < b.t; });
    return out;
}

void TestHelpers() {
    CHECK(std::abs(st::WrapAngle(3.0 * std::numbers::pi) - std::numbers::pi) < 1e-9 ||
          std::abs(st::WrapAngle(3.0 * std::numbers::pi) + std::numbers::pi) < 1e-9);
    Vec3 const v = st::FromBody({1.0, 2.0, 0.0}, 0.7);
    Vec3 const back = st::ToBody(v, 0.7);
    CHECK(std::abs(back.x - 1.0) < 1e-9 && std::abs(back.y - 2.0) < 1e-9);
    // Yaw 90 degrees: forward is +y, right is -x (UE3: x toward y).
    Vec3 const right = st::FromBody({0.0, 1.0, 0.0}, std::numbers::pi / 2.0);
    CHECK(std::abs(right.x + 1.0) < 1e-9 && std::abs(right.y) < 1e-9);
    CHECK(st::SwingHeight(0.0) == 0.0 && std::abs(st::SwingHeight(0.5) - 1.0) < 1e-12 && st::SwingHeight(1.0) < 1e-12);
    CHECK(st::SwingAlong(0.0) == 0.0 && st::SwingAlong(1.0) == 1.0 && std::abs(st::SwingAlong(0.5) - 0.5) < 1e-12);
    st::Settings s;
    st::Stride const walk = st::StrideAt(140.0, 90.0, s);
    CHECK(walk.cadence > 1.8 && walk.cadence < 2.3);
    CHECK(std::abs(walk.length * walk.cadence - 140.0) < 1e-6);
    st::Stride const run = st::StrideAt(600.0, 90.0, s);
    CHECK(run.cadence > 3.5 && run.cadence <= s.cadenceMax);
    CHECK(run.swingShare > walk.swingShare);
}

void TestStandStill() {
    Run run;
    for (int i = 0; i < 900; ++i) {
        // A still player's head jitter: 1 cm.
        double const j = std::sin(i * 0.37) * 1.0;
        run.Tick({j, 0.5 * j, 0.0}, 0.01 * std::sin(i * 0.11));
    }
    st::Output const& out = run.stepper.Last();
    CHECK(out.steps == 0);
    CHECK(out.mode == st::Mode::Standing);
    CHECK(run.slides == 0);
    CHECK(run.crossings == 0);
}

void TestWalk(double mps, char const* label) {
    Run run;
    double const speed = mps * kUpm;
    double const seconds = 6.0;
    int const n = static_cast<int>(seconds / kDt);
    Vec3 body{0.0, 0.0, 0.0};
    for (int i = 0; i < n; ++i) {
        run.Tick(body, 0.0);
        // The game's linear walk reaches the stick's speed within 0.1 s (research/38 "Linear walking").
        body.x += speed * std::min(1.0, (i + 1) * kDt / 0.1) * kDt;
    }
    st::Output const& out = run.stepper.Last();
    // After a second's start, the steps alternate and come at the stride's cadence.
    std::vector<Lift> const lifts = Merged(run, 1.0);
    bool alternate = true;
    for (std::size_t i = 1; i < lifts.size(); ++i) {
        alternate = alternate && lifts[i].side != lifts[i - 1].side;
    }
    std::vector<double> gaps;
    for (std::size_t i = 1; i < lifts.size(); ++i) gaps.push_back(lifts[i].t - lifts[i - 1].t);
    double const mean = Mean(gaps);
    double spread = 0.0;
    for (double g : gaps) spread = std::max(spread, std::abs(g - mean));
    st::Stride const stride = st::StrideAt(speed, 90.0, st::Settings{});
    double const expected = 1.0 / stride.cadence;
    if (Report()) {
        std::printf("stepping %s: %zu steps after 1 s, every %.3f s (expected %.3f, spread %.3f), slides %d, crossings %d, planted from "
                    "the body at most %.1f units, lag resets %llu\n",
            label, lifts.size(), mean, expected, spread, run.slides, run.crossings, run.maxPlantedFromBody,
            static_cast<unsigned long long>(out.resets));
    }
    CHECK(out.mode == st::Mode::Stepping);
    CHECK(alternate);
    CHECK(lifts.size() >= static_cast<std::size_t>(4.0 * stride.cadence) - 1);
    CHECK(std::abs(mean - expected) < 0.05 * expected);
    CHECK(spread < 0.1 * expected);
    CHECK(run.slides == 0);
    CHECK(run.crossings == 0);
    CHECK(out.resets == 0);
    // The planted feet stay within the leg's reach of the body (the steps keep up).
    CHECK(run.maxPlantedFromBody < 0.85 * 90.0 + 12.0);
}

void TestStop() {
    Run run;
    Vec3 body{0.0, 0.0, 0.0};
    for (int i = 0; i < 270; ++i) {
        run.Tick(body, 0.0);
        body.x += 140.0 * kDt;
    }
    for (int i = 0; i < 270; ++i) run.Tick(body, 0.0);
    std::uint64_t const steps = run.stepper.Last().steps;
    for (int i = 0; i < 450; ++i) run.Tick(body, 0.0);
    st::Output const& out = run.stepper.Last();
    CHECK(out.mode == st::Mode::Standing);
    CHECK(out.steps == steps);  // settled: no more steps
    for (int side : {0, 1}) {
        Vec3 const rest{0.0, side == 0 ? -12.0 : 12.0, 0.0};
        CHECK(Flat(out.feet[static_cast<std::size_t>(side)].at - (body + rest)) < 6.5);
        CHECK(out.feet[static_cast<std::size_t>(side)].phase == st::Phase::Planted);
    }
}

void TestRealStep() {
    // The player steps 0.3 m to the right in half a second (the head carries the body), then stands.
    Run run;
    Vec3 body{0.0, 0.0, 0.0};
    for (int i = 0; i < 90; ++i) run.Tick(body, 0.0);
    for (int i = 0; i < 45; ++i) {
        double const k = (i + 1) / 45.0;
        double const s = k * k * (3.0 - 2.0 * k);
        run.Tick({0.0, 30.0 * s, 0.0}, 0.0);
    }
    for (int i = 0; i < 270; ++i) run.Tick({0.0, 30.0, 0.0}, 0.0);
    st::Output const& out = run.stepper.Last();
    if (Report()) {
        std::printf("stepping real step: %llu steps (left %llu, right %llu), first the %s foot\n",
            static_cast<unsigned long long>(out.steps), static_cast<unsigned long long>(out.stepsBy[0]),
            static_cast<unsigned long long>(out.stepsBy[1]),
            run.lifts[1].empty() ? "left" : run.lifts[0].empty() || run.lifts[1].front() < run.lifts[0].front() ? "right" : "left");
    }
    CHECK(out.stepsBy[0] == 1 && out.stepsBy[1] == 1);  // one step a foot
    CHECK(!run.lifts[1].empty() && (run.lifts[0].empty() || run.lifts[1].front() < run.lifts[0].front()));  // the right leads
    CHECK(run.crossings == 0);
    CHECK(run.slides == 0);
    CHECK(out.mode == st::Mode::Standing);
    for (int side : {0, 1}) {
        Vec3 const rest{0.0, (side == 0 ? -12.0 : 12.0) + 30.0, 0.0};
        CHECK(Flat(out.feet[static_cast<std::size_t>(side)].at - rest) < 6.5);
    }
    // A small step (8 cm) moves no foot.
    Run small;
    for (int i = 0; i < 90; ++i) small.Tick({}, 0.0);
    for (int i = 0; i < 45; ++i) small.Tick({0.0, 8.0 * (i + 1) / 45.0, 0.0}, 0.0);
    for (int i = 0; i < 180; ++i) small.Tick({0.0, 8.0, 0.0}, 0.0);
    CHECK(small.stepper.Last().steps == 0);
}

void TestTurnOnTheSpot() {
    Run run;
    double yaw = 0.0;
    for (int i = 0; i < 360; ++i) {  // 4 s at 90 degrees a second: a full turn
        run.Tick({}, yaw);
        yaw += std::numbers::pi / 2.0 * kDt;
    }
    for (int i = 0; i < 180; ++i) run.Tick({}, yaw);
    st::Output const& out = run.stepper.Last();
    if (Report()) {
        std::printf("stepping turn: %llu steps (left %llu, right %llu), crossings %d\n", static_cast<unsigned long long>(out.steps),
            static_cast<unsigned long long>(out.stepsBy[0]), static_cast<unsigned long long>(out.stepsBy[1]), run.crossings);
    }
    CHECK(out.stepsBy[0] >= 4 && out.stepsBy[1] >= 4);  // it shuffles round
    CHECK(out.mode == st::Mode::Standing);
    CHECK(run.crossings == 0);
    for (int side : {0, 1}) {
        st::Foot const& f = out.feet[static_cast<std::size_t>(side)];
        CHECK(std::abs(st::WrapAngle(f.yaw - yaw)) < 13.0 * std::numbers::pi / 180.0);
    }
}

void TestNoCrossing() {
    // Strafes both ways, a diagonal and a backward walk, with a slow turn: the left foot always on the right's left.
    struct Leg {
        double fwd, right, seconds, turnDegS;
    };
    Leg const legs[] = {{0.0, 1.2, 3.0, 0.0}, {0.0, -1.2, 3.0, 0.0}, {0.9, 0.9, 3.0, 20.0}, {-1.0, 0.0, 3.0, -20.0},
        {0.0, 2.5, 2.0, 0.0}, {0.0, -2.5, 2.0, 0.0}};
    Run run;
    Vec3 body{};
    double yaw = 0.0;
    Vec3 velocity{};  // body frame, units a second: each change reached within 0.1 s (the game's linear walk)
    for (Leg const& l : legs) {
        int const n = static_cast<int>(l.seconds / kDt);
        Vec3 const want{l.fwd * kUpm, l.right * kUpm, 0.0};
        for (int i = 0; i < n; ++i) {
            run.Tick(body, yaw);
            Vec3 const d = want - velocity;
            double const len = Flat(d);
            double const most = 600.0 / 0.1 * kDt;
            velocity = len <= most ? want : velocity + d * (most / len);
            Vec3 const v = st::FromBody(velocity, yaw);
            body = body + v * kDt;
            yaw += l.turnDegS * std::numbers::pi / 180.0 * kDt;
        }
    }
    if (Report()) {
        std::printf("stepping strafes: %llu steps, crossings %d, slides %d, lag resets %llu\n",
            static_cast<unsigned long long>(run.stepper.Last().steps), run.crossings, run.slides,
            static_cast<unsigned long long>(run.stepper.Last().resets));
    }
    CHECK(run.crossings == 0);
    CHECK(run.slides == 0);
    CHECK(run.stepper.Last().steps > 20);
}

void TestFloor() {
    // A walk up onto a 20-unit step at x = 100: the planted feet on the floor under them.
    st::FloorAt const floor = [](Vec3 at) -> std::optional<double> { return at.x > 100.0 ? 20.0 : 0.0; };
    Run run;
    Vec3 body{};
    for (int i = 0; i < 360; ++i) {
        body.z = body.x > 100.0 ? 20.0 : 0.0;
        run.Tick(body, 0.0, floor);
        body.x += 120.0 * kDt;
    }
    st::Output const& out = run.stepper.Last();
    CHECK(run.maxFloorError < 1e-9);
    CHECK(out.feet[0].at.z == 20.0 || out.feet[0].phase == st::Phase::Swing);
    // No floor found: the body's.
    Run none;
    st::FloorAt const missing = [](Vec3) -> std::optional<double> { return std::nullopt; };
    for (int i = 0; i < 90; ++i) none.Tick({0.0, 0.0, 5.0}, 0.0, missing);
    CHECK(none.stepper.Last().feet[0].at.z == 5.0);
}

void TestFloorRefused() {
    // research/79 section 6.4 (ME3's high ankles): the game's floor trace began inside something beside the hips and answered
    // its start, 60 units over the floor, for landings to one side; the planted foot kept that height and the leg reached up for
    // it. A floor past a step up (or down) from the body's is not this foot's: the body's floor, every landing.
    st::FloorAt const shelf = [](Vec3 at) -> std::optional<double> {
        if (at.y > 6.0) return 60.0;    // to the right: "a floor" 60 units up
        if (at.y < -60.0) return -80.0;  // far to the left: a drop past a step down
        return 0.0;
    };
    Run run;
    Vec3 body{};
    double highest = 0.0;
    for (int i = 0; i < 540; ++i) {
        // A walk forward, then a full turn on the spot: landings on both sides.
        double const yaw = i < 270 ? 0.0 : (i - 270) * kDt * std::numbers::pi / 2.0;
        run.Tick(body, yaw, shelf);
        if (i < 270) body.x += 140.0 * kDt;
        for (st::Foot const& f : run.stepper.Last().feet) {
            if (f.phase == st::Phase::Planted) highest = (std::max)(highest, std::abs(f.at.z));
        }
    }
    st::Output const& out = run.stepper.Last();
    CHECK(highest < 1e-9);
    CHECK(out.floorsRefused > 0);
    CHECK(out.steps > 4);
    // A real step up stays a floor (TestFloor's 20 units; 35 the limit).
    Run up;
    st::FloorAt const step = [](Vec3 at) -> std::optional<double> { return at.x > 100.0 ? 30.0 : 0.0; };
    Vec3 b{};
    double planted = 0.0;
    for (int i = 0; i < 360; ++i) {
        up.Tick(b, 0.0, step);
        b.x += 120.0 * kDt;
        for (st::Foot const& f : up.stepper.Last().feet) {
            if (f.phase == st::Phase::Planted && f.at.x > 110.0) planted = (std::max)(planted, f.at.z);
        }
    }
    CHECK(planted == 30.0);
    if (Report()) {
        std::printf("  floor refused: %llu landings past a step from the body's floor, the planted feet at most %.2f units off it\n",
            static_cast<unsigned long long>(out.floorsRefused), highest);
    }
}

void TestReach() {
    // research/79 section 6.4 (ME3's run): the base's straight legs reach about 49 units across the floor from under the hip
    // with the body down its 15 cm, and the run's stance (1.4 m steps) planted feet 50-100 units out: the drawn ankles stayed
    // in the air, 15-22 units over the floor. With Inputs::reach no planted foot is farther than that from under its hip (one
    // tick's travel aside), forward at a run and sideways at a fast strafe; without it the old stride.
    constexpr double kReach = 45.0;
    struct Case {
        double speed;
        double heading;  // the motion against the facing (radians)
    };
    for (Case c : {Case{400.0, 0.0}, Case{167.0, 0.0}, Case{325.0, std::numbers::pi / 2.0}, Case{222.0, -std::numbers::pi / 2.0}}) {
        for (double reach : {0.0, kReach}) {
            Run run;
            run.in.reach = reach;
            Vec3 body{};
            double farthest = 0.0;
            for (int i = 0; i < 540; ++i) {
                double const ramp = std::min(1.0, i * kDt / 0.1);
                run.Tick(body, 0.0);
                body.x += std::cos(c.heading) * c.speed * ramp * kDt;
                body.y += std::sin(c.heading) * c.speed * ramp * kDt;
                if (i < 180) continue;  // past the start
                for (int side : {0, 1}) {
                    st::Foot const& f = run.stepper.Last().feet[static_cast<std::size_t>(side)];
                    if (f.phase != st::Phase::Planted) continue;
                    Vec3 const rest = body + st::FromBody(run.in.rest[static_cast<std::size_t>(side)], 0.0);
                    farthest = (std::max)(farthest, Flat(f.at - rest));
                }
            }
            st::Output const& out = run.stepper.Last();
            if (reach > 0.0) {
                CHECK(farthest <= kReach + c.speed * kDt + 1.0);
                CHECK(out.resets == 0);
                CHECK(run.crossings == 0);
            } else if (c.speed >= 222.0) {
                CHECK(farthest > kReach + 5.0);  // the cases the bound is for (52.5 forward at 400, 84-86 sideways)
            }
            if (Report()) {
                std::printf("  reach %.0f, %.0f u/s at %.0f degrees: planted feet at most %.1f units from under the hips, %llu lifts "
                            "past the reach, cadence %.2f\n", reach, c.speed, c.heading * 180.0 / std::numbers::pi, farthest,
                    static_cast<unsigned long long>(out.reachLifts), out.cadence);
            }
        }
    }
    // The stride: a run's step shortened, the cadence up; a walk inside the reach unchanged.
    st::Settings const s{};
    st::Stride const run = st::StrideAt(400.0, 90.0, s);
    st::Stride const kept = st::WithinReach(run, 400.0, kReach, s);
    CHECK(kept.length < run.length);
    CHECK(kept.cadence > run.cadence);
    CHECK(std::abs(kept.length * kept.cadence - 400.0) < 1e-6 || kept.cadence == s.cadenceMax);
    st::Stride const slow = st::StrideAt(60.0, 90.0, s);
    CHECK(st::WithinReach(slow, 60.0, kReach, s).length == slow.length);
}

Affine Mesh(Vec3 origin, double yaw, double scale = 1.0) {
    Affine a;
    a.m[0][0] = std::cos(yaw) * scale;
    a.m[0][1] = std::sin(yaw) * scale;
    a.m[1][0] = -std::sin(yaw) * scale;
    a.m[1][1] = std::cos(yaw) * scale;
    a.m[2][2] = scale;
    a.m[3][0] = origin.x;
    a.m[3][1] = origin.y;
    a.m[3][2] = origin.z;
    return a;
}

void TestNextFrame() {
    // research/79 section 6.4: the planted ankles drawn one tick's mesh move ahead (ME3's run, 4.6 units at 400 u/s). A
    // world point sent through InNextFrame lands, in the frame the mesh moves to next, where the world point is.
    struct Case {
        Vec3 before, now;
        double yawBefore, yawNow, scale;
    };
    for (Case c : {Case{{0, 0, 0}, {5, 0, 0}, 0.0, 0.0, 1.0}, Case{{100, 50, 0}, {104, 53, 1}, 0.3, 0.38, 1.0},
             Case{{-20, 7, 3}, {-23, 9, 3}, -1.2, -1.15, 1.185}}) {
        Affine const before = Mesh(c.before, c.yawBefore, c.scale);
        Affine const now = Mesh(c.now, c.yawNow, c.scale);
        Affine const next = Mesh(c.now + (c.now - c.before), 2.0 * c.yawNow - c.yawBefore, c.scale);
        auto const nowInv = InverseAffine(now);
        auto const nextInv = InverseAffine(next);
        CHECK(nowInv.has_value() && nextInv.has_value());
        if (!nowInv || !nextInv) continue;
        Vec3 const world{37.0, -12.0, -88.0};
        auto const p = st::InNextFrame(before, now, *nowInv, world, false, 30.0, 0.5);
        CHECK(p.has_value() && Length(*p - TransformPoint(*nextInv, world)) < 1e-6);
        auto const d = st::InNextFrame(before, now, *nowInv, {1.0, 0.0, 0.0}, true, 30.0, 0.5);
        CHECK(d.has_value() && Length(*d - TransformDirection(*nextInv, {1.0, 0.0, 0.0})) < 1e-6);
        // Without a move it's this frame's.
        auto const still = st::InNextFrame(now, now, *nowInv, world, false, 30.0, 0.5);
        CHECK(still.has_value() && Length(*still - TransformPoint(*nowInv, world)) < 1e-6);
    }
    // A teleport or a cut: no prediction.
    Affine const a = Mesh({0, 0, 0}, 0.0);
    Affine const far = Mesh({500, 0, 0}, 0.0);
    Affine const turned = Mesh({0, 0, 0}, 1.0);
    CHECK(!st::InNextFrame(a, far, *InverseAffine(far), {}, false, 30.0, 0.5).has_value());
    CHECK(!st::InNextFrame(a, turned, *InverseAffine(turned), {}, false, 30.0, 0.5).has_value());
}

void TestTeleport() {
    Run run;
    for (int i = 0; i < 30; ++i) run.Tick({}, 0.0);
    run.Tick({1000.0, 0.0, 0.0}, 0.0);
    st::Output const& out = run.stepper.Last();
    CHECK(out.resets == 1);
    CHECK(Flat(out.feet[0].at - Vec3{1000.0, -12.0, 0.0}) < 1e-9);
    CHECK(out.steps == 0);
}

void TestSwingLifts() {
    // While swinging the foot is in the air, never under the floor; the toe-off pitches the heel up.
    Run run;
    Vec3 body{};
    double maxLift = 0.0;
    double minZ = 0.0;
    double maxPitch = 0.0;
    for (int i = 0; i < 360; ++i) {
        run.Tick(body, 0.0);
        body.x += 140.0 * kDt;
        for (st::Foot const& f : run.stepper.Last().feet) {
            maxLift = std::max(maxLift, f.at.z);
            minZ = std::min(minZ, f.at.z);
            maxPitch = std::max(maxPitch, f.pitch);
        }
    }
    CHECK(maxLift > 5.0 && maxLift < 25.0);
    CHECK(minZ >= -1e-9);
    CHECK(maxPitch > 0.05);
}

void TestLegGoal() {
    // A leg: hip (0) > knee (1) > ankle (2) > toe (3) ahead and under the ankle; the body faces +x.
    std::vector<Transform> pose(4);
    pose[0].translation = {0.0, 10.0, 90.0};
    pose[1].translation = {2.0, 10.0, 50.0};
    pose[2].translation = {0.0, 10.0, 9.0};
    pose[3].translation = {14.0, 10.0, 1.0};
    std::vector<int> const parents{-1, 0, 1, 2};
    ArmChain const leg{0, 1, 2};
    BodyFrame body;
    // The foot turned 90 degrees (to +y) and flat: the ankle 8 units over the sole (the toe's height under it).
    auto const goal = st::StepLegGoal(pose, parents, leg, {5.0, 20.0, 0.0}, {0.0, 1.0, 0.0}, 0.0, 0.0, body);
    CHECK(goal.has_value());
    if (goal) {
        CHECK(std::abs(goal->wrist.x - 5.0) < 1e-9 && std::abs(goal->wrist.y - 20.0) < 1e-9 && std::abs(goal->wrist.z - 8.0) < 1e-9);
        Vec3 const toe = Rotate(goal->rotation, {1.0, 0.0, 0.0});  // the base foot's forward (identity rotation)
        CHECK(std::abs(toe.y - 1.0) < 1e-9);
        CHECK(std::abs(goal->pole.y - 1.0) < 1e-9);
    }
    // Pitched toe down by 20 degrees and raised: the forward tips down, the ankle rises by the raise.
    auto const pitched = st::StepLegGoal(pose, parents, leg, {0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, 20.0 * std::numbers::pi / 180.0, 3.0, body);
    CHECK(pitched.has_value());
    if (pitched) {
        Vec3 const toe = Rotate(pitched->rotation, {1.0, 0.0, 0.0});
        CHECK(toe.z < -0.3 && toe.z > -0.36);
        CHECK(std::abs(pitched->wrist.z - 11.0) < 1e-9);
    }
    CHECK(!st::StepLegGoal(pose, parents, ArmChain{0, 1, 7}, {}, {1.0, 0.0, 0.0}, 0.0, 0.0, body).has_value());

    // The straight leg's reach (StepDrop): a hip 90 over the floor, a leg of 40.05 + 41.05; under the hip nothing to drop, 30 ahead
    // the hip comes down until the ankle is within 0.99 of the leg.
    std::vector<ArmChain> const legs{leg};
    double const length = Length(pose[1].translation - pose[0].translation) + Length(pose[2].translation - pose[1].translation);
    std::vector<Vec3> under{Vec3{0.0, 10.0, 90.0 - 0.95 * length}};
    CHECK(st::StepDrop(pose, legs, under, {0.0, 0.0, 1.0}, 20.0) == 0.0);
    std::vector<Vec3> ahead{Vec3{30.0, 10.0, 90.0 - 0.99 * length}};
    double const drop = st::StepDrop(pose, legs, ahead, {0.0, 0.0, 1.0}, 20.0);
    Vec3 const hip{0.0, 10.0, 90.0 - drop};
    CHECK(drop > 1.0 && std::abs(Length(ahead[0] - hip) - 0.99 * length) < 1e-6);
    CHECK(st::StepDrop(pose, legs, ahead, {0.0, 0.0, 1.0}, 2.0) == 2.0);  // capped
    std::vector<Vec3> across{Vec3{500.0, 10.0, 0.0}};
    CHECK(st::StepDrop(pose, legs, across, {0.0, 0.0, 1.0}, 7.0) == 7.0);  // out of reach across: all of it
}

} // namespace

int RunSteppingTests() {
    gFailures = 0;
    TestHelpers();
    TestStandStill();
    TestWalk(1.4, "walk 1.4 m/s");
    TestWalk(0.6, "slow walk 0.6 m/s");
    TestWalk(3.0, "jog 3 m/s");
    TestWalk(6.0, "run 6 m/s");
    TestStop();
    TestRealStep();
    TestTurnOnTheSpot();
    TestNoCrossing();
    TestFloor();
    TestFloorRefused();
    TestReach();
    TestNextFrame();
    TestTeleport();
    TestSwingLifts();
    TestLegGoal();
    return gFailures;
}

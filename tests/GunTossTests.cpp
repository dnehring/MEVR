// SPDX-License-Identifier: MIT
// Offline tests for the gun as a prop (research/89 section 9, core/ik/GunToss): which let-go is a toss, the flight under
// gravity, the assisted catch (a fresh squeeze within reach, never a grip held through the toss), the bounce and the rest on
// its side, the pick-up from where it lies, the return to its holster (lying too long, the player gone, the game putting it
// away), and the flip's turn.

#include "core/ik/GunToss.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/GunTossTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace gt = mevr::ik::gun_toss;
using mevr::ik::Transform;
using mevr::ik::Vec3;

constexpr double kUpm = 100.0;
constexpr double kDt = 1.0 / 90.0;

gt::Gun Pistol() {
    gt::Gun g;
    g.barrel = {1.0, 0.0, 0.0};
    g.up = {0.0, 0.0, 1.0};
    g.muzzle = {25.0, 0.0, 5.0};
    return g;
}

// A floor at z = 0.
std::optional<gt::Hit> Floor(Vec3 from, Vec3 to) {
    if (from.z >= 0.0 && to.z < 0.0) {
        double const t = from.z / (from.z - to.z);
        return gt::Hit{from + (to - from) * t, {0.0, 0.0, 1.0}};
    }
    return std::nullopt;
}

gt::Release ReleaseAt(Vec3 at, Vec3 velocity, Vec3 spin = {}) {
    gt::Release r;
    r.carrier.translation = at;
    r.handGrip = at;
    r.velocity = velocity;
    r.spin = spin;
    r.hand = 1;
    return r;
}

gt::Input HandsAt(Vec3 right, bool rightDown, Vec3 left = {0.0, 500.0, 150.0}, bool leftDown = false) {
    gt::Input in;
    in.deltaSeconds = kDt;
    in.unitsPerMeter = kUpm;
    in.hands[0] = {true, left, leftDown};
    in.hands[1] = {true, right, rightDown};
    in.player = {0.0, 0.0, 0.0};
    return in;
}

void Rules() {
    gt::Settings s;
    CHECK(!s.on);  // off by default until the headset check
    CHECK(!gt::IsToss(1.0, 200.0, s));
    CHECK(gt::IsToss(2.0, 0.0, s));
    CHECK(gt::IsToss(0.2, 720.0, s));
    CHECK(!gt::IsToss(std::nan(""), std::nan(""), s));
    gt::Segment const handle = gt::Handle(Pistol(), Transform{});
    CHECK(std::abs(gt::DistanceToSegment({0.0, 0.0, -10.0}, handle) - 10.0) < 1e-9);
    CHECK(gt::DistanceToSegment({7.5, 0.0, 1.5}, handle) < 1e-9);
}

// Thrown up 3 m/s and caught by the same hand on the way down with a fresh squeeze.
void TossAndCatch() {
    gt::Settings s;
    gt::Machine m;
    Vec3 const hand{0.0, 0.0, 150.0};
    CHECK(m.Toss(Pistol(), ReleaseAt(hand, {0.0, 0.0, 300.0}), kUpm, s));
    CHECK(!m.Toss(Pistol(), ReleaseAt(hand, {0.0, 0.0, 300.0}), kUpm, s));  // one flight at a time
    CHECK(m.OutOfHand());
    double t = 0.0;
    double peak = 0.0;
    bool caught = false;
    bool done = false;
    int caughtBy = -1;
    for (int i = 0; i < 200 && !done; ++i) {
        t += kDt;
        gt::Step const step = m.Update(HandsAt(hand, t >= 0.55), Floor, s);
        if (step.phase == gt::Phase::Flying) {
            peak = std::max(peak, step.carrier.translation.z);
        }
        if (step.event == gt::Event::Caught) {
            caught = true;
            caughtBy = step.hand;
            CHECK(t > 0.55 && t < 0.62);
            CHECK(std::abs(step.weight - 1.0) < 1e-9);
            CHECK(!m.OutOfHand());  // easing in: the hold is the hand's again
        }
        done = step.event == gt::Event::Done;
    }
    CHECK(caught);
    CHECK(caughtBy == 1);
    CHECK(done);
    CHECK(m.CurrentPhase() == gt::Phase::Held);
    // About 0.46 m above the release (v^2 / 2g).
    CHECK(peak > 190.0 && peak < 200.0);
}

// A squeeze too early (held through the gun's arrival) catches nothing: the gun falls, bounces, lies on its side; a fresh
// squeeze at it picks it up.
void HeldSqueezeMissesThenPickUp() {
    gt::Settings s;
    gt::Machine m;
    Vec3 const hand{0.0, 0.0, 150.0};
    CHECK(m.Toss(Pistol(), ReleaseAt(hand, {0.0, 0.0, 300.0}), kUpm, s));
    double t = 0.0;
    bool caught = false;
    bool bounced = false;
    bool rested = false;
    for (int i = 0; i < 400 && !rested; ++i) {
        t += kDt;
        gt::Step const step = m.Update(HandsAt(hand, t >= 0.30), Floor, s);
        caught = caught || step.event == gt::Event::Caught;
        bounced = bounced || step.event == gt::Event::Bounced;
        rested = step.event == gt::Event::Rested;
    }
    CHECK(!caught);
    CHECK(bounced);
    CHECK(rested);
    CHECK(m.CurrentPhase() == gt::Phase::Resting);
    // Settled on its side: the gun's side (barrel x up) along the floor's normal, its centre a half thickness up.
    gt::Step lying;
    for (int i = 0; i < 30; ++i) {
        lying = m.Update(HandsAt(hand, false), Floor, s);
    }
    Vec3 const side = mevr::ik::Rotate(lying.carrier.rotation, mevr::ik::Cross(Pistol().barrel, Pistol().up));
    CHECK(std::abs(side.z) > 0.99);
    Vec3 const com = mevr::ik::Apply(lying.carrier, gt::CentreOfMass(Pistol()));
    CHECK(std::abs(com.z - s.gunRadiusM * kUpm) < 0.5);
    CHECK(lying.weight == 1.0);
    // A grip held over it from before is no pick-up; a fresh one is.
    gt::Step step = m.Update(HandsAt(com, true), Floor, s);
    CHECK(step.event == gt::Event::PickedUp);
    CHECK(step.hand == 1);
}

void HeldThroughIsNoCatch() {
    gt::Settings s;
    gt::Machine m;
    Vec3 const hand{0.0, 0.0, 150.0};
    // The left hand's grip was already down as the gun left the right hand, and the gun flies right through it.
    CHECK(m.Toss(Pistol(), ReleaseAt(hand, {0.0, 0.0, 0.0}), kUpm, s));
    bool caught = false;
    for (int i = 0; i < 30; ++i) {
        gt::Step const step = m.Update(HandsAt({0.0, 300.0, 150.0}, false, {5.0, 0.0, 145.0}, true), Floor, s);
        caught = caught || step.event == gt::Event::Caught;
    }
    CHECK(!caught);
}

void TheOtherHandCatches() {
    gt::Settings s;
    gt::Machine m;
    // Tossed sideways from the right hand toward the left (1.5 m/s and a little up).
    CHECK(m.Toss(Pistol(), ReleaseAt({0.0, 0.0, 150.0}, {0.0, 150.0, 150.0}), kUpm, s));
    Vec3 const left{0.0, 40.0, 158.0};
    bool caught = false;
    int by = -1;
    double t = 0.0;
    for (int i = 0; i < 90 && !caught; ++i) {
        t += kDt;
        gt::Step const step = m.Update(HandsAt({0.0, -200.0, 150.0}, false, left, t >= 0.15), Floor, s);
        if (step.event == gt::Event::Caught) {
            caught = true;
            by = step.hand;
        }
    }
    CHECK(caught);
    CHECK(by == 0);
}

void ReturnRules() {
    gt::Settings s;
    {
        // Lying still returnS: back to its holster; the game puts it away: done.
        gt::Machine m;
        CHECK(m.Toss(Pistol(), ReleaseAt({0.0, 0.0, 20.0}, {}), kUpm, s));
        bool returned = false;
        double lyingFor = 0.0;
        for (int i = 0; i < 1000 && !returned; ++i) {
            gt::Step const step = m.Update(HandsAt({0.0, 300.0, 150.0}, false), Floor, s);
            if (m.CurrentPhase() == gt::Phase::Resting) {
                lyingFor += kDt;
            }
            returned = step.event == gt::Event::Return;
        }
        CHECK(returned);
        CHECK(lyingFor > s.returnS - 0.05 && lyingFor < s.returnS + 0.05);
        CHECK(m.CurrentPhase() == gt::Phase::Returning);
        CHECK(m.OutOfHand());
        gt::Input in = HandsAt({0.0, 300.0, 150.0}, false);
        // A squeeze at it now is no pick-up: it's on its way back.
        in.hands[1] = {true, {10.0, 0.0, 3.0}, true};
        CHECK(m.Update(in, Floor, s).event != gt::Event::PickedUp);
        in.weaponOut = false;
        gt::Step const done = m.Update(in, Floor, s);
        CHECK(done.event == gt::Event::Done);
        CHECK(m.CurrentPhase() == gt::Phase::Held);
        CHECK(!m.OutOfHand());
    }
    {
        // The player walks away from where it lies.
        gt::Machine m;
        CHECK(m.Toss(Pistol(), ReleaseAt({0.0, 0.0, 20.0}, {}), kUpm, s));
        for (int i = 0; i < 120 && m.CurrentPhase() != gt::Phase::Resting; ++i) {
            m.Update(HandsAt({0.0, 300.0, 150.0}, false), Floor, s);
        }
        CHECK(m.CurrentPhase() == gt::Phase::Resting);
        gt::Input in = HandsAt({0.0, 300.0, 150.0}, false);
        in.player = {250.0, 0.0, 0.0};
        CHECK(m.Update(in, Floor, s).event == gt::Event::Return);
    }
    {
        // Nothing under it: back to its holster after maxFlightS in the air.
        gt::Machine m;
        CHECK(m.Toss(Pistol(), ReleaseAt({0.0, 0.0, 20.0}, {}), kUpm, s));
        bool returned = false;
        for (int i = 0; i < 1000 && !returned; ++i) {
            returned = m.Update(HandsAt({0.0, 300.0, 150.0}, false), {}, s).event == gt::Event::Return;
        }
        CHECK(returned);
        CHECK(m.FlightSeconds() > s.maxFlightS - 0.05);
    }
    {
        // Put away by the game mid-flight (a cinematic, a switch): done at once.
        gt::Machine m;
        CHECK(m.Toss(Pistol(), ReleaseAt({0.0, 0.0, 150.0}, {0.0, 0.0, 200.0}), kUpm, s));
        gt::Input in = HandsAt({0.0, 300.0, 150.0}, false);
        in.weaponOut = false;
        CHECK(m.Update(in, Floor, s).event == gt::Event::Done);
        CHECK(m.CurrentPhase() == gt::Phase::Held);
    }
}

// A flip: 720 degrees a second about the gun's side; half a second turns it once, a quarter of a second half way.
void Flip() {
    gt::Settings s;
    gt::Machine m;
    double const spin = 4.0 * std::numbers::pi;
    CHECK(m.Toss(Pistol(), ReleaseAt({0.0, 0.0, 10000.0}, {}, {0.0, spin, 0.0}), kUpm, s));
    gt::Step step;
    for (int i = 0; i < 45; ++i) {
        step = m.Update(HandsAt({0.0, 300.0, 150.0}, false), Floor, s);
        if (i == 21) {
            Vec3 const half = mevr::ik::Rotate(step.carrier.rotation, Pistol().barrel);
            CHECK(half.x < -0.99);
        }
    }
    Vec3 const once = mevr::ik::Rotate(step.carrier.rotation, Pistol().barrel);
    CHECK(once.x > 0.99);
}

} // namespace

int RunGunTossTests() {
    Rules();
    TossAndCatch();
    HeldSqueezeMissesThenPickUp();
    HeldThroughIsNoCatch();
    TheOtherHandCatches();
    ReturnRules();
    Flip();
    return gFailures;
}

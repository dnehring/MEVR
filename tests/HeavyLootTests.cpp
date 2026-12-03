// SPDX-License-Identifier: MIT
// ME3's heavy weapon as loot (core/ik/HeavyLoot; the owner, 2026-12-03): let go at the back, it goes on the back; anywhere
// else, it falls from the hand; never under the trigger. The hand's velocity at the release, and the check that a dropped
// weapon stays reachable.
#include "core/ik/HeavyLoot.hpp"

#include <cmath>
#include <cstdio>

namespace {
int failures = 0;
void Check(bool ok, char const* what, int line) {
    if (!ok) { std::printf("FAIL tests/HeavyLootTests.cpp:%d: %s\n", line, what); ++failures; }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace mevr::ik;
using namespace mevr::ik::heavy_loot;

LetGoInput Held(bool grip, bool trigger = false, bool inBack = false) {
    LetGoInput in;
    in.heavyHeld = true;
    in.gripDown = grip;
    in.trigger = trigger;
    in.inBack = inBack;
    return in;
}
}  // namespace

int RunHeavyLootTests() {
    {  // Held then opened away from the back: a drop, once.
        LetGo g;
        CHECK(g.Update(Held(true)).action == LetGoAction::None);
        CHECK(g.Update(Held(false)).action == LetGoAction::Drop);
        CHECK(g.Update(Held(false)).action == LetGoAction::None);
    }
    {  // Opened at the back: on the back.
        LetGo g;
        g.Update(Held(true, false, true));
        CHECK(g.Update(Held(false, false, true)).action == LetGoAction::Stow);
    }
    {  // Where the grip opened decides, not where the hand goes next.
        LetGo g;
        g.Update(Held(true, true, true));
        LetGoStep s = g.Update(Held(false, true, true));  // opened at the back while firing
        CHECK(s.action == LetGoAction::None && s.waitsForTrigger && s.inBack);
        s = g.Update(Held(false, true, false));
        CHECK(s.action == LetGoAction::None && s.waitsForTrigger);
        CHECK(g.Update(Held(false, false, false)).action == LetGoAction::Stow);
    }
    {  // A squeeze while waiting for the trigger calls it off.
        LetGo g;
        g.Update(Held(true, true));
        g.Update(Held(false, true));
        CHECK(g.Update(Held(true, true)).action == LetGoAction::None);
        CHECK(g.Update(Held(true, false)).action == LetGoAction::None);
    }
    {  // Never held by the grip (the game's pick up put it in the hand): nothing until the grip closes once.
        LetGo g;
        CHECK(g.Update(Held(false)).action == LetGoAction::None);
        CHECK(g.Update(Held(false)).action == LetGoAction::None);
    }
    {  // Out of the hand: forgotten.
        LetGo g;
        g.Update(Held(true));
        LetGoInput away;
        away.heavyHeld = false;
        CHECK(g.Update(away).action == LetGoAction::None);
        CHECK(g.Update(Held(false)).action == LetGoAction::None);
    }
    {  // Velocity over the last 0.1 s: 1 m/s along +X at 90 Hz.
        HandVelocity v;
        CHECK(!v.Velocity());
        for (int i = 0; i < 30; ++i) {
            v.Add(1.0 / 90.0, Vec3{i / 90.0, 1.0, 0.0});
        }
        auto const vel = v.Velocity();
        CHECK(vel && std::abs(vel->x - 1.0) < 1e-6 && std::abs(vel->y) < 1e-9);
        v.Reset();
        CHECK(!v.Velocity());
    }
    {  // A slow tick (one sample past the window) still gives a velocity.
        HandVelocity v;
        v.Add(0.0, Vec3{0.0, 0.0, 0.0});
        v.Add(0.25, Vec3{0.5, 0.0, 0.0});
        auto const vel = v.Velocity();
        CHECK(vel && std::abs(vel->x - 2.0) < 1e-6);
    }
    {  // The cap keeps the direction.
        Vec3 const c = CapSpeed(Vec3{6.0, 8.0, 0.0}, 5.0);
        CHECK(std::abs(Length(c) - 5.0) < 1e-9 && std::abs(c.x / c.y - 0.75) < 1e-9);
        Vec3 const slow = CapSpeed(Vec3{1.0, 0.0, 0.0}, 5.0);
        CHECK(slow.x == 1.0);
    }
    {  // Settling: in the air, at rest on the floor, through it, too high, still falling.
        SettleInput in;
        in.floorZ = 0.0;
        in.z = 50.0;
        in.ageS = 0.5;
        in.falling = true;
        CHECK(Settle(in).verdict == Verdict::Watching);
        in.falling = false;
        in.z = 10.0;
        CHECK(Settle(in).verdict == Verdict::Settled);
        in.z = 150.0;  // a table: still reachable
        CHECK(Settle(in).verdict == Verdict::Settled);
        in.z = 250.0;  // on top of a tall prop
        CHECK(Settle(in).verdict == Verdict::Rescue);
        in.z = -120.0;  // under the floor, at rest or not
        CHECK(Settle(in).verdict == Verdict::Rescue);
        in.falling = true;
        CHECK(Settle(in).verdict == Verdict::Rescue);
        in.z = 30.0;
        in.ageS = 5.0;
        CHECK(Settle(in).verdict == Verdict::Rescue);
    }
    std::printf("heavy loot: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures;
}

// SPDX-License-Identifier: MIT
// The holsters' grab buffer (core/ik/BodySlots, Input::grabBufferS; research/19 section 14, 2026-11-26): with the grip
// holding the gun, a squeeze just after the hand left a slot, or one begun just before it got there and still held, takes
// that slot's gun; never a slot the gun was just put away in. A squeeze with nothing in hand reaches while it is held.
#include "core/ik/BodySlots.hpp"

#include <cmath>
#include <cstdio>

namespace {
int failures = 0;
void Check(bool ok, char const* what, int line) {
    if (!ok) { std::printf("FAIL tests/HolsterGrabBufferTests.cpp:%d: %s\n", line, what); ++failures; }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace mevr::ik::body_slots;

// Two slots: 0 the pistol at the hip (r 0.14), 1 the assault rifle over the shoulder (r 0.20); 2-4 off. A 90 Hz tick.
Input Base(double d0, double d1) {
    Input in;
    in.distance = {d0, d1, -1.0, -1.0, -1.0};
    in.radius = {0.14, 0.20, 0.13, 0.20, 0.12};
    in.weapon = {Weapon::Pistol, Weapon::AssaultRifle, Weapon::None, Weapon::None, Weapon::None};
    in.available = {true, true, false, false, false};
    in.gripHolds = true;
    in.releaseGrace = 0.2;
    in.deltaSeconds = 1.0 / 90.0;
    in.grabBufferS = 0.2;
    return in;
}

// Steps until `seconds` have passed (the same input each tick); returns the last step with an action, if any.
Step Run(Machine& m, Input const& in, double seconds) {
    Step last;
    for (double t = 0.0; t < seconds - 1e-9; t += in.deltaSeconds) {
        Step const s = m.Update(in);
        if (s.action != Action::None) {
            last = s;
        }
    }
    return last;
}
}  // namespace

int RunHolsterGrabBufferTests() {
    // Late: the hand at the hip's edge, out again, and the squeeze 0.1 s after it left: the pistol, from that slot.
    {
        Machine m;
        Input in = Base(0.13, 1.0);
        Run(m, in, 0.2);
        CHECK(m.InSlot() == 0);
        in.distance[0] = 0.25;  // past radius + margin: out
        Step s = m.Update(in);
        CHECK(s.left == 0 && m.InSlot() == -1);
        Run(m, in, 0.09);
        in.gripDown = in.newSqueeze = true;
        s = m.Update(in);
        CHECK(s.action == Action::Draw && s.slot == 0 && s.weapon == Weapon::Pistol);
        CHECK(s.buffered == Step::Buffered::Late && s.bufferedS > 0.08 && s.bufferedS < 0.13);
        CHECK(m.CurrentPhase() == Phase::Grab);
        // Kept squeezed, it's carried as any draw: let go away from the slot and it goes back after the grace.
        in.newSqueeze = false;
        in.held = Weapon::Pistol;
        Run(m, in, 0.5);
        in.gripDown = false;
        CHECK(m.Update(in).action == Action::ReturnArmed);
    }
    // Late, but too late (0.3 s after the hand left): nothing drawn, and far from every slot it isn't a miss either.
    {
        Machine m;
        Input in = Base(0.13, 1.0);
        Run(m, in, 0.2);
        in.distance[0] = 0.25;
        Run(m, in, 0.3);
        in.gripDown = in.newSqueeze = true;
        Step const s = m.Update(in);
        CHECK(s.action == Action::None && s.buffered == Step::Buffered::None);
    }
    // Early: the squeeze begins 5 cm short of the slot, and the hand gets there 0.1 s later with the grip still held.
    {
        Machine m;
        Input in = Base(0.24, 1.0);
        Run(m, in, 0.2);
        in.gripDown = in.newSqueeze = true;
        Step s = m.Update(in);
        CHECK(s.action == Action::None);  // 0.24 m: beyond the near margin too
        in.newSqueeze = false;
        Run(m, in, 0.09);
        in.distance[0] = 0.12;
        s = m.Update(in);
        CHECK(s.entered == 0 && s.action == Action::Draw && s.weapon == Weapon::Pistol);
        CHECK(s.buffered == Step::Buffered::Early && s.bufferedS > 0.08 && s.bufferedS < 0.13);
    }
    // The reach (2026-12-01): with nothing in hand, a fist held for 1.5 s on the way still draws on arrival; past a
    // slot whose weapon isn't carried (refused) it goes on reaching and draws at the next.
    {
        Machine m;
        Input in = Base(0.24, 1.0);
        m.Update(in);
        in.gripDown = in.newSqueeze = true;
        m.Update(in);
        in.newSqueeze = false;
        Run(m, in, 1.5);
        in.distance[0] = 0.12;
        Step const s = m.Update(in);
        CHECK(s.entered == 0 && s.action == Action::Draw && s.weapon == Weapon::Pistol && s.buffered == Step::Buffered::Early);

        Machine r;
        Input ri = Base(0.24, 1.0);
        ri.available[1] = false;
        r.Update(ri);
        ri.gripDown = ri.newSqueeze = true;
        r.Update(ri);
        ri.newSqueeze = false;
        Run(r, ri, 0.5);
        ri.distance[1] = 0.10;
        CHECK(r.Update(ri).action == Action::Unavailable);
        Run(r, ri, 0.3);
        ri.distance[1] = 1.0;
        Run(r, ri, 0.3);
        ri.distance[0] = 0.12;
        CHECK(r.Update(ri).action == Action::Draw);
    }
    // A squeeze that took hold of a gun that's out has no reach: the buffer's 0.2 s, then nothing. And a grip that opened
    // on the way: nothing.
    {
        Machine m;
        Input in = Base(0.24, 1.0);
        in.held = Weapon::Pistol;
        in.available[1] = true;
        m.Update(in);
        in.gripDown = in.newSqueeze = true;
        m.Update(in);
        in.newSqueeze = false;
        Run(m, in, 0.3);
        in.distance[1] = 0.12;
        CHECK(m.Update(in).action == Action::None);

        Machine open;
        Input in2 = Base(0.24, 1.0);
        open.Update(in2);
        in2.gripDown = in2.newSqueeze = true;
        open.Update(in2);
        in2.newSqueeze = false;
        in2.gripDown = false;
        open.Update(in2);
        in2.distance[0] = 0.12;
        CHECK(open.Update(in2).action == Action::None);
    }
    // Holstered at the hip, then a squeeze as the hand leaves: not drawn again from there.
    {
        Machine m;
        Input in = Base(0.6, 1.0);
        in.held = Weapon::Pistol;
        in.gripDown = in.newSqueeze = true;
        m.Update(in);  // taking the gun that's out
        in.newSqueeze = false;
        Run(m, in, 0.3);
        in.distance[0] = 0.10;
        Run(m, in, 0.1);
        CHECK(m.InSlot() == 0);
        in.gripDown = false;
        Step s = m.Update(in);
        CHECK(s.action == Action::Holster && s.slot == 0);
        in.held = Weapon::None;
        in.distance[0] = 0.25;
        Run(m, in, 0.05);
        in.gripDown = in.newSqueeze = true;
        s = m.Update(in);
        CHECK(s.action != Action::Draw && s.buffered == Step::Buffered::None);
        // A new visit forgets it: in and out again, and a late squeeze draws.
        in.gripDown = false;
        in.newSqueeze = false;
        m.Update(in);
        in.distance[0] = 0.10;
        Run(m, in, 0.1);
        in.distance[0] = 0.25;
        Run(m, in, 0.05);
        in.gripDown = in.newSqueeze = true;
        s = m.Update(in);
        CHECK(s.action == Action::Draw && s.buffered == Step::Buffered::Late);
    }
    // Carrying the pistol (the grip held for long) into the rifle's slot: no draw, early or otherwise.
    {
        Machine m;
        Input in = Base(0.10, 1.0);
        Run(m, in, 0.1);
        in.gripDown = in.newSqueeze = true;
        CHECK(m.Update(in).action == Action::Draw);
        in.newSqueeze = false;
        in.held = Weapon::Pistol;
        in.distance[0] = 0.6;
        Run(m, in, 1.0);
        in.distance[1] = 0.10;
        CHECK(Run(m, in, 0.3).action == Action::None);
    }
    // A let-go pistol taken again just before the hand reached the rifle's slot: the rifle (a switch), on arrival.
    {
        Machine m;
        Input in = Base(0.6, 0.5);
        in.held = Weapon::Pistol;
        in.gripDown = in.newSqueeze = true;
        m.Update(in);
        in.newSqueeze = false;
        Run(m, in, 0.2);
        in.gripDown = false;
        CHECK(m.Update(in).action == Action::ReturnArmed);
        in.gripDown = in.newSqueeze = true;
        CHECK(m.Update(in).action == Action::ReturnCancelled);
        in.newSqueeze = false;
        in.distance[1] = 0.15;
        Step const s = m.Update(in);
        CHECK(s.action == Action::Draw && s.weapon == Weapon::AssaultRifle && s.buffered == Step::Buffered::Early);
    }
    // grabBufferS = 0: only a squeeze inside a slot, as before.
    {
        Machine m;
        Input in = Base(0.13, 1.0);
        in.grabBufferS = 0.0;
        Run(m, in, 0.2);
        in.distance[0] = 0.25;
        Run(m, in, 0.05);
        in.gripDown = in.newSqueeze = true;
        CHECK(m.Update(in).action == Action::None);
        in.newSqueeze = false;
        in.distance[0] = 0.10;
        CHECK(m.Update(in).action == Action::None);
    }
    // The old mapping (gripHolds off) has no buffer: its squeeze away from a slot is RB to the game.
    {
        Machine m;
        Input in = Base(0.13, 1.0);
        in.gripHolds = false;
        Run(m, in, 0.2);
        in.distance[0] = 0.25;
        Run(m, in, 0.05);
        in.gripDown = in.newSqueeze = true;
        CHECK(m.Update(in).action == Action::None);
    }
    return failures;
}

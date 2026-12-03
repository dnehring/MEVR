// SPDX-License-Identifier: MIT
// The heavy weapon off the back with both hands (core/ik/BodySlots BackGrab; the owner, 2026-12-03): both hands at their
// shoulders' zones, both grips closed within the window, draw once; while both hands are there the pair owns the grips
// (the right hand's shoulder slot draws nothing: Input::claimed).
#include "core/ik/BodySlots.hpp"

#include <cstdio>

namespace {
int failures = 0;
void Check(bool ok, char const* what, int line) {
    if (!ok) { std::printf("FAIL tests/HeavyBackGrabTests.cpp:%d: %s\n", line, what); ++failures; }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace mevr::ik::body_slots;

constexpr double kTick = 1.0 / 90.0;

BackGrabInput Pair(double rightDistance, double leftDistance, bool rightGrip, bool leftGrip) {
    BackGrabInput in;
    in.right = {true, rightDistance, 0.24, rightGrip};
    in.left = {true, leftDistance, 0.24, leftGrip};
    in.carried = true;
    in.deltaSeconds = kTick;
    return in;
}

// Ticks for `seconds` with the same input; true if any tick drew.
bool Run(BackGrab& grab, BackGrabInput const& in, double seconds) {
    bool drew = false;
    for (double t = 0.0; t < seconds - 1e-9; t += kTick) {
        drew = grab.Update(in).draw || drew;
    }
    return drew;
}
}  // namespace

int RunHeavyBackGrabTests() {
    // Both hands back, both grips together: one draw, not again while held.
    {
        BackGrab grab;
        CHECK(!Run(grab, Pair(0.1, 0.1, false, false), 0.2));
        BackGrabStep const s = grab.Update(Pair(0.1, 0.1, true, true));
        CHECK(s.draw && s.claims && s.apartS < 1e-9);
        CHECK(!Run(grab, Pair(0.1, 0.1, true, true), 0.5));
        // Both let go and squeeze again: another draw.
        grab.Update(Pair(0.1, 0.1, false, false));
        CHECK(Run(grab, Pair(0.1, 0.1, true, true), 0.1));
    }
    // The right grip first, the left 0.3 s later: drawn (within the 0.5 s window), apart about 0.3 s.
    {
        BackGrab grab;
        Run(grab, Pair(0.1, 0.1, true, false), 0.3);
        BackGrabStep const s = grab.Update(Pair(0.1, 0.1, true, true));
        CHECK(s.draw && s.apartS > 0.28 && s.apartS < 0.33);
    }
    // The left grip 0.8 s after the right: too far apart, nothing; open both and squeeze together: drawn.
    {
        BackGrab grab;
        Run(grab, Pair(0.1, 0.1, true, false), 0.8);
        CHECK(!Run(grab, Pair(0.1, 0.1, true, true), 0.3));
        grab.Update(Pair(0.1, 0.1, false, false));
        CHECK(Run(grab, Pair(0.1, 0.1, true, true), 0.05));
    }
    // Only one hand at the back: no draw, no claim (the shoulder slot draws as before).
    {
        BackGrab grab;
        BackGrabStep const s = grab.Update(Pair(0.1, 0.6, true, true));
        CHECK(!s.draw && !s.claims && s.rightIn && !s.leftIn);
    }
    // A fist closed 0.2 s before the hand got there (the buffer, 0.3 s) still arms; one closed 0.6 s before doesn't.
    {
        BackGrab grab;
        Run(grab, Pair(0.1, 0.6, true, true), 0.2);
        CHECK(grab.Update(Pair(0.1, 0.1, true, true)).draw);
        BackGrab late;
        Run(late, Pair(0.1, 0.6, true, true), 0.6);
        CHECK(!late.Update(Pair(0.1, 0.1, true, true)).draw);
    }
    // No heavy weapon carried, or it is already out: nothing, no claim.
    {
        BackGrab grab;
        BackGrabInput in = Pair(0.1, 0.1, true, true);
        in.carried = false;
        BackGrabStep s = grab.Update(in);
        CHECK(!s.draw && !s.claims);
        in.carried = true;
        in.held = true;
        s = grab.Update(in);
        CHECK(!s.draw && !s.claims);
    }
    // Drawn, then "held" for a few ticks and false again for a tick before it is in hand (ME3 switching away from a rifle):
    // the squeeze that drew it doesn't draw again (it did six times in 0.1 s on the fixture, 2026-12-03); a new one does.
    {
        BackGrab grab;
        CHECK(grab.Update(Pair(0.1, 0.1, true, true)).draw);
        BackGrabInput held = Pair(0.1, 0.1, true, true);
        held.held = true;
        CHECK(!Run(grab, held, 0.05));
        CHECK(!Run(grab, Pair(0.1, 0.1, true, true), 0.5));
        grab.Update(Pair(0.1, 0.1, false, false));
        CHECK(grab.Update(Pair(0.1, 0.1, true, true)).draw);
    }
    // The left hand untracked behind the back: not in its zone.
    {
        BackGrab grab;
        BackGrabInput in = Pair(0.1, 0.1, true, true);
        in.left.tracked = false;
        CHECK(!grab.Update(in).draw);
    }
    // The zones are the shoulder slots' places, a little larger.
    {
        Layout const layout = DefaultLayout();
        Slot const right = BackGrabZone(layout, false);
        Slot const left = BackGrabZone(layout, true);
        CHECK(right.offset.x > 0.0 && left.offset.x < 0.0 && right.offset.z < 0.0 && left.offset.z < 0.0);
        CHECK(right.radius > layout.slots[1].radius && left.radius > layout.slots[3].radius);
    }
    // The cue: three pulses, the first at once, then one every kBackCueGapS; nothing after; a Reset stops it.
    {
        PulseTrain train;
        CHECK(!train.Step(kTick));
        train.Start(kBackCuePulses, kBackCueGapS);
        int pulses = 0;
        double firstAt = -1.0, lastAt = -1.0;
        for (int i = 0; i < 90; ++i) {
            if (train.Step(kTick)) {
                ++pulses;
                lastAt = i * kTick;
                if (firstAt < 0.0) firstAt = lastAt;
            }
        }
        CHECK(pulses == 3 && firstAt == 0.0);
        CHECK(lastAt > 2.0 * kBackCueGapS - kTick && lastAt < 2.0 * kBackCueGapS + 2.0 * kTick);
        train.Start(kBackCuePulses, kBackCueGapS);
        CHECK(train.Step(kTick));
        train.Reset();
        CHECK(!train.Running() && !train.Step(1.0));
        CHECK(BackCue(0.5).amplitude > 0.0f && BackCue(0.0).amplitude == 0.0f);
    }
    // The slot machine: a claimed squeeze at the rifle's shoulder slot draws nothing, an unclaimed one draws.
    {
        Input in;
        in.distance = {-1.0, 0.05, -1.0, -1.0, -1.0};
        in.radius = {0.14, 0.20, 0.14, 0.20, 0.12};
        in.weapon = {Weapon::Pistol, Weapon::AssaultRifle, Weapon::None, Weapon::None, Weapon::None};
        in.available = {true, true, false, false, false};
        in.gripHolds = true;
        in.deltaSeconds = kTick;
        Machine m;
        m.Update(in);
        in.claimed = true;
        in.gripDown = in.newSqueeze = true;
        CHECK(m.Update(in).action == Action::None);
        in.newSqueeze = false;
        CHECK(m.Update(in).action == Action::None);  // still held, still claimed: no reach for the slot
        in.gripDown = false;
        in.claimed = false;
        CHECK(m.Update(in).action == Action::None);  // the release returns nothing: nothing was drawn
        in.gripDown = in.newSqueeze = true;
        CHECK(m.Update(in).action == Action::Draw);
    }
    return failures;
}

// SPDX-License-Identifier: MIT
// Offline tests for biotics by gesture (core/vr/BioticGestures, research/88): the lift, the pull and the shield's detectors,
// the push's place among them (the switch gate and the cooldown), and each game's assignment of powers to gestures.

#include "core/vr/BioticGestures.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/BioticGestureTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace bio = mevr::vr::biotics;

constexpr double kTick = 1.0 / 90.0;
// The palm up for the left grip: +X (out of the palm) turned onto +Y, 90 degrees about Z.
constexpr XrQuaternionf kPalmUp{0.0f, 0.0f, 0.70710678f, 0.70710678f};
constexpr XrQuaternionf kPalmSide{0.0f, 0.0f, 0.0f, 1.0f};
// The palm down: +X turned onto -Y, -90 degrees about Z.
constexpr XrQuaternionf kPalmDown{0.0f, 0.0f, -0.70710678f, 0.70710678f};
XrPosef const kHead{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.70f, 0.0f}};  // looking along -Z

struct Run {
    bio::State state;
    bio::Settings settings;
    double time = 0.0;
    std::vector<bio::Gesture> fired;
    std::vector<bio::Gesture> refused;
    std::vector<bio::Gesture> unfocused;
    bool focus = true;  // the left trigger held (the biotic focus)
    float pushProgress = 0.0f;  // the push's own detector's progress (core/vr/PowerWheel's Push::progress)
    std::uint16_t live = (1u << bio::kGestures) - 1u;  // the gestures with a power (Input::live)
    std::vector<bio::Gesture> unassigned;
    std::array<int, bio::kGestures> builtTicks{};      // ticks each gesture was the wind-up
    int graced = 0;             // casts on the grace (the trigger or the fist let go partway)
    float releasedS = 0.0f;     // the last such cast's
    // The wind-up seen before the first cast: the gesture building furthest, its peak, and the ticks it was seen.
    bio::Gesture building = bio::Gesture::None;
    float buildingPeak = 0.0f;
    int buildingTicks = 0;

    bio::Step Tick(XrVector3f hand, XrQuaternionf palm, float grip = 0.0f, bool push = false, bool gripFree = true) {
        bio::Input in;
        in.time = time;
        in.tracked = true;
        in.hand = {palm, hand};
        in.head = kHead;
        in.grip = grip;
        in.gripFree = gripFree;
        in.pushFired = push;
        in.pushProgress = pushProgress;
        in.focus = focus;
        in.live = live;
        bio::Step const step = bio::StepGestures(state, in, settings);
        if (step.unassigned != bio::Gesture::None) unassigned.push_back(step.unassigned);
        if (int const i = bio::Index(step.building); i >= 0) ++builtTicks[static_cast<std::size_t>(i)];
        if (step.graced) {
            ++graced;
            releasedS = step.releasedS;
        }
        if (fired.empty() && step.building != bio::Gesture::None && step.fired == bio::Gesture::None) {
            if (step.progress > buildingPeak) {
                buildingPeak = step.progress;
                building = step.building;
            }
            ++buildingTicks;
        }
        if (step.fired != bio::Gesture::None) fired.push_back(step.fired);
        if (step.refused != bio::Gesture::None) refused.push_back(step.refused);
        if (step.unfocused != bio::Gesture::None) unfocused.push_back(step.unfocused);
        time += kTick;
        return step;
    }
    // Holds the hand still for `seconds`.
    void Hold(XrVector3f hand, XrQuaternionf palm, double seconds, float grip = 0.0f) {
        for (double t = 0.0; t < seconds; t += kTick) Tick(hand, palm, grip);
    }
    // Moves the hand in a straight line at constant speed over `seconds`.
    void Move(XrVector3f from, XrVector3f to, XrQuaternionf palm, double seconds) {
        int const n = std::max(1, static_cast<int>(seconds / kTick));
        for (int i = 1; i <= n; ++i) {
            float const k = static_cast<float>(i) / static_cast<float>(n);
            Tick({from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k, from.z + (to.z - from.z) * k}, palm);
        }
    }
    int Count(bio::Gesture g) const {
        int n = 0;
        for (auto f : fired) n += f == g ? 1 : 0;
        return n;
    }
};

void TestLift() {
    // Low with the palm up (0.5 m under the eyes), raised 0.30 m in 0.2 s (1.5 m/s): one lift.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        r.Hold({-0.2f, 1.5f, -0.3f}, kPalmUp, 0.3);
        CHECK(r.Count(bio::Gesture::Lift) == 1);
        CHECK(r.fired.size() == 1);
    }
    // The palm sideways: a raise, not a lift.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmSide, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmSide, 0.2);
        CHECK(r.fired.empty());
    }
    // Slow (0.5 m/s): nothing.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.6);
        CHECK(r.fired.empty());
    }
    // Starting at the chest (0.2 m under the eyes): not low enough.
    {
        Run r;
        r.Hold({-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.5f, -0.3f}, {-0.2f, 1.8f, -0.3f}, kPalmUp, 0.2);
        CHECK(r.fired.empty());
    }
    // A fist: no lift, the fist layer's lift.
    {
        Run r;
        for (int i = 0; i < 20; ++i) r.Tick({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.8f);
        for (int i = 1; i <= 18; ++i) r.Tick({-0.2f, 1.2f + 0.3f * static_cast<float>(i) / 18.0f, -0.3f}, kPalmUp, 0.8f);
        CHECK(r.Count(bio::Gesture::Lift) == 0);
        CHECK(r.Count(bio::Gesture::FistLift) == 1);
    }
    // Two lifts need the hand to slow between them, and the cooldown.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.5f, -0.3f}, {-0.2f, 1.2f, -0.3f}, kPalmUp, 0.4);
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.3);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        CHECK(r.Count(bio::Gesture::Lift) == 2);
    }
}

void TestPull() {
    // The arm out (0.5 m ahead), yanked in 0.35 m in 0.15 s (2.3 m/s): one pull.
    {
        Run r;
        r.Hold({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.2);
        r.Move({-0.15f, 1.4f, -0.5f}, {-0.15f, 1.4f, -0.15f}, kPalmSide, 0.15);
        r.Hold({-0.15f, 1.4f, -0.15f}, kPalmSide, 0.3);
        CHECK(r.Count(bio::Gesture::Pull) == 1);
        CHECK(r.fired.size() == 1);
    }
    // The arm only half out (0.25 m): nothing.
    {
        Run r;
        r.Hold({-0.15f, 1.4f, -0.25f}, kPalmSide, 0.2);
        r.Move({-0.15f, 1.4f, -0.25f}, {-0.15f, 1.4f, 0.05f}, kPalmSide, 0.12);
        CHECK(r.fired.empty());
    }
    // The arm dropped fast (mostly down): no pull.
    {
        Run r;
        r.Hold({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.2);
        r.Move({-0.15f, 1.4f, -0.5f}, {-0.15f, 0.9f, -0.15f}, kPalmSide, 0.15);
        CHECK(r.Count(bio::Gesture::Pull) == 0);
    }
    // A push, then the hand comes back fast: the push casts, the return is no pull.
    {
        Run r;
        r.Hold({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.1);
        r.Tick({-0.15f, 1.4f, -0.55f}, kPalmSide, 0.0f, true);
        r.Move({-0.15f, 1.4f, -0.55f}, {-0.15f, 1.4f, -0.15f}, kPalmSide, 0.15);
        CHECK(r.Count(bio::Gesture::Push) == 1);
        CHECK(r.Count(bio::Gesture::Pull) == 0);
        CHECK(!r.refused.empty() && r.refused.back() == bio::Gesture::Pull);
    }
}

void TestFocus() {
    // Without the trigger held (the biotic focus) a lift, a pull and a push don't cast, and say so.
    {
        Run r;
        r.focus = false;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        CHECK(r.fired.empty());
        CHECK(!r.unfocused.empty() && r.unfocused.front() == bio::Gesture::Lift);
    }
    {
        Run r;
        r.focus = false;
        r.Hold({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.2);
        r.Tick({-0.15f, 1.4f, -0.55f}, kPalmSide, 0.0f, true);
        CHECK(r.fired.empty());
        CHECK(!r.unfocused.empty() && r.unfocused.back() == bio::Gesture::Push);
    }
    // The trigger pulled only at the end of the motion: not held through it, no cast.
    {
        Run r;
        r.focus = false;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.4f, -0.3f}, kPalmUp, 0.13);
        r.focus = true;
        r.Move({-0.2f, 1.4f, -0.3f}, {-0.2f, 1.45f, -0.3f}, kPalmUp, 0.03);
        CHECK(r.Count(bio::Gesture::Lift) == 0);
    }
    // Pulled as the motion starts: cast.
    {
        Run r;
        r.focus = false;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.focus = true;
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        CHECK(r.Count(bio::Gesture::Lift) == 1);
    }
    // bioticTrigger = 0: no trigger needed.
    {
        Run r;
        r.focus = false;
        r.settings.requireTrigger = false;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        CHECK(r.Count(bio::Gesture::Lift) == 1);
    }
    // The shield needs no trigger.
    {
        Run r;
        r.focus = false;
        XrVector3f const chest = bio::ShieldCentre(kHead, r.settings);
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold(chest, kPalmSide, 0.25, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
    }
    CHECK(bio::NeedsFocus(bio::Gesture::Slam) && !bio::NeedsFocus(bio::Gesture::Shield));
}

void TestSlam() {
    // High (at the eyes) with the palm down, brought down 0.5 m in 0.25 s (2 m/s): one slam, no pull.
    {
        Run r;
        r.Hold({-0.2f, 1.7f, -0.35f}, kPalmDown, 0.2);
        r.Move({-0.2f, 1.7f, -0.35f}, {-0.2f, 1.2f, -0.35f}, kPalmDown, 0.25);
        r.Hold({-0.2f, 1.2f, -0.35f}, kPalmDown, 0.3);
        CHECK(r.Count(bio::Gesture::Slam) == 1);
        CHECK(r.fired.size() == 1);
    }
    // The palm up coming down (a lift's hand going back): no slam.
    {
        Run r;
        r.Hold({-0.2f, 1.7f, -0.35f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.7f, -0.35f}, {-0.2f, 1.2f, -0.35f}, kPalmUp, 0.25);
        CHECK(r.fired.empty());
    }
    // From the chest (0.3 m under the eyes): not high enough.
    {
        Run r;
        r.Hold({-0.2f, 1.4f, -0.35f}, kPalmDown, 0.2);
        r.Move({-0.2f, 1.4f, -0.35f}, {-0.2f, 0.9f, -0.35f}, kPalmDown, 0.25);
        CHECK(r.fired.empty());
    }
    // Slow (0.8 m/s): nothing.
    {
        Run r;
        r.Hold({-0.2f, 1.7f, -0.35f}, kPalmDown, 0.2);
        r.Move({-0.2f, 1.7f, -0.35f}, {-0.2f, 1.2f, -0.35f}, kPalmDown, 0.6);
        CHECK(r.fired.empty());
    }
    // A lift, then the hand turned palm down and brought back down at once: the lift, and the slam held back.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.35f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.35f}, {-0.2f, 1.65f, -0.35f}, kPalmUp, 0.2);
        r.Tick({-0.2f, 1.65f, -0.35f}, kPalmDown);
        r.Move({-0.2f, 1.65f, -0.35f}, {-0.2f, 1.2f, -0.35f}, kPalmDown, 0.2);
        CHECK(r.Count(bio::Gesture::Lift) == 1);
        CHECK(r.Count(bio::Gesture::Slam) == 0);
    }
}

// Moves a fist (the grip held) in a straight line.
void MoveFist(Run& r, XrVector3f from, XrVector3f to, XrQuaternionf palm, double seconds, bool gripFree = true) {
    int const n = std::max(1, static_cast<int>(seconds / kTick));
    for (int i = 1; i <= n; ++i) {
        float const k = static_cast<float>(i) / static_cast<float>(n);
        r.Tick({from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k, from.z + (to.z - from.z) * k}, palm, 0.9f, false, gripFree);
    }
}
void HoldFist(Run& r, XrVector3f at, XrQuaternionf palm, double seconds, bool gripFree = true) {
    for (double t = 0.0; t < seconds; t += kTick) r.Tick(at, palm, 0.9f, false, gripFree);
}

void TestFist() {
    // The fist punch: the push with the grip held.
    {
        Run r;
        HoldFist(r, {-0.15f, 1.4f, -0.4f}, kPalmSide, 0.2);
        r.Tick({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.9f, true);
        CHECK(r.Count(bio::Gesture::FistPush) == 1);
        CHECK(r.Count(bio::Gesture::Push) == 0);
    }
    // The fist yank.
    {
        Run r;
        HoldFist(r, {-0.15f, 1.4f, -0.5f}, kPalmSide, 0.2);
        MoveFist(r, {-0.15f, 1.4f, -0.5f}, {-0.15f, 1.4f, -0.15f}, kPalmSide, 0.15);
        CHECK(r.Count(bio::Gesture::FistPull) == 1);
        CHECK(r.Count(bio::Gesture::Pull) == 0);
    }
    // The fist slam, the palm sideways (a hammer fist): no palm rule for a fist.
    {
        Run r;
        HoldFist(r, {-0.2f, 1.7f, -0.35f}, kPalmSide, 0.2);
        MoveFist(r, {-0.2f, 1.7f, -0.35f}, {-0.2f, 1.2f, -0.35f}, kPalmSide, 0.25);
        CHECK(r.Count(bio::Gesture::FistSlam) == 1);
        CHECK(r.fired.size() == 1);
    }
    // The open hand with the palm sideways, the same motion: no slam (the open slam needs the palm down).
    {
        Run r;
        r.Hold({-0.2f, 1.7f, -0.35f}, kPalmSide, 0.2);
        r.Move({-0.2f, 1.7f, -0.35f}, {-0.2f, 1.2f, -0.35f}, kPalmSide, 0.25);
        CHECK(r.fired.empty());
    }
    // The grip closed midway through a lift: neither layer.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.3f, -0.3f}, kPalmUp, 0.07);
        MoveFist(r, {-0.2f, 1.3f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.13);
        CHECK(r.fired.empty());
    }
    // A fist whose squeeze something else took (ME1's grenade, the foregrip): nothing.
    {
        Run r;
        HoldFist(r, {-0.2f, 1.7f, -0.35f}, kPalmSide, 0.2, false);
        MoveFist(r, {-0.2f, 1.7f, -0.35f}, {-0.2f, 1.2f, -0.35f}, kPalmSide, 0.25, false);
        CHECK(r.fired.empty());
    }
    // With the trigger held, a squeeze on the chest makes a fist: no shield.
    {
        Run r;
        XrVector3f const chest = bio::ShieldCentre(kHead, r.settings);
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold(chest, kPalmSide, 0.2, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 0);
    }
    // Without the trigger a fist motion casts nothing.
    {
        Run r;
        r.focus = false;
        HoldFist(r, {-0.2f, 1.7f, -0.35f}, kPalmSide, 0.2);
        MoveFist(r, {-0.2f, 1.7f, -0.35f}, {-0.2f, 1.2f, -0.35f}, kPalmSide, 0.25);
        CHECK(r.fired.empty());
    }
    // A punch from low that rises on its way (0.4 m forward, 0.2 m up in 0.15 s: fast enough for the lift): the punch, no
    // fist lift (the owner's ME1 session, 2026-11-25: 15 of 16 Stasis casts were punches caught as the fist lift).
    {
        Run r;
        HoldFist(r, {-0.15f, 1.2f, -0.2f}, kPalmSide, 0.3);
        MoveFist(r, {-0.15f, 1.2f, -0.2f}, {-0.15f, 1.4f, -0.6f}, kPalmSide, 0.15);
        r.Tick({-0.15f, 1.4f, -0.62f}, kPalmSide, 0.9f, true);
        CHECK(r.Count(bio::Gesture::FistLift) == 0);
        CHECK(r.Count(bio::Gesture::FistPush) == 1);
    }
    // A punch from high that falls on its way (0.45 m forward, 0.3 m down in 0.2 s): the punch, no fist slam.
    {
        Run r;
        HoldFist(r, {-0.15f, 1.7f, -0.2f}, kPalmSide, 0.3);
        MoveFist(r, {-0.15f, 1.7f, -0.2f}, {-0.15f, 1.4f, -0.65f}, kPalmSide, 0.2);
        r.Tick({-0.15f, 1.4f, -0.67f}, kPalmSide, 0.9f, true);
        CHECK(r.Count(bio::Gesture::FistSlam) == 0);
        CHECK(r.Count(bio::Gesture::FistPush) == 1);
    }
    // A fist lift that drifts forward a little (0.3 m up, 0.08 m forward): still the lift.
    {
        Run r;
        HoldFist(r, {-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        MoveFist(r, {-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.38f}, kPalmUp, 0.2);
        CHECK(r.Count(bio::Gesture::FistLift) == 1);
    }
    // The open hand's lift the same: a palm-up hand swept forward and up is no lift.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.2f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.2f}, {-0.2f, 1.45f, -0.65f}, kPalmUp, 0.18);
        CHECK(r.Count(bio::Gesture::Lift) == 0);
    }
    CHECK(bio::IsFist(bio::Gesture::FistPull) && !bio::IsFist(bio::Gesture::Pull));
    CHECK(bio::Fisted(bio::Gesture::Slam) == bio::Gesture::FistSlam && bio::Fisted(bio::Gesture::Shield) == bio::Gesture::Shield);
}

void TestShield() {
    bio::Settings const s;
    XrVector3f const chest = bio::ShieldCentre(kHead, s);
    CHECK(std::abs(chest.y - (1.70f - s.shieldBelowM)) < 1e-4f);
    CHECK(std::abs(chest.z + s.shieldAheadM) < 1e-4f);
    // On the chest, the grip squeezed and held a moment: the shield (not before shieldHoldS).
    {
        Run r;
        r.focus = false;  // the shield is made without the trigger
        bio::Step const entered = r.Tick(chest, kPalmSide);
        CHECK(entered.shieldEntered && entered.shieldOffered);
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold(chest, kPalmSide, 0.1, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 0);
        r.Hold(chest, kPalmSide, 0.1, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
    }
    // The grip squeezed away from the chest: nothing.
    {
        Run r;
        r.focus = false;  // the shield is made without the trigger
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.1);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.1, 0.9f);
        CHECK(r.fired.empty());
    }
    // A tap of the chest, then the grip 0.3 s later on the way out: no shield (the hand must be on the chest: the owner,
    // 2026-11-25); with bioticShieldWindowS 0.6 (the old rule) the shield; 1 s later: nothing.
    {
        Run r;
        r.focus = false;  // the shield is made without the trigger
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.3);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.25, 0.9f);
        CHECK(r.fired.empty());
    }
    {
        Run r;
        r.focus = false;
        r.settings.shieldWindowS = 0.6f;
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.3);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.25, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
    }
    {
        Run r;
        r.focus = false;
        r.settings.shieldWindowS = 0.6f;
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 1.0);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.25, 0.9f);
        CHECK(r.fired.empty());
    }
    // A squeeze something else took (ME1's grenade at the left chest): no shield.
    {
        Run r;
        r.focus = false;  // the shield is made without the trigger
        r.Hold(chest, kPalmSide, 0.1);
        for (int i = 0; i < 10; ++i) r.Tick(chest, kPalmSide, 0.9f, false, false);
        CHECK(r.fired.empty());
    }
    // The grip already closed as the hand arrives: only a new squeeze counts.
    {
        Run r;
        r.focus = false;  // the shield is made without the trigger
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.1, 0.9f);
        r.Hold(chest, kPalmSide, 0.2, 0.9f);
        CHECK(r.fired.empty());
        r.Hold(chest, kPalmSide, 0.1, 0.0f);
        r.Hold(chest, kPalmSide, 0.25, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
    }
    // The shield has its own cooldown: a push 0.3 s after a shield casts (it held pushes back until 2026-11-25).
    {
        Run r;
        r.focus = false;  // the shield is made without the trigger
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold(chest, kPalmSide, 0.25, 0.9f);
        r.focus = true;
        r.Hold({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.2);
        r.Tick({-0.15f, 1.4f, -0.55f}, kPalmSide, 0.0f, true);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
        CHECK(r.Count(bio::Gesture::Push) == 1);
    }
    // A push made from the chest with the trigger held: no tick, no target, no shield, the push casts.
    {
        Run r;
        bool entered = false, offered = false;
        for (double t = 0.0; t < 0.3; t += kTick) {
            bio::Step const step = r.Tick(chest, kPalmSide);
            entered = entered || step.shieldEntered;
            offered = offered || step.shieldOffered;
        }
        r.Tick({chest.x, chest.y, chest.z - 0.12f}, kPalmSide, 0.0f, true);
        CHECK(!entered && !offered);
        CHECK(r.Count(bio::Gesture::Push) == 1 && r.Count(bio::Gesture::Shield) == 0);
    }
    // A punch from the chest: the grip closed first, the trigger 0.08 s later (it lags the grip in play): a fist, no shield.
    {
        Run r;
        r.focus = false;
        r.Hold(chest, kPalmSide, 0.5);
        r.Hold(chest, kPalmSide, 0.08, 0.9f);
        r.focus = true;
        bool dropped = false;
        for (double t = 0.0; t < 0.3; t += kTick) dropped = r.Tick(chest, kPalmSide, 0.9f).shieldDropped != nullptr || dropped;
        r.Tick({chest.x, chest.y, chest.z - 0.12f}, kPalmSide, 0.9f, true);
        CHECK(dropped);
        CHECK(r.Count(bio::Gesture::Shield) == 0);
        CHECK(r.Count(bio::Gesture::FistPush) == 1);
    }
    // The trigger let go just before the squeeze (the end of a push): no shield; after shieldFocusClearS it is one again.
    {
        Run r;
        r.Hold(chest, kPalmSide, 0.2);
        r.focus = false;
        r.Hold(chest, kPalmSide, 0.2);
        r.Hold(chest, kPalmSide, 0.3, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 0);
        r.Hold(chest, kPalmSide, 0.2);
        r.Hold(chest, kPalmSide, 0.3, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
    }
    // The grip squeezed as the hand leaves the chest fast (a motion from the chest without the trigger yet): no shield.
    {
        Run r;
        r.focus = false;
        r.Hold(chest, kPalmSide, 0.5);
        for (int i = 1; i <= 27; ++i) {
            float const k = static_cast<float>(i) / 27.0f;
            r.Tick({chest.x, chest.y, chest.z - 0.4f * k}, kPalmSide, 0.9f);  // 1.3 m/s forward, the grip closed
        }
        CHECK(r.Count(bio::Gesture::Shield) == 0);
    }
}

void TestTracking() {
    // The hand lost mid-raise: the motion starts over.
    Run r;
    r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
    bio::Input lost;
    lost.time = r.time;
    bio::StepGestures(r.state, lost, r.settings);
    r.time += 0.3;
    r.Move({-0.2f, 1.25f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.15);
    CHECK(r.state.count > 0);
}

void TestAssignment() {
    using bio::Game;
    using bio::Gesture;
    std::array<std::string, bio::kGestures> const automatic{"auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto"};
    // ME1: Lift, Throw, Barrier; no Pull, so Singularity takes the pull; no Slam.
    {
        std::vector<std::string> const roster{"TK_Throw", "TK_Lift", "KF_Barrier", "SD_Warp", "SD_Singularity"};
        auto const a = bio::ResolveAll(automatic, Game::LE1, roster);
        CHECK(a.index[0] == 1);
        CHECK(a.index[1] == 0);
        CHECK(a.index[2] == 4);
        CHECK(a.index[3] == 2);
        CHECK(a.index[4] == -1);
        CHECK(a.Any());
    }
    // ME1 without Singularity: nothing on the pull.
    {
        std::vector<std::string> const roster{"TK_Throw", "TK_Lift", "KF_Barrier", "SD_Warp"};
        CHECK(bio::ResolveAll(automatic, Game::LE1, roster).index[2] == -1);
    }
    // ME1 with Singularity given to the lift by hand: the pull doesn't take it again ("if not already assigned").
    {
        std::vector<std::string> const roster{"TK_Throw", "TK_Lift", "SD_Singularity"};
        std::array<std::string, bio::kGestures> const settings{"SD_Singularity", "auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto"};
        auto const a = bio::ResolveAll(settings, Game::LE1, roster);
        CHECK(a.index[0] == 2);
        CHECK(a.index[2] == -1);
    }
    // ME2: no Lift, so Singularity takes the lift; an unknown power's label is its base name.
    {
        std::vector<std::string> const roster{"Throw", "Pull", "SFXPower_Singularity", "Barrier"};
        auto const a = bio::ResolveAll(automatic, Game::LE2, roster);
        CHECK(a.index[0] == 2);
        CHECK(a.index[1] == 0);
        CHECK(a.index[2] == 1);
        CHECK(a.index[3] == 3);
    }
    // ME3: Slam on the slam, Singularity on the lift.
    {
        std::vector<std::string> const roster{"Singularity", "Slam"};
        auto const a = bio::ResolveAll(automatic, Game::LE3, roster);
        CHECK(a.index[0] == 0);
        CHECK(a.index[4] == 1);
    }
    // An explicit label wins over auto (and auto doesn't take it twice); none is none; case doesn't matter.
    {
        std::vector<std::string> const roster{"Throw", "Pull", "Singularity", "Barrier", "Warp"};
        std::array<std::string, bio::kGestures> const settings{"auto", "warp", "Singularity", "none", "auto", "auto", "auto", "auto", "auto"};
        auto const a = bio::ResolveAll(settings, Game::LE2, roster);
        CHECK(a.index[0] == -1);  // Singularity went to the pull
        CHECK(a.index[1] == 4);
        CHECK(a.index[2] == 2);
        CHECK(a.index[3] == -1);
    }
    // Nothing the player has: nothing assigned.
    {
        std::vector<std::string> const roster{"Overload", "Incinerate"};
        CHECK(!bio::ResolveAll(automatic, Game::LE3, roster).Any());
        CHECK(bio::Resolve("Barrier", Game::LE3, Gesture::Shield, roster, {}) == -1);
    }
    CHECK(bio::Index(Gesture::Shield) == 3 && bio::FromIndex(3) == Gesture::Shield);
    CHECK(bio::Index(Gesture::Slam) == 4 && bio::FromIndex(4) == Gesture::Slam);
    CHECK(bio::Index(Gesture::FistSlam) == 8 && bio::FromIndex(8) == Gesture::FistSlam);
    CHECK(std::string(bio::Key(Gesture::FistPush)) == "bioticFistPush");
    // The fist layer. ME1's Adept: Warp on the fist punch, Stasis on the fist lift.
    {
        std::vector<std::string> const roster{"TK_Throw", "TK_Lift", "SD_Warp", "SD_Singularity", "KF_Stasis", "KF_Barrier"};
        auto const a = bio::ResolveAll(automatic, Game::LE1, roster);
        CHECK(a.index[bio::Index(Gesture::FistPush)] == 2);
        CHECK(a.index[bio::Index(Gesture::FistLift)] == 4);
        CHECK(a.index[bio::Index(Gesture::FistPull)] == -1);
        CHECK(a.index[bio::Index(Gesture::FistSlam)] == -1);
    }
    // ME3's Vanguard: Charge on the punch, Nova on the fist slam, so Shockwave on the fist lift.
    {
        std::vector<std::string> const roster{"Pull", "Shockwave", "BioticCharge", "Nova"};
        auto const a = bio::ResolveAll(automatic, Game::LE3, roster);
        CHECK(a.index[bio::Index(Gesture::Pull)] == 0);
        CHECK(a.index[bio::Index(Gesture::FistPush)] == 2);
        CHECK(a.index[bio::Index(Gesture::FistSlam)] == 3);
        CHECK(a.index[bio::Index(Gesture::FistLift)] == 1);
    }
    // ME2's Vanguard: no Nova, so Shockwave slams.
    {
        std::vector<std::string> const roster{"Pull", "SFXPower_Shockwave", "SFXPower_BioticCharge"};
        auto const a = bio::ResolveAll(automatic, Game::LE2, roster);
        CHECK(a.index[bio::Index(Gesture::FistSlam)] == 1);
        CHECK(a.index[bio::Index(Gesture::FistLift)] == -1);
        CHECK(a.index[bio::Index(Gesture::FistPush)] == 2);
    }
    // ME3: Dark Channel on the fist yank; Reave first when both.
    {
        std::vector<std::string> const roster{"DarkChannel", "Reave"};
        CHECK(bio::ResolveAll(automatic, Game::LE3, roster).index[bio::Index(Gesture::FistPull)] == 1);
    }
    CHECK(std::string(bio::Key(Gesture::Pull)) == "bioticPull");
}

// Tech by gesture (research/88 section 15, the owner's mapping of 2026-12-01): the Tech tile's lists, by what the hand does, on
// each game; the biotics' lists never take a tech power, nor the tech's a biotic one.
void TestTechAssignment() {
    using bio::Game;
    using bio::Gesture;
    using bio::Kind;
    std::array<std::string, bio::kGestures> const automatic{"auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto"};
    auto at = [](bio::Assignment const& a, Gesture g) { return a.index[static_cast<std::size_t>(bio::Index(g))]; };
    // ME1's Engineer (2DA labels): Overload on the push, Sabotage on the punch, AI Hacking on the pull, Neural Shock on the fist
    // yank, Damping on the slam, Shield Boost at the chest.
    {
        std::vector<std::string> const roster{"EL_EMP_Delivery", "EL_Damping_Delivery", "DC_Sabotage_Delivery", "DC_Hacking", "MD_Shock",
            "AR_ShieldBoost"};
        auto const a = bio::ResolveAll(automatic, Game::LE1, roster, Kind::Tech);
        CHECK(at(a, Gesture::Push) == 0);
        CHECK(at(a, Gesture::FistPush) == 2);
        CHECK(at(a, Gesture::Pull) == 3);
        CHECK(at(a, Gesture::FistPull) == 4);
        CHECK(at(a, Gesture::Slam) == 1);
        CHECK(at(a, Gesture::Shield) == 5);
        CHECK(at(a, Gesture::Lift) == -1 && at(a, Gesture::FistLift) == -1 && at(a, Gesture::FistSlam) == -1);
        CHECK(!bio::ResolveAll(automatic, Game::LE1, roster).Any());  // the Biotics tile has none of them
    }
    // ME2's Engineer (base names; the drone's unknown label is its base name): Overload, Incinerate punched, AI Hacking yanked, the
    // drone raised, Cryo Blast on the fist lift; no Energy Drain, so the pull has nothing.
    {
        std::vector<std::string> const roster{"Overload", "Incinerate", "CryoFreeze", "AIHacking", "CombatDrone"};
        auto const a = bio::ResolveAll(automatic, Game::LE2, roster, Kind::Tech);
        CHECK(at(a, Gesture::Push) == 0);
        CHECK(at(a, Gesture::FistPush) == 1);
        CHECK(at(a, Gesture::FistLift) == 2);
        CHECK(at(a, Gesture::FistPull) == 3);
        CHECK(at(a, Gesture::Lift) == 4);
        CHECK(at(a, Gesture::Pull) == -1);
        CHECK(at(a, Gesture::Shield) == -1);
    }
    // ME2's Sentinel: the Biotics tile has Throw and Warp, the Tech tile Overload, Cryo Blast and Tech Armor (by its PowerName too).
    {
        std::vector<std::string> const roster{"Throw", "Warp", "Overload", "CryoFreeze", "PowerArmor"};
        auto const b = bio::ResolveAll(automatic, Game::LE2, roster);
        auto const t = bio::ResolveAll(automatic, Game::LE2, roster, Kind::Tech);
        CHECK(at(b, Gesture::Push) == 0 && at(b, Gesture::FistPush) == 1);
        CHECK(at(b, Gesture::Shield) == -1);
        CHECK(at(t, Gesture::Push) == 2 && at(t, Gesture::FistLift) == 3 && at(t, Gesture::Shield) == 4);
        CHECK(at(t, Gesture::FistPush) == -1);
    }
    // ME2's bonus powers: Energy Drain ("ShieldJack") on the pull, Neural Shock on the fist slam, Geth Shield Boost at the chest
    // when no Tech Armor.
    {
        std::vector<std::string> const roster{"ShieldJack", "NeuralShock", "GethShieldBoost"};
        auto const a = bio::ResolveAll(automatic, Game::LE2, roster, Kind::Tech);
        CHECK(at(a, Gesture::Pull) == 0 && at(a, Gesture::FistSlam) == 1 && at(a, Gesture::Shield) == 2);
    }
    // ME3's Engineer (PowerName): Overload, Incinerate, Cryo Blast, the drone raised, the turret slammed down, Sabotage ("Hacking")
    // yanked.
    {
        std::vector<std::string> const roster{"Overload", "Incinerate", "CryoBlast", "CombatDrone", "SentryTurret", "Hacking"};
        auto const a = bio::ResolveAll(automatic, Game::LE3, roster, Kind::Tech);
        CHECK(at(a, Gesture::Push) == 0);
        CHECK(at(a, Gesture::FistPush) == 1);
        CHECK(at(a, Gesture::FistLift) == 2);
        CHECK(at(a, Gesture::Lift) == 3);
        CHECK(at(a, Gesture::Slam) == 4);
        CHECK(at(a, Gesture::FistPull) == 5);
        CHECK(at(a, Gesture::FistSlam) == -1);
    }
    // ME3's bonus powers: Decoy slams when there's no turret, Defense Drone ("ProtectorDrone") raised when there's no Combat Drone,
    // Defense Matrix ("GethShieldBoost") at the chest when there's no Tech Armor; Energy Drain pulled.
    {
        std::vector<std::string> const roster{"Decoy", "ProtectorDrone", "GethShieldBoost", "EnergyDrain"};
        auto const a = bio::ResolveAll(automatic, Game::LE3, roster, Kind::Tech);
        CHECK(at(a, Gesture::Slam) == 0 && at(a, Gesture::Lift) == 1 && at(a, Gesture::Shield) == 2 && at(a, Gesture::Pull) == 3);
    }
    // An explicit label: a tech key may name any power (here a biotic one), auto still never takes one twice.
    {
        std::vector<std::string> const roster{"Overload", "Throw"};
        std::array<std::string, bio::kGestures> settings = automatic;
        settings[static_cast<std::size_t>(bio::Index(Gesture::FistPush))] = "Overload";
        auto const a = bio::ResolveAll(settings, Game::LE3, roster, Kind::Tech);
        CHECK(at(a, Gesture::FistPush) == 0);
        CHECK(at(a, Gesture::Push) == -1);
    }
    CHECK(std::string(bio::Key(Gesture::FistSlam, Kind::Tech)) == "techFistSlam");
    CHECK(std::string(bio::Key(Gesture::Lift, Kind::Tech)) == "techLift");
    CHECK(std::string(bio::KindTitle(Kind::Tech)) == "Tech" && std::string(bio::KindName(Kind::Biotics)) == "biotics");
}

// The glow and the ring (StepLook): the shared cooldown's one ring (ME2, ME3), ME1's segments, the ember, the flare and the tick
// when ready, nothing shown unprimed but the tick still given.
void TestLook() {
    auto slots = [](float cooldown, bool pull = true) {
        std::array<bio::Slot, bio::kGestures> s{};
        for (int g = 0; g < bio::kGestures; ++g) s[static_cast<std::size_t>(g)] = {true, true, cooldown};
        if (!pull) {
            s[2] = {};  // ME1: no pull here, and no slam
            s[4] = {};
            for (int g = 5; g < bio::kGestures; ++g) s[static_cast<std::size_t>(g)] = {};  // nor the fist layer's
        }
        return s;
    };
    // The sequels: one cooldown, one ring; cooling at half, the glow eases toward the ember's 0.39.
    {
        bio::LookState st;
        bio::LookInput in;
        in.primed = true;
        in.shared = true;
        in.slots = slots(0.5f);
        bio::Look look;
        for (int i = 0; i < 90; ++i) {
            in.time = i / 90.0;
            look = bio::StepLook(st, in);
        }
        CHECK(look.ring == 1 && std::abs(look.fill[0] - 0.5f) < 1e-4f && !look.ready[0] && look.gesture[0] == -1);
        CHECK(std::abs(look.glow - (0.18f + 0.42f * 0.5f)) < 0.01f);
        CHECK(look.readyNow == 0 && look.flare == 0.0f);
        // Ready: one tick, the flare, then the glow full.
        in.slots = slots(0.0f);
        in.time += 1.0 / 90.0;
        look = bio::StepLook(st, in);
        CHECK(look.readyNow == 1u && look.flare > 0.9f && look.ready[0]);
        for (int i = 0; i < 90; ++i) {
            in.time += 1.0 / 90.0;
            look = bio::StepLook(st, in);
        }
        CHECK(look.readyNow == 0 && look.flare == 0.0f && std::abs(look.glow - 1.0f) < 0.01f);
    }
    // ME1: a segment per gesture with a power (no pull here: three), each its own fill; the push cooling.
    {
        bio::LookState st;
        bio::LookInput in;
        in.primed = true;
        in.shared = false;
        in.slots = slots(0.0f, false);
        in.slots[1].cooldown = 0.3f;
        bio::Look const look = bio::StepLook(st, in);
        CHECK(look.ring == 3);
        CHECK(look.gesture[0] == 0 && look.gesture[1] == 1 && look.gesture[2] == 3);
        CHECK(look.ready[0] && !look.ready[1] && look.ready[2]);
        CHECK(std::abs(look.fill[1] - 0.7f) < 1e-4f);
        CHECK(look.readyNow == 0);  // the first look: nothing was cooling
        // The push ready: its bit alone.
        in.slots[1].cooldown = 0.0f;
        in.time = 0.5;
        bio::Look const next = bio::StepLook(st, in);
        CHECK(next.readyNow == (1u << 1));
    }
    // Not primed: no glow, no ring; the tick still comes when ready. A disabled power is never ready.
    {
        bio::LookState st;
        bio::LookInput in;
        in.primed = false;
        in.shared = true;
        in.slots = slots(0.4f);
        bio::Look look = bio::StepLook(st, in);
        in.slots = slots(0.0f);
        in.time = 0.1;
        look = bio::StepLook(st, in);
        CHECK(look.glow == 0.0f && look.ring == 0);
        CHECK(look.readyNow == 1u);
        bio::LookState st2;
        in.primed = true;
        in.slots = slots(0.0f);
        for (auto& slot : in.slots) slot.enabled = false;
        look = bio::StepLook(st2, in);
        CHECK(look.ring == 0 && look.glow == 0.0f);  // nothing castable: no ring, no glow
    }
    // A power the game disables and enables again with no cooldown run: no tick (only a cooldown's end is "ready again").
    {
        bio::LookState st;
        bio::LookInput in;
        in.primed = true;
        in.shared = false;
        in.slots = slots(0.0f, false);
        bio::Look look = bio::StepLook(st, in);
        in.slots[0].enabled = false;
        in.time = 0.1;
        look = bio::StepLook(st, in);
        in.slots[0].enabled = true;
        in.time = 0.2;
        look = bio::StepLook(st, in);
        CHECK(look.readyNow == 0);
        // Cooling while disabled, then enabled and ready: that is a real "ready again".
        in.slots[0] = {true, false, 0.5f};
        in.time = 0.3;
        look = bio::StepLook(st, in);
        in.slots[0] = {true, true, 0.0f};
        in.time = 0.4;
        look = bio::StepLook(st, in);
        CHECK(look.readyNow == 1u);
    }
}

}  // namespace

// Let go partway, like a ball thrown (the owner, 2026-11-26; research/88 section 13): the grace.
void TestGrace() {
    // A lift with the trigger let go partway (after 0.07 s of a 0.2 s raise): cast, on the grace.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.305f, -0.3f}, kPalmUp, 0.07);
        r.focus = false;
        r.Move({-0.2f, 1.305f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.13);
        CHECK(r.Count(bio::Gesture::Lift) == 1);
        CHECK(r.graced == 1);
        CHECK(r.releasedS > 0.0f && r.releasedS <= r.settings.focusGraceS);
    }
    // The same with the grace off (bioticFocusGraceS 0): held through, as before, so nothing.
    {
        Run r;
        r.settings.focusGraceS = 0.0f;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.305f, -0.3f}, kPalmUp, 0.07);
        r.focus = false;
        r.Move({-0.2f, 1.305f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.13);
        CHECK(r.fired.empty());
        CHECK(!r.unfocused.empty());
    }
    // Let go long before the motion (0.4 s): nothing.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.focus = false;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.4);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        CHECK(r.fired.empty());
    }
    // A tap of the trigger (0.05 s) just before a motion: not a focus, nothing.
    {
        Run r;
        r.focus = false;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.focus = true;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.05);
        r.focus = false;
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        CHECK(r.fired.empty());
    }
    // The push let go 0.06 s before its detector fires: cast.
    {
        Run r;
        r.Hold({-0.15f, 1.4f, -0.4f}, kPalmSide, 0.2);
        r.focus = false;
        r.Hold({-0.15f, 1.4f, -0.4f}, kPalmSide, 0.06);
        r.Tick({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.0f, true);
        CHECK(r.Count(bio::Gesture::Push) == 1);
        CHECK(r.graced == 1);
    }
    // A punch with the fist opened and the trigger let go partway (the hand opening as it throws): still the punch, not the
    // open push.
    {
        Run r;
        HoldFist(r, {-0.15f, 1.4f, -0.4f}, kPalmSide, 0.2);
        r.focus = false;
        r.Hold({-0.15f, 1.4f, -0.45f}, kPalmSide, 0.05);
        r.Tick({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.0f, true);
        CHECK(r.Count(bio::Gesture::FistPush) == 1);
        CHECK(r.Count(bio::Gesture::Push) == 0);
    }
    // The fist opened partway with the trigger still held: the punch.
    {
        Run r;
        HoldFist(r, {-0.15f, 1.4f, -0.4f}, kPalmSide, 0.2);
        r.Hold({-0.15f, 1.4f, -0.45f}, kPalmSide, 0.05);
        r.Tick({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.0f, true);
        CHECK(r.Count(bio::Gesture::FistPush) == 1);
        CHECK(r.Count(bio::Gesture::Push) == 0);
    }
    // The shield's squeeze (no trigger), then the trigger and an open push 0.15 s after the grip let go: the push, not the
    // punch (the shield's squeeze is no fist of the fist layer).
    {
        Run r;
        r.focus = false;
        XrVector3f const chest = bio::ShieldCentre(kHead, r.settings);
        r.Hold(chest, kPalmSide, 0.5);
        r.Hold(chest, kPalmSide, 0.25, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
        r.focus = true;
        r.Hold({-0.15f, 1.4f, -0.4f}, kPalmSide, 0.15);
        r.Tick({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.0f, true);
        CHECK(r.Count(bio::Gesture::Push) == 1);
        CHECK(r.Count(bio::Gesture::FistPush) == 0);
    }
}

// The wind-up: the motion's progress before it casts (research/88 section 13).
void TestWindUp() {
    // A lift builds before it casts: seen as the lift, past half its thresholds, over several ticks.
    {
        Run r;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        CHECK(r.Count(bio::Gesture::Lift) == 1);
        CHECK(r.building == bio::Gesture::Lift);
        CHECK(r.buildingPeak >= 0.5f && r.buildingPeak < 1.0f);
        CHECK(r.buildingTicks >= 3);
    }
    // The pull and the slam build too.
    {
        Run r;
        r.Hold({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.2);
        r.Move({-0.15f, 1.4f, -0.5f}, {-0.15f, 1.4f, -0.15f}, kPalmSide, 0.15);
        CHECK(r.Count(bio::Gesture::Pull) == 1);
        CHECK(r.building == bio::Gesture::Pull);
    }
    {
        Run r;
        r.Hold({-0.2f, 1.7f, -0.35f}, kPalmDown, 0.2);
        r.Move({-0.2f, 1.7f, -0.35f}, {-0.2f, 1.2f, -0.35f}, kPalmDown, 0.25);
        CHECK(r.Count(bio::Gesture::Slam) == 1);
        CHECK(r.building == bio::Gesture::Slam);
    }
    // Without the trigger nothing builds (it wouldn't cast).
    {
        Run r;
        r.focus = false;
        r.Hold({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.2);
        r.Move({-0.2f, 1.2f, -0.3f}, {-0.2f, 1.5f, -0.3f}, kPalmUp, 0.2);
        CHECK(r.buildingTicks == 0);
    }
    // The push's own progress comes through: the open hand's push, a fist's punch.
    {
        Run r;
        r.Hold({-0.15f, 1.4f, -0.4f}, kPalmSide, 0.2);
        r.pushProgress = 0.6f;
        bio::Step const step = r.Tick({-0.15f, 1.4f, -0.42f}, kPalmSide);
        CHECK(step.building == bio::Gesture::Push);
        CHECK(std::abs(step.progress - 0.6f) < 1e-4f);
    }
    {
        Run r;
        HoldFist(r, {-0.15f, 1.4f, -0.4f}, kPalmSide, 0.2);
        r.pushProgress = 0.7f;
        bio::Step const step = r.Tick({-0.15f, 1.4f, -0.42f}, kPalmSide, 0.9f);
        CHECK(step.building == bio::Gesture::FistPush);
    }
    // Held back by the cooldown just after a cast: nothing builds.
    {
        Run r;
        r.Hold({-0.15f, 1.4f, -0.4f}, kPalmSide, 0.2);
        r.Tick({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.0f, true);
        CHECK(r.Count(bio::Gesture::Push) == 1);
        r.pushProgress = 0.8f;
        bio::Step const step = r.Tick({-0.15f, 1.4f, -0.52f}, kPalmSide);
        CHECK(step.building == bio::Gesture::None);
    }
    // The shield's hold builds from the squeeze to its cast.
    {
        Run r;
        r.focus = false;
        XrVector3f const chest = bio::ShieldCentre(kHead, r.settings);
        r.Hold(chest, kPalmSide, 0.5);
        r.Tick(chest, kPalmSide, 0.9f);
        bio::Step const step = r.Tick(chest, kPalmSide, 0.9f);
        CHECK(step.building == bio::Gesture::Shield);
        CHECK(step.progress > 0.0f && step.progress < 1.0f);
        r.Hold(chest, kPalmSide, 0.2, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
    }
}

// A gesture with no power spends nothing (the owner's ME2 session, 2026-11-29: a Vanguard with the Charge alone, on the punch,
// drew the fist back before punching; the draw was a fist pull with nothing on it, whose arm's-return gate held the punch).
void TestUnassigned() {
    auto const only = [](bio::Gesture g) { return static_cast<std::uint16_t>(1u << bio::Index(g)); };
    auto const drawThenPunch = [](Run& r) {
        HoldFist(r, {-0.15f, 1.4f, -0.5f}, kPalmSide, 0.2);
        MoveFist(r, {-0.15f, 1.4f, -0.5f}, {-0.15f, 1.4f, -0.15f}, kPalmSide, 0.15);  // drawn back: a fist pull
        MoveFist(r, {-0.15f, 1.4f, -0.15f}, {-0.15f, 1.4f, -0.45f}, kPalmSide, 0.12);
        r.Tick({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.9f, true);                         // the punch, 0.12 s later
    };
    // Only the punch has a power: the draw is reported, the punch casts.
    {
        Run r;
        r.live = only(bio::Gesture::FistPush);
        drawThenPunch(r);
        CHECK(r.Count(bio::Gesture::FistPull) == 0);
        CHECK(r.Count(bio::Gesture::FistPush) == 1);
        CHECK(r.refused.empty());
        CHECK(r.unassigned.size() == 1 && r.unassigned.front() == bio::Gesture::FistPull);
        CHECK(r.builtTicks[static_cast<std::size_t>(bio::Index(bio::Gesture::FistPull))] == 0);  // no wind-up for nothing
    }
    // Both with powers: the pull casts and holds the punch back, as before (the arm's return).
    {
        Run r;
        drawThenPunch(r);
        CHECK(r.Count(bio::Gesture::FistPull) == 1);
        CHECK(r.Count(bio::Gesture::FistPush) == 0);
        CHECK(!r.refused.empty() && r.refused.back() == bio::Gesture::FistPush);
        CHECK(r.unassigned.empty());
    }
    // An unassigned push is answered once, and nothing fires.
    {
        Run r;
        r.live = only(bio::Gesture::FistPush);
        r.Hold({-0.15f, 1.4f, -0.4f}, kPalmSide, 0.2);
        r.Tick({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.0f, true);
        r.Hold({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.2);
        CHECK(r.fired.empty());
        CHECK(r.unassigned.size() == 1 && r.unassigned.front() == bio::Gesture::Push);
    }
    // No shield power: the squeeze on the chest neither casts nor builds.
    {
        Run r;
        r.focus = false;
        r.live = only(bio::Gesture::FistPush);
        XrVector3f const chest = bio::ShieldCentre(kHead, r.settings);
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold(chest, kPalmSide, 0.3, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 0);
        CHECK(r.builtTicks[static_cast<std::size_t>(bio::Index(bio::Gesture::Shield))] == 0);
        CHECK(r.unassigned.size() == 1 && r.unassigned.front() == bio::Gesture::Shield);
    }
}

int RunBioticGestureTests() {
    gFailures = 0;
    TestLift();
    TestUnassigned();
    TestPull();
    TestFocus();
    TestGrace();
    TestWindUp();
    TestSlam();
    TestFist();
    TestShield();
    TestTracking();
    TestAssignment();
    TestTechAssignment();
    TestLook();
    if (gFailures == 0) std::printf("biotic gesture tests: ok\n");
    return gFailures;
}

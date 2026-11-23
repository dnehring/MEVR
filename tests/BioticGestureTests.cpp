// SPDX-License-Identifier: MIT
// Offline tests for biotics by gesture (core/vr/BioticGestures, research/88): the lift, the pull and the shield's detectors,
// the push's place among them (the switch gate and the cooldown), and each game's assignment of powers to gestures.

#include "core/vr/BioticGestures.hpp"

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
XrPosef const kHead{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.70f, 0.0f}};  // looking along -Z

struct Run {
    bio::State state;
    bio::Settings settings;
    double time = 0.0;
    std::vector<bio::Gesture> fired;
    std::vector<bio::Gesture> refused;

    bio::Step Tick(XrVector3f hand, XrQuaternionf palm, float grip = 0.0f, bool push = false, bool gripFree = true) {
        bio::Input in;
        in.time = time;
        in.tracked = true;
        in.hand = {palm, hand};
        in.head = kHead;
        in.grip = grip;
        in.gripFree = gripFree;
        in.pushFired = push;
        bio::Step const step = bio::StepGestures(state, in, settings);
        if (step.fired != bio::Gesture::None) fired.push_back(step.fired);
        if (step.refused != bio::Gesture::None) refused.push_back(step.refused);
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
    // A fist: nothing (the grip is a grenade's or the shield's).
    {
        Run r;
        for (int i = 0; i < 20; ++i) r.Tick({-0.2f, 1.2f, -0.3f}, kPalmUp, 0.8f);
        for (int i = 1; i <= 18; ++i) r.Tick({-0.2f, 1.2f + 0.3f * static_cast<float>(i) / 18.0f, -0.3f}, kPalmUp, 0.8f);
        CHECK(r.Count(bio::Gesture::Lift) == 0);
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

void TestShield() {
    bio::Settings const s;
    XrVector3f const chest = bio::ShieldCentre(kHead, s);
    CHECK(std::abs(chest.y - (1.70f - s.shieldBelowM)) < 1e-4f);
    CHECK(std::abs(chest.z + s.shieldAheadM) < 1e-4f);
    // On the chest, the grip squeezed: the shield.
    {
        Run r;
        bio::Step const entered = r.Tick(chest, kPalmSide);
        CHECK(entered.shieldEntered);
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold(chest, kPalmSide, 0.1, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
    }
    // The grip squeezed away from the chest: nothing.
    {
        Run r;
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.1);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.1, 0.9f);
        CHECK(r.fired.empty());
    }
    // A tap of the chest, then the grip 0.3 s later on the way out: the shield; 1 s later: nothing.
    {
        Run r;
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.3);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.1, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
    }
    {
        Run r;
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 1.0);
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.1, 0.9f);
        CHECK(r.fired.empty());
    }
    // A squeeze something else took (ME1's grenade at the left chest): no shield.
    {
        Run r;
        r.Hold(chest, kPalmSide, 0.1);
        for (int i = 0; i < 10; ++i) r.Tick(chest, kPalmSide, 0.9f, false, false);
        CHECK(r.fired.empty());
    }
    // The grip already closed as the hand arrives: only a new squeeze counts.
    {
        Run r;
        r.Hold({-0.3f, 1.2f, -0.4f}, kPalmSide, 0.1, 0.9f);
        r.Hold(chest, kPalmSide, 0.2, 0.9f);
        CHECK(r.fired.empty());
        r.Hold(chest, kPalmSide, 0.1, 0.0f);
        r.Hold(chest, kPalmSide, 0.1, 0.9f);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
    }
    // The cooldown: a push 0.3 s after a shield is held back.
    {
        Run r;
        r.Hold(chest, kPalmSide, 0.1);
        r.Hold(chest, kPalmSide, 0.1, 0.9f);
        r.Hold({-0.15f, 1.4f, -0.5f}, kPalmSide, 0.2);
        r.Tick({-0.15f, 1.4f, -0.55f}, kPalmSide, 0.0f, true);
        CHECK(r.Count(bio::Gesture::Shield) == 1);
        CHECK(r.Count(bio::Gesture::Push) == 0);
        CHECK(!r.refused.empty() && r.refused.back() == bio::Gesture::Push);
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
    std::array<std::string, bio::kGestures> const automatic{"auto", "auto", "auto", "auto"};
    // ME1: Lift, Throw, no Pull, Barrier.
    {
        std::vector<std::string> const roster{"TK_Throw", "TK_Lift", "KF_Barrier", "SD_Warp"};
        auto const a = bio::ResolveAll(automatic, Game::LE1, roster);
        CHECK(a.index[0] == 1);
        CHECK(a.index[1] == 0);
        CHECK(a.index[2] == -1);
        CHECK(a.index[3] == 2);
        CHECK(a.Any());
    }
    // ME2: no Slam, so the lift raises Singularity; an unknown power's label is its base name.
    {
        std::vector<std::string> const roster{"Throw", "Pull", "SFXPower_Singularity", "Barrier"};
        auto const a = bio::ResolveAll(automatic, Game::LE2, roster);
        CHECK(a.index[0] == 2);
        CHECK(a.index[1] == 0);
        CHECK(a.index[2] == 1);
        CHECK(a.index[3] == 3);
    }
    // Slam before Singularity.
    {
        std::vector<std::string> const roster{"Singularity", "Slam"};
        auto const a = bio::ResolveAll(automatic, Game::LE3, roster);
        CHECK(a.index[0] == 1);
    }
    // An explicit label wins over auto (and auto doesn't take it twice); none is none; case doesn't matter.
    {
        std::vector<std::string> const roster{"Throw", "Pull", "Singularity", "Barrier", "Warp"};
        std::array<std::string, bio::kGestures> const settings{"auto", "warp", "Singularity", "none"};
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
    CHECK(std::string(bio::Key(Gesture::Pull)) == "bioticPull");
}

}  // namespace

int RunBioticGestureTests() {
    gFailures = 0;
    TestLift();
    TestPull();
    TestShield();
    TestTracking();
    TestAssignment();
    if (gFailures == 0) std::printf("biotic gesture tests: ok\n");
    return gFailures;
}

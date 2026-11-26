// SPDX-License-Identifier: MIT
// Offline tests for the biotic hand's haptics (core/vr/BioticHaptics, research/88 section 13): every gesture its own feel, the
// fist layer heavier and lower, the cues played on time and by priority, the wind-up's hum rising and stopping.

#include "core/vr/BioticHaptics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/BioticHapticsTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace bio = mevr::vr::biotics;
namespace bh = mevr::vr::biotics::haptics;

constexpr double kTick = 1.0 / 90.0;
constexpr bio::Gesture kMotions[] = {bio::Gesture::Push, bio::Gesture::Pull, bio::Gesture::Lift, bio::Gesture::Slam,
    bio::Gesture::FistPush, bio::Gesture::FistPull, bio::Gesture::FistLift, bio::Gesture::FistSlam};

bool SamePattern(bh::Pattern const& a, bh::Pattern const& b) {
    if (a.count != b.count) return false;
    for (int i = 0; i < a.count; ++i) {
        bh::Beat const& x = a.beats[static_cast<std::size_t>(i)];
        bh::Beat const& y = b.beats[static_cast<std::size_t>(i)];
        if (x.at != y.at || x.seconds != y.seconds || x.amplitude != y.amplitude || x.frequency != y.frequency) return false;
    }
    return true;
}
float Peak(bh::Pattern const& p) {
    float peak = 0.0f;
    for (int i = 0; i < p.count; ++i) peak = std::max(peak, p.beats[static_cast<std::size_t>(i)].amplitude);
    return peak;
}

void TestFeels() {
    // Every motion has a wind-up and a commit of its own; no two commits alike, no two wind-ups alike.
    for (bio::Gesture const g : kMotions) {
        bh::Feel const& f = bh::FeelOf(g);
        CHECK(f.windUp.highAmplitude > f.windUp.lowAmplitude);
        CHECK(f.commit.count > 0);
        for (int i = 0; i < f.commit.count; ++i) {
            bh::Beat const& b = f.commit.beats[static_cast<std::size_t>(i)];
            CHECK(b.seconds >= 0.02f);  // shorter is lost on some controllers
            CHECK(b.amplitude > 0.0f && b.amplitude <= 1.0f);
        }
    }
    for (bio::Gesture const a : kMotions) {
        for (bio::Gesture const b : kMotions) {
            if (a == b) continue;
            bh::Feel const& fa = bh::FeelOf(a);
            bh::Feel const& fb = bh::FeelOf(b);
            CHECK(!SamePattern(fa.commit, fb.commit));
            bool const sameHum = fa.windUp.lowHz == fb.windUp.lowHz && fa.windUp.highHz == fb.windUp.highHz &&
                                 fa.windUp.pulseHz == fb.windUp.pulseHz && fa.windUp.highAmplitude == fb.windUp.highAmplitude;
            CHECK(!sameHum);
        }
    }
    // The fist layer heavier and lower than its open twin.
    for (bio::Gesture const open : {bio::Gesture::Push, bio::Gesture::Pull, bio::Gesture::Lift, bio::Gesture::Slam}) {
        bh::Feel const& o = bh::FeelOf(open);
        bh::Feel const& f = bh::FeelOf(bio::Fisted(open));
        CHECK(f.windUp.highAmplitude >= o.windUp.highAmplitude);
        CHECK(Peak(f.commit) >= Peak(o.commit));
    }
    CHECK(bh::FeelOf(bio::Gesture::FistPush).windUp.lowHz < bh::FeelOf(bio::Gesture::Push).windUp.lowHz);
    // The slams land at once: no release; the throws have one. The shield's cast is the chest's own confirmation.
    CHECK(bh::FeelOf(bio::Gesture::Slam).release.count == 0);
    CHECK(bh::FeelOf(bio::Gesture::FistSlam).release.count == 0);
    CHECK(bh::FeelOf(bio::Gesture::Push).release.count > 0);
    CHECK(bh::FeelOf(bio::Gesture::FistPush).release.count > 0);
    CHECK(bh::FeelOf(bio::Gesture::Shield).commit.count == 0);
    CHECK(bh::FeelOf(bio::Gesture::Shield).windUp.highAmplitude > 0.0f);
    // The fist's click heavier and lower than the focus's.
    CHECK(Peak(bh::FistClick()) > Peak(bh::FocusClick()));
    CHECK(bh::FistClick().beats[0].frequency < bh::FocusClick().beats[0].frequency);
}

struct Played {
    double time;
    bh::Beat beat;
};

void TestCues() {
    // A commit plays each of its beats at its time, one a tick.
    {
        bh::State state;
        std::vector<Played> played;
        double t = 10.0;
        for (int i = 0; i < 60; ++i, t += kTick) {
            bh::Input in;
            in.time = t;
            in.committed = i == 0 ? bio::Gesture::FistPull : bio::Gesture::None;
            bh::Output const out = bh::Step(state, in);
            if (out.pulse) played.push_back({t, out.beat});
        }
        bh::Pattern const& p = bh::FeelOf(bio::Gesture::FistPull).commit;
        CHECK(static_cast<int>(played.size()) == p.count);
        for (std::size_t i = 0; i < played.size() && i < static_cast<std::size_t>(p.count); ++i) {
            double const late = played[i].time - (10.0 + p.beats[i].at);
            CHECK(late >= -1e-9 && late < kTick + 1e-9);
            CHECK(played[i].beat.amplitude == p.beats[i].amplitude);
        }
    }
    // A click never cuts a commit short; a release after the commit plays once the commit is over.
    {
        bh::State state;
        int pulses = 0;
        double t = 0.0;
        for (int i = 0; i < 90; ++i, t += kTick) {
            bh::Input in;
            in.time = t;
            in.committed = i == 0 ? bio::Gesture::Pull : bio::Gesture::None;
            in.focusTaken = i == 2;
            in.released = i == 50 ? bio::Gesture::Pull : bio::Gesture::None;
            pulses += bh::Step(state, in).pulse ? 1 : 0;
        }
        CHECK(pulses == bh::FeelOf(bio::Gesture::Pull).commit.count + bh::FeelOf(bio::Gesture::Pull).release.count);
    }
    // The layers' clicks alone.
    {
        bh::State state;
        bh::Input in;
        in.time = 1.0;
        in.fistClosed = true;
        bh::Output const out = bh::Step(state, in);
        CHECK(out.pulse && out.beat.amplitude == bh::FistClick().beats[0].amplitude);
    }
    // The trigger and the fist at once: the fist's click, the heavier.
    {
        bh::State state;
        bh::Input in;
        in.time = 1.0;
        in.focusTaken = true;
        in.fistClosed = true;
        bh::Output const out = bh::Step(state, in);
        CHECK(out.pulse && out.beat.amplitude == bh::FistClick().beats[0].amplitude);
    }
    // The shield's cast (no snap of its own) stops its hold's hum at once.
    {
        bh::State state;
        double t = 0.0;
        for (int i = 0; i < 12; ++i, t += kTick) {
            bh::Input in;
            in.time = t;
            in.building = bio::Gesture::Shield;
            in.progress = 0.1f * static_cast<float>(i);
            bh::Step(state, in);
        }
        bh::Input cast;
        cast.time = t;
        cast.committed = bio::Gesture::Shield;
        bh::Output const out = bh::Step(state, cast);
        CHECK(out.continuous && out.amplitude == 0.0f);
        CHECK(!out.pulse);
    }
    // A release for a gesture with none (the slam): nothing.
    {
        bh::State state;
        bh::Input in;
        in.time = 1.0;
        in.released = bio::Gesture::Slam;
        CHECK(!bh::Step(state, in).pulse);
    }
}

void TestHum() {
    // Below its start nothing; past it a hum between its low and high; let go, it fades and one stop is sent.
    bh::State state;
    double t = 0.0;
    auto step = [&](bio::Gesture g, float progress) {
        bh::Input in;
        in.time = t;
        in.building = g;
        in.progress = progress;
        t += kTick;
        return bh::Step(state, in);
    };
    bh::Hum const& push = bh::FeelOf(bio::Gesture::Push).windUp;
    CHECK(!step(bio::Gesture::Push, push.startAt * 0.5f).continuous);
    bh::Output out;
    for (int i = 0; i < 20; ++i) out = step(bio::Gesture::Push, 0.9f);
    CHECK(out.continuous);
    CHECK(out.amplitude > push.lowAmplitude && out.amplitude <= push.highAmplitude);
    CHECK(out.frequency > push.lowHz && out.frequency <= push.highHz);
    // Rising with the progress.
    bh::State other;
    double u = 0.0;
    auto settle = [&](float progress) {
        bh::Output o;
        for (int i = 0; i < 30; ++i, u += kTick) {
            bh::Input in;
            in.time = u;
            in.building = bio::Gesture::Push;
            in.progress = progress;
            o = bh::Step(other, in);
        }
        return o;
    };
    CHECK(settle(0.5f).amplitude < settle(0.95f).amplitude);
    // The motion stops short: the hum fades within 0.25 s, and exactly one stop (amplitude 0) is sent.
    int stops = 0;
    bool still = false;
    for (int i = 0; i < 23; ++i) {
        bh::Output const o = step(bio::Gesture::None, 0.0f);
        if (o.continuous && o.amplitude == 0.0f) ++stops;
        still = !o.continuous || o.amplitude == 0.0f;
    }
    CHECK(stops == 1);
    CHECK(still);
    for (int i = 0; i < 10; ++i) CHECK(!step(bio::Gesture::None, 0.0f).continuous);
}

void TestHumRules() {
    // A pulsed wind-up (the pull's tug) varies at a steady progress; a smooth one (the push's) settles.
    {
        bh::State state;
        float lo = 1.0f, hi = 0.0f;
        double t = 0.0;
        for (int i = 0; i < 60; ++i, t += kTick) {
            bh::Input in;
            in.time = t;
            in.building = bio::Gesture::Pull;
            in.progress = 0.8f;
            bh::Output const o = bh::Step(state, in);
            if (i > 20) {
                lo = std::min(lo, o.amplitude);
                hi = std::max(hi, o.amplitude);
            }
        }
        CHECK(hi - lo > 0.1f);
        CHECK(lo > 0.0f);  // a trough, never a stop
    }
    {
        bh::State state;
        float lo = 1.0f, hi = 0.0f;
        double t = 0.0;
        for (int i = 0; i < 60; ++i, t += kTick) {
            bh::Input in;
            in.time = t;
            in.building = bio::Gesture::Push;
            in.progress = 0.8f;
            bh::Output const o = bh::Step(state, in);
            if (i > 20) {
                lo = std::min(lo, o.amplitude);
                hi = std::max(hi, o.amplitude);
            }
        }
        CHECK(hi - lo < 0.01f);
    }
    // After a commit the hum holds off (the arm's return), then may come again.
    {
        bh::State state;
        double t = 0.0;
        bh::Input in;
        in.time = t;
        in.committed = bio::Gesture::Push;
        bh::Step(state, in);
        bool hummed = false;
        for (int i = 1; i < 20; ++i) {
            bh::Input next;
            next.time = t + i * kTick;
            next.building = bio::Gesture::Push;
            next.progress = 0.9f;
            bh::Output const o = bh::Step(state, next);
            hummed = hummed || (o.continuous && o.amplitude > 0.0f);
        }
        CHECK(!hummed);  // 0.21 s: still quiet
        bool later = false;
        for (int i = 40; i < 60; ++i) {
            bh::Input next;
            next.time = t + i * kTick;
            next.building = bio::Gesture::Push;
            next.progress = 0.9f;
            bh::Output const o = bh::Step(state, next);
            later = later || (o.continuous && o.amplitude > 0.0f);
        }
        CHECK(later);
    }
    // Stop: silence at once, a stop owed if it hummed.
    {
        bh::State state;
        double t = 0.0;
        for (int i = 0; i < 10; ++i, t += kTick) {
            bh::Input in;
            in.time = t;
            in.building = bio::Gesture::FistSlam;
            in.progress = 1.0f;
            bh::Step(state, in);
        }
        bh::Input stop;
        stop.time = t;
        stop.stop = true;
        bh::Output const o = bh::Step(state, stop);
        CHECK(o.continuous && o.amplitude == 0.0f);
        stop.time += kTick;
        CHECK(!bh::Step(state, stop).continuous);
    }
}

}  // namespace

int RunBioticHapticsTests() {
    gFailures = 0;
    TestFeels();
    TestCues();
    TestHum();
    TestHumRules();
    if (gFailures == 0) std::printf("biotic haptics tests: ok\n");
    return gFailures;
}

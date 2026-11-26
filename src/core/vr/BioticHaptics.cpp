// SPDX-License-Identifier: MIT
#include "core/vr/BioticHaptics.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace mevr::vr::biotics::haptics {
namespace {

constexpr float kPi = 3.14159265f;

Pattern Beats(std::initializer_list<Beat> beats) {
    Pattern p;
    for (Beat const& b : beats) {
        if (p.count < kMaxBeats) p.beats[static_cast<std::size_t>(p.count++)] = b;
    }
    return p;
}

// research/88 section 13's table. Open hand: lighter and higher; the fist layer: heavier and lower.
Feel const kPush{  // a shove away (Throw): a smooth hum rising in pitch, one sharp snap, a push-off as it leaves
    {0.3f, 0.12f, 0.50f, 160.0f, 240.0f, 0.0f, 0.0f},
    Beats({{0.0f, 0.045f, 0.85f, 200.0f}}),
    Beats({{0.0f, 0.05f, 0.55f, 160.0f}})};
Feel const kPull{  // a tug toward you (ME1's Singularity, the sequels' Pull): a pulsing low hum, two tugs, a slow swell
    {0.3f, 0.15f, 0.50f, 110.0f, 110.0f, 9.0f, 0.6f},
    Beats({{0.0f, 0.05f, 0.65f, 110.0f}, {0.09f, 0.07f, 0.85f, 90.0f}}),
    Beats({{0.0f, 0.16f, 0.40f, 80.0f}})};
Feel const kLift{  // a float up (Lift, the sequels' Singularity): a light hum rising, three rising ticks, a soft float
    {0.3f, 0.10f, 0.38f, 220.0f, 320.0f, 0.0f, 0.0f},
    Beats({{0.0f, 0.02f, 0.35f, 240.0f}, {0.06f, 0.02f, 0.50f, 280.0f}, {0.12f, 0.03f, 0.70f, 320.0f}}),
    Beats({{0.0f, 0.12f, 0.30f, 260.0f}})};
Feel const kSlam{  // a blow down (Slam): a falling tremble, one heavy thud; it lands at once
    {0.3f, 0.15f, 0.55f, 140.0f, 100.0f, 16.0f, 0.5f},
    Beats({{0.0f, 0.09f, 1.0f, 70.0f}}),
    {}};
Feel const kShield{  // the hold on the chest (Barrier): a swell through the hold; the chest's own confirmation plays the cast
    {0.0f, 0.10f, 0.35f, 150.0f, 150.0f, 0.0f, 0.0f},
    {},
    {}};
Feel const kFistPush{  // a punch (Warp, Biotic Charge): a rough hum, a hard punch and its kick, a thump as it flies
    {0.3f, 0.20f, 0.65f, 100.0f, 140.0f, 22.0f, 0.45f},
    Beats({{0.0f, 0.05f, 1.0f, 110.0f}, {0.07f, 0.03f, 0.50f, 80.0f}}),
    Beats({{0.0f, 0.07f, 0.80f, 90.0f}})};
Feel const kFistLift{  // a hold in the air (Stasis): a rising whine, a crisp freeze (two clicks), a tick as it takes
    {0.3f, 0.18f, 0.55f, 260.0f, 340.0f, 0.0f, 0.0f},
    Beats({{0.0f, 0.02f, 1.0f, 320.0f}, {0.045f, 0.02f, 0.80f, 320.0f}}),
    Beats({{0.0f, 0.02f, 0.50f, 320.0f}})};
Feel const kFistPull{  // a drain (Reave, Dark Channel, Dominate): a slow deep pulse, a draining rumble, a deep thump
    {0.3f, 0.20f, 0.60f, 90.0f, 80.0f, 6.0f, 0.7f},
    Beats({{0.0f, 0.08f, 0.90f, 90.0f}, {0.10f, 0.10f, 0.60f, 70.0f}, {0.22f, 0.12f, 0.35f, 60.0f}}),
    Beats({{0.0f, 0.08f, 0.70f, 70.0f}})};
Feel const kFistSlam{  // a ground hit (Nova, Shockwave): a heavy tremble, a double impact; it lands at once
    {0.3f, 0.25f, 0.75f, 120.0f, 80.0f, 18.0f, 0.55f},
    Beats({{0.0f, 0.08f, 1.0f, 70.0f}, {0.12f, 0.10f, 0.80f, 60.0f}}),
    {}};
Feel const kNone{};
Pattern const kFocusClick = Beats({{0.0f, 0.025f, 0.45f, 240.0f}});
Pattern const kFistClick = Beats({{0.0f, 0.035f, 0.70f, 110.0f}});

void Start(State& state, Pattern const& pattern, int priority, double time) {
    if (pattern.count == 0) return;
    bool const busy = state.next < state.playing.count;
    if (busy && priority < state.priority) return;  // a click never cuts a commit or a release short
    state.playing = pattern;
    state.startedAt = time;
    state.next = 0;
    state.priority = priority;
}

}  // namespace

float Pattern::Length() const {
    float end = 0.0f;
    for (int i = 0; i < count; ++i) {
        Beat const& b = beats[static_cast<std::size_t>(i)];
        end = std::max(end, b.at + b.seconds);
    }
    return end;
}

Feel const& FeelOf(Gesture gesture) {
    switch (gesture) {
    case Gesture::Push: return kPush;
    case Gesture::Pull: return kPull;
    case Gesture::Lift: return kLift;
    case Gesture::Slam: return kSlam;
    case Gesture::Shield: return kShield;
    case Gesture::FistPush: return kFistPush;
    case Gesture::FistLift: return kFistLift;
    case Gesture::FistPull: return kFistPull;
    case Gesture::FistSlam: return kFistSlam;
    case Gesture::None: break;
    }
    return kNone;
}

Pattern const& FocusClick() {
    return kFocusClick;
}

Pattern const& FistClick() {
    return kFistClick;
}

Output Step(State& state, Input const& in) {
    Output out;
    float const dt = static_cast<float>(std::clamp(in.time - state.lastTime, 0.0, 0.1));
    state.lastTime = in.time;
    if (in.stop) {
        state.playing = {};
        state.next = 0;
        state.priority = 0;
        state.level = 0.0f;
        state.humming = Gesture::None;
        if (state.humOn) {
            out.continuous = true;  // amplitude 0: stop it
            state.humOn = false;
        }
        return out;
    }

    // The cues, by priority: the commit, the release, the layers' clicks.
    if (in.committed != Gesture::None) {
        Start(state, FeelOf(in.committed).commit, 3, in.time);
        state.quietUntil = in.time + kQuietAfterCommitS;
        state.level = 0.0f;
    }
    if (in.released != Gesture::None) Start(state, FeelOf(in.released).release, 2, in.time);
    if (in.focusTaken) Start(state, FocusClick(), 1, in.time);
    if (in.fistClosed) Start(state, FistClick(), 1, in.time);  // both at once: the fist's, the heavier
    if (state.next < state.playing.count) {
        Beat const& beat = state.playing.beats[static_cast<std::size_t>(state.next)];
        if (in.time >= state.startedAt + beat.at) {
            out.pulse = true;
            out.beat = beat;
            ++state.next;
        }
    }

    // The wind-up's hum.
    Feel const& feel = FeelOf(in.building);
    Hum const& hum = feel.windUp;
    float want = 0.0f;
    float hz = 0.0f;
    bool const humming = in.building != Gesture::None && in.time >= state.quietUntil && hum.highAmplitude > 0.0f &&
                         in.progress >= hum.startAt;
    if (humming) {
        float const k = hum.startAt < 1.0f ? std::clamp((in.progress - hum.startAt) / (1.0f - hum.startAt), 0.0f, 1.0f) : 1.0f;
        want = hum.lowAmplitude + (hum.highAmplitude - hum.lowAmplitude) * k;
        hz = hum.lowHz + (hum.highHz - hum.lowHz) * k;
        if (in.building != state.humming) {
            state.humming = in.building;
            state.humSince = in.time;
        }
    }
    float const tau = want > state.level ? kHumAttackS : kHumReleaseS;
    state.level += (want - state.level) * (1.0f - std::exp(-dt / tau));
    if (state.level < kHumFloor && want <= 0.0f) {
        state.level = 0.0f;
        state.humming = Gesture::None;
    }
    float amplitude = state.level;
    if (amplitude > 0.0f && state.humming != Gesture::None) {
        Hum const& playing = FeelOf(state.humming).windUp;
        if (playing.pulseHz > 0.0f) {
            float const phase = 2.0f * kPi * playing.pulseHz * static_cast<float>(in.time - state.humSince);
            amplitude *= 1.0f - playing.pulseDepth + playing.pulseDepth * (0.5f + 0.5f * std::cos(phase));
        }
        if (hz <= 0.0f) hz = playing.lowHz;  // fading out: the pitch it had
    }
    if (state.level >= kHumFloor) {  // the eased level, not the pulse's dip: a tug's trough never stops and restarts it
        out.continuous = true;
        out.amplitude = std::min(amplitude, 1.0f);
        out.frequency = hz;
        state.humOn = true;
    } else if (state.humOn) {
        out.continuous = true;  // amplitude 0: stop it
        state.humOn = false;
    }
    return out;
}

}  // namespace mevr::vr::biotics::haptics

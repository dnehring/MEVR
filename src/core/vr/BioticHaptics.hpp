// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/BioticGestures.hpp"

#include <array>

// What the biotic hand feels (the owner, 2026-11-26: "different haptics to correspond with different modes", the gesture felt
// "before we actually do the biotic", all of the cues "in different combinations depending upon the biotic in question" and a
// wind-up of its own per gesture; research/88 section 13). Four cues in the left hand:
//   the wind-up   a hum while a motion builds toward its gesture (Step::building, Step::progress), rising with it: felt before
//                 the cast, gone if the motion doesn't make it; each gesture its own (a smooth rising hum, a tug, a tremble ...);
//   the commit    the snap the instant the gesture is recognized and cast, each gesture its own rhythm;
//   the release   a thump when the game's power actually leaves the hand (ME1's BioPawn.ReleasePower, about 0.5 s after the
//                 cast; the sequels' projectile spawning), only for the gestures whose power goes somewhere;
//   the layers    a click when the trigger takes the focus, a heavier, lower one when the fist closes with it (the fist layer).
// Open-hand gestures feel lighter and higher, the fist layer's heavier and lower. Amplitudes are at the default strength
// ([PowerWheel] haptic 0.35: the caller scales by haptic / 0.35); frequencies are hints a runtime may flatten, so rhythm and
// strength carry each feel. Pure (no OpenXR, no engine): game/PowerWheel plays the output through HostServices hapticPulseHz
// and hapticContinuous. Unit-tested in tests/BioticHapticsTests.cpp.
namespace mevr::vr::biotics::haptics {

struct Beat {
    float at = 0.0f;         // seconds after the cue began
    float seconds = 0.0f;
    float amplitude = 0.0f;  // 0..1 at the default strength
    float frequency = 0.0f;  // Hz; 0 the runtime's choice
};
inline constexpr int kMaxBeats = 4;
struct Pattern {
    std::array<Beat, kMaxBeats> beats{};
    int count = 0;
    float Length() const;    // seconds until its last beat ends
};

// The wind-up: from `startAt` of the motion's progress the hum rises from lowAmplitude to highAmplitude and its pitch from lowHz
// to highHz; pulseHz > 0 pulses it at that rate by pulseDepth (a tug, a tremble), 0 a smooth hum.
struct Hum {
    float startAt = 0.3f;
    float lowAmplitude = 0.0f;
    float highAmplitude = 0.0f;
    float lowHz = 0.0f;
    float highHz = 0.0f;
    float pulseHz = 0.0f;
    float pulseDepth = 0.0f;
};

struct Feel {
    Hum windUp;
    Pattern commit;   // none (count 0) where another confirmation plays (the shield's chest confirmation)
    Pattern release;  // none where the power lands at once (the slams) or stays with Shepard (the shield)
};
Feel const& FeelOf(Gesture gesture);
Pattern const& FocusClick();
Pattern const& FistClick();

struct Input {
    double time = 0.0;
    // The wind-up: Step::building and Step::progress, only for a gesture whose power would cast now (game/PowerWheel: assigned,
    // available, ready, with a target where it needs one).
    Gesture building = Gesture::None;
    float progress = 0.0f;
    Gesture committed = Gesture::None;  // recognized and cast this tick
    Gesture released = Gesture::None;   // the game's power left the hand this tick
    bool focusTaken = false;            // the trigger became the focus this tick
    bool fistClosed = false;            // the fist closed with the focus this tick
    bool stop = false;                  // biotics ended or the hand was lost: silence
};

struct State {
    Pattern playing;
    double startedAt = -1e9;
    int next = 0;               // the next beat of `playing`
    int priority = 0;           // the commit 3, the release 2, the layers' clicks 1
    float level = 0.0f;         // the hum's eased strength (before its pulse)
    Gesture humming = Gesture::None;
    double humSince = 0.0;      // its pulse's phase
    double quietUntil = -1e9;   // after a commit the hum holds off (the arm's return hums for nothing)
    double lastTime = 0.0;
    bool humOn = false;         // a continuous request is out: a stop is owed when it ends
};

struct Output {
    // The hum: send it (amplitude 0 stops it) when `continuous`.
    bool continuous = false;
    float amplitude = 0.0f;
    float frequency = 0.0f;
    // At most one beat a tick (the host plays one pulse a frame per hand).
    bool pulse = false;
    Beat beat;
};

inline constexpr float kQuietAfterCommitS = 0.3f;
inline constexpr float kHumAttackS = 0.02f;   // the hum's easing up ...
inline constexpr float kHumReleaseS = 0.04f;  // ... and down (a motion that doesn't make it fades in about 0.15 s)
inline constexpr float kHumFloor = 0.01f;     // quieter than this is off

Output Step(State& state, Input const& input);

}  // namespace mevr::vr::biotics::haptics

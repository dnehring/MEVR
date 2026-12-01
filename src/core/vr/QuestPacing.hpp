// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <deque>
#include <string_view>
#include <vector>

namespace mevr::vr::quest_pacing {
enum class Action { Refresh, RefreshCycle, Performance };
// Unknown tokens fail closed. List order is significant; auto is headset-specific.
std::vector<Action> Actions(std::string_view value, bool streamed);
// The frame loop's wait (research/22 "A Quest stuck at half rate after a load"): true = xrWaitFrame for the next frame right
// after xrEndFrame, before the game renders it (the early wait); false = at Present, once the game has rendered the frame
// (Halcyon's own order, the late wait). [Performance] earlyFrameWait: `automatic` when the key is absent or "auto", else
// `forced` (its value as a number: 0 the late wait, anything else the early one). `streamed`: a streamed Meta headset
// (colour::StreamedHeadset), which auto always gives the late wait. `autoEarlyElsewhere`: what auto means for any other
// headset, the game's own default (ME1 true: the PS VR2 needed the early wait for 90 Hz in October 2026; the sequels true too
// since 2026-11-28, the owner's answer to question 21 after lane BETA11 measured it halving their render thread, research/94).
bool EarlyWait(bool automatic, int forced, bool streamed, bool autoEarlyElsewhere);
char const* Name(Action action);
// [Performance] refreshHz (the owner, 2026-11-30: the sequels at 90 Hz; a Quest 3 over Virtual Desktop ran ME3 at 144 Hz, a
// 6.94 ms period its 6.8 ms render thread missed, and 144 with reprojection didn't pan smoothly; research/sequel-render-levers.md
// "ME3, Shepard's cabin"): the display rate to ask the runtime for, given the one it runs at and the ones it lists. Returns the
// listed rate nearest `target` (the lower of two as near), or 0 when nothing should be asked: no target (0 or less), no list,
// or the runtime already within half a hertz of that rate.
float ChooseRefreshRate(float target, float current, std::vector<float> const& listed);
struct Sample {
    double now = 0, interval = 0, work = 0, period = 0;
    bool eligible = false;
    std::uint64_t level = 0; // stable world identity; zero means unknown, never replenishes the budget
    double gpuWork = -1, gpuAge = -1; // seconds; completed GPU span and age at this sample, negative means unavailable
};
enum class Event { None, Entering, Recovering, Recovered, GaveUp };
struct Result {
    Event event = Event::None;
    double rate = 0, workP90 = 0, elapsed = 0;
    unsigned tries = 0;
};
class Detector {
public:
    Result Step(Sample const& sample, unsigned maxTries, bool force = false);
    void Suspend(); // focus/mode/invalid sample: fresh evidence, same level budget and cooldown
private:
    struct Reading { double time, interval, work, period; };
    std::deque<Reading> readings_;
    std::uint64_t level_ = 0;
    unsigned tries_ = 0;
    bool stuck_ = false, gaveUp_ = false;
    double entered_ = 0, lastTry_ = -1e30, healthySince_ = 0;
};

// Ownership of the cached frame prediction. Failed begin keeps the waited ticket; a load must
// finish a begun ticket, never throw it away and wait/begin a second frame over it.
struct FrameSlot {
    enum class State { Empty, Waited, Begun } state = State::Empty;
    bool Pending() const { return state != State::Empty; }
    bool NeedsBegin() const { return state == State::Waited; }
    void Waited() { state = State::Waited; }
    void Begun() { state = State::Begun; }
    void Clear() { state = State::Empty; } // after ownership transferred, or session STOPPING
};
} // namespace mevr::vr::quest_pacing

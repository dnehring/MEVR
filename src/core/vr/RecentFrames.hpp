// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <mutex>
#include <string>
#include <vector>

// The last seconds of frame timing, always kept (research/123): every VR frame's interval, the display period the runtime
// handed out, the time in xrWaitFrame and xrEndFrame and the render thread's own work; every engine tick's interval and its
// work. A bug report carries them with a one-line verdict on who set the pace, so "it was laggy" arrives with the lag in it
// (the 0.5.2 report of 2026-12-06 held ME2 at 60 fps against 90 Hz, and nothing in it said why). Pure: the host's recorder
// (plugin/RecentFrames) fills the rings; tested in tests/Main.cpp.
namespace mevr::vr::recent_frames {

// One VR frame, from one xrEndFrame's return to the next one's on the thread that submits.
struct Frame {
    double atS = 0;          // its end, seconds on the recorder's clock
    float intervalMs = 0;    // since the previous frame's end
    float periodMs = 0;      // the display period xrWaitFrame handed out for it (0: none seen)
    float waitMs = 0;        // in xrWaitFrame, wall (its own and, with the early wait, the next frame's)
    float endFrameMs = 0;    // in xrEndFrame, wall
    float busyMs = -1;       // the submitting thread's CPU time over the interval (-1: not measured, e.g. a thread change)
};

// One engine tick on the game thread.
struct Tick {
    double atS = 0;        // its end
    float intervalMs = 0;  // since the previous tick's start
    float engineMs = 0;    // the engine's own tick, wall
    float hostMs = 0;      // the whole hook: the engine's tick and ours, wall
};

// A fixed ring: the newest N records, the oldest overwritten. Its own lock (one writer thread, a reader now and then).
template <class T, std::size_t N>
class Ring {
public:
    void Push(T const& value) {
        std::lock_guard lock(mutex_);
        items_[next_ % N] = value;
        ++next_;
    }
    // Oldest first.
    std::vector<T> Copy() const {
        std::lock_guard lock(mutex_);
        std::size_t const count = next_ < N ? next_ : N;
        std::vector<T> out;
        out.reserve(count);
        for (std::size_t i = next_ - count; i < next_; ++i) out.push_back(items_[i % N]);
        return out;
    }
    void Clear() {
        std::lock_guard lock(mutex_);
        next_ = 0;
    }

private:
    mutable std::mutex mutex_;
    std::array<T, N> items_{};
    std::size_t next_ = 0;
};

inline constexpr std::size_t kFrames = 8192;  // 30 s at 240 Hz with room
inline constexpr std::size_t kTicks = 8192;
inline constexpr double kWindowSeconds = 30.0;

struct Summary {
    std::size_t frames = 0;
    std::size_t ticks = 0;
    double seconds = 0;            // the frames' span
    double fps = 0;                // frames over that span
    double intervalMedianMs = 0;
    double intervalP90Ms = 0;
    double headsetPeriodMs = 0;    // the shortest display period handed out (the 5th percentile): the headset's refresh
    double headsetHz = 0;
    double periodMedianMs = 0;     // the period handed out most of the time (twice the headset's: the runtime throttles)
    double throttledShare = 0;     // frames handed a period of 1.5 headset periods or more
    double overShare = 0;          // frames whose interval was 1.5 headset periods or more (a missed display)
    double waitMedianMs = 0;
    double endFrameMedianMs = 0;
    double busyMedianMs = -1;      // -1: no frame measured it
    double busyP90Ms = -1;
    double tickIntervalMedianMs = 0;
    double engineMedianMs = 0;
    double hostMedianMs = 0;
};

// The records whose end falls within `windowS` before `nowS`.
Summary Summarize(std::vector<Frame> const& frames, std::vector<Tick> const& ticks, double nowS, double windowS = kWindowSeconds);

enum class Pace { NoFrames, FullRate, Throttled, RenderThread, GameThread, Outside };
char const* PaceName(Pace pace);  // "no-frames", "full-rate", "throttled", "render-thread", "game-thread", "outside"

struct Verdict {
    Pace pace = Pace::NoFrames;
    std::string text;  // one or two sentences for REPORT.md and the log
};
Verdict Judge(Summary const& summary);

// The report's perf/recent-frames.json: the summary, the verdict, then the records (times from the window's start).
std::string Json(Summary const& summary, Verdict const& verdict, std::vector<Frame> const& frames, std::vector<Tick> const& ticks,
    double nowS, double windowS = kWindowSeconds);

} // namespace mevr::vr::recent_frames

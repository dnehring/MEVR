// SPDX-License-Identifier: MIT
#include "core/vr/RecentFrames.hpp"

#include <algorithm>
#include <format>

namespace mevr::vr::recent_frames {
namespace {

// The value at fraction `q` of the sorted values (nearest rank); 0 for none.
double Quantile(std::vector<double> values, double q) {
    if (values.empty()) return 0;
    std::sort(values.begin(), values.end());
    std::size_t const at = static_cast<std::size_t>(q * static_cast<double>(values.size() - 1) + 0.5);
    return values[std::min(at, values.size() - 1)];
}

std::string Ms(double value) {
    return std::format("{:.1f}", value);
}

std::string Capital(std::string text) {
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = static_cast<char>(text[0] - 'a' + 'A');
    return text;
}

} // namespace

Summary Summarize(std::vector<Frame> const& frames, std::vector<Tick> const& ticks, double nowS, double windowS) {
    Summary s;
    double const from = nowS - windowS;
    std::vector<double> intervals, periods, waits, ends, busy;
    double first = 0, last = 0;
    for (Frame const& f : frames) {
        if (f.atS < from || f.atS > nowS || f.intervalMs <= 0) continue;
        if (s.frames == 0) first = f.atS - f.intervalMs * 1e-3;
        last = f.atS;
        ++s.frames;
        intervals.push_back(f.intervalMs);
        if (f.periodMs > 0) periods.push_back(f.periodMs);
        waits.push_back(f.waitMs);
        ends.push_back(f.endFrameMs);
        if (f.busyMs >= 0) busy.push_back(f.busyMs);
    }
    if (s.frames > 0) {
        s.seconds = last - first;
        s.fps = s.seconds > 0 ? static_cast<double>(s.frames) / s.seconds : 0;
        s.intervalMedianMs = Quantile(intervals, 0.5);
        s.intervalP90Ms = Quantile(intervals, 0.9);
        s.waitMedianMs = Quantile(waits, 0.5);
        s.endFrameMedianMs = Quantile(ends, 0.5);
        if (!busy.empty()) {
            s.busyMedianMs = Quantile(busy, 0.5);
            s.busyP90Ms = Quantile(busy, 0.9);
        }
        if (!periods.empty()) {
            s.headsetPeriodMs = Quantile(periods, 0.05);
            s.periodMedianMs = Quantile(periods, 0.5);
        }
        if (s.headsetPeriodMs > 0) {
            s.headsetHz = 1000.0 / s.headsetPeriodMs;
            std::size_t throttled = 0, over = 0;
            for (double p : periods) throttled += p >= 1.5 * s.headsetPeriodMs ? 1 : 0;
            for (double i : intervals) over += i >= 1.5 * s.headsetPeriodMs ? 1 : 0;
            s.throttledShare = static_cast<double>(throttled) / static_cast<double>(periods.size());
            s.overShare = static_cast<double>(over) / static_cast<double>(intervals.size());
        }
    }
    std::vector<double> tickIntervals, engine, host;
    for (Tick const& t : ticks) {
        if (t.atS < from || t.atS > nowS) continue;
        ++s.ticks;
        if (t.intervalMs > 0) tickIntervals.push_back(t.intervalMs);
        engine.push_back(t.engineMs);
        host.push_back(t.hostMs);
    }
    s.tickIntervalMedianMs = Quantile(tickIntervals, 0.5);
    s.engineMedianMs = Quantile(engine, 0.5);
    s.hostMedianMs = Quantile(host, 0.5);
    return s;
}

char const* PaceName(Pace pace) {
    switch (pace) {
    case Pace::NoFrames: return "no-frames";
    case Pace::FullRate: return "full-rate";
    case Pace::Throttled: return "throttled";
    case Pace::RenderThread: return "render-thread";
    case Pace::GameThread: return "game-thread";
    case Pace::Outside: return "outside";
    }
    return "unknown";
}

Verdict Judge(Summary const& s) {
    Verdict v;
    if (s.frames < 30 || s.seconds < 1.0) {
        v.pace = Pace::NoFrames;
        v.text = std::format("Too few VR frames in the last {:.0f} s to judge ({}): the headset wasn't showing the game (a load, the "
                             "flat front end, the headset asleep).", kWindowSeconds, s.frames);
        return v;
    }
    std::string const rate = s.headsetHz > 0 ? std::format("{:.1f} fps against the headset's {:.0f} Hz", s.fps, s.headsetHz)
                                             : std::format("{:.1f} fps (no display period seen)", s.fps);
    std::string const work = std::format(
        "per {} ms frame (median) the render thread worked {} ms{}, the game thread's tick took {} ms",
        Ms(s.intervalMedianMs), s.busyMedianMs >= 0 ? Ms(s.busyMedianMs) : std::string("?"),
        s.busyP90Ms >= 0 ? " (p90 " + Ms(s.busyP90Ms) + ")" : std::string(), Ms(s.hostMedianMs));
    if (s.headsetHz > 0 && s.fps >= 0.95 * s.headsetHz && s.overShare < 0.05) {
        v.pace = Pace::FullRate;
        v.text = "Full rate: " + rate + "; " + work + ".";
        return v;
    }
    if (s.headsetPeriodMs > 0 && s.throttledShare >= 0.5) {
        v.pace = Pace::Throttled;
        v.text = std::format("The runtime throttled the game: {}; xrWaitFrame handed out a {} ms display period ({:.0f}% of frames "
                             "at 1.5 headset periods or more), so the headset showed reprojected frames in between. SteamVR does this "
                             "after missed frames when motion smoothing is off. {}.",
            rate, Ms(s.periodMedianMs), 100.0 * s.throttledShare, Capital(work));
        return v;
    }
    double const frame = s.intervalMedianMs;
    if (s.busyMedianMs >= 0 && s.busyMedianMs >= 0.85 * frame) {
        v.pace = Pace::RenderThread;
        v.text = "The render thread sets the pace: " + rate + "; " + work +
                 " (its own work, or the driver spinning for a held GPU: a frame-timing capture tells them apart).";
        return v;
    }
    if (s.tickIntervalMedianMs > 0 && s.hostMedianMs >= 0.85 * s.tickIntervalMedianMs) {
        v.pace = Pace::GameThread;
        v.text = "The game thread sets the pace: " + rate + "; " + work + " of each " + Ms(s.tickIntervalMedianMs) + " ms tick.";
        return v;
    }
    v.pace = Pace::Outside;
    v.text = "The frame waits outside the game: " + rate + ", yet " + work +
             std::format("; each frame spent {} ms in xrWaitFrame and {} ms in xrEndFrame. Something outside the mod's and the engine's own work "
                         "holds each frame: the GPU, the runtime's compositor, the desktop window or a frame limiter.",
                 Ms(s.waitMedianMs), Ms(s.endFrameMedianMs));
    return v;
}

std::string Json(Summary const& s, Verdict const& v, std::vector<Frame> const& frames, std::vector<Tick> const& ticks, double nowS,
    double windowS) {
    std::string escaped;
    for (char c : v.text) {
        if (c == '"' || c == '\\') escaped += '\\';
        escaped += c;
    }
    std::string out = "{\n";
    out += std::format("  \"windowSeconds\": {:.0f},\n  \"pace\": \"{}\",\n  \"verdict\": \"{}\",\n", windowS, PaceName(v.pace), escaped);
    out += std::format(
        "  \"summary\": {{\"frames\": {}, \"ticks\": {}, \"seconds\": {:.2f}, \"fps\": {:.2f}, \"intervalMedianMs\": {:.3f}, "
        "\"intervalP90Ms\": {:.3f}, \"headsetHz\": {:.2f}, \"headsetPeriodMs\": {:.3f}, \"periodMedianMs\": {:.3f}, "
        "\"throttledShare\": {:.3f}, \"overShare\": {:.3f}, \"waitMedianMs\": {:.3f}, \"endFrameMedianMs\": {:.3f}, "
        "\"busyMedianMs\": {:.3f}, \"busyP90Ms\": {:.3f}, \"tickIntervalMedianMs\": {:.3f}, \"engineMedianMs\": {:.3f}, "
        "\"hostMedianMs\": {:.3f}}},\n",
        s.frames, s.ticks, s.seconds, s.fps, s.intervalMedianMs, s.intervalP90Ms, s.headsetHz, s.headsetPeriodMs, s.periodMedianMs,
        s.throttledShare, s.overShare, s.waitMedianMs, s.endFrameMedianMs, s.busyMedianMs, s.busyP90Ms, s.tickIntervalMedianMs,
        s.engineMedianMs, s.hostMedianMs);
    double const from = nowS - windowS;
    out += "  \"frameColumns\": [\"atS\", \"intervalMs\", \"periodMs\", \"waitMs\", \"endFrameMs\", \"busyMs\"],\n  \"frames\": [";
    bool firstRow = true;
    for (Frame const& f : frames) {
        if (f.atS < from || f.atS > nowS) continue;
        out += std::format("{}\n    [{:.4f}, {:.3f}, {:.3f}, {:.3f}, {:.3f}, {:.3f}]", firstRow ? "" : ",", f.atS - from, f.intervalMs,
            f.periodMs, f.waitMs, f.endFrameMs, f.busyMs);
        firstRow = false;
    }
    out += "\n  ],\n  \"tickColumns\": [\"atS\", \"intervalMs\", \"engineMs\", \"hostMs\"],\n  \"ticks\": [";
    firstRow = true;
    for (Tick const& t : ticks) {
        if (t.atS < from || t.atS > nowS) continue;
        out += std::format("{}\n    [{:.4f}, {:.3f}, {:.3f}, {:.3f}]", firstRow ? "" : ",", t.atS - from, t.intervalMs, t.engineMs, t.hostMs);
        firstRow = false;
    }
    out += "\n  ]\n}\n";
    return out;
}

} // namespace mevr::vr::recent_frames

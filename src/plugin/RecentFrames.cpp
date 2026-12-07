// SPDX-License-Identifier: MIT
#include "plugin/RecentFrames.hpp"

#include "core/vr/RecentFrames.hpp"

#include <Windows.h>
#include <intrin.h>

#include <atomic>
#include <fstream>

namespace mevr::host::recent_frames {
namespace {

namespace rf = vr::recent_frames;

double QpcFrequency() {
    static double const frequency = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return static_cast<double>(f.QuadPart);
    }();
    return frequency;
}

double Seconds(std::int64_t qpc) {
    return static_cast<double>(qpc) / QpcFrequency();
}

float Ms(std::int64_t delta) {
    return static_cast<float>(1000.0 * static_cast<double>(delta) / QpcFrequency());
}

rf::Ring<rf::Frame, rf::kFrames> gFrames;
rf::Ring<rf::Tick, rf::kTicks> gTicks;

// The submitting thread's state between two xrEndFrame returns. Only that thread writes it; a change of thread restarts it.
std::atomic<DWORD> gFrameThread{0};
std::int64_t gLastEndQpc = 0;
std::uint64_t gLastCycles = 0;   // QueryThreadCycleTime: the thread's own cycles, on the time stamp counter's scale
std::uint64_t gLastTsc = 0;      // __rdtsc at the same moment
std::int64_t gWaitQpc = 0;       // xrWaitFrame's wall time since the last end
std::int64_t gPeriodNs = 0;      // the last period handed out

// The game thread's tick (only the game thread calls these).
std::int64_t gTickBegin = 0;
std::int64_t gEngineBegin = 0;
std::int64_t gEngineEnd = 0;
std::int64_t gLastTickBegin = 0;

std::uint64_t ThreadCycles() {
    ULONG64 cycles = 0;
    QueryThreadCycleTime(GetCurrentThread(), &cycles);
    return cycles;
}

} // namespace

std::int64_t Now() {
    LARGE_INTEGER q{};
    QueryPerformanceCounter(&q);
    return q.QuadPart;
}

void WaitFrame(std::int64_t beginQpc, std::int64_t endQpc, std::int64_t periodNs) {
    if (GetCurrentThreadId() != gFrameThread.load(std::memory_order_relaxed)) return;  // the next EndFrame adopts the thread
    gWaitQpc += endQpc - beginQpc;
    if (periodNs > 0) gPeriodNs = periodNs;
}

void EndFrame(std::int64_t beginQpc, std::int64_t endQpc) {
    DWORD const thread = GetCurrentThreadId();
    std::uint64_t const cycles = ThreadCycles();
    std::uint64_t const tsc = __rdtsc();
    if (thread != gFrameThread.load(std::memory_order_relaxed)) {
        gFrameThread.store(thread, std::memory_order_relaxed);
        gLastEndQpc = endQpc;
        gLastCycles = cycles;
        gLastTsc = tsc;
        gWaitQpc = 0;
        return;
    }
    rf::Frame f;
    f.atS = Seconds(endQpc);
    f.intervalMs = Ms(endQpc - gLastEndQpc);
    f.periodMs = static_cast<float>(static_cast<double>(gPeriodNs) * 1e-6);
    f.waitMs = Ms(gWaitQpc);
    f.endFrameMs = Ms(endQpc - beginQpc);
    // The thread's cycles against the time stamp counter's over the same span: the share of it the thread ran.
    if (tsc > gLastTsc && cycles >= gLastCycles) {
        double const share = static_cast<double>(cycles - gLastCycles) / static_cast<double>(tsc - gLastTsc);
        f.busyMs = static_cast<float>((share > 1.0 ? 1.0 : share) * f.intervalMs);
    }
    gFrames.Push(f);
    gLastEndQpc = endQpc;
    gLastCycles = cycles;
    gLastTsc = tsc;
    gWaitQpc = 0;
}

void TickBegin() {
    gTickBegin = Now();
    gEngineBegin = gEngineEnd = 0;
}

void EngineBegin() {
    gEngineBegin = Now();
}

void EngineEnd() {
    gEngineEnd = Now();
}

void TickEnd() {
    if (gTickBegin == 0) return;
    std::int64_t const end = Now();
    rf::Tick t;
    t.atS = Seconds(end);
    t.intervalMs = gLastTickBegin != 0 ? Ms(gTickBegin - gLastTickBegin) : 0.0f;
    t.engineMs = gEngineEnd > gEngineBegin && gEngineBegin != 0 ? Ms(gEngineEnd - gEngineBegin) : 0.0f;
    t.hostMs = Ms(end - gTickBegin);
    gTicks.Push(t);
    gLastTickBegin = gTickBegin;
    gTickBegin = 0;
}

bool Save(std::filesystem::path const& file, std::string* verdict) {
    std::vector<rf::Frame> const frames = gFrames.Copy();
    std::vector<rf::Tick> const ticks = gTicks.Copy();
    double const now = Seconds(Now());
    rf::Summary const summary = rf::Summarize(frames, ticks, now);
    rf::Verdict const judged = rf::Judge(summary);
    if (verdict != nullptr) *verdict = judged.text;
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    std::string const text = rf::Json(summary, judged, frames, ticks, now);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

} // namespace mevr::host::recent_frames

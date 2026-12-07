// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

// The last 30 s of frame timing, always kept (core/vr/RecentFrames, research/123), in every game's host: fed by the frame-
// breakdown probe's wrapped xrWaitFrame and xrEndFrame (plugin/PerfProbe, installed by each renderer's bridge) and the engine
// tick hook (plugin/Entry). A few clock reads per frame and per tick; nothing written until a bug report asks (ReportRequest).
namespace mevr::host::recent_frames {

std::int64_t Now();  // QPC

// The submitting thread, around the runtime's calls. `periodNs`: the display period the wait handed out (0: none).
void WaitFrame(std::int64_t beginQpc, std::int64_t endQpc, std::int64_t periodNs);
void EndFrame(std::int64_t beginQpc, std::int64_t endQpc);

// The game thread: the hook's start, the engine's tick around it, the hook's end.
void TickBegin();
void EngineBegin();
void EngineEnd();
void TickEnd();

// Writes perf/recent-frames.json's content to `file` (the last 30 s); `verdict` gets its one line. Any thread.
bool Save(std::filesystem::path const& file, std::string* verdict);

} // namespace mevr::host::recent_frames

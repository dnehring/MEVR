// SPDX-License-Identifier: MIT
// This process's video memory as Windows sees it, for the log (research/78 "The second of them crashed"): ME2 died of heap
// corruption 11 ms after the mod failed to make a plain 27 MB texture, with DLSS's two 5232 x 2944 outputs live, and no log
// said whether the card's memory was full.
//
// IDXGIAdapter3::QueryVideoMemoryInfo: local is the card's own memory, shared the system memory the GPU may use. The budget is
// what Windows lets this process hold now, after every other program on the GPU (the desktop, the headset's streamer, other
// tools); past it Windows moves the process's resources out of the card, and new ones may fail.
//
// Log lines: `video memory: <adapter>, N GB dedicated` once; `video memory: local A used of a B budget (P%), shared ...; over
// the last N readings: peak, least headroom` every 10 s; `video memory: over budget: ...` (warn) the first time a 10 s window
// goes over; `video memory: <what> failed: <reading>; the device ...` (error) at a failed creation.
#pragma once

#include <d3d11.h>

#include <cstdint>
#include <string>

namespace mevr::d3d11::video_memory {

struct Reading {
    bool valid = false;
    std::uint64_t localUsage = 0, localBudget = 0, localReserve = 0;
    std::uint64_t sharedUsage = 0, sharedBudget = 0;
};

// One reading in words: "local 18.2 GB used of a 21.9 GB budget (83%), shared 0.6 GB of 16.0 GB".
std::string Describe(Reading const& reading);

// A 10 s window's figures (pure: the offline tests drive it).
struct Window {
    Reading last;
    std::uint64_t peakUsage = 0;
    std::int64_t leastHeadroom = 0;   // local budget minus usage at the tightest reading (negative: over budget)
    unsigned readings = 0, overBudget = 0;
    void Add(Reading const& reading);
    std::string Line() const;
};

// QueryVideoMemoryInfo for this process on the device's adapter (kept while the device is the same).
Reading Read(ID3D11Device* device);

// Once a frame from the renderer's Present (the perf seam on every game; the render thread): a reading every 250 ms, the
// window's line every 10 s, a warning the first time a window goes over budget.
void Frame(ID3D11DeviceContext* context);

// A creation that failed (`what`, e.g. "blit: copy texture 3488x1960"): this moment's reading and whether the device was
// removed, at most 8 lines a 10 s window. `device` may be null (a caller with none at hand): the last frame's adapter.
void Failed(ID3D11Device* device, std::string const& what);

} // namespace mevr::d3d11::video_memory

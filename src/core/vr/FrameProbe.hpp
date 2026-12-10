// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

// The frame-breakdown probe's records and their CSV form (plugin/PerfProbe, research/22). Pure; tested
// in tests/Main.cpp. Times go out in milliseconds since the capture began, on the CPU's clock; GPU
// timestamps are mapped onto that clock with the probe's clock syncs.
namespace mevr::vr::frame_probe {

// Steps of one frame on Halcyon's render thread, in the order they happen. A frame runs from the end of
// one Present (its start) to the end of the next.
enum Point : int {
    kStart = 0,      // the previous Present returned
    kPass0,          // Stereo 2's first eye captured, at the clear that starts the second (the last one)
    kPresent,        // Present entered: the game's work for both eyes and the UI is issued
    kPreamble,       // Halcyon's Present hook preamble done (GPU timing tick, the pass publish, its logs)
    kFrameEntry,     // its frame function entered, after the runtime's event poll
    kFrameReads,     // its game-state reads done (camera mode name, game mode)
    kFrameCine,      // its cine decision published
    kFramePrepared,  // pre-wait pacing done (also present when wait/begin already ran for this frame)
    kWaitBegin,      // xrWaitFrame
    kWaitEnd,
    kBeginBegin,     // xrBeginFrame
    kBeginEnd,
    kInputBegin,     // our controllers: xrSyncActions, the action reads, the locates, haptics, floor
    kInputEnd,
    kFrameBegunEnd,  // the rest of our OnFrameBegun (test loop, publishing)
    kFrameReady,     // own ticket consumed; copies/layers can proceed, even with cached begin/input
    kOverlayBegin,   // our quads: HUD panel, reticle, sights, squad menu, wheel
    kOverlayEnd,
    kEndFrameBegin,  // xrEndFrame: the eye copies are issued by now
    kEndFrameEnd,
    kNextWaitBegin,  // wait/begin/input for N+1, after ending this row's frame N
    kNextWaitEnd,
    kNextBeginBegin,
    kNextBeginEnd,
    kNextInputBegin,
    kNextInputEnd,
    kNextFrameBegunEnd,
    kEnd,            // Present returns (after the desktop mirror's present, on the frames it runs)
    kPointCount
};

// The column stem for a point: "start", "pass0", "present", ...
char const* PointName(int point);

// The points that also take a GPU timestamp, and a point's index among them (-1: none).
inline constexpr std::array<int, 5> kGpuPoints{kStart, kPass0, kPresent, kEndFrameBegin, kEnd};
int GpuIndex(int point);

// The render levers' occlusion counters (plugin/RenderLevers ProbeCounters), monotonic and wrapping, read at the frame's
// start, the first eye's capture and Present: what each half of a frame asked of its occlusion (research/125 section 7h).
enum OcclusionCounter : int {
    kUmbraReads = 0,   // GetQueryData reads inside Umbra's resolve
    kUmbraUnready,     // ... that came back without a result
    kUmbraHidden,      // ... that answered 0 (hidden)
    kUe3Reads,         // GetQueryData reads outside it (the engine's own primitive occlusion)
    kUe3Unready,       // ... without a result
    kHeldMarks,        // instances Umbra marked visible in an eye render (held visibility's count, the lever at 1 or 2)
    kHeldFresh,        // ... of them new to that eye
    kHeldRefused,      // ... refused (the lever at 2)
    kRender0Draws,     // draws inside the frame's first scene render (a capture nested in it included)
    kRender1Draws,     // ... its second
    kOtherRenderDraws, // ... a third or later scene render, or a capture render (the scene render hook's own path)
    kOcclusionCounterCount
};
char const* OcclusionCounterName(int counter);
// The points the occlusion counters are read at, and a point's index among them (-1: none).
inline constexpr std::array<int, 3> kOcclusionPoints{kStart, kPass0, kPresent};
int OcclusionIndex(int point);

// GPU time by stage of the scene render (research/125 section 7j): while a capture runs, the render levers' pass hooks take a
// GPU timestamp as each stage begins and ends, labelled with the stage, which scene render of the frame it belongs to and the
// edge. Durations are inclusive (a stage called inside another counts in both) and summed over a stage's calls in that render.
// The names are the render levers' hooks'; what each draws is research/22's and research/32's (LE1's functions, ME2's matched
// instruction for instruction: tools/ghidra/symbols-le2.csv).
enum GpuStage : int {
    kStageRender = 0,    // the whole scene render (FSceneRenderer::Render; on sharePass 5 the second eye's replay inside it)
    kStageUmbraBase,     // RenderUmbraBasePass: the world's opaque base pass (the render levers' "prepass")
    kStageBeforeLights,  // the before-lights pass: the engine's own occlusion queries
    kStageDpgPass,       // a depth priority group's "pass": its lights
    kStageDpgLights,     // a depth priority group's "lights": its translucency
    kStageForeground,    // the foreground pass
    kStageFinish,        // the scene render's finish: the post-process chain (the engine's own, without the replay after it)
    kStageSecondEye,     // sharePass 5: the second eye's replay, after the finish
    kStageCount
};
char const* GpuStageName(int stage);
inline constexpr int kStageRenders = 3;           // the frame's first scene render, its second, any other (a capture's)
inline constexpr std::size_t kStageStamps = 128;  // per frame (64 ran out in 15% of ME2's frames); later ones dropped, counted
struct StageStamp {
    std::uint8_t stage = 0;
    std::uint8_t render = 0;
    bool end = false;
};

struct Frame {
    std::array<StageStamp, kStageStamps> stages{};      // the GPU stage stamps in the order issued (stageCount of them)
    std::array<std::uint64_t, kStageStamps> stageGpu{};  // their GPU ticks, once collected
    std::uint8_t stageCount = 0;
    std::uint8_t stagesDropped = 0;
    std::array<std::array<std::uint32_t, kOcclusionCounterCount>, kOcclusionPoints.size()> occlusion{};
    bool occlusionValid = false;                       // the render levers answered (a host without them: no columns' values)
    std::array<std::int64_t, kPointCount> qpc{};       // QueryPerformanceCounter; 0: not reached
    std::array<std::uint64_t, kPointCount> cycles{};   // the render thread's cycle count there
    std::array<std::uint32_t, kPointCount> draws{};    // immediate-context draws so far (a wrapping counter)
    std::array<std::uint64_t, kGpuPoints.size()> gpu{};  // GPU timestamp ticks; 0: none
    bool gpuValid = false;             // the timestamps arrived and the GPU clock held steady
    std::int64_t swapchainWaitQpc = 0;  // spent in xrWaitSwapchainImage, summed
    std::int64_t displayPeriodNs = 0;   // xrWaitFrame's predictedDisplayPeriod
    bool shouldRender = true;
    bool xrFrame = false;               // xrWaitFrame ran (a headset frame)
    std::uint32_t accessViolations = 0;  // raised on any thread during the frame
    std::uint32_t pass0Marks = 0;       // how often the first eye was captured (the last one counts)
    std::uint32_t renderThread = 0, previousRenderThread = 0;
    bool cpuValid = true;              // false across a thread handoff: cycle counters are unrelated
};

// A frame's GPU ms per render and stage: each end pairs with the latest open begin of its stage and render (a stamp without
// its pair adds nothing); -1 where no pair closed. Needs frame.gpuValid and the GPU's tick rate.
using StageMs = std::array<std::array<double, kStageCount>, kStageRenders>;
StageMs StageDurations(Frame const& frame, double gpuFrequency);

// A nonblocking instrumentation lease. Concurrent/nested Presents keep running, but are not sampled
// into the same row. It never serializes the game or holds a mutex across an XR/runtime call.
class PresentOwnership {
public:
    bool TryEnter(std::uint32_t thread) {
        if (thread == 0) return false;
        std::uint32_t empty = 0;
        return owner_.compare_exchange_strong(empty, thread, std::memory_order_acq_rel);
    }
    void Leave(std::uint32_t thread) {
        owner_.compare_exchange_strong(thread, 0, std::memory_order_release);
    }
    std::uint32_t Owner() const { return owner_.load(std::memory_order_acquire); }
private:
    std::atomic<std::uint32_t> owner_{0};
};

// One engine tick on the game thread: the engine's own tick, then ours (the host's and the mod's).
struct Tick {
    std::int64_t beginQpc = 0;
    std::int64_t engineEndQpc = 0;
    std::int64_t endQpc = 0;
    std::uint64_t beginCycles = 0;
    std::uint64_t engineEndCycles = 0;
    std::uint64_t endCycles = 0;
    // Appended instrumentation: preserve the original engine/host columns and their meaning.
    std::int64_t hookBeginQpc = 0;
    std::int64_t drainBeginQpc = 0;
    std::uint64_t hookBeginCycles = 0;
    std::uint64_t drainBeginCycles = 0;
    std::uint32_t queuedCalls = 0;
};

// Numeric identities are process-local, never dereferenced when writing the finished capture.
// outcome: 0 skipped (object gone), 1 executed, 2 faulted. Includes validation and dispatch.
struct QueuedCall {
    std::size_t tick = 0;
    std::uintptr_t object = 0, function = 0;
    std::int64_t beginQpc = 0, endQpc = 0;
    std::uint64_t beginCycles = 0, endCycles = 0;
    int outcome = 0;
};

// One reading of the GPU clock against the CPU's, taken with the GPU idle: GPU time minus CPU time, in
// seconds, at a QPC instant.
struct ClockSync {
    std::int64_t qpc = 0;
    double gpuMinusCpu = 0.0;
    bool valid = false;
};

struct Clocks {
    double qpcFrequency = 0.0;    // QPC ticks per second
    double cycleFrequency = 0.0;  // thread cycle counts per second
    double gpuFrequency = 0.0;    // GPU timestamp ticks per second
    std::int64_t originQpc = 0;   // the capture's start: time 0 in the CSVs
    ClockSync syncBegin;
    ClockSync syncEnd;
};

// The GPU-minus-CPU offset at `qpc`: interpolated between the two syncs (the clocks drift a little),
// or the one that is valid; 0 with none.
double GpuOffsetAt(Clocks const& clocks, std::int64_t qpc);

// A GPU timestamp on the CPU's clock, in ms since the capture began (`qpc`: when, roughly, for the drift).
double GpuMs(Clocks const& clocks, std::uint64_t ticks, std::int64_t qpc);

// CSV, one line per frame: index; per point t_<name> (ms since the capture began), busy_<name> (the
// render thread's busy ms since the frame's start) and draws_<name> (since the frame's start), empty for
// points not reached; gpu_<name> (ms, CPU clock) for the GPU points; then the frame's extras, the occlusion
// counters, and per render and stage gst_<stage>_r<render> (GPU ms, empty: none) and gst_dropped. Lines end
// in "\n".
std::string FrameCsvHeader();
std::string FrameCsvRow(std::size_t index, Frame const& frame, Clocks const& clocks);

// CSV: original six columns, then whole-hook/queue timing and queued-call count. Missing marks stay empty.
std::string TickCsvHeader();
std::string TickCsvRow(std::size_t index, Tick const& tick, Clocks const& clocks);
std::string QueuedCallCsvHeader();
std::string QueuedCallCsvRow(std::size_t index, QueuedCall const& call, Clocks const& clocks);

} // namespace mevr::vr::frame_probe

// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string>

// Frame pacing (research/22 "A Quest stuck at half rate after a load", "Quest cadence detection"; T10): the frame loop's
// wait ([Performance] earlyFrameWait, frameLoop) and the streamed-Meta cadence watch with its recovery requests
// ([Performance] pacingRecovery, pacingRecoveryTries). One module for the three games' hosts; each renderer reaches it
// through its seams (LE1's MELEVR::MevrBridge::EarlyFrameWait, FullFrameLoop and QuestPacing*; the sequels' MevrSeams group 7
// of the same names, plugin/HalcyonSequelBridge.cpp). All on the Present thread.
namespace mevr::host::quest_pacing {
void PresentBegin();
void PresentEnd();
// CPU cycles spent in runtime calls are excluded even when the compositor blocks there.
class RuntimeCall {
public:
    RuntimeCall();
    ~RuntimeCall();
private:
    std::uint64_t begin_;
};
std::string StatusJson(); // Present thread, also used by snapshots
bool NextFramePhase();
void SetNextFramePhase(bool next);

// The seams' bodies (the renderer's instance and its loader's xrGetInstanceProcAddr, whether XR_FB_display_refresh_rate and
// XR_EXT_performance_settings were enabled on it; each submitted frame's facts right after its xrEndFrame; the session's
// STOPPING, before its xrEndSession).
void Init(void* instance, void* getProc, bool refreshEnabled, bool performanceEnabled) noexcept;
bool FullFrameLoop() noexcept;
bool Enabled() noexcept;
void Frame(void* session, int state, bool capped, std::uint64_t level, std::int64_t period, bool shouldRender,
    std::int64_t prediction, unsigned layers, int result) noexcept;
void Stopped() noexcept;
// [Performance] earlyFrameWait (vr::quest_pacing::EarlyWait), re-read once a second, logged when it changes.
// `autoEarlyElsewhere`: the game's auto for a headset that isn't a streamed Meta one (ME1 true, the sequels false).
bool EarlyFrameWait(bool autoEarlyElsewhere) noexcept;
// Counts the display rate changes [Performance] refreshHz put in place (once the runtime runs at the asked rate): a renderer
// that learned the rate once a session learns it again when this moves (MevrSeams::DisplayRefreshGeneration).
unsigned RefreshGeneration() noexcept;
} // namespace mevr::host::quest_pacing

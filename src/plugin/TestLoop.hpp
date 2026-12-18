// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/Controllers.hpp"

#include <openxr/openxr.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct ID3D11Texture2D;
namespace mevr::vr::recording {
struct FloorSample;  // core/vr/PoseRecording.hpp
}

// The headset test loop (CLAUDE.md, "Test loop"): lets Claude check VR changes without the player
// describing what they see. LE1 and LE2, with Halcyon's renderer in the host.
//
// Eye snapshots: what each eye shows, saved as PNGs to %LOCALAPPDATA%\MEVR\snapshots\<stamp>-left.png
// and -right.png (the world with our HUD panel, reticle, squad weapon menu and Halcyon's menu drawn
// in, as the compositor shows them), the layers on their own (-left-world.png, -hud.png, -squad.png,
// -menu.png, and the guided calibration's -calibration*.png), and
// <stamp>.json (head, controllers, aim ray, the mod's arm IK and weapon state, the layers). The
// swapchain images are copied into staging textures on the Present thread as they are released,
// mapped two or more frames later (no stall), and converted and written on a worker thread.
//
// Pose recording and replay: the head's eye views and both controllers (poses and inputs) per frame
// to %LOCALAPPDATA%\MEVR\recordings\<stamp>.mevrrec (core/vr/PoseRecording), and back as if they were
// live: the controllers where our actions are synced (HalcyonBridge's OnFrameBegun), the head where
// Halcyon locates its views (the wrapped xrLocateViews, keeping the runtime's FOVs). Replayed buttons
// and sticks only when asked (inputs=1), so a replay doesn't fire weapons by default. Since 2026-11-19 a recording
// also carries the host's floor sample (the eyes over the floor, plugin/XrHost), and a replay drives that sample too
// (ReplayFloor): the recorded one, or for an older or synthetic recording the live one moved by the replayed head's
// height, so a recorded crouch, lean or reach reaches posture, floor lock, body scale and the holsters.
//
// Triggers: End (snapshot) and Home (recording on/off) while the game has focus; both stick clicks
// tapped together (snapshot: down and up within 300 ms; held 400 ms they open Halcyon's menu instead,
// HalcyonBridge with gamepad::UpdateStickChord); the menu's VR hands tab; and request files in
// %LOCALAPPDATA%\MEVR, polled once a second, read and deleted:
//   snapshot.request  [count=N] [interval=seconds] [delay=seconds] [tag=word]
//   record.request    [start|stop|toggle] [seconds=N]
//   replay.request    <path.mevrrec | latest | stop> [loop=1] [inputs=1]
//   perf.request      [seconds=N] [delay=seconds] [tag=word]   (the frame-breakdown probe, plugin/PerfProbe)
//   eyediff.request   [tag=word]   (one paired frame's two D3D11 streams compared, plugin/DrawReplay)
// %LOCALAPPDATA%\MEVR\testloop.status (JSON, rewritten once a second from the game thread's tick) says what is
// recording or replaying, the last snapshot's JSON, and "world": when it was written (a file that stops changing means
// the game thread stopped ticking), the engine ticks, and how long since a Present and since a Present with a scene
// render (render_levers::WorldDrawn: a loading screen draws no scene, a load that never ends stays so).
// tools/game-watch.ps1 turns it into a verdict.
//
// Both of Halcyon's renderers (LE1's and ME2's) give it the same: their session's function slots once resolved
// (WrapSessionFunctions), each new session, each begun frame (with the controllers) and the game thread's tick. On LE2 the
// perf.request and eyediff.request files are taken and ignored (the probe and the draw replay are LE1's host only so far).
namespace mevr::host::testloop {

// ---- Present thread (Halcyon's frame loop) ----------------------------------------------------------
// The renderer has resolved its session functions (MevrBridge::WrapSessionFunctions, either game): each slot is
// replaced with our wrapper, the real function kept (xrAcquireSwapchainImage and xrReleaseSwapchainImage: the images for
// snapshots; xrEndFrame: the layers; xrLocateViews: the head recorded, or a replay's put in its place). A slot already
// holding our wrapper is left alone.
void WrapSessionFunctions(void** acquireSwapchainImage, void** releaseSwapchainImage, void** endFrame,
    void** locateViews) noexcept;
// A new session: forget every swapchain seen (their handles die with the old session).
void OnSessionCreated(XrSession session);
// After xrBeginFrame and the live controller sync, before the sample is published: records the frame,
// or replaces `state` with the replay's (poses; buttons and sticks too with inputs=1), and runs the
// snapshot capture. `focused`: the session has input focus.
// Applies queued developer renderer controls on the owning Present thread.
void OnPresent();
void OnFrameBegun(XrSession session, XrSpace appSpace, XrTime displayTime, bool focused,
                  vr::controllers::State& state);
// While a replay runs (Replaying()), the floor sample plugin/XrHost publishes for `displayTime`, the frame's (its MeasureFloor,
// the same thread, right before OnFrameBegun): `out` the replayed frame's own floor where the recording has one, else `live`
// moved by the replayed head's height in the app space over the live head's `liveHeadY` (vr::recording::ReplayedFloor). False
// (`out` untouched) when no replay has started, or it ends this frame: the live sample stands.
bool ReplayFloor(XrTime displayTime, vr::recording::FloorSample const& live, std::optional<float> liveHeadY,
                 vr::recording::FloorSample& out);
// Our own quads (HalcyonOverlays), right before a swapchain image is released: Halcyon's go through
// the wrapped xrReleaseSwapchainImage instead.
void OnImageWritten(XrSwapchain swapchain, ID3D11Texture2D* image);
// The renderer is about to copy `source` into eye `eye`'s image (0 left, 1 right; ME2's CopyTextureToEyeFullFrame): a
// snapshot armed now also saves the source as <stamp>-source-left/right.png, so an eye that comes out wrong tells whether
// the game's picture or the copy into the eye was.
void OnEyeSource(int eye, ID3D11Texture2D* source);
#if (defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)) && defined(MEVR_STEREO_NGX)
// A snapshot can compare the engine's raw eye with the same eye after DLSS and before the headset copy.
void OnDlssEye(int eye, ID3D11Texture2D* input, ID3D11Texture2D* output);
#endif
// Right after that copy, before the image is released: saved as <stamp>-copied-left/right.png (the image the renderer
// wrote, by its own pointer; the eye layer is the image the test loop finds by the acquired index at its release).
void OnEyeCopied(int eye, ID3D11Texture2D* image);
// Complete the staged sample after release without accessing the now-unowned image.
// Failed publication discards the copied-eye diagnostic.
void OnEyeReleased(int eye, bool published);
// A snapshot is armed: a quad that redraws only on change (the omni-tool's rail) draws and releases an image this frame,
// or the snapshot has no copy of it. Any thread.
bool SnapshotArmed();
// The armed snapshot's stamp (empty when none is armed) and the snapshots' folder: a module that saves images of its own
// for a snapshot names them <stamp>-<what>.png there (the depth layer's -left-depth.png, research/78). Present thread.
std::string ArmedSnapshotStamp();
std::wstring SnapshotFolder();
// A swapchain whose images never change once filled (the reticle): its pixels (premultiplied
// sRGB RGBA8, 0xAABBGGRR), drawn into snapshots instead of a copy.
void SetStaticImage(XrSwapchain swapchain, std::uint32_t width, std::uint32_t height, std::vector<std::uint32_t> pixels);
// A static image's pixels (SetStaticImage), copied; false if `swapchain` has none (the spectator camera, plugin/Spectator).
bool CopyStaticImage(XrSwapchain swapchain, std::uint32_t& width, std::uint32_t& height, std::vector<std::uint32_t>& pixels);
// Something else that wants one swapchain's image right before Halcyon releases it (the gun sights'
// scope copies the eye image it magnifies: plugin/SightLayers). One at a time; `tap` nullptr (or a null
// swapchain) clears it. Present thread.
using ReleaseTap = void (*)(XrSwapchain swapchain, ID3D11Texture2D* image);
void SetReleaseTap(XrSwapchain swapchain, ReleaseTap tap);
// Names a swapchain's layer in snapshots ("hud", "reticle"); ForgetSwapchain when it's destroyed.
void NameSwapchain(XrSwapchain swapchain, char const* name);
void ForgetSwapchain(XrSwapchain swapchain);
// Halcyon's menu quad this frame (MevrBridge::OnMenuQuad): the quad layer that matches is "menu".
// `position` as submitted; `headLocked`: in VIEW space (placed from the rendered head in snapshots),
// else in the app space (world-locked panels: the eyes' space, placed as is).
void NoteMenuQuad(float const position[3], bool headLocked, float width, float height);

// ---- Any thread ----------------------------------------------------------------------------------------
// A replay drives the controllers (and with inputs=1, the buttons and sticks).
bool Replaying();
bool ReplayDrivesInputs();
bool Recording();

struct SnapshotRequest {
    int count = 1;
    double intervalSeconds = 0.0;
    double delaySeconds = 0.0;
    std::string tag;          // appended to the file names
    char const* trigger = "key";
};
void RequestSnapshot(SnapshotRequest const& request);
// `command`: -1 toggle, 0 stop, 1 start. `seconds` > 0: stop by itself after that long.
void RequestRecording(int command, double seconds = 0.0);
// Loads a recording (empty path or "latest": the newest in the recordings folder) and plays it from
// the next frame. Stops a recording in progress. `fovs`: the recorded per-eye FOVs stand in for the runtime's too
// (a real headset's asymmetric projections on the fake headset, research/37).
// `head` false (head=0 in replay.request): the runtime's head stays live and only the controllers (and with `inputs` the
// buttons and sticks) are replayed: our fake headset's driver plays the head through SteamVR (research/125).
bool StartReplay(std::wstring const& path, bool loop, bool inputs, bool fovs = false, std::string* error = nullptr,
    bool head = true);
void StopReplay();
// The last [Report] recentSeconds (30) of the head and controllers, kept in memory (frozen while the main menu is open), written
// to `path` as a .mevrrec for a bug report (research/100). Any thread but the Present thread; waits up to 2 s for the next
// headset frame to copy them. False when nothing is kept (no frames, recentSeconds 0) or the file can't be written.
bool SaveRecent(std::filesystem::path const& path, double* seconds = nullptr);

struct Status {
    bool recording = false;
    double recordingSeconds = 0.0;
    bool replaying = false;
    bool replayLoop = false;
    bool replayInputs = false;
    bool replayFovs = false;
    double replaySeconds = 0.0;
    double replayDuration = 0.0;
    std::string replayPath;
    std::string lastRecording;
    std::string lastSnapshot;  // the last snapshot's JSON
    int snapshotsPending = 0;
    bool framesRunning = false;  // a headset frame ran in the last second
};
Status GetStatus();

// ---- Game thread -----------------------------------------------------------------------------------
// After each engine tick: the keys, the request files (once a second), the status file.
void Tick(float deltaSeconds);

// ---- The mod's state for snapshots (HostServices v8) ----------------------------------------------
// True while a snapshot is pending: the mod then publishes its status each tick.
bool ModStatusWanted();
// A JSON object (arm IK, hand aim, weapon), copied.
void SetModStatus(char const* json);

} // namespace mevr::host::testloop

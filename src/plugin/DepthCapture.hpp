// SPDX-License-Identifier: MIT
#pragma once

// Inside the per-eye depth layer (plugin/DepthLayer.hpp, research/78 and research/80): what the shared host module
// (plugin/DepthLayer.cpp: settings, the gate, the swapchain, the resample pass, logs, snapshots) and each game's capture
// (where the eye renders' depth is copied) say to each other. One capture is linked per host:
//   - plugin/DepthCaptureLe1.cpp: ME1's one-Draw frames (sharePass 5), through plugin/DrawReplay's clear and draw taps and
//     plugin/RenderLevers' eye-render tap; index 0 the first eye's render, 1 the replay;
//   - plugin/DepthCaptureSequel.cpp: ME2's (and later ME3's) two engine renders a Present, through RenderLevers' depth taps,
//     the renderer's clear seam and its left-eye snapshot seam (the pair latch, core PairLatch).
// Render thread throughout (the taps, the clears and the submit all run on the game's rendering thread).

#include "core/vr/DepthLayer.hpp"
#include "core/vr/MotionCapture.hpp"
#include "halcyon/MevrSeams.h"

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>

namespace mevr::host::depth_layer {

namespace core = vr::depth_layer;

constexpr std::uint64_t kCaptureFreshMs = 100;   // a frame's depth older than this belongs to another frame
constexpr int kTapLogFrames = 3;                 // the first frames' clear sequences, logged whole (and the first gameplay frames')

// %LOCALAPPDATA%\MEVR\settings.ini, [Stereo] ([Stereo.LE1] / [Stereo.LE2] / [Stereo.LE3] for one game), read once.
struct Settings {
    bool loaded = false;
    bool on = false;
    bool motionSnapshot = false;      // [Stereo] motionSnapshot, alongside submitDepth
    bool temporalGuides = false, temporalJitter = false;
    int alternateFrameWarp = 0;
    unsigned alternateFrameWarpGuard = 0; // horizontal render margin in pixels on each side (LE2)
    bool alternateFrameWarpDebug = false; // [Stereo] alternateFrameWarpDebug: the warped eye tinted by where each pixel came from
    // [Stereo] alternateFrameWarpUnion (1 by default): under the moving hybrid (5) both eyes render the union of the two eyes'
    // horizontal views, so the full eye holds the warped eye's outer band at this frame's time instead of that eye's last
    // frame (research/78 "The hybrid's outer band"). 0: each eye's own frustum, the band from history.
    bool alternateFrameWarpUnion = true;
    // [Stereo] alternateFrameWarpEffects (1 by default): under the moving hybrid the near render starts black, and what it draws
    // past its geometry (effects that write no depth: an ammo power's flames on the gun, glows, holograms) is laid over the
    // warped eye in place of the full eye's copy, which the warp would put at the background's depth (research/78 "Effects that
    // write no depth"). Read at attach (the render levers' hook).
    bool alternateFrameWarpEffects = true;
    // [Stereo] alternateFrameWarpInEngine (1 by default): move the AFW mode-5 opaque warp inside Pass 1 right before
    // RenderFog/RenderDistortion/RenderTranslucency on linear HDR SceneColor + D24S8 SceneDepth so UE3 renders all
    // translucency and distortion at every distance natively for both eyes. Set to 0 to use the legacy post-Present warp.
    bool alternateFrameWarpInEngine = true;
    // DLSS Super Resolution (dlssSr 1 or 2) turned `on` and the temporal jitter on by itself, the player's own submitDepth and
    // temporalJitter being 0: alternate frame warping may run with it (research/78 "AFW with DLSS"), each frame's whole eye
    // reconstructed before the warp builds the other, and no depth submitted on a warped frame.
    bool dlssDrivesGuides = false;
    // [Stereo] submitDepth = 1 itself: each eye's depth chained to its projection view for the runtime
    // (XR_KHR_composition_layer_depth). DLSS Super Resolution turns `on` for its capture, guides and depth images only:
    // with the depth handed to it as well, Virtual Desktop's session broke 3-5 s into ME2's gameplay (LibOVR
    // ovrError_RuntimeException, the headset frozen; research/78 "Broken on Quest 3 through Virtual Desktop").
    bool handToRuntime = false;
    double infiniteM = 10000.0;       // [Stereo] depthInfiniteM: the stand-in for an infinite plane; 0 submits +inf
    core::Source source = core::Source::Compose;   // [Stereo] depthSource = auto | final | world
    int worldClear = 2;               // [Stereo] depthWorldClear: the scene depth's clear the world is copied before (1-based)
    // [Stereo] depthWorld = foreground | clear (research/78 run 3): where each eye's world depth is copied. foreground (the
    // default): when the eye render's foreground pass begins; clear: before the scene depth's clear number depthWorldClear
    // (DEP1's rule, LE1 only; LE1's tail has only one).
    bool worldAtForeground = true;
    // [Debug] depthCensus = 1: enable the periodic 10 s GPU depth readback census (off by default to avoid periodic readback stalls).
    bool depthCensus = false;
};
Settings const& CurrentSettings();

// A copy of an eye render's scene depth, with the view the resample pass reads.
struct Copy {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    D3D11_TEXTURE2D_DESC desc{};
};
struct Family {
    DXGI_FORMAT copy = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
};
Family FamilyOf(DXGI_FORMAT f);
// CopyResource of `source` into `c` (made or remade at its size and family), timed on the GPU and counted.
bool CopyInto(ID3D11DeviceContext* context, Copy& c, ID3D11Resource* source, D3D11_TEXTURE2D_DESC const& desc);
// Inspect the currently bound DSV on `context` as a fallback scene-depth target (shared across LE1 and sequel captures).
Microsoft::WRL::ComPtr<ID3D11Texture2D> BoundDepthTarget(ID3D11DeviceContext* context, UINT expectW, UINT expectH,
    bool allowTaller, D3D11_TEXTURE2D_DESC& outDesc);

// The shared module's state the captures follow.
bool MayCaptureNow();          // the last submit's verdict (core MayCapture): this frame's taps may copy
bool LastFrameGameplay();      // the last frame was on foot with the world layer (its clear sequence is logged)
bool TapThread();              // a tap on this thread may capture (core ThreadFollow::Tap)
bool Faulted();
void NoteFault(char const* where);   // an exception in a tap: off for the session (the submit logs where)
void ExpectedSize(UINT* width, UINT* height);   // the colour source's size at the last submit (0 before the first)
bool SampleFrame();            // this frame counts its depth targets and samples its depth values (the census)
std::string const& SampleLabel();
// A log line that could come every frame: at most `max` a 10 s window, the rest counted in the 10 s line.
struct Limited {
    int logged = 0;
    std::uint64_t quiet = 0;
};
bool Allow(Limited& l, int max);

namespace capture {

// The log's names of index 0 and 1: the render pass 0's colour came from, and pass 1's (LE1: "first eye", "replay").
extern char const* const kPassName[2];
// The settings line's words for depthWorld = foreground.
extern char const* const kWorldAtForeground;

// The instance has the extension and the setting is on (`on`): the taps go in (logged); else they come out.
void Install(bool on);

struct EyeDepth {
    bool copyColour = false; // sequels submit a render-target-only left capture and a live backbuffer
    bool singleDepthComplete = false; // automatic depth selection proved one copy contains the whole eye
    core::Terms projection{}; // actual projection before multiplication by the translated view
    std::optional<std::array<float,2>> jitterNdc;
    std::optional<vr::motion_capture::View> renderView;
    bool world = false, final = false;           // this frame's copies exist
    Copy const* worldCopy = nullptr;             // where they are (may hold another frame's when the flags are false)
    Copy const* finalCopy = nullptr;
    core::SourceChoice choice;                   // what the resample takes
    float foregroundClear = 1.0f;                // the foreground clear's value (compose)
    UINT srcWidth = 0, srcHeight = 0;            // the resample's source rectangle (top left of the copies)
    int sceneClears = 0;                         // for the source line
};
struct FrameDepth {
    bool matchedRasterPair = false;
    std::array<std::array<float,2>,2> forwardUv{{{.5f,.5f},{.5f,.5f}}};
    bool both = false;          // both eyes' depth captured in this frame's render(s), fresh (core Facts::depthBothEyes)
    bool sizesMatch = false;    // core Facts::sizesMatch
    bool worldBoth = false;     // both eyes had a world copy (the 10 s line's count)
    EyeDepth pass[2];           // [0] the render pass 0's colour came from, [1] pass 1's
    bool haveTerms = false;     // the projection's depth terms were read
    core::Terms terms;
};
// The submit, before the gate: this frame's depth. `colour` the frame's colour[0]'s description (zero if none).
FrameDepth Take(MevrSeams::DepthLayerFrame const& frame, D3D11_TEXTURE2D_DESC const& colour, std::uint64_t nowMs,
                bool beforeEyeCopy = false);
// The gate's per-game facts.
bool HeldView(int gameMode);
bool Gameplay(int gameMode);
// After the submit (its gate ran): the frame's captures end, its clear sequence is logged.
void EndFrame();
// The Present moved to another thread: what was captured belongs to the old one.
void Drop();
// The 10 s line's part of the capture ("" for none), and what it counts reset.
std::string WindowText();

// For the power VFX (plugin/Vfx, research/86 section 9.7): this frame's world depth of render pass `pass` (0 the left eye's
// render, 1 the right's), read before the frame's submit takes the pair; render thread. False when none is fresh (the depth
// layer off, nothing captured, or LE1's capture, which doesn't offer it yet).
struct Peek {
    ID3D11ShaderResourceView* view = nullptr;   // the world copy's (lives until the next capture of that slot)
    UINT width = 0, height = 0;                 // the copy's size
    UINT usedWidth = 0, usedHeight = 0;         // the part the eye's colour covers (its top left)
    core::Terms terms;
    bool haveTerms = false;
};
bool PeekWorld(int pass, std::uint64_t nowMs, Peek* out);
// This capture offers its depth to the power VFX (the sequels' yes; LE1's no): the depth layer installs its taps for them
// without the layer itself (capture only).
bool OffersPeek();

// Read only actual scene renders from this Present. With a single draw the left-copy latch has no pair.
bool PeekAlternateEye(bool single, std::uint64_t sequence, D3D11_TEXTURE2D_DESC const& colour, EyeDepth (&eyes)[2],
                      char const** failure = nullptr);
// The live scene depth texture learned at the foreground clear (render thread; nullptr until learned).
ID3D11Texture2D* SceneDepthTexture() noexcept;
// The two renders PeekAlternateEye returned, joined with their raster record (MevrMetricView::MatchRaster): each eye's
// temporal jitter, and what the guides need of a peeked eye (research/78 "AFW with DLSS"). False: no record for them.
bool AlternateEyeGuides(std::uint64_t world, D3D11_TEXTURE2D_DESC const& colour, EyeDepth (&eyes)[2]);

} // namespace capture
} // namespace mevr::host::depth_layer

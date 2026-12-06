// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// Per-eye depth with the world's projection layer, LE1, LE2 and LE3 (research/78, research/80): the shared module, in the three
// games' hosts, over each game's capture (plugin/DepthCapture.hpp). A development spike, off by default: [Stereo] submitDepth = 1
// in %LOCALAPPDATA%\MEVR\settings.ini ([Stereo.LE1] / [Stereo.LE2] / [Stereo.LE3] for one game; file-only; no menu row; read once at the
// instance's creation). Its levers, file-only too: depthInfiniteM (10000: an infinite plane submitted at that many metres; 0
// submits +infinity), depthSource (auto | final | world), depthWorld (foreground | clear) and depthWorldClear (LE1).
//
// What it does when on:
//   - instance: asks for XR_KHR_composition_layer_depth only when the runtime lists it (MevrSeams::DepthLayerWanted);
//   - LE1, each one-Draw frame (sharePass = 5): plugin/DrawReplay's depth-clear tap and plugin/RenderLevers' eye-render tap
//     copy each eye's scene depth out of its render (plugin/DepthCaptureLe1); LE2 and LE3, each of their two engine renders: RenderLevers'
//     depth taps, the renderer's clear and left-eye snapshot seams (plugin/DepthCaptureSequel); the world's depth before the
//     foreground pass clears it, and where needed the render's end, only on frames whose last frame could carry depth (core
//     MayCapture: nothing at the front end, flat panels, the cinema screen, menus), on the thread the Present runs on
//     (followed: it changes at a level load; research/78 section 6);
//   - at the frame's end (MevrSeams::DepthLayerSubmit): core/vr/DepthLayer's gate; on an allowed frame both eyes' depth
//     resampled onto the colour's grid into one depth swapchain (two array slices, or one double-wide image), and an
//     XrCompositionLayerDepthInfoKHR chained on each projection view, with the range read off the engine's projection.
// Off: no extension asked, no swapchain, no taps, nothing chained (byte-identical frames).
// Logs "depth layer:"; snapshots "depthLayer" and <stamp>-left-depth.png, -right-depth.png, depth\<stamp>.json (the alignment).
namespace mevr::host::depth_layer {

// {"enabled": ..., "extension": ..., "format": ..., "submitted": N, "why": {...}, "range": {...}, ...}, or "null" when off.
std::string StatusJson();

#if defined(MEVR_STEREO_NGX)
struct DlssStatus {
    int mode, quality;
    bool producedEyes, failed;
    unsigned baseWidth = 0, baseHeight = 0;
};
// Called by the in-game menu on the render thread.
DlssStatus SessionDlssStatus() noexcept;
#endif

} // namespace mevr::host::depth_layer

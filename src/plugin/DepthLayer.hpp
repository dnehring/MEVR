// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// Per-eye depth with the world's projection layer, LE1 (Halcyon's ME1 renderer in the host): research/78. A development
// spike, off by default: [Stereo] submitDepth = 1 in %LOCALAPPDATA%\MEVR\settings.ini (file-only; no menu row; read once at
// the instance's creation). Its levers, file-only too: depthInfiniteM (10000: an infinite plane submitted at that many
// metres; 0 submits +infinity), depthSource (auto | final | world), depthWorldClear (2: each eye's world depth copied
// before the scene depth's second clear in its render, the foreground's).
//
// What it does when on:
//   - instance: asks for XR_KHR_composition_layer_depth only when the runtime lists it (MevrBridge::DepthLayerWanted);
//   - each one-Draw frame (sharePass = 5): plugin/DrawReplay's depth-clear tap and plugin/RenderLevers' eye-render tap copy
//     each eye's scene depth out of its render (the world's before the foreground pass clears it, and the render's end),
//     only on frames whose last frame could carry depth (core MayCapture: nothing at the front end, flat panels, the cinema
//     screen, menus), on the thread the Present runs on (followed: it changes at a level load; research/78 section 6);
//   - at the frame's end (MevrBridge::DepthLayerSubmit): core/vr/DepthLayer's gate; on an allowed frame both eyes' depth
//     resampled onto the colour's grid into one depth swapchain (two array slices, or one double-wide image), and an
//     XrCompositionLayerDepthInfoKHR chained on each projection view, with the range read off the engine's projection.
// Off: no extension asked, no swapchain, no taps, nothing chained (byte-identical frames).
// Logs "depth layer:"; snapshots "depthLayer" and <stamp>-left-depth.png, -right-depth.png, depth\<stamp>.json (the alignment).
namespace mevr::host::depth_layer {

// {"enabled": ..., "extension": ..., "format": ..., "submitted": N, "why": {...}, "range": {...}, ...}, or "null" when off.
std::string StatusJson();

} // namespace mevr::host::depth_layer

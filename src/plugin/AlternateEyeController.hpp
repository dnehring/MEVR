// SPDX-License-Identifier: MIT
#pragma once

// The hybrid stereo's controller (research/78, "AFW"), one for the sequels' renderers: each frame it takes the two scene
// renders the depth capture kept (plugin/DepthCaptureSequel), warps the full eye into the other eye's camera
// (core/d3d11/AlternateEyeWarp) and asks the game thread, through plugin/AlternateEyeExperiment's request seam, which eye to
// render in full next and whether the other is the clipped near render. Moved out of ME2's renderer (its me2_xr.cpp, where it
// was written for ME2 on 2026-12-05) so ME3's renderer calls the same code (research/78-afw-trilogy-feasibility section 8.0).
// Each renderer keeps only its own seams: what makes a frame eligible, where the two images come from, the submit's routing
// and crop. Kept to C++17 and forward declarations: ME3's renderer tree builds as C++17.

#include <cstdint>
#include <string>

struct ID3D11DeviceContext;
struct ID3D11Texture2D;

namespace mevr::host::alternate_eye {

// What the renderer lends the controller for one frame.
struct Renderer {
    ID3D11DeviceContext* context = nullptr;     // the game's immediate context (Present thread)
    void* session = nullptr;                    // the XrSession (DLSS's reconstructed eye)
    unsigned submitWidth = 0, submitHeight = 0; // the eye swapchains' images
    void (*log)(std::string const& line) = nullptr;   // the renderer's own log ([AFW...] lines)
};

struct Frame {
    ID3D11Texture2D* warped = nullptr;   // the reconstructed eye, or null: no hybrid image this frame
    ID3D11Texture2D* actual = nullptr;   // the full eye's image
    int actualEye = 0;                   // the eye rendered in full
    bool single = false;                 // one engine render this frame
    bool foreground = false;             // the other render was the near pass (its image is not an eye)
    bool inEngine = false;               // Pass 1 ran in-engine pre-translucency HDR warp + native translucency + full depth
};

// What the headset was shown, counted per second against whether the head moved ([AFW-HEADSET]).
enum class Output { Hybrid, Stereo, Other };

// The mode this frame runs: [Stereo] alternateFrameWarp (0 off, 1-4 the experiments, 5 the moving hybrid), 0 while the
// depth layer or temporal jitter is on, and 5 when DLSS turned the guides and the jitter on by itself and asks for the
// hybrid's reconstructed eye (research/78 "AFW with DLSS"). Any thread.
int FrameMode() noexcept;
// Mode 5 with [Stereo] alternateFrameWarpUnion (the default): both eyes render the union of the eyes' horizontal views and
// the submit crops each to its own (research/78 "The hybrid's outer band").
bool UnionWindowWanted() noexcept;
// DLSS Super Resolution reconstructs the hybrid's full eye (research/78 "AFW with DLSS"); false without DLSS in the build.
bool DlssEyeWanted() noexcept;

// One frame. `mode` from FrameMode, `eligible` the renderer's own gate (gameplay, life-size stereo mode 2, no menu, movie,
// load or head-locked screen), `freshPair` a pass 0 captured this frame, `pass0Eye` the eye pass 0 was planned for,
// `sequence` pass 0's capture sequence, `world` the raster record's world. Present thread.
Frame Render(Renderer const& renderer, int mode, bool eligible, bool freshPair, int pass0Eye, std::uint64_t sequence,
             ID3D11Texture2D* pass0, ID3D11Texture2D* backbuffer, std::uint64_t world);
// After a submit the renderer measured: what it showed, with the head's centre pose (OpenXR's position and orientation).
void RecordHeadset(Renderer const& renderer, Output output, float const (&position)[3], float const (&orientation)[4]);
// Stand down: no request to the game thread, no cull, no history. Present thread.
void Reset() noexcept;

} // namespace mevr::host::alternate_eye

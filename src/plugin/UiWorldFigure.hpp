// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/SceneCaptureScope.hpp"

#include <cstdint>
#include <optional>
#include <string>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;
struct ID3D11Texture2D;

// The squad member behind the equipment, XMods and squad screens: the host's side (research/57 section 7; the mod's side:
// game/UiWorldFigure). The mod's scene capture looks through the game's UI world's camera, but it lives in the level, whose
// scene the capture loop hands it. A capture's probe builds its view family from the eye renderer's first field, the FScene
// (0x4EE4B0, research/57 section 7): for our capture alone, recognised by its render target (the probe's +0x1C), that field holds
// the UI world's scene for the call, so the capture renders the UI world. It must render without Umbra (Umbra knows only the
// level: its visible instances indexed the UI world's views out of range, the render thread's fault at 0x76A5FB, 2026-11-05), so
// it gets no Umbra camera query (Install below); a render while one is still pending for it renders the level, consuming it. Its
// picture is then drawn behind the game's UI on the world UI's panel (plugin/HalcyonOverlays) over the 16:9 stage.
namespace mevr::hook {
class Context;
}

namespace mevr::host::ui_world_figure {

// At attach (LE1): the per-capture Umbra camera thunk (0x7526C0) that BeginRenderingViewFamily (0x7655A0, game thread) calls for
// each of the level's captures while the eye's family uses Umbra. The 2D probe's slot 8 (0x4FD550) then sets the capture's Umbra
// camera, kicks its query and on the render thread counts it (+0x6C), and that capture must then render through Umbra to consume
// it. Ours is skipped (it renders the UI world, which Umbra doesn't know): its count stays 0, so the probe renders it without
// Umbra (0x4EE4B0's second branch) and nothing is left in Umbra's pipeline (the deadlock of 2026-11-05: the eye's resolve waited
// for ever on the unconsumed capture query).
void Install(hook::Context& init);

// The capture loop's hook (plugin/RenderLevers, render thread), around each capture's CaptureScene.
struct CaptureSwap {
    void* original = nullptr;  // the eye renderer's scene, to put back (nullptr: nothing swapped)
    bool skip = false;        // our capture, but the UI world's scene wasn't found: it doesn't render (it would show the level)
};
CaptureSwap BeginCapture(void* captureInfo, void* mainRenderer);
void EndCapture(void* mainRenderer, CaptureSwap const& swap);

// HostServices v57: planar reflection captures blanked by [Performance] planarReflections = 0 (game/CaptureHold).
// Any thread; null or count 0 clears the list.
void SetBlankedCaptures(vr::scene_capture::BlankedTarget const* list, std::uint32_t count);
// Render thread (plugin/RenderLevers::CaptureSceneHook): if `captureInfo` belongs to a blanked reflection capture and has no
// pending Umbra query, clears its D3D11 render target to black and returns true so the capture's scene render is skipped.
bool SkipBlankedCapture(void* captureInfo, ID3D11DeviceContext* context);

// The figure's picture for this frame's world UI panel (Present thread), or nullopt: no figure wanted, the capture hasn't rendered
// the UI world lately, or its texture isn't found. One per game's adapter: LE1's (plugin/UiWorldFigure.cpp, our capture) and
// the sequels' (plugin/UiWorldFigureSequel.cpp, the game's own frame).
struct Picture {
    ID3D11ShaderResourceView* srv = nullptr;  // owned here; valid until the next ForFrame
    float decodeGamma = 1.0f;                 // the shader raises a sample to this (8-bit display-ready without an sRGB view)
    float opacity = 1.0f;
    bool wholeWindow = false;                 // it covers the game's whole window (the sequels' frame), not the 16:9 stage
};
std::optional<Picture> ForFrame(ID3D11Device* device, float backdrop);

// A new session or device: drop the texture and the view.
void Forget();
// Snapshot JSON (the host's "figure").
std::string StatusJson();

// ---- The sequels' adapter (plugin/UiWorldFigureSequel.cpp; research/57 section 12) ------------------------------------
// None of LE1's seams above exist in MassEffect2.exe or MassEffect3.exe. There the screen keeps asking for the UI world, so the
// game renders it as its own frame from its own camera (the renderer's flat menu render), and the renderer holds the eyes on
// the last clean level pair, sends the screen's UI to our HUD panel and hands its frame here: it is the picture behind the UI.
// Any thread: a screen of ours stands in game mode `mode` (the GUI mode) showing its squad member in the game's UI world (the
// mod's state fresh, active, State::figure kFigureGameRender). MevrSeams::WorldUiFigure.
bool GameRenderWanted(int mode) noexcept;
// Present thread, each frame the renderer shows such a screen: its frame (the UI world's render without the screen's UI), copied
// for the picture. MevrSeams::WorldUiFigureFrame.
void NoteGameFrame(ID3D11DeviceContext* context, ID3D11Texture2D* frame) noexcept;

} // namespace mevr::host::ui_world_figure

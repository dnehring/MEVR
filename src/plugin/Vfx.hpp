// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <d3d11.h>

#include <string>

namespace mevr::vr::vfx {
struct DashEvent;
struct HandEvent;
struct ShellPoint;
struct ArmShellHeader;
}
namespace mevr::vr::vfx::bolt {
struct Event;
}

// The power VFX in the game (research/86 section 9.7, docs/trilogy-plan.md T59): the host's side of the dash kit. The mod sends
// the running dash each game tick (HostServices v45 setVfx, core/vr/VfxDash's DashEvent); right after a world eye's colour went
// into its swapchain image (MevrSeams::EyeEffects, every game's renderer) the kit is evaluated for that moment and drawn into the
// image by plugin/VfxDraw, as the eye sees it with the pose and FOV the image is submitted with: the scene's picture copied out
// of the image, the effect, its bloom, its distortion and its light on the room composited back. Occlusion and the light on the
// room need the eye's depth: the per-eye depth capture's world depth (plugin/DepthCapture.hpp), copied while a dash runs (the
// depth layer's capture-only mode where the layer itself is off, research/86 section 9.8).
// Settings: [Vfx] on (1), bloom (0.9), distortUv (0.016), roomLight (1.0), in the settings file, read once. Logs `vfx:` (the first
// draw, each dash's span, the cost every 10 s while drawing). Draws on its own device context state (the game's untouched).
namespace mevr::host::vfx {

// HostServices v45 setVfx: the mod's dash this tick; null or a size that doesn't match forgets it. Any thread.
void Set(vr::vfx::DashEvent const* event);
// HostServices v46 setVfxHand: the biotic hand this tick (research/88 section 7), drawn while under 250 ms old. Any thread.
void SetHand(vr::vfx::HandEvent const* hand);
// HostServices v48 setVfxBolt: a running bolt this tick (core/vr/VfxBolt; research/86 section 10.7), kept by its serial in one
// of two slots (ME3's Double Throw), drawn while under 250 ms old, each in its own palette. Null forgets both. Any thread.
void SetBolt(vr::vfx::bolt::Event const* event);
// HostServices v52 setArmShell: the biotic arm's posed shell this tick (research/106 sections 9 and 10), drawn as `header` says
// (the fit check's dots or the biotic skin) while under 250 ms old. Null or no points forgets it. A header with kShellRight is the
// right arm's (the omni-tool watch, its own slot: no points forgets only it). Any thread.
void SetArmShell(vr::vfx::ArmShellHeader const* header, vr::vfx::ShellPoint const* points, std::uint32_t count);

// Render thread: draws the fresh dash into `image` (an eye's swapchain image, just filled) as the eye at `pose` with `fov` sees
// it. `pass` the render pass the colour came from (its depth: 0 the left eye's render, 1 the right's). Nothing while no dash is
// fresh, [Vfx] on = 0, or the image's format has no colour view we can draw.
void DrawEye(ID3D11DeviceContext* context, int eye, int pass, ID3D11Texture2D* image, XrPosef const& pose, XrFovf const& fov);

// Game thread, each scene view (the renderer's view hook): the player's move through the dash (research/86 section 9.11), the
// offset in the game's world units to add to the game's camera at `camera` so the view sweeps from A to B before the game's
// teleport. `replay` (the frame's second pass) returns the first pass's answer. Zero while no dash is fresh or [Vfx] on = 0.
void ViewMove(bool replay, float const camera[3], float out[3]);

// Where the right wrist's omni-tool watch (SetArmShell with kShellRight, drawn by DrawEye) last had its emitter, in tracking space:
// the squad's power wheel's light leaves from it (plugin/PowerWheel). False when it wasn't drawn in the last 250 ms. Any thread.
bool WatchEmitter(XrVector3f& out);

// [Vfx] on (read once). Any thread.
bool Enabled();
// Render thread, each stereo frame of a renderer that calls DrawEye only while an effect runs (LE1's, through
// MevrSeams::EyeEffectsWanted): reads the settings and starts the shaders' compile once, as DrawEye's first call does.
void Prepare();
// The VFX want the eyes' depth captured now: on, and a dash, a lit hand or a bolt fresh (sent in the last half second). Any thread.
bool WantsDepth();
// Render thread: the renderer's one warm-up (DrawEye with nothing to show, research/86 section 10.8) waits for an eye: its shaders
// are compiled and it hasn't drawn yet. A renderer that calls DrawEye only while an effect runs (LE1's) hands it one frame then.
bool WarmPending();

// {"on": ..., "dash": {...} or null, "draws": N, ...}
std::string StatusJson();

} // namespace mevr::host::vfx

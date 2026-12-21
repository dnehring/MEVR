// SPDX-License-Identifier: MIT
#pragma once

#include <d3d11.h>
#include <openxr/openxr.h>

// Whether each eye's image is new every frame (the owner's report 2026-12-20-220334-LE1: the left eye "skipping frames"
// while the right is smooth). At each release of an eye's swapchain image (the image Halcyon hands the runtime), a
// 128x128 box from that eye's middle is copied into a staging ring and read a few frames later without waiting; its
// hash against the eye's previous one says whether the eye showed a new picture. Every 10 s the log line `eye freshness:`
// counts, per eye, frames repeated or not released at all, overall and while the head turned. A snapshot and the desktop
// mirror can't see a repeated frame (it is sharp); this can. [Debug] eyeFreshness = 1 turns it on (read at the first
// frame); off, it costs one branch. Present thread only (TestLoop's wrappers).
namespace mevr::host::eye_freshness {

bool Enabled();  // [Debug] eyeFreshness, read once
void OnRelease(XrSwapchain swapchain, ID3D11Texture2D* image);
// Before the real xrEndFrame: the projection layer's swapchains and rects (for the next frame's releases) and the head's
// orientation this frame (the left eye's view, located for this frame's time).
void OnEndFrame(XrFrameEndInfo const& info, XrPosef const& head, bool headValid);

} // namespace mevr::host::eye_freshness

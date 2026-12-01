---
type: Gotcha
title: What the engine works out on the CPU's symmetric window lands off each eye's own frustum, mirrored between the eyes
description: In life-size stereo's mode 2 only the GPU matrix carries the eye's off-centre frustum; anything the engine places or clips on the CPU's matrices (light scissor rects, occlusion query boxes, lens flares, a sun sprite) lands several degrees off in the eye's image, in opposite directions per eye, and never shows on the fake headset's symmetric eyes
tags: [rendering, stereo, mode-2, lights, scissor, sequels, host]
status: stable
timestamp: 2026-12-01T05:10:00Z
generated: { by: claude-code/fable-5.2, at: 2026-12-01T05:10:00Z }
bitten: [2026-11-29, 2026-11-30]
---

# Symptom

Something differs between the eyes, on opposite sides in each, and moves with the head. Wordings so far:

- "two different views when it comes to what's dark shadow between left and right eye ... a weird type of flicker"
  (the owner, ME2's Lazarus intro, 2026-11-29); "black boxes" and "black bars" through a doorway; "each eye drops the
  opposite door panel" (report 2, through mist); "a persistent type of shadow", "only the right eye sees it"; a grey panel
  with a faint logo standing in an open doorway (2026-11-30). Read as occlusion culling for two days. It was the far
  room's wall **drawn but unlit**, a band with a perfectly straight vertical edge.
- ME3, Shepard's cabin: "a horizontal shadow" facing the door, "black lines" (the owner, 2026-11-30): a lamp's light cut
  along a straight horizontal line, in both eyes; it showed only at the owner's eye size (2288x2448), not at the runner's
  default 3072x2216. **Reproduce at the owner's render size.**
- Earlier members of the class, each met under its own name: ME1's objects popping with head motion (Umbra's occlusion
  queries, research/35 attempt 36, `umbraEyeMatrix`), ME1's sun sprite off the sun (REN-05), ME3's lens flares off their
  lamps, differently per eye (research/le3-flares-and-window.md, `flareWindow`).

It does not show with symmetric eyes: SteamVR's null driver hid it until the recording carried a headset's FOVs.

# Cause

Mode 2 (`MevrMetricView::ApplyEyeFrustum`, LE1's `ApplyMetricFrustumSEH`) writes the eye's off-centre frustum into the
view's TranslatedViewProjection (`+0x1D0`) only. The projection and the world-space ViewProjection (`+0x260`) keep the
CPU's symmetric window that holds both eyes, so culling stays conservative. Anything the engine computes from those CPU
matrices and then uses in the eye's image is misplaced: a direction at tangent t is the window's column
(t / tanWin + 1) / 2 but the eye's column (t - tanL) / (tanR - tanL). For a Quest 3's right eye (40 deg left, 54 right, a
+-54 deg window) that is up to 18% of the image's width at its left side; the left eye is the mirror image.

The lights: UE3 clips each dynamic light and projected shadow to a scissor rect, its screen bounds on the CPU's matrices.
Off the eye's frustum, the rect cuts the light short of its real extent.

# Check

1. Does it need off-centre eyes? Replay a still pose with a headset's FOVs and again without:
   `python tools/make-look-recording.py out.mevrrec 10 90 --yaw <deg> --eye-fovs -54,40,44,-55,-40,54,44,-55 --ipd 0.0628`,
   `tools/replay.ps1 -Path out.mevrrec -Loop -Fovs` (and without `-Fovs`). Only with them: this class.
2. Clean images: console `show particles`, `show fog`, `show lensflares` (toggles), then `tools/snapshot.ps1`; align the
   two eyes on the far scenery and look for a straight-edged difference.
3. The lights' rects: `[Performance] scissorToEye = 0` brings an unlit band back, `1` removes it; the levers line counts
   `scissor rects: ... widened onto the eye's frustum`.
4. No visibility lever changes it (`umbraEyeMatrix`, `umbraShareResults`, `umbraNeverHide`, `perEyeViewState`,
   `ue3QueryWait`): if one does, it is culling after all.

# Fix in place

Per member, the CPU's result is moved onto the eye's frustum for that one use:

- Light and shadow scissor rects (LE2, LE3): `[Performance] scissorToEye` (default 1), `core/vr/WindowRect.hpp`
  (`Widen`: the union of the rect and its place in the eye's image), `plugin/RenderLevers.cpp` `WidenEyeScissor` behind
  `MevrSeams::EyeScissorRects`, called from an inline hook on the real `ID3D11DeviceContext::RSSetScissorRects`
  (`MhRSSetScissorRects`, `src/halcyon/le2/d3d_capture.cpp`, `le3/`). **A vtable patch of that slot never fires**: the
  game's RHI calls the function directly, as it does the draws and the depth clear. The rects' frame is the eye's image
  (the render's target), not the viewport bound at the call: ME3 sets a light's rect while its 1024x1024 shadow map's
  viewport is still bound.
- Umbra's occlusion queries: `umbraEyeMatrix` (the eye's matrix in `+0x260` around `UmbraCommander::IssueOcclusionQueries`).
- ME3's lens flares: `plugin/FlareWindow` (`[Stereo] flareWindow`).
- ME1's second eye in the one-Draw replay: whole-viewport rects (`plugin/DrawReplay.cpp`, 4b07c02).

Not yet looked at: ME1's first eye in mode 2 (it draws the engine's own rects through its own frustum too), ME1's sun
sprite, anything else that reads `+0x260` or `FSceneView::WorldToScreen` for a screen position.

# Citations

- research/102-me2-eye-different-culling.md, section 5d (the reproduction, the oracle, the A/B table).
- research/30-metric-stereo.md sections 9.4-9.6; research/35 attempt 36; research/37 "lights clipped in the second eye".
- `src/core/vr/WindowRect.hpp`, `src/halcyon/MevrMetricView.h` (`g_written`), `src/plugin/RenderLevers.cpp`.

---
# SPDX-License-Identifier: MIT
type: Gotcha
title: Stamping LE1 stereo pairs from live g_pairArmSeq races UE3's one-frame thread lag and jitters head turns
description: Halcyon LE1's CaptureStereoPass(0) read the game thread's live g_pairArmSeq atomic on the render thread; under UE3's one-frame lag, faster renders collided with frame N+1 and tagged frame N's pixels with next frame's head pose.
tags: [stereo, le1, threading, pose-tag, jitter, rendering]
status: stable
timestamp: 2026-12-12T21:10:00Z
generated: { by: antigravity, at: 2026-12-12T21:10:00Z }
bitten: [2026-11-28, 2026-12-12]
---

# Symptom

Turning the head left and right in Mass Effect 1 produced violent frame-to-frame jitter while standing still or turning with the stick looked smooth, even at a locked 72 fps with `3.06 ms` render-thread frames and uniform `13.9 ms` head-pose samples (`2026-12-12-203727-LE1`). `[MEVR-TAGDEPTH]` flipped almost evenly between depth 1 and depth 2 (`408/311` in 10 s), while `[MEVR-DRAWNCAM]` still reported `0.00 deg` error because both diagnostics looked up the same raced arm id.

# Cause

On the game thread, `render_hook.cpp` stored each frame's latched pose arm into one live atomic (`g_pairArmSeq`). Under UE3's `FFrameEndSync` (`bAllowOneFrameThreadLag = TRUE`), the game thread runs up to one frame ahead of the render thread. On the render thread, `d3d_capture.cpp`'s `CaptureStereoPass(0)` read `GetPairArmSeq()` after eye 0 finished rendering. Whenever the game thread had already started frame `N+1` before `CaptureStereoPass(0)` ran (which became ~57% of frames once skipping planar reflections dropped eye 0 render time to ~3 ms), frame `N`'s pixels were stamped with `arm = N+1` and declared to the OpenXR compositor with a future head rotation (1.5–3.1 deg ahead).

# Check

Look at `[MEVR-TAGDEPTH]` during head turns: depth oscillating between `1` and `2` (`drawn 1/2/3/4+ presents back`) at steady frame rate is the signature. With dev channels enabled, `[MEVR-ARMRACE]` logs `racedFixed` and `unmatched` per 10 s of published stereo pairs; healthy gameplay holds `unmatched=0` and steady depth `0/900/0/0`.

# Fix in place

`MevrRecordDrawnCamera` records each primary gameplay eye-0 `FSceneView` camera (`ViewMatrix` + `-PreViewTranslation`) and its exact `arm` into a bounded sequence ring (`g_mevrDrawnRing`, matched by `mevr::vr::scene_capture::MatchDrawnCameraArm` in `src/core/vr/SceneCaptureScope.hpp`). At eye-0 `SceneRenderHook` entry on the render thread (`src/plugin/RenderLevers.cpp`), `ReadRenderedEye0CameraSEH` reads the `FSceneRenderer`'s own `Views[0]` camera and calls `seam::NoteRenderedEye0Camera`, resolving the exact arm that built those pixels into `D3DCapture::SetRenderedPairArm`. On Save 98 replaying the `2026-12-12-203727-LE1` head turns, `[MEVR-ARMRACE]` caught 133–205 raced frames per 10 s with `unmatched=0`, locking `[MEVR-TAGDEPTH]` to `0/900/0/0`.

# Citations

- [Research/111, head-turn stutter](../../../research/111-chora-cpu-and-head-turn-stutter.md).
- `src/core/vr/SceneCaptureScope.hpp` (`DrawnCameraRecord`, `MatchDrawnCameraArm`).
- `src/halcyon/le1/render_hook.cpp` (`MevrRecordDrawnCamera`, `ResolveRenderedCameraArm`).
- `src/halcyon/le1/d3d_capture.cpp` (`SetRenderedPairArm`, `CaptureStereoPass`).

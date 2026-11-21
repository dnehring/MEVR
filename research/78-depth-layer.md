<!-- SPDX-License-Identifier: MIT -->
# 78. Per-eye depth with the world's projection layer (XR_KHR_composition_layer_depth)

2026-11-21, lane DEP1. A development spike on ME1 (Halcyon's LE1 renderer), **off by default**: `[Stereo] submitDepth = 1`.
Built and tested offline (unit tests, the resample shader on WARP, both build trees). Run once in the game on the fake
headset (2026-11-21, section 12): the extension is there on SteamVR, but no gameplay frame got depth (the thread guard;
fixed by lane DEP2 the same day). Every statement below about gameplay frames is still **[verify]** until the check of
section 9 has run again.

## 1. Why (the owner, 2026-11-21)

Runtime reprojection uses the app's depth when it gets it:
- **Meta's ASW 2.0** (Quest over Link, our main audience) does positional timewarp with submitted depth.
- **Virtual Desktop's OpenXR runtime (VDXR, open source, mbucchia/VirtualDesktop-OpenXR)** forwards it to its streamer:
  `frame.cpp` turns `XrCompositionLayerDepthInfoKHR` into `ovrLayerType_EyeFovDepth` with
  `Projection22 = farZ / (nearZ - farZ)`, `Projection23 = farZ * nearZ / (nearZ - farZ)`, `Projection32 = -1`; it checks
  the depth swapchain's array index and image rect against the swapchain's description and that an image was released;
  `session.cpp` `quirk_use_depth` defaults on. Whether VD's Space Warp uses it is unknown (headset question, section 10).
- **VDXR's experimental DLSS-NR** takes depth when the app submits it (research/77 section 4).

So the numbers must be exact: nearZ/farZ, the depth range, the image rect, and depth that matches each eye's colour
pixel for pixel.

## 2. The spec, as used here

From the `XrCompositionLayerDepthInfoKHR` man page (OpenXR 1.1):
- `minDepth`, `maxDepth`: the window-space depths of the near and far frustum planes; `minDepth < maxDepth`, both in [0, 1].
- `nearZ`, `farZ`: positive distances in metres to the near and far planes, in (0, +infinity], never equal. **A reversed
  mapping (nearer = larger depth value) is `nearZ > farZ`.**
- The depth swapchain: `faceCount` 1. Nothing on the page requires the depth's sub-image to have the colour's size.

So `nearZ` is always "the distance at `minDepth`" and `farZ` "the distance at `maxDepth`". The code keeps that meaning for
every mapping (forward or reversed, finite or infinite): `core/vr/DepthLayer` `Range`.

**Infinity:** the spec allows `+infinity`, but VDXR's `Projection23 = farZ * nearZ / (nearZ - farZ)` is inf/inf = NaN with
it. So an infinite plane is submitted as a finite stand-in, `[Stereo] depthInfiniteM` (10000 m; `0` submits +infinity).
The error that costs (spec model against the engine's own mapping): 1% at 100 m with 10 km, 0.1% with 100 km; the
self-check (section 5) measures it every frame.

## 3. Where each eye's depth comes from (sharePass 5, the default)

`[Performance] sharePass = 5` (research/37): one `FViewportClient::Draw` a frame. The first eye renders normally while
`plugin/DrawReplay` records its tail (from the world DPG's light targets on: pre-pass, passes, foreground, finish). In the
render's finish hook (`plugin/RenderLevers` `FinishHook` -> `OneDrawSecondEye`) the second eye is the tail re-issued with
the second view's bytes substituted. **Both eyes render into the same engine scene depth texture**, one after the other.

Halcyon takes the colour: pass 0 (the first eye) is the backbuffer at the replay's first scene-sized depth clear
(`d3d_capture.cpp` `ClearDepthStencilViewHook` -> `SfrOnSceneDepthClear` -> `CaptureStereoPass(0)`), pass 1 is the
backbuffer at Present (`SfrOnPresent` -> `CaptureStereoPass(1)`). `xr_session.cpp` `CopyStereoPassCaptureToEyes` routes pass 0
to `MetricRecord::pass0Eye` and blits each whole render onto its whole eye image (`CopyTextureToEyeFullFrame`: FSR or
bilinear, no crop, no convergence shift for a life-size pair).

The depth is copied out of that same texture at the matching moments (`src/plugin/DepthLayer.cpp`):

| eye | copy | when | hook |
|---|---|---|---|
| first (pass 0) | **world** | right before the scene depth's 2nd depth clear in its tail (`[Stereo] depthWorldClear`, default 2) | `DrawReplay` `TapDepthClear` (pass 0): the recorder's `ClearDepthStencilViewHook`, or Halcyon's `NoteClearDepthStencilView` |
| first | **final** | after its finish, before the replay starts (the state pass 0's colour is captured in) | `RenderLevers` `TellEyeRender(0)` in `OneDrawSecondEye` |
| second (pass 1) | **world** | right before the replayed 2nd clear | `DrawReplay` `Issue` (pass 1, `t_replayingTail`) |
| second | **final** | after `ReplayDrawsSEH` returned 0 | `TellEyeRender(1)`; a failed replay is `TellEyeRender(2)`: no depth |

The "scene depth" is the first depth-clearing `ClearDepthStencilView` of each pass whose texture is the colour source's
size (the previous submit's `GetStereoPassPair` image; 512 wide or more on the very first frame), single-sampled.

**Why two copies.** Halcyon's own depth capture (`d3d_capture.cpp` `[RELIEF M0.5]`, `NoteDepthDraw`) found that in stereo the
scene depth is "trampled to 1.0" before any post-scene sample point, and only mid-scene copies held real depth. UE3 clears
the depth buffer before the foreground DPG (`ReplaySEH`'s order: world DPG pass and lights, then `kForegroundRva`, then the
foreground DPG), which fits that. So the world's depth is copied before that clear, the foreground's survives to the end,
and the resample pass composes them: where the final value isn't the foreground clear's value the foreground drew there
(its depth), elsewhere the world's (`core::Compose`). **[verify]** the tail's clear sequence: the first three frames log
`depth layer: frame N depth clears: first eye [WxH fmt F depth D flags 1 scene, first] [... scene, the world copied] ... |
replay ...`. If the tail shows only one scene clear (the pre-pass clear before the mark), set `depthWorldClear = 1`; if the
final depth is already whole, `depthSource = final`. Halcyon's draw recorder hooks every clear variant inline (research/37
experiment 6), so it sees clears Halcyon's vtable hook missed.

### 3.1 Which copy feeds an eye (lane DEP2, 2026-11-21; `core::ChooseSource`, `core::TakesWorldCopy`)

- The world copy is taken only at the scene depth's clear number `depthWorldClear`, never with `depthSource = final`, and
  only on a frame the gate lets copy (section 6.1).
- `depthSource = auto` (and `world`) on an eye whose tail had fewer scene clears than `depthWorldClear` (the front end's
  single clear to 1.000, section 12) uses the render's end alone (`TooFewClears`); a clear seen whose copy failed is
  `CopyFailed`; a tail with the clear keeps the compose path (`WorldCopied`). `final` is `Setting`.
- Logged once per change of either eye's choice: `depth layer: depth source (depthSource auto): first eye composed (the
  world copied before the foreground's clear; 2 scene clears), replay ...`.

### 3.2 The world copied when the foreground begins; the depth targets counted (lane DEP2, run 3)

Run 3 (section 12) submitted a flat far plane: the render's end holds 1.0 everywhere, as Halcyon's own depth capture found
(`d3d_capture.cpp` `[RELIEF M0.5]`/`[RELIEF M0.6]`: "the pooled scene depth is trampled to 1.0" before any post-scene
point; it copied mid-scene from the most-drawn depth target). UE3 clears the depth before the foreground DPG, and LE1's tail
shows no second `ClearDepthStencilView`, so that clear (or another overwrite) doesn't pass through a view clear. So by
default (`[Stereo] depthWorld = foreground`; `clear` is DEP1's rule):
- **first eye:** the world's depth is copied when its foreground pass begins (`RenderLevers` `ForegroundHook`, first eye
  render only, not a capture: `TellForeground` -> the eye-render tap's phase 3, the recording suspended), and the number of
  tail draws before it is noted (`gForegroundMark`);
- **second eye:** the replay re-issues the same calls, so it copies at the same point of the stream: its first event with
  at least that many draws done (`core::ReplayWorldCopyDue`), **the replayed depth clear** (the foreground's: it comes right
  after the point the first eye copied at, before the foreground's first draw) or a draw (`DrawReplay`'s new draw tap,
  `SetDepthDrawTap`, before every draw of stream 0 as it records and of the replay), or the replay's end. Run 4 copied at
  the draw, after the replayed clear: flat 1.0 (section 12);
- the copies come from **the depth target the first eye's draws bind most** (a census on sampled frames, `CensusDraw` via
  `OMGetRenderTargets` before each draw; of the colour's size, single-sampled, a depth format), else the one its clear saw;
- the eye's depth is **composed**: the render's end where it isn't the foreground clear's value (the first scene clear after
  the world copy, run 4: the only one, to 1.0; the foreground: hands, gun),
  the world's elsewhere (`core::Compose`; with a flat end, the world everywhere). `ChooseSource` says `NoWorldCopy` when a
  frame had none.

The census and a value sample run on the first three gameplay frames that may carry depth, once a 10 s window, and on a
snapshot's frame. Each logs (section 8):
- `depth layer: depth targets (<label>): first eye N draws (K without a depth target): [<texture> WxH fmt F xS: D draws #a-#b,
  cleared, world copied, final copied] ...; world <texture> at draw M, final <texture> | replay ...; foreground began at draw M;
  the scene depth <texture> (D draws)[, changed]; the copies' format 44 read as 46` (44 `R24G8_TYPELESS`, 46
  `R24_UNORM_X8_TYPELESS`, the view the resample pass reads);
- `depth layer: depth values (<label>): first eye world [n px, min .. max .., D distinct, x% at the max, y% at 1.0] final [...] |
  replay world [...] final [...] | submitted left [...] right [...]`: each copy's raw values read back, and the submitted
  slices (D32) after the pass.

**Other share modes** (0-3) and the one-Draw fallback (Halcyon's second Draw resumed, `render levers: one Draw: ...`) give no
taps: those frames log `no depth for both eyes in this frame's render`. Only sharePass 5 has per-eye depth today.

## 4. The projection (what the depth values mean)

UE3's matrices are row-major with row vectors; with `w = z` (`P[11] = 1`, `P[15] = 0`) the window depth of a point at forward
distance `z` (game units) is `d = (P[10] z + P[14]) / (P[11] z + P[15]) = A + B / z`. The code reads `P[10]`, `P[11]`,
`P[14]`, `P[15]` from the first eye's view (FViewInfo `+0xD0`, `RenderLevers` `CapturedOffset(0xD0)`) **every frame** and
derives both planes (`FromProjection`): depth 0 at `z0 = -B / A` (infinite when `A = 0`), depth 1 at `z1 = B / (1 - A)`
(infinite when `A = 1`). Both eyes share these terms (mode 2 changes only `P[0]`, `P[5]`, `P[8]`, `P[9]` of the GPU matrix).

**What LE1 has (measured, run 2, section 12):** `P[10] 0.999, P[14] -9.99` (P[11] 1, P[15] 0) on the front end and in
gameplay, the scene depth cleared to 1.0: **forward-Z, infinite far plane with UE3's Z_PRECISION epsilon**
(`FPerspectiveMatrix` with MinZ == MaxZ: `P[10] = 1 - e`, `P[14] = -near (1 - e)`). So `d = 0.999 (1 - 10 / z)`: depth 0 at
the near plane (10 units, 0.1 m), **0.999 at infinity, never 1**. The general rule (`FromProjection`): the depth at infinity
is `a`; when `a` lies inside (0, 1) the frustum ends there, so forward `maxDepth = a` with `farZ = +inf`, reversed
`minDepth = a` with `nearZ = +inf`; the rest as before (depth 0 at `-b / a`, 1 at `b / (1 - a)`). The exact range for LE1:
`nearZ 0.1 m`, `farZ +inf`, `minDepth 0`, `maxDepth 0.999`, forward.

**What is submitted** (`Submittable`): the spec allows `maxDepth < 1` (both in [0, 1], `minDepth < maxDepth`), but VDXR builds
its projection from `nearZ` and `farZ` alone (section 1), which assumes [0, 1]: read so, 10 m would come back as 9.1 m and
100 m as 50 m. So the resample pass **rescales** the engine's depth onto [0, 1] (`saturate((d - rawMin) / (rawMax -
rawMin))`, `ResampleConstants::depthMin`/`depthScale`, `Range::rawMin`/`rawMax`) and the depth info says `minDepth 0`,
`maxDepth 1`, `nearZ 0.1 m`, `farZ` the 10 km stand-in: a forward infinite mapping any runtime reads the same way, with or
without the min/max. The sky (cleared to 1.0, past 0.999) saturates to 1: the far plane.

What the code base said LE1 has (before run 2; the reversed guess below was wrong for the scene depth):
- **Reversed-Z, infinite far plane:** Halcyon's DIBR grid uses `GREATER` ("reversed-Z: nearest (highest d) wins"), its depth
  viz "near = high d"; ME2's calcview notes "LE2 is FORWARD-Z (clears depth to 1.0) - opposite of LE1 reversed-Z";
  `tests/MetricViewTests.cpp`'s fake view uses `P[10] = 0, P[14] = 10` ("UE3's reversed-Z near plane").
- **Near plane 10 units** (`LocalPlayer.NearClipPlane`, research/21: 10.0; research/47).
- So `d = 10 / z`, and at **100 units per metre**: `nearZ = +infinity` (depth 0; submitted as 10000 m), `farZ = 0.1 m`
  (depth 1), `minDepth 0`, `maxDepth 1`, `nearZ > farZ` (reversed).
- One conflict: Halcyon's comments call LE1's scene depth "~[0.94, 1.0]", which `d = 10/z` gives only within 10.6 cm. The
  forward infinite form `d = 1 - 10/z` gives exactly that range beyond 1.7 m. The code doesn't care (it reads the matrix),
  and `tests/DepthLayerTests.cpp` covers both forms and the finite ones; the log says which it found.

**Units per metre:** the life-size plan's eye distance in game units over the runtime's eye distance in metres
(`plugin/MetricStereo` `RenderScale` = `plan.ipdUU / plan.ipdM`): Halcyon's 50 times its lean gain times `sfr2MetricDepth`
(pinned to 1 by the baseline), 100 at life size. Depth then means real metres along each declared eye's forward axis,
which is what the runtime reprojects with. A pair that isn't life-size (mode 0, upstream's convergence shift) never carries
depth.

## 5. The self-check, the formats and the sizes

- **Round trip** (`core::Check`): points at 0.15-100 m (past the near plane) through the engine's mapping, the pass's
  rescale (`SubmittedDepth`), and back through the submitted numbers with the spec's model (`D = nearZ farZ / (farZ + d' (nearZ - farZ))`, `d' = (d - minDepth) /
  (maxDepth - minDepth)`, either plane +inf). A frame whose worst error is over 2% carries no depth (`BadRange`).
- **Swapchain:** one, through `plugin/Swapchains` (name `depth`, evictable, retried every 2 s or once room is freed, never
  latched off): `arraySize = 2` (slice = eye), the colour eye image's size, `usage = DEPTH_STENCIL_ATTACHMENT`, the first
  format the runtime lists of D32_FLOAT (40), D24_UNORM_S8_UINT (45), D32_FLOAT_S8X24_UINT (20), D16_UNORM (55). A refused
  two-slice create (other than the runtime's limit) falls back to one double-wide image (the right eye's rect offset by the
  width). `Swapchains::AfterEndFrame` counts a depth swapchain chained on a projection view as shown.
- **Size:** the depth goes into the swapchain at the **colour swapchain's size** (the headset's eye size; the render is
  0.85 of it by default and FSR upscales the colour). The spec doesn't require equal sizes, but every runtime then has to
  map between two grids; VDXR checks the depth rect against the depth swapchain's own description; Meta's behaviour with
  unequal sizes is unknown. Same size lets the depth info take **the colour view's own `imageRect`** (including SteamVR's
  and Meta's crop, `[STEAMVRFOV]`/`[LINKFOV]`).
- **Resample:** point sampling, never a blend (a blend across an edge invents a surface the colour doesn't have).
  Destination pixel `x` reads source texel `floor((2x + 1) srcW / (2 dstW))`, the texel holding the pixel's centre under the
  same whole-to-whole map the colour blit uses; integer math in the shader, so the GPU picks exactly `SourceTexel`'s texel
  (`tests/DepthLayerTests.cpp` runs `ResampleShader()` on WARP: 7x5 into a 10x8 array slice, all three source modes, and
  compose with UE3's rescale against `core::Rescale`, within 2e-7).
  Nearest keeps every depth edge within half a source texel of the colour's (which FSR or bilinear fills from the same
  texels); a conservative min/max would move silhouettes by a texel.
- **Cost (estimate, [verify] by the log):** four depth copies a frame at render size (about 2040x2080 x 4 B = 17 MB each, ~70
  MB a frame, ~6 GB/s at 90 Hz) and one full-screen depth write per eye at eye size. The log reports the resample pass's
  GPU time (timestamp queries, 4-deep ring) and the copies' count and MB every 10 s.

## 6. Which frames carry depth (`core::Decide`, in this order)

`Off`, `NoExtension`, `NotWorldLayer` (the flat panel, the 3D cinema screen, the front end, no render: `proj` not among the
frame's layers), `HeadLost`, `NotStereo2` (Stereo 2 and its captured pair fed the eyes), `NotLifeSize`, `HeldPair` (Halcyon
re-showing a held pair), `NotGameplay` (game mode 0 only), `MenuOpen` (Halcyon's or ours), `HeldView` (the world UI's
reserved views, `WorldUiActive`, `GalaxyHeld`), `Fading` (the transition fade's layer), `ViewJumped` (the declared eyes'
centre moved over 0.25 m or the left eye turned over 25 degrees in a frame: a recenter or teleport; 5 frames without),
`DeclarationRepaired` (`[XRVALIDATE]` replaced a view), `NoDepthSource`, `SizeMismatch`, `BadRange`, `NoSwapchain`.
`ThreadChanged` and `ThreadMismatch` (section 6.2) come between `DeclarationRepaired` and `NoDepthSource`.
A frame without depth submits exactly what it did before (nothing chained).

### 6.1 No copies on a frame that can't carry depth (lane DEP2)

The taps run inside the render, before the frame's facts exist, so they follow the **last** submit's verdict:
`core::MayCapture(facts)` is `Decide` with what only the copies or one frame decide assumed good (the head, a fresh pair,
no dip, jump, repair or thread change, the depth, the sizes) and the swapchain as "exists, or may be made now"
(not refused with its retry pending, a format the runtime offers). **The range is not assumed** (run 2: 2790 copies, 62 GB
in 10 s, while every frame was `BadRange`): it comes from the projection terms, read every frame without a copy, so a
usable range lets the next frame copy. So the front end, a flat panel, the cinema screen, a menu, another game mode, an
unusable range copy nothing (`copies 0` in the 10 s line); the first gameplay frame after them copies nothing
either (it carries no depth: `NoDepthSource`) and the next one does. The projection terms are still read at every first
eye's end (no copy). The clear sequence is still recorded where it is logged (section 8), without copies.

### 6.2 The thread (lane DEP2)

The taps and the submit run on the game's rendering thread, and **that thread changes**: UE3 stops and starts it around a
level load (section 12: 19232 at the front end, 41776 from the load into gameplay on). Nothing is pinned
(`core::ThreadFollow`):
- a tap captures only on the thread the last submit ran on; a tap on another one captures nothing and marks the frame;
- the submit: the first one logs `depth layer: the Present runs on thread N`; on another thread than the last submit's
  (`Changed`) both eyes' copies, the frame's passes, the jump guard's history and the last source choice are dropped,
  `depth layer: the Present moved from thread A to B ...` is logged (at most 4 a 10 s window), the frame is
  `ThreadChanged` and the next one carries on; on the same thread with a tap of this frame elsewhere (`Mismatch`) the
  frame is `ThreadMismatch`, logged once a session (warning) and counted in the 10 s line (`Present thread N (this
  session: C changes, M frames with a tap on another thread)`). Only an exception still turns the layer off for the
  session (logged once).

## 7. The seams and files

- `src/core/vr/DepthLayer.{hpp,cpp}` (MIT): the range, round trip, gate, jump guard, texel map, compose rule, shade, edge
  alignment, the resample shader's text. Tests: `tests/DepthLayerTests.cpp` (`RunDepthLayerTests`, in `mevr-tests`).
- `src/plugin/DepthLayer.{hpp,cpp}` (MIT, LE1 and LE2 hosts since lane DEP4, research/80 section 11): settings, the swapchain,
  the pass, the depth infos, logs, status, snapshot images. The taps moved unchanged to `src/plugin/DepthCaptureLe1.cpp`
  (`plugin/DepthCapture.hpp` is what the two say to each other); `MEVR_HALCYON_HOST_SOURCES` has both.
- `src/plugin/DrawReplay` `SetDepthClearTap`; `src/plugin/RenderLevers` `SetEyeRenderTap` (function pointers: the sequels'
  hosts compile these files without the depth layer).
- `src/plugin/MetricStereo` `RenderScale`; `src/plugin/TestLoop` `ArmedSnapshotStamp`, `SnapshotFolder`, and the snapshot
  JSON's `"depthLayer"`; `src/plugin/Swapchains` notes depth swapchains as shown.
- Halcyon, `[MEVR]` seams in `src/halcyon/le1/xr_session.cpp` (declared in `src/halcyon/MevrSeams.h` since lane DEP4, `mevr_bridge.h` before): the instance's extension list
  (`XR_KHR_composition_layer_depth` enabled only when listed and `DepthLayerWanted()`; the array grew from 4 to 5), then
  `DepthLayerInstance(enabled)`; `mevrFading` set where the transition fade's layer is added; `mevrDeclRepaired` in
  `[XRVALIDATE]`; one block after validation, before `xrEndFrame`, filling `DepthLayerFrame` and calling
  `DepthLayerSubmit(frame, projViews)` (it chains `XrCompositionLayerDepthInfoKHR` on `projViews[e].next`).

**Off is byte-identical:** no extension asked, no taps installed, no swapchain, `DepthLayerSubmit` returns at once and
`GetStereoPassPair` isn't called.

## 8. Settings, logs, snapshots

`%LOCALAPPDATA%\MEVR\settings.ini`, file-only, read once when the OpenXR instance is made (a game start):
`[Stereo] submitDepth = 0|1`, `depthInfiniteM = 10000`, `depthSource = auto|final|world`, `depthWorldClear = 2`. A
`[Stereo.LE1]` section overrides them for ME1 alone. No menu row; no new default for players (the owner decides).

Logs (`LE1MEVR.log`), all `depth layer:`: the settings; the extension (or the runtime lacking it); the swapchain (format, the
runtime's list, layout, size); each change of the frame's verdict (`depth layer: submitted -> a dip from black`); the first
three frames' clear sequences (`frame N depth clears: ...`) and the first three gameplay frames' (`gameplay frame N depth
clears: ...`, frames after one on foot with the world layer); the depth source per eye on each change (section 3.1); the
Present's thread and its changes (section 6.2); every 10 s: frames with depth, the reasons without, the swapchain, the
submitted and exact range, the scale and `P[10]`/`P[14]`, the round trip, frames with a world copy for both eyes, the
pass's GPU ms, the copies, the Present's thread with the session's changes and mismatches, and what the limited lines left
out. **Nothing logs every frame:** verdict changes at most 8, source and thread changes and swapchain lines at most 4 each
per 10 s window (the rest counted in the 10 s line: `not logged: verdict changes N, ...`), the mismatch warning, a fault
and "no depth format" once a session.

Snapshots (`tools/snapshot.ps1`): the JSON's `"depthLayer"` (counts, reasons, ranges, round trip, terms); and on a snapshot
frame that carried depth, a few frames later, `<stamp>-left-depth.png` and `<stamp>-right-depth.png` (the **submitted** slice
read back, each pixel's distance under the submitted range in a log grey: 0.1 m white, 1000 m dark grey, the far plane
black) and `snapshots\depth\<stamp>.json` with each eye's **alignment**: on the colour source's grid (the image the eye blit
took, render size), depth edges (neighbours over 15% apart in distance) against the colour's luminance gradient, the best of
the 7x7 shifts around (0, 0). `(0, 0)` = aligned; anything else names the shift. `snapshot.ps1` prints both.

## 9. The in-game check (fake headset; needs the owner's yes and the game slot)

1. Build `build-mono` from main and back up `%LOCALAPPDATA%\MEVR\settings.ini`; add `[Stereo.LE1]` `submitDepth = 1` to it
   (and `[Debug] requests = 1` to `ASI\LE1MEVR.ini`, which the session tool checks for the players' build).
2. `tools/fake-headset-session.ps1 -Tag depth -Command "tools\snapshot.ps1 -Count 3 -Interval 2 -Delay 5; tools\console.ps1 'mevr findplayer pawn'"`
   (or a run script that also replays `tools/make-look-recording.py`'s full turn with `tools\replay.ps1 -Loop` before the
   snapshots, to see depth with head motion).
3. Read in the session's `LE1MEVR.log`: `XR_KHR_composition_layer_depth enabled on the instance` (SteamVR lists it
   **[verify]**), `depth swapchain made`, the three `gameplay frame N depth clears` lines (is there a second scene clear? which value?), `depth source ...`, `copies 0` at the front end, one `Present moved` at the load,
   the 10 s lines (`N of M frames with depth`, `P[10]`, `P[14]`, `exact: nearZ +inf, farZ 0.1 m, reversed`, round trip under
   1%, GPU ms).
4. Look at `<stamp>-left-depth.png` / `-right-depth.png` next to `<stamp>-left.png`: the room's shapes, Shepard's hands and gun
   bright, sky black; and the printed alignment `(0, 0)` for both eyes. A `(1, 0)`-type shift means the texel map or the
   wrong pass's depth; a flat image means the wrong clear (try `depthWorldClear = 1` or `depthSource = final`).
5. Put `settings.ini` back.

## 10. What the owner judges in the headset (with and without `submitDepth`)

- **Quest over Link, ASW:** frames dropped on purpose (Eden Prime's heavy cells, or the Oculus Debug Tool's ASW forced to
  45 Hz only for this test, never asked of players): with depth, near objects (hands, gun, door frames) should warble less on
  head translation; without, ASW 1.0-style warping.
- **Virtual Desktop, SSW:** the same scene; whether VD's Space Warp changes with depth is unknown.
- **VDXR's experimental DLSS-NR** (research/77): whether the near geometry ghosts less with depth.
- Either way: any **swimming, tearing at silhouettes or a world that bends** with depth on is a wrong range or alignment;
  turn it off and note the scene.

## 11. The sequels (what they'd need; not built)

**The implementation guide is [research/80](80-depth-layer-sequels.md)** (lane DEP3, 2026-11-21): the sequels' two engine
renders, the foreground and finish taps without sharePass, the pair latch that follows Halcyon's left-eye snapshot, the
seams moved to `MevrSeams.h`, the checks per game. The notes below are DEP1's first sketch.

The core is game-independent. ME2's and ME3's frames go through `plugin/EyeCopy` and their own Halcyon renderers
(`src/halcyon/le2`, `le3`), with the same seam vocabulary (`MevrSeams`):
- a depth source per eye: their second eye is a renderer pass of its own (no one-Draw replay yet), so a tap at each pass's
  scene depth clear and end (ME2's `calcview_hook` / `d3d_capture` know their pass boundary) instead of `RenderLevers`';
- their projection terms (ME2 is **forward-Z**, clears to 1.0, by its calcview's note: `FromProjection` handles it) and
  their render scale (`metric_stereo::RenderScale` is already shared);
- the seam: a `MevrSeams::DepthLayerSubmit` with the same frame facts, implemented once in `plugin/Seams.cpp`, and the
  extension request in their `xr_session`/`me2_xr` instance code;
- the gate's facts from their own decisions (cinema screen, flat menus, `EyeImageSize`).
Port it as the shared core plus a per-game adapter (docs/trilogy-parity-ledger.md), after ME1's in-game check.

## 12. The first run in the game (2026-11-21 06:05, lane DEP1's build; fixed by lane DEP2)

Fake headset (SteamVR's null driver), players' build 0.4.0+2c474d57, `[Stereo.LE1] submitDepth = 1`; the session's
`LE1MEVR.log` (`%LOCALAPPDATA%\MEVR\sessions\2026-11-21_06-05-17-depth`):
1. `XR_KHR_composition_layer_depth enabled on the instance; the taps are in`: **SteamVR lists the extension** (section 13 item
   1, for SteamVR).
2. The front end's first three frames: each eye's tail clears its scene depth **once**, `[2284x2448 fmt 44 depth 1.000 flags 3
   scene, first]` (fmt 44 = `R24G8_TYPELESS`, flags 3 = depth and stencil, cleared to 1.0: forward-Z there), the same in the
   replay. No second ("foreground") clear, so `depthWorldClear = 2` never fired. Gameplay's sequence is still unknown
   (the first three frames of the session were the front end's): logged now separately (section 8).
3. The 10 s line at the front end: `0 of 1030 frames with depth ... no world projection layer ... 1030; P[10] 0.999 P[14]
   -9.99 ... copies 1992 (44551 MB)`: the copies ran every frame although no frame could carry depth (22 MB each, about 4.4
   GB/s). `P[10] 0.999, P[14] -9.99` is a forward finite mapping (`d = 0.999 - 9.99 / z`: depth 0 at 10 units, 1 at about
   10,000 units), the front end's camera; gameplay's is [verify].
4. At the load into gameplay (06:06:00): `a depth clear's tap ran on thread 41776, the Present thread is 19232: off for the
   session`, then `the submit ran on thread 41776, ...: off for the session` **27,235 times**, every frame until the quit.
   The rendering thread had been restarted by the load; the guard had pinned the first thread it saw, and logged its
   verdict every frame. No gameplay frame got depth, no depth PNG was written.

Lane DEP2's fixes: the thread followed (section 6.2), no copies where the gate says no (section 6.1), one clear per eye
handled by the source choice (section 3.1), every line that could repeat per frame limited (section 8); unit tests
`TestMayCapture`, `TestThreadFollow`, `TestSourceChoice` in `tests/DepthLayerTests.cpp`.

**Run 2** (2026-11-21 06:32, players' build 0.4.0+f36a7241, session `2026-11-21_06-32-34-depth2`): the thread fix held
(`the Present moved from thread 40624 to 27604 (a level load ...)`, no errors), the front end showed `copies 0 (0 MB)`, and
gameplay's tail also has **one** scene clear per eye (`gameplay frame 1..3 depth clears: first eye [2284x2448 fmt 44 depth
1.000 flags 3 scene, first] | replay [same]`: forward-Z, cleared to 1.0; so `auto` takes the render's end alone). But every
gameplay frame was `no usable depth range from the projection` (1395 of 1395 in 10 s; `scale 100.0 units/m, P[10] 0.999
P[14] -9.99`, `exact: nearZ 0 m, farZ 0 m`): `FromProjection` only knew infinity at depth 0 or 1, and UE3's epsilon puts it
at 0.999 (`b / (1 - a)` came out negative: "a plane behind the eye"). And the copies ran on regardless (`copies 2790 (62398
MB)`), the gate having assumed the range. Fixed the same day (lane DEP2, section 4 and 6.1): the range is `nearZ 0.1 m`,
`farZ +inf`, `maxDepth 0.999`, submitted rescaled as `minDepth 0`, `maxDepth 1`, `nearZ 0.1 m`, `farZ 10000 m`; through it
(unit test `TestRanges`, the terms of run 2) 0.15 m reads back as 0.149999 m (0.0005%), 1 m as 0.99991 m (0.009%), 10 m as
9.99011 m (0.099%), 100 m as 99.0109 m (0.99%, the 10 km stand-in's cost). The 10 s line now prints the terms with seven
decimals (`P[10] P[11] P[14] P[15]`) and the engine's depths at the two ends (`depths 0.0000000..0.9990000`).

**Run 3** (2026-11-21 06:43, 0.4.0+8695e7fc, session `2026-11-21_06-43-53-depth3`, snapshots `2026-11-21_06-46-*`): the
plumbing works: `depth swapchain made: two array slices 1912x1952, 40` (SteamVR offers 29 91 2 10 24 40 55 45 20), source
auto = the render's end (one scene clear per eye), `1394 of 1394 frames with depth`, range nearZ 0.1 m / farZ 10000 m, exact
forward infinite, depths 0..0.999, round trip 0.99%, the resample pass 0.047 ms of GPU, copies 2788 (62 GB) per 10 s (22 MB
each: the 2284x2448 R24G8 source). **But the submitted depth is flat**: every `-depth.png`, both eyes, still and turning, is
(16, 16, 16) on all 3,732,224 pixels (the shade of 1000 m and beyond: depth 1.0, the far plane), and every alignment
`{valid: false, depthEdges: 0}`, while the colour shows a room (a salarian at a desk 2-3 m away, tables at 1 m). Checked
offline: the copy's view is `R24_UNORM_X8_TYPELESS` (FamilyOf), the pass `Load`s `.r` of `Texture2D<float>` (the WARP test),
the PNG reads slice e of the swapchain image through an `R32_TYPELESS` staging copy; none reads 1.0 from real depth. So the
copy at the render's end is of a target that is 1.0 by then (Halcyon's "trampled to 1.0", above) or not the one the base pass
draws into. Lane DEP2 (the same day) copies the world when the foreground begins, from the most-drawn depth target, and logs
the census and the values (section 3.2), so run 4 says which.

**Run 4** (2026-11-21 06:58, 0.4.0+2ea257e7, session `2026-11-21_06-58-24-depth4`, snapshots `2026-11-21_07-00-*`): **the
left eye works.** `depth values (the 10 s sample): first eye world [5591232 px, min 0.9328414 max 0.9983823, 470005
distinct]`, submitted left 0.9337839..0.9993816 with 384,332 distinct values; the left `-depth.png` shows the room, and
`left depth: best shift (0, 0) ... 89064 depth edges` on all six snapshots, still and turning: **aligned**. The first eye's
render's end is flat 1.0 (the trample). The census (`depth targets (the 10 s sample)`): the recorded tail has 94 draws (5
without a depth target; the room is small), 88 of them into `0x...b60` 2284x2448 fmt 44 (draws #0-#89, the cleared one, both
copies from it), one into a 1142x1224 fmt 44 target (#70), the foreground at draw 90; the replay the same. **The right eye
was flat**: `replay world [... min 1.0 max 1.0, 1 distinct]` copied "at draw 91" (before the replay's draw #90), submitted
right 1.0 everywhere, `right depth: alignment not measured (0 depth edges)`. The reason is in the stream's order: the tail's
only depth clear (the tail begins `OMSetRenderTargets RSSetViewports ... DrawIndexed`: no clear before its first draw) comes
after the first eye's foreground mark (90 draws), before the foreground's first draw. The first eye copied at the
foreground hook, before that clear; the replay copied before its draw #90, which is after the replayed clear. Fixed (lane
DEP2, section 3.2): the replay copies at its first event with 90 draws done, the replayed clear (`ReplayWorldCopyDue`;
unit test with run 4's numbers). Also: the first census frame had no source yet (`first eye world [none]`: nothing learned
and the clear comes later); the copy now falls back to the depth target bound at the foreground hook. **Cost:** 5,579 copies
in 10 s, 124 GB (4 a frame, 22 MB each: both eyes' world and render's end, the whole 2284x2448 R24G8 target), about 12 GB/s;
the 10 s line now gives the copies' GPU time (`copies N (M MB, X ms GPU a frame)`, timestamp pairs around each copy). The
render's end is needed only for the foreground (hands, gun); if the copies cost, a resample straight from the world copy and
a smaller copy of the foreground's region are the next steps.

**What run 5 should show:** `depth values (...)`: replay world with hundreds of thousands of distinct values like the first
eye's (min near 0.93), submitted right the same; `right depth: best shift (0, 0)` on the snapshots; the 10 s line's copy
GPU time.

**What run 4 should show** (written after run 3; grep `depth layer`): `depth targets (gameplay frame 1..3)`: which texture the draws bind most
(is it the cleared one? `cleared` and `world copied` on the same entry), the draw at which the foreground began (well inside
the tail's draws), the replay's same entries; `depth values (gameplay frame 1..3)`: the first eye's world copy with many
distinct values and min well under 0.999, the final either the same plus the hands or flat 1.0 (`100.0% at 1.0`), the
submitted slices with many distinct values; `depth source ... composed (the world copied before the foreground)`; then a
snapshot's `-depth.png` with the room's shapes and an alignment of (0, 0). If the world copy is flat too, the depth is gone
before the foreground: the census's busiest target and its draws' range say where to copy instead (Halcyon copied every 256
draws into it).

**What the next run should show** (written after run 1): at the front end `copies 0 (0 MB)`; at the load one `the Present moved from thread A to
B` and no error; `gameplay frame 1..3 depth clears` (one or two scene clears?); `depth source ...` once; then `N of M frames
with depth` with N near M on foot, `exact: nearZ 0.1 m, farZ +inf, forward, infinite, depths 0.0000000..0.9990000`, round
trip near 0.99% worst at 100 m, `depth swapchain made`, the pass's GPU ms, copies about 2 a frame (the render's end per
eye; no world copies with one clear), and the snapshots' depth PNGs and alignment.

**Runs 5 and 6 (2026-11-21 07:09 and 07:13, main 843db889, players' build, fake headset; sessions
`%LOCALAPPDATA%\MEVR\sessions\2026-11-21_07-09-45-depth5` and `..._07-13-03-depth6`): both eyes carry the world's depth.**
- Every gameplay frame carried depth (`1395 of 1395 frames with depth`), no error lines.
- Values: first eye world 0.9328..0.9984 with about 473,000 distinct values; the replay's world 0.9328..0.9984 with about
  472,000; the submitted slices 0.9338..0.9994 with about 386,000 each.
- Alignment `best shift (0, 0)` for both eyes on all 12 snapshots of run 5 (still and during a full head turn), 84,000-89,000
  depth edges per eye standing.
- Run 6 replayed tracked hands (`make-walk-recording.py --plan stand:900 --hands view --grip`): Shepard's hands and forearms
  are in the submitted depth, near (bright), aligned (0, 0) in both eyes. They are drawn in the world pass, not the
  foreground, so the world copy carries them. No gun was drawn in that run (the grip alone doesn't draw one), so a held gun's
  depth is still to be seen. Our quads (the HUD, the reticle, the grab ring) are separate layers and rightly not in it.
- Cost: the resample pass 0.065 ms GPU, the four copies 0.067 ms GPU a frame (22 MB each, about 12 GB/s), about 0.13 ms in all
  on the RTX 4090.
- Not yet run: the owner's headset (Quest over Link with ASW forced, Virtual Desktop SSW, VDXR DLSS-NR), with
  `[Stereo.LE1] submitDepth = 1` against 0; a drawn gun; the Mako; the sequels.

**In the owner's headset (2026-11-21 10:45, players' build 0.4.0+843db889, Virtual Desktop's VDXR runtime, SSW
always on):** `XR_KHR_composition_layer_depth enabled on the instance`, the depth swapchain 2688x2880 (two slices), every
on-foot frame with depth (`411 of 411 frames with depth`), the frames off foot, on flat panels and in dips without, the
range as on the fake headset (nearZ 0.1 m, round trip 0.99% at 100 m); GPU about 0.4 ms a frame at that size (resample
0.19 ms, copies 0.22 ms). The owner: "depth looked fine, nothing out of the ordinary" (no swimming or bending silhouettes).
Whether it improves SSW needs the same scene with `submitDepth = 0`; Link's ASW and VDXR's DLSS-NR are untried.

**The cost, A/B on the fake headset (2026-11-21, the VR performance session, main 3137a253; research/50):** John's Save 96,
Chora's Den and the Wards market under a look-around replay, an idle machine, one launch each with `[Stereo.LE1]
submitDepth` 1 then 0 (1393 of 1393 frames with depth on, none off). Medians on against off: Chora's Den GPU 6.75 / 6.70 ms,
game thread 4.44 / 4.41, render 2.79 / 2.73; the market GPU 6.98 / 6.97. No measurable cost at the fake headset's
1912x1952; the headset-size copies (the owner's VDXR session above: about 0.4 ms at 2688x2880) and anything a real
compositor does with the depth are not in it.

## 13. Still [verify]

0. Which texture holds the world's depth and when (run 3: the render's end is flat; section 3.2's census and values).
1. That Meta's runtime and VDXR list the extension (SteamVR does: section 12), and the formats they offer.
2. LE1's projection form is measured (forward, UE3's epsilon, section 4); still: that the viewport's depth range is 0..1 and the 10 s line's `depths` in gameplay.
3. Gameplay's scene depth clear sequence (the front end has one clear: section 12) and that the final depth holds the
   foreground.
4. That a nested scene capture (the scope's, research/39) doesn't share the scene depth between the copies.
5. Alignment `(0, 0)` on both eyes, and the copies' and the pass's cost.
6. The headset judgments of section 10.

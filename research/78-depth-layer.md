<!-- SPDX-License-Identifier: MIT -->
# 78. Per-eye depth with the world's projection layer (XR_KHR_composition_layer_depth)

2026-11-21, lane DEP1. A development spike on ME1 (Halcyon's LE1 renderer), **off by default**: `[Stereo] submitDepth = 1`.
Built and tested offline (unit tests, the resample shader on WARP, both build trees); **not yet run in the game**. Every
statement below about the running game is **[verify]** until the fake-headset check of section 9 has run.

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

**Other share modes** (0-3) and the one-Draw fallback (Halcyon's second Draw resumed, `render levers: one Draw: ...`) give no
taps: those frames log `no depth for both eyes in this frame's render`. Only sharePass 5 has per-eye depth today.

## 4. The projection (what the depth values mean)

UE3's matrices are row-major with row vectors; with `w = z` (`P[11] = 1`, `P[15] = 0`) the window depth of a point at forward
distance `z` (game units) is `d = (P[10] z + P[14]) / (P[11] z + P[15]) = A + B / z`. The code reads `P[10]`, `P[11]`,
`P[14]`, `P[15]` from the first eye's view (FViewInfo `+0xD0`, `RenderLevers` `CapturedOffset(0xD0)`) **every frame** and
derives both planes (`FromProjection`): depth 0 at `z0 = -B / A` (infinite when `A = 0`), depth 1 at `z1 = B / (1 - A)`
(infinite when `A = 1`). Both eyes share these terms (mode 2 changes only `P[0]`, `P[5]`, `P[8]`, `P[9]` of the GPU matrix).

What the code base says LE1 has (**[verify]**: the 10 s log line prints `P[10]` and `P[14]`):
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

- **Round trip** (`core::Check`): points at 0.15-100 m (past the near plane) through the engine's mapping and back through
  the submitted numbers with the spec's model (`D = nearZ farZ / (farZ + d' (nearZ - farZ))`, `d' = (d - minDepth) /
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
  (`tests/DepthLayerTests.cpp` runs `ResampleShader()` on WARP: 7x5 into a 10x8 array slice, all three source modes).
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
A frame without depth submits exactly what it did before (nothing chained).

## 7. The seams and files

- `src/core/vr/DepthLayer.{hpp,cpp}` (MIT): the range, round trip, gate, jump guard, texel map, compose rule, shade, edge
  alignment, the resample shader's text. Tests: `tests/DepthLayerTests.cpp` (`RunDepthLayerTests`, in `mevr-tests`).
- `src/plugin/DepthLayer.{hpp,cpp}` (MIT, LE1 host): settings, taps, the swapchain, the pass, the depth infos, logs, status,
  snapshot images. In `MEVR_HALCYON_HOST_SOURCES`.
- `src/plugin/DrawReplay` `SetDepthClearTap`; `src/plugin/RenderLevers` `SetEyeRenderTap` (function pointers: the sequels'
  hosts compile these files without the depth layer).
- `src/plugin/MetricStereo` `RenderScale`; `src/plugin/TestLoop` `ArmedSnapshotStamp`, `SnapshotFolder`, and the snapshot
  JSON's `"depthLayer"`; `src/plugin/Swapchains` notes depth swapchains as shown.
- Halcyon, `[MEVR]` seams in `src/halcyon/le1/xr_session.cpp` (declared in `mevr_bridge.h`): the instance's extension list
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
three frames' clear sequences; every 10 s: frames with depth, the reasons without, the swapchain, the submitted and exact
range, the scale and `P[10]`/`P[14]`, the round trip, frames with a world copy for both eyes, the pass's GPU ms, the copies.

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
   **[verify]**), `depth swapchain made`, the three `frame N depth clears` lines (is there a second scene clear? which value?),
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

## 12. Still [verify]

1. That SteamVR, Meta's runtime and VDXR list the extension, and the formats they offer.
2. LE1's projection form (`P[10]`, `P[14]`) and that the viewport's depth range is 0..1.
3. The tail's scene depth clear sequence (the foreground clear as the 2nd) and that the final depth holds the foreground.
4. That a nested scene capture (the scope's, research/39) doesn't share the scene depth between the copies.
5. Alignment `(0, 0)` on both eyes, and the copies' and the pass's cost.
6. The headset judgments of section 10.

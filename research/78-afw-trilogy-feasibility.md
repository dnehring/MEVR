<!-- SPDX-License-Identifier: MIT -->
# AFW (alternate frame warping) on ME1 and ME3: what it would take

Read-only study, 2026-12-08. No game was run, nothing was built, and no repository file was changed. Every path below is
relative to the repository root, and the line numbers are those of the AFW landing's working tree. UU means Unreal
units (100 UU per metre at metric scale). **[verify]** marks an inference the code read here does not settle. Mode 5's
image error on ME2 was out of this study's scope.

**Since written (same day, research/78 "A moving head"):** mode 5's image error was the history search, not a camera
mismatch, and is fixed. The held-visibility hazard of section 7.1 is closed: heldVisibility stands down while
`[Stereo] alternateFrameWarp` is set (`plugin/RenderLevers.cpp`, `gHeldOffForAfw`).

## 0. Verdict in brief

- **ME3 (LE3)**: the same renderer shape as ME2: Halcyon's SFR, with two full engine Draws a frame and a metric latch per
  pass. AFW ports seam for seam. The work is mostly de-forking ME2's AFW controller into one shared module and mirroring
  five small seams. ME3 also has the largest prize: the render thread sets the pace on the PS VR2 (10.1 ms of an 11.1 ms
  period in the Dagger fight, with each eye about 5 ms). Effort: about 4 to 6 working days once ME2's mode 5 image is right.
  The ME3 depth capture has never run in the game (DEP5), so its first run is on this path.
- **ME1 (LE1)**: a different architecture. sharePass 5 ("One Draw") already makes the second eye a D3D11 replay with no
  second engine traversal. On the CPU the whole second eye is about 1.1 ms of replay plus about 0.8 ms of recording, out of
  6.2 ms at the Presidium. On the owner's real headset the **GPU** set the pace: 10.77 ms of 11.11 ms, against 3.0 ms on
  the render thread (research/111, 2026-12-04 16:02). So ME1's AFW is a GPU lever.
  - The near pass must come out of the replay. A native second engine Draw would bring back the second Umbra resolve and
    InitViews (research/37: 1.4 ms), which costs more than the replay it replaces.
  - Effort: 2 to 3 weeks in stages. The near-draw classifier (which recorded draws are the player's) is the uncertain part
    and needs Ghidra.

## 1. The reference: ME2's AFW as built

| Piece | Where | Game-independent today? |
|---|---|---|
| Request seam: `nextDrawEye` (bit 0 the eye, `kForegroundPair = 2`, `kAlternate = 4`), `kForegroundFar = 125.0f` UU, `cullDistantInstances`, `ForegroundCullDistance(p[16])`, `FrameEvidence` | `src/plugin/AlternateEyeExperiment.hpp:15-52` | yes (host namespace `mevr::host::alternate_eye`) |
| The warp: `Camera`, `WithDepthTerms` (:27), `EyeOf` (:39), `Depth`, `NearLayer`, HLSL `kWarpShader` (:62-218), `Warp::Ready` (:226, requires `DXGI_FORMAT_R8G8B8A8_UNORM`, one sample), `Warp::Run` (:231-317) | `src/core/d3d11/AlternateEyeWarp.hpp` | yes (MIT, core) |
| Shader bytecode bake (`tools/bake-afw-shaders.cpp`, `MEVR_AFW_PRECOMPILED`) | `CMakeLists.txt:315-330` | wired to `halcyon-le2` and the tests only |
| Option `MEVR_EXPERIMENTAL_AFW` | `CMakeLists.txt:46-48` | yes |
| Controller `class AfwExperiment`: `Render` (:323-471), `RecordHeadset` (:473), `Reset` (:502), `MovingHybrid` (:520-572), `Grant` (:574-580), `ReadCamera` (:586), `SameCamera`/`RasterMismatch` (:595/:633), `Warp` (:673), singleton (:706) | `src/halcyon/le2/me2_xr.cpp:306-711` | **no**: inside ME2's Halcyon file; uses `g_ctx`, `g_aerSwapW/H`, `XLog` and the test loop |
| Submit integration (`afwMode`, `afwEligible`, source routing, flat-flash fallback) | `src/halcyon/le2/me2_xr.cpp:2955-3002`; guard 1309, 2878, 3153; headset measure 3125-3132; Reset 3833; RecordHeadset 3858 | no |
| Game-thread consumption: `DrawDetour` exchanges `nextDrawEye`, skips or clips pass 1 | `src/halcyon/le2/calcview_hook.cpp:1151-1236` (retry off while foreground: 1256) | no |
| `t_afwEye`, `t_afwForeground`, `SetAfwForegroundProjection` (far plane 125 UU on `p[10]`/`p[14]`, then VP and TVP recomputed) | `src/halcyon/le2/calcview_hook.cpp:210-233` | no (but layout-free apart from `MevrMetricView::ViewFields`) |
| `CalcViewDetour`: view state by actual eye (`rightState`, :1654); alternate plan swap (:1685-1692); foreground projection before `ApplyEyeFrustum` (:1709-1711) | `src/halcyon/le2/calcview_hook.cpp` | no |
| Depth/camera for the warp: `PeekAlternateEye` (:548-592), `renderView` read in `OnEnd` (:245-254), `gAfwRenders` (:268-270) | `src/plugin/DepthCaptureSequel.cpp` | the module is shared by LE2 and LE3; the AFW parts are `#if MEVR_WITH_HALCYON_LE2` |
| Settings parse and "wanted" | `src/plugin/DepthLayer.cpp:167-171, 1703-1704, 1949-1950` | LE2-gated |
| Distance cull on Umbra's visible-instance callback at `t_renderIndex == 1` | `src/plugin/RenderLevers.cpp:369-376, 419-452, 2197-2215, 3120-3141, 3176-3200` | LE2-gated |
| Menu row "Experimental Hybrid Stereo" and the DLSS exclusion | `src/plugin/MainMenuSettings.cpp:380-401, 1500-1507, 1514-1518` | LE2-gated |
| Runners | `tools/le2-halcyon-run/afw-sweep.ps1` (`-Mode` ValidateSet 0-4: no 5), `afw-headset.ps1` | LE2 only |

ME2's measured numbers (docs/systems/stereo-and-image.md:93-170), Freedom's Progress at 2500x2500, null headset:

| Mode | Render-thread work | GPU span |
|---|---:|---:|
| Rendered stereo | 6.98-7.51 ms | 4.44-4.85 ms |
| AFW only | 2.72-2.80 ms | 1.60-1.69 ms |
| + native near pass | 6.71 ms | 4.71 ms |
| + near pass + distance cull | 5.31 ms | 2.77 ms |

The near pass with the cull kept 40-46% of the AFW-only CPU saving and 59-66% of its GPU saving. In the main session's
PS VR2 run, mode 5 cut the second eye from 3.47 to 0.61 ms with the head still. The parity ledger has **no AFW row** (grep of
`docs/trilogy-parity-ledger.md`); R02/R03 (One Draw, the D3D replay) are "missing" on both sequels.

## 2. Q1: how each renderer makes two eyes, and where a "render one eye" request would land

### ME3

- Halcyon's `VrMode::Sfr` (4, the default; `src/halcyon/le3/calcview_hook.cpp:120-136`, `kDrawRva = 0x6D1E30`).
- `DrawDetour` (`le3/calcview_hook.cpp:1225-1294`):
  - Pass 0 is the game's own Draw (:1261-1262, `t_replay = false`).
  - `if (!sfrGameplay) return;` (:1269).
  - Pass 1 is `SfrReplayDrawSEH` with `t_replay = true` (:1271-1273).
  - The `sfrGameplay` gate (:1229-1233) also admits `convoFp` (first-person conversations own the camera).
- `CalcViewDetour`'s SFR branch (:1444-1511): a view state per pass (:1462-1472, keyed on `t_replay` only),
  `MevrMetricView::Latch(t_replay, ...)` (:1489), `ApplyEyeOffset` (:1497), `ApplyHeadLook`, `ApplyFov`,
  `ApplyEyeFrustum` (:1504), `RefreshInverseSlots` (:1505).
- **The request would land exactly where ME2's does: between :1269 and :1271.** Exchange `nextDrawEye`; if granted, set
  `t_afwEye`/`t_afwForeground`; skip pass 1 or run it clipped. Nothing on ME3 consumes `nextDrawEye` today.
- Missing against ME2:
  - `t_afwEye`/`t_afwForeground` and `s_afwLastEye`;
  - the alternate plan swap (`le2/calcview_hook.cpp:1685-1692`);
  - `rightState` by the actual eye (:1654);
  - `SetAfwForegroundProjection` before `ApplyEyeFrustum` (:1709-1711);
  - the retry guard (:1256). ME3 has no same-frame retry of pass 1 in `DrawDetour` [verify that `SfrReplayDrawSEH` has none].

### ME1

- One engine Draw a frame under sharePass 5. `HookFViewportClientDraw` (`src/halcyon/le1/render_hook.cpp:3042-3160`)
  takes the One Draw branch at :3107-3113: no second Draw, and `NotifySfrReplayEnqueued`.
- The second eye is made on the render thread from the first render's recorded D3D11 tail:
  - The scene render hook records at `index == 0` (`src/plugin/RenderLevers.cpp:2125-2164`).
  - In the finish hook, `OneDrawSecondEye` (:1808-1875) runs `TailReplayable`, then `SynthesiseSecondView` (:1619-1668,
    `T(pvt2 - pvt1) x TVP2` with p0/p5/p8/p9 from the game thread's `Pass1View`), then `TellEyeRender(0)`,
    `BeginEyeScissor(1)`, `t_wedgeReplay`, `ReplayDrawsSEH`, and finally `TellEyeRender(1|2)`.
  - The replay is `draw_replay::Replay` (`src/plugin/DrawReplay.cpp:3298-3414`). It issues every tail entry in order, with
    buffer-shadow switching, the screen-matrix rewrite (`ScreenBeforeDraw`) and the value substitution `gSubstitution.Build(first, second)`.
- **So "pass 0 / pass 1" on ME1 is "engine render / D3D replay".**
  - The skip-or-clip decision is consumed on the **render thread**, in `OneDrawSecondEye`, at the one call `ReplayDrawsSEH`.
  - The eye choice is made on the **game thread**. `ApplyMetricEyeOffset` (`render_hook.cpp:2020-2069`) latches
    `g_metricLatched` at pass 0, renders from `passes[pass]` and records pass 1's world delta and frustum terms into
    `s_pass1Pending` (:2047-2058). `RecordPass1View` (:2701-2729) carries them to the render thread through
    `MevrBridge::RecordPass1View`/`FindPass1View` (`src/halcyon/le1/mevr_bridge.h:286-314`).
- **The natural carrier for an ME1 request is `Pass1View`.** It is already keyed to the frame (raster key, `firstTVP`) and
  read by the render thread for this exact frame. Add `afwEye`/`afwForeground` fields there. The game thread reads the
  grant in `HookFViewportClientDraw`: for alternation, swap `g_metricLatched.passes[0]/[1]` and `pass0Eye` before pass 0, as
  ME2's alternate plan does. The render thread's `OneDrawSecondEye` acts on it.
- The submit reads the routing from the pair record: `eyeForPass0 = g_mevrPairRecord.pass0Eye`
  (`src/halcyon/le1/xr_session.cpp:2477`). An alternating eye must therefore reach `RecordMetricLatch` (`render_hook.cpp:2152`)
  with the real `pass0Eye`, not the plan's.
- The two-Draw path (`SfrGuardedReplay`, sharePass 0/2) still exists. As an AFW near pass it would re-run the whole engine
  (Umbra, InitViews, ~1.4 ms on the CPU per research/37), more than the replay costs (research/111: `Replay` 17.9% of 6.2 ms,
  about 1.1 ms). **Not a candidate.** Two Draws sharing one Umbra resolve also deadlock the command ring (research/37).

## 3. Q2: per-eye depth and camera

### ME3

- The capture module is already in the ME3 host: `DepthCaptureSequel.cpp` is compiled for the sequel hosts
  (`CMakeLists.txt:1437/1498`). The table sets `depthTapsVerified = true` (`src/plugin/RenderLeversTable.hpp:323-328`) with the
  note "not yet run in the game" (DEP5).
- Gates to widen from LE2 to LE3 (all `#if defined(MEVR_WITH_HALCYON_LE2)` now):
  - `renderView` read in `OnEnd` (`DepthCaptureSequel.cpp:245-254`; also needed when only AFW asks);
  - `gAfwRenders` (:268-270);
  - `PeekAlternateEye` (:548-592);
  - the settings parse (`DepthLayer.cpp:167-171`);
  - "capture wanted" (:1703-1704, :1949-1950).
- Camera: ME2's `ReadCamera` builds `afw::Camera{*depth.renderView, p.p10/p.p11, p.p14}` from `EyeDepth.projection` and the
  render's TVP/pvt (`ReadRenderMotionView`). The same code serves ME3 if the FViewInfo offsets match. `RenderLeversTable.hpp`
  says every offset the levers use was read in ME3's code and matches ME1, except the stride (0x11B0).
  [verify on the first run: `[AFW-CAMERAS]` log lines show TVPs that differ between the eyes by the IPD and agree with
  `MevrMetricView::LatchedPlan`.]
- The **destination camera** is the near pass's own camera with the full eye's depth terms (`afw::WithDepthTerms`, used by
  `MovingHybrid`, `le2/me2_xr.cpp:520-572`). That is mode 5's rule, now under repair. Port only after it is right on ME2.

### ME1

- `DepthCaptureLe1.cpp` (512 lines) captures per pass:
  - pass 0 world depth through DrawReplay's depth clear/draw taps;
  - pass 1 during the replay (`t_replayingTail`, `DrawReplay.cpp:3365-3368`);
  - final copies through the eye-render tap (phases 0-3).
- It sets `renderView` only with `motionSnapshot` or `temporalGuides` (:375-380). `OffersPeek` returns false, and
  `PeekAlternateEye` is **not defined** for LE1.
- The depth format is 44 (R24G8).
- Source camera: `TellEyeRender(0)` already hands the tap the first render's projection, TVP (view +0x1D0) and pvt (+0x250)
  (`RenderLevers.cpp:1555-1569`).
- **Destination camera: `SynthesiseSecondView` already computes the other eye's exact view every frame**: TVP and pvt from
  the game thread's `Pass1View` delta and its frustum terms, using `Invert4` (`RenderLevers.cpp:1619-1668`). This is the camera
  One Draw draws the second eye with, and it passed the Citadel doorway test (research/78). The external research rule
  (warp into exactly the submitted peer camera) is therefore already met on ME1 by construction. ME1's AFW can take its
  destination from the same `ViewFields second` that `Replay` would have used, which avoids the class of mismatch mode 5 has.
  [verify: the submit declares the pair's FOVs from `g_mevrPairRecord.passes[pass]` (`xr_session.cpp:5900`); the warped eye
  must be declared with pass 1's tangents, which `SynthesiseSecondView` used.]
- Foreground: on ME1 the player's hands and body are drawn in the world pass, not the foreground DPG (research/80 2.1;
  research/78 run 6). The warp's `Depth.foreground` input is therefore normally the clear value. `CurrentDepth` then falls
  back to `world` (`AlternateEyeWarp.hpp:87-90`): fine.
- **Colour format.** `Warp::Ready` requires `R8G8B8A8_UNORM`.
  - ME1's eye sources are `CopyResource` copies of the backbuffer (`src/halcyon/le1/d3d_capture.cpp:7788-7852`). The format is
    logged as `[PASSCAP] ... fmt=`.
  - With `[Colour] hdrDisplay = -1` (the default since 2026-11-14) the game keeps its 8-bit frame. [verify: 28 =
    R8G8B8A8_UNORM; 87 = B8G8R8A8_UNORM would need an SRV with a swizzle or a `Ready` that accepts BGRA.]
  - With `hdrDisplay = 1` (float scRGB) AFW must stand down.
  - ME2's submit accepts `R8G8B8A8_UNORM` or `_SRGB` (`le2/me2_xr.cpp:2019-2020`).

## 4. Q3: the near pass

### ME3: as ME2 (a clipped engine render)

- Pass 1 runs with the 125 UU far plane (`SetAfwForegroundProjection`) and the distance cull on the visible-instance hook.
  The cull already honours ME3's call shape: `marks = !instanceCallAlsoKeepsBooks || (a7 != 0 && a6 == 0)`
  (`RenderLevers.cpp:415`), and it refuses only `marks` calls (:443). ME3's book-keeping calls are left alone.
- The cull's install condition must include LE3: `afwNeedsVisibility` (`RenderLevers.cpp:3120-3141`). The instance hook is
  already installed on LE3 for held visibility (`heldVisibilityVerified = true`, `RenderLeversTable.hpp:321`).
- A replay-only near pass is not on the table for ME3: DrawReplay is not attached on the sequels (ledger R03, "missing").

### ME1: a near pass out of the replay

| Option | CPU (render thread) | GPU | Build cost | Picture risk |
|---|---|---|---|---|
| (a) No near pass: warp only, pose-corrected history | saves the replay (~1.1 ms); recording stays unless also skipped (~0.8 ms) | saves most of the second eye | small | tracked hands and gun warped from the other eye: ME2's sweep showed duplicate forearm fragments and shifted glow (stereo-and-image.md:120-125) |
| (b) Full tail replayed with a near-clipped projection (125 UU far plane in the synthesised second view) | **no saving**: the replay's ~1.1 ms and the recording stay | saves the pixel work beyond 1.25 m; vertex work, shadow depths and post-process stay [verify the share] | small: rewrite p10/p14 of the second view's projection as `SetAfwForegroundProjection` does, before `Replay` | as ME2 mode 3/4; occlusion queries in the clipped replay would report far objects as hidden (see 7.6) |
| (c) Filtered replay: only the player's own draws (body, hands, gun) plus the post-process chain | ~0.05-0.2 ms (a walk of the stream without D3D calls, plus ~50-100 issued draws) [verify] | the player's pixels plus the full-screen post passes | large: a classifier and a state closure (below) | native near layer lacks nearby static geometry: needs a depth-tested compose (warp shader change) |
| (d) Native second engine Draw clipped to 125 UU | **worse**: the second Umbra resolve and InitViews come back (~1.4 ms + render) | as ME2 mode 4 | medium | Umbra command ring with two Draws needs its own resolve (research/37) |

**Recommendation for ME1: (b) first** (cheap, measures the GPU prize), **then (c)** if the CPU matters at the place being
fixed. External research recommendation 2 is the same idea: replay only the player's own draws on LE1 via DrawReplay.

What (c) needs, concretely:

1. **A classifier at record time.** The recorder must know, for each draw it records, whether it belongs to the player.
   Candidates, best first:
   - **An engine-side bracket.** Hook the render thread's per-primitive draw entry for skeletal meshes, so the recorder
     sees which `FPrimitiveSceneInfo` is drawing, and keep a set of the player's primitives. The mod knows the components
     (`ue3::Kept` pawn, its mesh, the head and the weapon). The render thread knows the scene info. Mapping one to the
     other needs the component pointer in the proxy or scene info. [verify with Ghidra; the native-code skill; a new RVA
     row in `engine/Addresses.hpp` with a pattern]
   - **The Umbra instance callback** (verified on LE1) records `*(void**)record` = the `FPrimitiveSceneInfo` (used by
     `VisibleSetAdd`, `RenderLevers.cpp:425`). It gives the near set (`distanceSq`, radius at +0x38), but **not** which D3D
     draws belong to it. It still needs the bracket above.
   - **D3D identity.** Tag draws whose bound vertex buffer is one of the player's skeletal mesh LOD buffers. NPCs sharing
     the mesh would be drawn too, which is harmless if the compose is depth-tested (step 3). Reading the buffers needs the
     mesh resource's native layout [verify].
2. **A state closure.** Add `draw_replay::ReplayFiltered(first, second, keep)` beside `Replay` (`DrawReplay.cpp:3298`). It
   walks the tail and keeps a shadow of the bound state without issuing it. Before each kept draw it issues the state diff,
   re-uploads the newest contents of each bound constant buffer through the substitution, and keeps `ScreenNoteState` /
   `ScreenNoteUpload` running on skipped entries and `ScreenBeforeDraw` on kept ones (the screen-space matrices). It replays
   the post-process chain in full; that needs a "post-process begins" mark in the recording, like `MarkTail` [verify the
   point with Ghidra or the tail census].
3. **A compose that tests depth.** The shader's `Project` drops source pixels within `protectedRange`, and `Resolve` takes
   native colour wherever the native depth is below clear (`AlternateEyeWarp.hpp:98-100, 116-119, 157-164`). With a
   filtered layer that drops nearby walls and lets the player's hand show through them.
   - Add a mode in which `protectedRange` is 0.
   - Add a source mask: the player's draws replayed depth-only in the **source** camera, so the warped copy of the hand is
     dropped and does not ghost.
   - Take the native pixel only where `nativeDepth <= warpedDepth`.
   - Keep the tests in `tests/AlternateEyeWarpTests.cpp` passing and add a case for each of these.

## 5. Q4: what is shared and what is ME2-specific (the de-fork)

**Already shared**, to be used as is:
- `core/d3d11/AlternateEyeWarp.hpp` and `plugin/AlternateEyeExperiment.hpp`;
- the `DepthCapture.hpp` interface (`EyeDepth`, `PeekAlternateEye`);
- `core/vr/HeldVisibility.hpp`;
- `MevrMetricView` (`src/halcyon/MevrMetricView.h`, GPL, one copy for the le2 and le3 trees: `Plan`, `Latch`,
  `ApplyEyeOffset`, `ApplyEyeFrustum`, `Mul4x4`).

**ME2-only, and a fork if copied:**
- `AfwExperiment` (`le2/me2_xr.cpp:306-711`);
- `SetAfwForegroundProjection` (`le2/calcview_hook.cpp:214-233`);
- the `DrawDetour`/`CalcViewDetour` edits and the submit block (`le2/me2_xr.cpp:2955-3002`);
- the LE2 gates in `DepthCaptureSequel.cpp`, `DepthLayer.cpp`, `RenderLevers.cpp`, `MainMenuSettings.cpp` and `CMakeLists.txt`.

**The de-fork the ledger rule asks for** (CLAUDE.md: "shared core plus a per-game adapter, never another game-specific copy"):

1. Move `AfwExperiment` out of `le2/me2_xr.cpp` into a host module, e.g. `src/plugin/AlternateEyeExperiment.cpp`. It was
   written by us in `e0c3db6d` (2026-12-05), so it can stay MIT [verify with `git log -p` that no Halcyon line moved with it].
   - Its renderer-specific inputs become an adapter struct: the D3D context, the eye source size (`g_aerSwapW/H`), a log
     function, the test-loop sinks (`OnAfwForegroundSource`, `OnAfwReferenceSource`).
   - Expose it as one seam in `src/halcyon/MevrSeams.h` (CLAUDE.md: "a seam more than one renderer has is `MevrSeams::X`"),
     e.g. `MevrSeams::AlternateEyeSubmit(const AlternateEyeFrame&, AfwOutput*)`, called from each tree's submit.
2. Move `SetAfwForegroundProjection` into `MevrMetricView.h` as `ApplyForegroundFar(sv, fields, farUU)` for le2 and le3.
   ME1 needs the same rewrite on the synthesised second view's projection, so the arithmetic should also exist as a pure
   function on a float[16] in `AlternateEyeExperiment.hpp` (unit-testable in `tests/AlternateEyeWarpTests.cpp`).
3. Replace each `#if defined(MEVR_WITH_HALCYON_LE2)` AFW gate with a capability:
   `renderer::Capabilities().alternateEye` (`plugin/Renderer.hpp`), set by each bridge when its seams exist.
4. Add a parity-ledger row (AFW: ME1 missing, ME2 forked/unverified, ME3 missing). Regenerate with
   `python tools/parity-ledger.py --write` and add a docs/trilogy-plan.md entry, in the same landing.

## 6. Q5: the expected gain

| Game | Where the time goes now | What AFW can remove | Expected [verify] |
|---|---|---|---|
| ME2 | stereo 7.0-7.5 ms render, 4.4-4.9 GPU (null headset, 2500^2) | measured: near+cull 5.31 ms / 2.77 GPU; mode 5 second eye 3.47 -> 0.61 ms (PS VR2, still head) | as measured |
| ME3 | Dagger fight, PS VR2: render work 10.1 ms median in an 11.1 ms period; each eye ~5 ms (Umbra resolve 1.7-1.8 ms + 3,000-3,700 draws); 33-38% late frames under held visibility (research/125 7b-7g) | the second eye's full render becomes a clipped render (near + cull) | second eye 5 -> ~1-1.5 ms if ME2's ratio holds (3.47 -> 0.61): render work ~10 -> ~6-6.5 ms, the late frames mostly gone. Unknown: whether ME3's Umbra resolve of a 1.25 m frustum is as cheap as ME2's |
| ME1 | Presidium (fake headset): render work 6.2 ms = first eye 57.5% (of which recorder and draw hooks 9.0%, recorder copies 3.7%), `Replay` 17.9% (~1.1 ms), Present 14.3% (research/111 lines 354-386). Owner's headset 2026-12-04: GPU 10.77 ms of 11.11 = the pace setter; render thread 3.0 ms | CPU: (a) ~1.1 ms (+0.8 if recording is also skipped); (b) none; (c) ~1.0 ms. GPU: the second eye's share of ~10.8 ms | GPU: by ME2's ratio (AFW only kept ~36% of stereo's GPU span; near+cull ~60%) a cut of roughly 2.5-4 ms on the owner's GPU-bound frame. CPU: small. ME1's GPU numbers on the null headset run at P3 clocks: use the headset or ratios (docs/systems/performance.md) |

So, does sharePass 5 already make ME1's second eye cheap? **On the CPU, yes.** No second engine traversal or Umbra resolve
remains: research/37 took the frame from 11.40 to 9.08 ms with the head moving, and recording plus replay is about 1.9 ms. **On
the GPU, no**: the replay re-issues every draw of the first eye (1,087-1,492 draws, about 25,600 calls a frame at the Presidium,
research/118), so the GPU does the full second eye. AFW on ME1 is worth building only if the owner's ME1 frame is GPU-bound in
the places that matter. The 2026-12-04 probe says it was at that spot. On the PS VR2 [verify]: research/125 7g ran the
owner's look on ME3, not ME1.

## 7. Q6: risks per game

### 7.1 Held visibility is keyed by render index, not by eye (ME3 and ME2 today; ME1 n/a)

`BeginHeldVisibility(renderer, index)` uses `gHeldEyes[index]` (`RenderLevers.cpp:1969-1999`). Each `hv::Eye` holds the set its
previous render marked and admits only `max(newFloor 300, 25% of held)` new instances (`core/vr/HeldVisibility.hpp:81-87,
149-160`). It is the ME2/ME3 default since today (`cb697f84`, heldVisibility 2).

Under AFW:
- **Index 0 alternates eyes** in mode 5. The left and right eyes are 6.4 UU apart, under the 150 UU jump test, so index 0
  holds the other eye's set. Mostly the same instances; the asymmetric outer fields differ and fall within the budget.
  Probably benign [verify].
- **Index 1 is the clipped near pass**, so its held set is the tiny near set. When AFW stops (a menu, a conversation, a load
  tail, an ineligible frame), the next full render at index 1 holds that near set and refuses every new instance past 300
  a frame. On ME3's ~2,600-7,650 instances an eye, **the right eye could miss geometry for about 8-25 frames** after every
  AFW exit. The jump/stale tests do not catch it: same place, under 250 ms.
- Fix, in the shared module:
  - key the sets by the eye rendered and the pass kind (full or clipped);
  - give the clipped pass its own set or no holding;
  - `Reset()` a set whose pass kind changed.
- **Check this on ME2 now**: the hazard is independent of the camera mismatch. Evidence would be `gHeldRefused` counters
  spiking on the first full frame after an AFW stand-down.

### 7.2 The per-eye view state alternates between full and clipped renders (ME3; ME2 today)

- With `perEyeViewState` 1 (the default on both sequels, `RenderLeversTable.hpp:258, 297`), ME2 picks the state by the
  actual eye (`le2/calcview_hook.cpp:1654`). Each eye's state then alternates between a full render and a 1.25 m clipped one.
- Its occlusion history (UE3's per-state queries) after a clipped frame describes almost nothing beyond 1.25 m. The next full
  render of that eye reads it.
- [verify whether far primitives with no fresh query count as visible (cost) or occluded (pop-out).]
- ME3 also has `umbraShareResultsDefault = 1`, where the first eye's Umbra results stand in for the second eye's unready ones
  (:314). For a clipped pass from the other eye that is probably harmless [verify].

### 7.3 TAA, jitter, DLSS (all games)

- AFW stands down under temporal jitter (`le2/me2_xr.cpp:2956`).
- Stereo DLSS (`MEVR_STEREO_NGX`) consumes two jittered rendered eyes:
  - ME1: `xr_session.cpp:2502-2527`, gated on `mevrMetricPair && mode == 2`;
  - ME3: `le3/me2_xr.cpp:2453-2463`, `srWorld`.
- `dlssSr` 1/2 forces `temporalJitter` on (`DepthLayer.cpp:186-187`), so the parse already excludes them.
- The menu blocks DLSS while AFW is set, on LE2 only (`MainMenuSettings.cpp:1514-1518`). Extend to LE1/LE3.
- ME3's `srWorld` requires `leftSrc == pass0 && rightSrc == backbuffer` (:2456), which an AFW frame breaks; that is correct.

### 7.4 Shadows

- **ME3**: the clipped pass renders shadows again for the near range.
  - The distance cull refuses Umbra instances beyond ~1.25 m + radius. If shadow casters are gathered through the same
    visibility path, a distant caster (a building's shadow over the player's hands) would be missing in the native near
    layer only. The result: hands lit in one eye and shadowed in the other [verify, in a fixture where the player stands in
    a large shadow].
  - ME2 mode 4's sweep did not test this.
- **ME1**: character shadows are already off under the replay (research/78 "the character-shadow defect"). Option (b) keeps
  the tail's shadow passes unchanged. Option (c) drops them unless the classifier keeps the player's shadow-depth draws [verify].

### 7.5 HUD, UI, game screens

- The warp moves every source pixel by the depth beneath it. Any UI baked into the eye images would double or smear.
- **ME2/ME3** gate AFW to game mode 0, not menus, movies, locked cinema or load tails (`le2/me2_xr.cpp:2958-2959`). The HUD is
  on our HUD panel [verify that ME3's eye sources carry no Scaleform in gameplay].
- **ME1**: Scaleform draws once per present after both passes and is mirrored into pass 0 by the SFR-UI path (`g_sfrPass0Rtv`,
  `d3d_capture.cpp:322, 4405-4412`). [verify that with ME1's HUD panel the pass textures are world-only in gameplay; else
  warp before the UI mirror or mask UI pixels.]

### 7.6 The second eye's wedge and occlusion queries (ME1)

- `otherEyeWedge = 2` relies on the replay's query tap (`t_wedgeReplay`, `OneDrawSecondEye`) for objects only the second eye
  sees. Skipping the replay (a) or clipping it (b) changes what those queries report.
- In (b) the far objects' queries would read zero pixels and could be culled the next frame for both eyes.
- Turn the tap off on AFW frames (`t_wedgeReplay = false`), check the wedge's counters, and re-arm it on the first full frame.
  [verify against the wedge's state machine, research/111 sections on the wedge, 2026-12-04.]

### 7.7 Outer field and asymmetric frusta (all games)

- Quest-style frusta (left -54/+40, right -40/+54 degrees) leave a ~14 degree strip of the destination eye outside the
  source eye's frustum. Only history (alternation), the near pass (near range only) or a guard band can fill it.
- ME2 has the guard: `alternateFrameWarpGuard` with `AdjustHorizontalWindow` (`le2/me2_xr.cpp:1309`); +128 px gave 40% less
  RGB error in the outer 625 px (stereo-and-image.md:162-170).
- ME3 needs the same window code (le3's equivalent of `:1309`).
- ME1 would widen the first render's frustum in `ApplyMetricFrustum`/`WriteMetricFrustumRawSEH` (`render_hook.cpp:2077-2149`).
  That changes the eye One Draw records, so `SynthesiseSecondView` must use the unwidened second view [verify].
- **A fixed-eye AFW, never alternating, can never fill the outer strip from history.** Alternation or the guard is mandatory.

### 7.8 Screen-space matrices

- ME1's replay rewrites `ScreenToShadowMatrix`/`ScreenToWorld`-style constants per draw (`replayScreenMatrices`,
  `DrawReplay.cpp:3382-3388`; `core/vr/ScreenMatrix`).
- In (b) the rewrite must be computed from the **clipped** second view, so screen-to-world stays consistent with the depth
  the clipped draws write [verify that `gSubstitution.Build(first, second)` derives them from `second`'s projection].
- In (c) the rewrite must keep tracking state on skipped entries.
- ME2/ME3: `RefreshInverseSlots` runs after the foreground projection (`le2/calcview_hook.cpp:1722`; ME3's at :1505), so it
  follows the clipped matrices.

### 7.9 Cinema screen, conversations, cutscenes

- AFW off on the 3D cinema screen, in conversations and cutscenes, and in first-person world conversations.
- **ME3**: `DrawDetour` runs SFR for `convoFp` (`le3/calcview_hook.cpp:1228-1233`). The AFW grant must also require
  `!convoFp` and `!g_mevrCineScreen`, as ME2's `afwDraw` does (`gmNow == 0 && !g_mevrCineScreen`).
- **ME1**: `SfrModeAllowsReplay` admits modes 5 and 6 (`render_hook.cpp:3096-3099`), so the AFW gate must be game mode 0 and
  `!g_mevrScreenThisFrame`. First-person world conversations: [verify which game mode they report on ME1].

### 7.10 Format, size and first use

- RGBA8 only (3).
- The precompiled bytecode must be linked into each host: `add_dependencies(halcyon-le1|le3 mevr-afw-shaders)` and
  `MEVR_AFW_PRECOMPILED`. Without it, first use stalls about 110 ms (research/78).

### 7.11 ME3-specific

- The flare correction and window (research/le3-flares-and-window.md), `scissorToEyeDefault = 1` (`RenderLeversTable.hpp:316`)
  and the `MevrHeldView`/ConvoFp origin guards in `CalcViewDetour` all run on the clipped pass too.
- The scissor-to-eye uses the light's rect off **this** eye's frustum, which is correct for the clipped pass [verify that the
  rect code reads the clipped projection].

## 8. Q7: step plans

Common rules for whoever implements this:
- one game run at a time (`tools/le2-halcyon-run/run-lock.ps1 -Take -Wait` in the background), under the run lock's 30 min
  cap (`-Extend` +15, 1 h maximum);
- back up saves before runs;
- build with `tools/build.ps1 -Tree <tree> [-Check] [-Test]`;
- never pipe a build through grep;
- AFW stays off by default (`alternateFrameWarp = 0`); the `-DMEVR_EXPERIMENTAL_AFW=ON` switch was removed on 2026-12-08 at
  the owner's ask (research/78 "AFW with DLSS"), so a port ships in every build behind its setting;
- ask the owner before any new player-facing default.

### 8.0 Prerequisite for both: the de-fork (about 1-1.5 days)

1. Wait until the main session's mode 5 camera fix lands on main. Port the fixed controller, not today's.
2. Create `src/plugin/AlternateEyeExperiment.cpp` (SPDX MIT if wholly ours; check `git log -p e0c3db6d -- src/halcyon/le2/me2_xr.cpp`).
   - Move `AfwFrame`, `AfwOutput` and `class AfwExperiment` from `le2/me2_xr.cpp:306-711` into it.
   - Replace `g_ctx`, `g_aerSwapW/H`, `XLog` and the test-loop calls with an adapter struct passed to `Render`.
3. Declare the seam in `src/halcyon/MevrSeams.h` (one signature, the three trees) and implement it in the new file.
   ME2's submit (`le2/me2_xr.cpp:2955-3002`) calls the seam.
4. Move `SetAfwForegroundProjection` into `src/halcyon/MevrMetricView.h` (`ApplyForegroundFar`). Add a pure float[16]
   version to `src/plugin/AlternateEyeExperiment.hpp` with a unit test in `tests/AlternateEyeWarpTests.cpp`: far 125 UU, near
   preserved, VP and TVP equal to view x projection.
5. Replace the AFW `#if defined(MEVR_WITH_HALCYON_LE2)` gates in `DepthCaptureSequel.cpp`, `DepthLayer.cpp` and
   `RenderLevers.cpp` with a capability bit on `renderer::Capabilities()` that each bridge sets when its AFW seams exist.
6. Make the shader bake a shared static library or object target and link it into `halcyon-le1` and `halcyon-le3` too
   (`CMakeLists.txt:315-330`).
7. Fix held visibility's keying (7.1) in `RenderLevers.cpp` `BeginHeldVisibility`. Add a `tests/` case in
   `core/vr/HeldVisibility`'s tests for "clipped then full at the same index".
8. Verify:
   - `tools/build.ps1 -Tree build-trilogy -Test` and `-Tree build-mono`;
   - ME2 `afw-sweep.ps1 -Mode 4` gives the same numbers as before (stereo-and-image.md table) within spread;
   - `ctest mevr-parity-ledger` after adding the AFW row.

### 8.1 ME3 plan (about 3-4 days after 8.0, of which 1-2 are runs)

1. **`src/halcyon/le3/calcview_hook.cpp`**: copy ME2's AFW edits into the same places.
   - After `t_replay` (:136): add `thread_local int t_afwEye = -1; thread_local bool t_afwForeground = false;`.
   - `DrawDetour` (:1225), between :1269 and :1271:
     - exchange `mevr::host::alternate_eye::nextDrawEye`;
     - compute `afwDraw = sfrGameplay && !convoFp && gameMode == 0 && !g_mevrCineScreen && request >= 0`;
     - resolve `kAlternate` from a static `s_afwLastEye`;
     - run pass 0 with `t_afwEye` set;
     - `if (afwEye >= 0 && !foreground) return;` (after resetting `t_afwEye`);
     - else run pass 1 with `t_afwForeground = true`.
     - Mirror `le2/calcview_hook.cpp:1151-1236` line for line, and keep ME3's native sampling and timing notes.
   - `CalcViewDetour` SFR branch:
     - :1465, the view state by actual eye: `rightState = t_afwEye >= 0 ? ((t_afwEye == 1) != t_replay) : t_replay`;
     - :1489, the alternate plan swap after `Latch`, as `le2:1685-1692`;
     - just before :1504, `if (mevrMetric && t_afwForeground) ApplyForegroundFar(...)`.
2. **`src/halcyon/le3/me2_xr.cpp`** submit (:2371-2465): call the shared seam with
   `eligible = mevrGameMode == 0 && mevrLife && mevrPair.mode == 2 && !sfrLockedCine && !mevrScreenNow && !moviePlayback && !Menu::IsOpen()`
   plus the load-tail flag [verify ME3's name]. Route `leftSrc/rightSrc` from `afwFrame.actualEye` and `swap` as
   `le2/me2_xr.cpp:2960-3002`. Declare the FOVs per eye from the plan (:2428-2432 already does mode 2).
   Add the guard window (le2:1309 equivalent) and the headset measurement hook.
3. **`src/plugin/RenderLevers.cpp`**: let the cull install and run on LE3 (`afwNeedsVisibility`, :3120-3141; the `index == 1` wrap,
   :2196-2215; `t_afwCullDistance`, :373-376, 419-452).
4. **`src/plugin/MainMenuSettings.cpp`**: show the row on LE3 (`Put("Stereo.LE3", ...)`) and extend the DLSS exclusion.
5. **Runner**: copy `tools/le2-halcyon-run/afw-sweep.ps1` to a game-parameterised form (or add `-Game LE3`) and add mode 5 to the
   `ValidateSet`. Use a seated ME3 save on foot (the Dagger fight save research/125 used) and the existing PS VR2 recording
   with `-Fovs`.
6. **First run on the fake headset** (the skill `sequel-run`), in this order, stopping at the first failure:
   1. mode 2 (both eyes kept): the depth capture's first ME3 run. Check that `[AFW-CAMERAS]` lines appear and that snapshots
      `afw-native-reference.png` and the warped eye align. This also closes DEP5's "built, not run".
   2. mode 4 then mode 5: `afw.actualEye` alternates, warps/eligible frames above 95%, no `[STEREODEAD]`/fallback runs.
   3. `tools/perf-matrix.ps1 -Game LE3 -Rounds 2 -Recording <PS VR2 rec> -Fovs` with modes 0/4/5. Judge render-thread work and
      the late-frame share against research/125 7e-7g.
   4. Snapshots at a still pose and in a head turn (`tools/snapshot.ps1`, `tools/replay.ps1 -Loop -Fovs`). Compare the warped
      eye with mode 2's native reference.
7. Owner's headset only after 6 passes, as a developer build. Add a `notes/headset-checklist.md` line.

### 8.2 ME1 plan (staged; about 2-3 weeks in all; stop after any stage that does not pay)

**Stage 1: warp alongside One Draw, no saving (2-3 days).** The oracle for everything after it.
1. Define `PeekAlternateEye` for LE1 in `src/plugin/DepthCaptureLe1.cpp`:
   - pass 0's world depth and final colour;
   - `renderView` always set when AFW is on (:375-380);
   - `OffersPeek` true.
2. Source and destination cameras come from `RenderLevers.cpp` `OneDrawSecondEye`:
   - the source from `TellEyeRender(0)`'s projection, TVP and pvt;
   - the destination from `SynthesiseSecondView`'s `second`.
   - Publish both per frame (a small struct beside `Pass1View`) for the submit.
3. In `src/halcyon/le1/xr_session.cpp` `CopyStereoPassCaptureToEyes` (:2387-2564), behind a developer flag, run the shared
   controller in "keep both" mode. Warp pass 0 into the other eye and **show One Draw's real pass 1**; save both in
   snapshots (`afw-native-reference`).
4. Verify on the fake headset (the skill `fake-headset-run`) at the Citadel doorway fixture (research/78: `BIOA_STA00`, pawn
   about (-9524.1, -2650.3, -31360.7) UU, yaw -36132, replay yaw 180, Quest frusta `-54,40,44,-55,-40,54,44,-55`).
   - Score the warp against One Draw's eye with the doorway scripts (research/78's CSVs as the reference).
   - Check the colour format in `[PASSCAP] fmt=`.

**Stage 2: skip the replay, alternate the eye (3-4 days).** The GPU measurement.
1. Carry the grant on `Pass1View` (`mevr_bridge.h:286-314`: add `int afwEye; bool afwForeground;`). Read it in `HookFViewportClientDraw`
   (`render_hook.cpp:3107`) and swap `g_metricLatched.passes`/`pass0Eye` in `ApplyMetricEyeOffset` (:2020-2031) for the
   alternate eye. `s_pass1Pending` must then describe the other eye. Record the real `pass0Eye` in `RecordMetricLatch`.
2. In `OneDrawSecondEye`, when the frame's `Pass1View` says AFW:
   - skip `ReplayDrawsSEH`;
   - set `t_wedgeReplay = false` (7.6);
   - call `TellEyeRender` with the existing failure phase (2) or a new one, so the capture still publishes a pair.
3. Pass 0 capture point: under One Draw it happens at the replay's first depth clear (`SfrOnSceneDepthClear`,
   `d3d_capture.cpp:4227-4259`). Without the replay, capture pass 0 in the finish hook instead (`CaptureStereoPass(0)` from the
   tap at phase 0). Let `SfrOnPresent`'s `CaptureStereoPass(1)` (:4276-4279) carry the warped eye's slot, or bypass the pair for
   AFW frames [verify which is simpler with the bank logic at :7819-7843].
4. Guard band or history for the outer strip (7.7): start with alternation and pose-corrected history (mode 5's rule),
   since a guard on ME1 changes One Draw's recorded eye.
5. Gate: game mode 0, `!g_mevrScreenThisFrame`, pair mode 2, no jitter/DLSS, `hdrDisplay` giving RGBA8, not in menus.
6. Verify: `tools/perf-matrix.ps1 -Game LE1 -Rounds 2 -Recording <turn> -Snapshots 1` at the Presidium spot
   (`mevr setloc 5984 -1859 298`, `mevr fpscap 90`, world paused), base vs AFW.
   - Read the render thread with `sample-render-thread.ps1 -Seconds 20`.
   - Read the GPU span on the real headset or by ratio: the null headset's GPU idles at P3, see the gotcha
     fake-headset-thirty-fps-gpu-idle-clock.
   - Picture: the doorway oracle plus snapshots with the hands raised (the tracked gun in view).
   - Expect hand and gun artefacts here: no near pass yet.

**Stage 3: the near pass (b), a clipped full replay (1-2 days).**
1. In `OneDrawSecondEye`, on AFW frames, apply the pure far-plane rewrite (8.0 step 4) to `second`'s projection before
   `Replay`. Leave the replay on, with `t_wedgeReplay` off.
2. Capture the near layer's depth through the existing pass-1 depth taps (`DepthCaptureLe1`, `t_replayingTail`) and its colour
   from the backbuffer at Present. Pass `NearLayer{colour, depth, range = 125}` to the warp.
3. Verify: hands and gun silhouettes in the warped eye against One Draw's (snapshots); GPU span against Stage 2 and base.
   This stage is GPU-only by design.

**Stage 4: the filtered replay (c) (1-2 weeks, uncertain).** Only if Stage 3's CPU cost matters at the owner's heavy places.
1. Find the classifier (4, option c.1) with the skill `native-code`: a hook point where the render thread draws one
   primitive's elements, its RVA, a pattern in `engine/Addresses.hpp`, a `ReflectCheck` row where reflection applies, and
   ctest `mevr-rva-table`.
2. Tag recorded draws in the recorder (`DrawReplay.cpp`, the draw ops), plus a mark where post-processing begins.
3. Add `ReplayFiltered` (4, option c.2) and the warp shader's depth-tested compose and source mask (4, option c.3). Add
   `tests/AlternateEyeWarpTests.cpp` cases for each.
4. Verify against Stage 3: same snapshots, CPU via `sample-render-thread.ps1`, and `tools/eye-diff.ps1` to confirm the kept draws'
   constants match the engine's own second-eye pass (it compares a paired frame call by call).

### 8.3 Effort summary

| Work | Estimate | Confidence |
|---|---|---|
| 8.0 de-fork + held-visibility keying | 1-1.5 days | high |
| ME3 seams, submit, gates, runner | 2 days | high (ME2's code is the template) |
| ME3 first runs (DEP5's first run included) and measurement | 1-2 days | medium (first run of ME3's depth capture) |
| ME1 Stage 1-2 | 5-7 days | medium |
| ME1 Stage 3 | 1-2 days | medium |
| ME1 Stage 4 | 1-2 weeks | low (classifier unknown) |

## 9. The [verify] list in one place

1. Whether ME3's FViewInfo offsets for TVP and pvt give correct `renderView` cameras (first mode 2 run).
2. ME3's Umbra resolve cost for a clipped frustum (the gain estimate).
3. Held visibility after an AFW stand-down: refused counts at index 1 (also on ME2 now).
4. The per-eye view state's occlusion history after a clipped frame (ME2/ME3).
5. Shadow casters under the distance cull (a player in a large shadow).
6. ME1 backbuffer format under `hdrDisplay -1` (`[PASSCAP] fmt=`).
7. Whether ME1's pass textures are world-only in gameplay with the HUD panel.
8. Which game mode ME1's first-person world conversations report.
9. ME1's wedge state machine with the replay skipped or clipped.
10. That the screen-space rewrite follows a clipped `second` projection.
11. ME1's GPU share of the second eye on the owner's headset (the prize).
12. A native hook point for ME1's per-primitive draw (Stage 4).

## 10. As built on ME3 (2026-12-10)

The owner asked for Hybrid on ME3 after trying it on ME2 with the PS VR2 (2026-12-10). Built as sections 8.0 and 8.1 say,
with these differences:

- **The controller** is `src/plugin/AlternateEyeController.cpp/.hpp` (MIT, in the ME2 and ME3 hosts), not a `MevrSeams`
  seam: both renderers are linked into their host, so they call `mevr::host::alternate_eye::Render`, `RecordHeadset`,
  `Reset`, `FrameMode`, `UnionWindowWanted` and `DlssEyeWanted` directly, lending it a `Renderer` (context, session, eye
  image size, log). The class moved unchanged in what it does; ME2's `me2_xr.cpp` keeps a 12-line `AfwRenderer()`.
- **The union crop** is one pure function, `CropToOwnView` in `plugin/AlternateEyeExperiment.hpp`, with a test in
  `tests/AlternateEyeWarpTests.cpp`; ME2's submit and ME3's call it.
- **Gates**: the AFW parts of `DepthCaptureSequel` (compiled only into the sequel hosts) are ungated; `DepthLayer`,
  `RenderLevers`, `TestLoop` and the menu take `MEVR_WITH_HALCYON_LE2 || MEVR_WITH_HALCYON_LE3` (the skycar's parts stay
  ME2's), and the setting is read only where `renderer::Capabilities().alternateEye` (set by both sequel renderers). The menu
  row writes `[Stereo.LE3] alternateFrameWarp`.
- **The shader bake** is built whenever an ME2 or ME3 Halcyon renderer is, and its header goes to the hosts (the controller
  lives there now), not to `halcyon-le2`.
- **ME3's seams** (`le3/calcview_hook.cpp`): `t_afwEye`/`t_afwForeground`; DrawDetour takes the request only with SFR
  gameplay, no first-person conversation (`convoFp`), `EngineProbe::ReadGameMode() == 0` and no 3D screen, and skips pass 1
  for a single eye; the view state by actual eye, the plan swap and `SetAfwForegroundProjection` as ME2's. `le3/me2_xr.cpp`:
  the union window in `MevrPlanStereo` (`out.unionWindow`), and in the SFR submit the controller's call (eligible: game mode
  0, life-size mode 2, no locked cinema, no first-person conversation, no menu), the routing, the source tag, the crop before
  `[LINKFOV]`, the frame evidence, `[AFW-HEADSET]`, the depth hand-off (`pairFresh`, `alternateEye`) and the reset. The guard
  window (`alternateFrameWarpGuard`) is not ported: the union window replaced it on ME2.
- **Held visibility (7.1)** needed no change: it stands down while `alternateFrameWarp` is set on both games
  (`gHeldOffForAfw`).
- **The distance cull** runs on ME3's visible-instance hook (held visibility's, research/125 7d) for the marking call only
  (`kLayout.instanceCallAlsoKeepsBooks`: the book-keeping calls pass through). It reads the record's radius at ME2's 0x38;
  **[verify]** ME3's offset (`umbraInstanceVerified` is false there): a wrong radius culls too much or too little of the near
  render, which the snapshots and `[AFW] culledInstances` show.
- **The runner**: `prep.ps1 -Game LE3 -RendererPreview -PreviewAlternateFrameWarp N` puts the mode into ME3's protected
  settings text (checked by launch), with self-test cases in `test-session.ps1`.

### 10.1 The first runs (2026-12-10, fake PS VR2)

Commit a34752f4's `build-trilogy`, our fake driver with the PS VR2 profile (`-FakeDriver mevrfake -HeadsetProfile psvr2`, eye
2325x2216, asymmetric frusta -61.5..43.4 and -43.4..61.5 degrees, no GPU load), Save 31 then `me3-combat.ps1` (Firebase Dagger,
Cerberus troopers, god on), a 10 s full head turn looped (`make-look-recording.py`), 15 s of `perf-probe.ps1`, snapshots
turning and still. One stretch per mode, the same build and place; one round each. Run folders
`%LOCALAPPDATA%\MEVR\afw-le3\20261210-100232-mode5` and `-100711-mode0` (scratch `run-afw-le3.ps1`), not committed.

| Dagger fight, head turning | Hybrid off (0) | Hybrid (5) |
|---|---|---|
| frames presented in 15 s (of 1,350) | 1,189 | 1,351 |
| intervals over 16.7 ms (a missed frame) | 162 (13.6%) | 0 |
| render thread's work, median / p90 (ms) | 7.41 / 10.44 | 5.73 / 6.95 |
| draws a frame, median / p90 | 4,048 / 7,054 | 3,018 / 4,052 |
| GPU span, median / p90 (ms) | 5.74 / 8.46 | 5.05 / 6.44 |
| second scene render on the GPU, median (ms) | 2.64 | 0.90 |

- **The Hybrid works on ME3 from the first frame**: over the stretch 4,929 of 5,001 eligible frames warped (98.6%), the headset
  tally 4,958 of 4,978 hybrid still and turning, 0 projection-write faults, the eyes alternating, the near render's own
  projection (`a=1.087 b=-10.87` against the full eye's `0.999 -9.99`), 2.7 million instances culled from the near renders,
  every near render starting black. The union window renders 3,072 wide and submits each eye's 2,325 (`L 0+2325 R 747+2325`).
  So the [verify] items 1 (ME3's FViewInfo offsets) and 10 hold for ME3; item 2 (Umbra on a clipped frustum) is answered by the
  second render's 0.90 ms on the GPU.
- **Pictures**: the still pair agrees (a straight-ahead dish at 66% across the left eye and 34% across the right, where the
  asymmetric frusta put it), the gun and the arms' arcs in both eyes. One seam: in the turning snapshot the warped eye's outer
  27 columns (about 1.4 degrees at the lens's edge) come from history, not this frame's full eye; the still snapshots and the
  full eye have none. **[verify]** whether ME2 shows the same under the same turn before calling it ME3's.
- **What it says**: on this bed the Hybrid turns ME3's Dagger fight from 13.6% missed frames into none: the render thread's
  work falls 1.7 ms at the median and 3.5 ms at p90, the draws by a quarter. One round each; the owner's real headset is the
  next measure (notes/headset-checklist.md). Off by default; a default needs the owner's yes.

### 10.2 Three rounds, the stand-down, and DLSS (2026-12-10, fake PS VR2)

The same bed as 10.1 (Save 31, `me3-combat.ps1`, the 10 s turn looped, 15 s probes), three rounds of each mode alternated: round
1 is 10.1's on `build-trilogy` at a34752f4, rounds 2 and 3 on main's 39501f28 (the play worktree's `build-mono-ngx` and
`build-trilogy`; DLSS was not on in either, see below). Run folders `%LOCALAPPDATA%\MEVR\afw-le3\20261210-*`, not committed.

| Dagger fight, head turning | Hybrid off (0), rounds 1 / 2 / 3 | Hybrid (5), rounds 1 / 2 / 3 |
|---|---|---|
| intervals over 16.7 ms | 13.6% / 1.4% / 1.7% | 0% / 0.1% / 0.1% |
| render thread's work, median (ms) | 7.41 / 6.60 / 6.55 | 5.73 / 5.40 / 5.44 |
| render thread's work, p90 (ms) | 10.44 / 9.00 / 9.13 | 6.95 / 6.64 / 6.56 |
| draws a frame, median | 4,048 / 4,386 / 4,380 | 3,018 / 3,025 / 3,008 |
| GPU span, median (ms) | 5.74 / 5.42 / 5.43 | 5.05 / 4.89 / 4.88 |
| frames warped of eligible | | 98.6% / 98.4% / 99.0% |

- **The gain is larger than the spread**: the Hybrid off spreads 0.9 ms at the median over three rounds (round 1 was the slow
  one: 10.1's 13.6% missed frames is its worst case, not its usual), the Hybrid 0.3 ms. The Hybrid takes 1.1 to 2.0 ms off the
  render thread's median and 2.4 to 3.9 ms off its p90, a quarter of the draws and about 0.5 ms of GPU.
- **The stand-down** (`run-afw-le3-standdown.ps1`): on foot at the Citadel (the `citadel-gameplay` fixture), Save 90's docking
  ride with its wheel up (game mode 7), on foot again. On foot the Hybrid warps from its first 2 s window (135 of 149, then every
  frame); in the conversation no frame is eligible (no `[AFW]` window for its three minutes) and the snapshot shows the 3D
  cinema screen with the wheel, whole in both eyes; back on foot it warps again in its first window (133 of 136). The gate's
  `mevrGameMode == 0` is what stands it down, as on ME2.
- **DLSS needs a render no wider than the eye.** At ME3's 3072x2216 with `[Stereo] dlssSr = 1` (the owner's ME3 setting), DLSS
  refuses the input (`input 3072x2216 outside driver range 1152x1176 to 2304x2352`), retries, then uses plain eye copies for
  the whole session (`stereo DLSS: using spatial eye copies`), with the Hybrid off or on. The Hybrid's DLSS path
  (`AlternateEyeSrWanted`: no failed DLSS) then stands it down too, so a "DLSS" run at that size measures neither. Our
  menu's DLSS tier sizes the render (`Settings::SetDlssResolution`, which records `dlssBaseWidth/Height`); the owner's
  settings.ini has `dlssSr=1` and no base, and MELE3VR.ini says 3072x2216, so the owner's ME3 most likely runs without DLSS
  today **[verify]** (notes/headset-checklist.md; the headset's eye decides the range). The runs now take `prep.ps1
  -PreviewDlssSr 1 -PreviewRenderSize 2304x2352` (the full eye on the fake PS VR2) and an NGX build.
- **Fixed in 9de3b27b**: with no saved DLSS size, a picture larger than the headset's DLSS output is now made at its own size
  (`render_target::DlssEyeSize`, as DLAA) instead of refused, and the host says so once (`stereo DLSS: no saved DLSS size
  ...`). At the owner's own settings (3072x2216, `dlssSr = 1`, no base), main's NGX build on a quiet machine: `stereo DLSS:
  mode 1 3072x2216 to 3072x2216 per eye`, the Hybrid with it (99.0% warped, `eye 1 reconstructed alone (3072x2216 to
  3072x2216)`) and each eye its whole 2,325 columns (`L 0+2325 R 747+2325`); one round each:

| Dagger fight, owner's settings, DLSS at 3072x2216 | Hybrid off | Hybrid |
|---|---|---|
| intervals over 16.7 ms | 6.9% | 0.3% |
| render thread's work, median / p90 (ms) | 6.87 / 9.66 | 6.22 / 7.66 |
| GPU span, median / p90 (ms) | 8.40 / 10.70 | 6.72 / 8.26 |
| draws a frame, median | 4,258 | 3,025 |

  The pictures agree in both eyes (the gun, the dishes where the frusta put them); the warped eye's thin outer strip from
  history (10.1) is there too.
- **With DLSS at the full eye**, two rounds on a quiet machine (build processes logged every 5 s: none during either), main's
  39501f28 from the play worktree's `build-mono-ngx`:

| Dagger fight, DLSS full eye, head turning | Hybrid off, rounds 1 / 2 | Hybrid, rounds 1 / 2 |
|---|---|---|
| intervals over 16.7 ms | 19.9% / 6.4% | 0.1% / 0% |
| render thread's work, median / p90 (ms) | 7.10 / 10.86, 6.72 / 9.57 | 5.55 / 6.87, 5.66 / 6.87 |
| GPU span, median / p90 (ms) | 7.73 / 11.05, 7.63 / 10.18 | 5.94 / 7.31, 5.92 / 7.33 |
| draws a frame, median | 3,909 / 4,220 | 3,013 / 3,011 |
| frames warped of eligible | | 99.0% / 99.1% |

  DLSS and the Hybrid run together as on ME2: `eye 0 reconstructed alone (2304x2352 to 2304x2352)`, the DLSS output of the
  full eye warped into the other. With DLSS the Hybrid saves GPU as well as render-thread time (1.7 to 1.8 ms at the median,
  3 to 3.7 ms at p90): DLSS runs for one eye a frame instead of two. One capture without the quiet check (11:25) read 87.7%
  missed frames and 14.6 ms of work: another session's build ran beside it, so it is left out.
- **The union window with DLSS**: the window renders the eyes' union inside the DLSS input, so at 2304 wide each eye submits
  1,743 columns (`L 0+1743 R 561+1743`), 75% of the 2,325 it gets without DLSS at 3,072. Whether the menu's DLSS sizing gives
  the union its room on ME3 (the owner's ME2 base is 5232x2944) is **[verify]**; until then the Hybrid with DLSS on ME3 trades
  sharpness for its time.

## Summary

**What exists:**
- ME2's AFW is the template: a game-independent warp (`core/d3d11/AlternateEyeWarp.hpp`), a request seam
  (`plugin/AlternateEyeExperiment.hpp`), depth and cameras through `PeekAlternateEye`, and a distance cull on Umbra's
  instance hook.
- Its controller (`AfwExperiment`, `le2/me2_xr.cpp:306-711`), its `DrawDetour`/`CalcViewDetour` seams and every
  `MEVR_WITH_HALCYON_LE2` gate (DepthCapture, DepthLayer, RenderLevers, menu, CMake) are ME2-only, with no ledger row.
  Copying them would be a fork.

**ME3: a straight port with the largest prize.**
- Its SFR is ME2's shape: pass 0 and pass 1 in `DrawDetour` (`le3/calcview_hook.cpp:1261-1273`), the metric latch in
  `CalcViewDetour` (:1444-1511), the same capture module and instance hook.
- Steps:
  - de-fork the controller behind one `MevrSeams` seam;
  - mirror ME2's five seams;
  - widen the gates and link the shader bake;
  - add LE3 and mode 5 to the sweep runner;
  - run modes 2, 4 and 5 on the fake headset. This is also the ME3 depth capture's first run.
- The render thread paces the PS VR2 (each eye ~5 ms). A clipped second eye could take render work from ~10 to ~6-6.5 ms
  [verify].
- Effort: 3-4 days after a 1-1.5 day de-fork, once mode 5's image is fixed.

**ME1: a GPU prize.**
- One Draw already removes the second engine render. The second eye is a D3D11 replay (`OneDrawSecondEye`): ~1.1 ms of
  replay plus ~0.8 ms of recording on the CPU.
- The GPU redraws everything, though, and it paced the owner's headset (10.77 of 11.11 ms).
- A native near Draw costs more than the replay. The near pass must come from the replay:
  - first, the full tail with a 125 UU far plane (GPU saving only);
  - later, the player's draws alone. That needs a Ghidra-found classifier, a state closure and a depth-tested compose.
- `SynthesiseSecondView` already gives the exact destination camera.
- Staged, the doorway oracle first: 2-3 weeks, the last stage uncertain.

**Risks:**
- Held visibility is keyed by render index. After an AFW stand-down, index 1 holds the near pass's tiny set and can refuse
  most of the scene for ~8-25 frames. **This applies to ME2 today.**
- Also:
  - view states alternating between full and clipped renders;
  - shadow casters lost to the cull;
  - ME1's wedge queries;
  - the outer-field strip (guard or alternation);
  - DLSS and jitter exclusion;
  - UI in the eye images;
  - conversation and cinema gates;
  - an RGBA8-only warp.

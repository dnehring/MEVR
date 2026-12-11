<!-- SPDX-License-Identifier: MIT -->
# 78. Can Halcyon render life-size stereo more efficiently?

2026-11-21 · Source review at `6f25260c` · ME1 is the performance case. ME2 and ME3 provide a useful comparison.

**December 8 result.** ME2's moving hybrid (AFW mode 5) works on a tracked headset. On the PS VR2 it warped every frame with history, both still and while turning. Turning p90 render-thread work fell from 11.1 ms to 7.5 ms, and the share of late frames from 8–9% to 0.1% or less. Mode 4 cannot warp on a tracked headset. The details are in [A moving head](#a-moving-head--2026-12-08), along with [what it would take on ME1 and ME3](78-afw-trilogy-feasibility.md).

**December 5 result.** ME1 One Draw passed the Citadel doorway test. In Alternate Frame Warping (AFW), reprojecting the previous real eye from its original camera kept the lamp visible through all 89 reveals on a head turn. Compiling the AFW shaders at build time also cut the median first-use CPU stall from 110 ms to 0.62 ms in game. The [experiment and measurements](#december-5-doorway-and-afw-results) follow the [earlier proposal](#december-5-follow-up-on-one-draw).

**Keep the metric camera. The most promising experiment is D3D11 instanced stereo on one high-volume opaque pass.** It can submit geometry for both eyes with one CPU draw call while each eye sees through its own projection. ME1 already saves the second trip through UE3. The additional prize is the time spent recording and issuing eligible D3D11 commands. Whether that prize is large enough depends on which passes consume that time. For a visual improvement such as restoring character shadows, investigating that specific pass against a two-Draw reference is a shorter path.

## AFW handoff · 2026-12-05

- **ME2 has an opt-in implementation.** `40b7a795` landed the warp and `2ba26648` added **Display → Experimental Hybrid Stereo**. The menu selects mode 4 after restart. It requires metric stereo with DLSS SR off. Mode 4 renders near geometry natively in the opposite eye through 1.25 m and warps the distant view. It still requires nearly stationary cameras. Mode 2 keeps both full renders and exercises pose-corrected history during movement. The installed ME2 binary was restored to the earlier player build after testing. [Settings and mode details](../docs/systems/stereo-and-image.md#me2-alternate-frame-warping-experiment)
- **ME1 passed the One Draw doorway comparison.** The private diagnostic kept both rendered eyes as the reference while running the same AFW shader. On the wider head turn, pose correction raised lamp recovery from 75/89 to 89/89 and reduced median position error from 1.92 to 0.31 px on frames both methods recovered. Neither method recovered the lamp when both the current source and its available history lacked it. ME1 integration into the gameplay renderer and measurement against One Draw are still open. [Doorway results](#december-5-doorway-and-afw-results)
- **The shader compilation fix is verified.** Embedded shader bytecode reduced the median first call from 109.95 to 0.62 ms in the ME1 diagnostic and reproduced both archived eye images byte for byte. The ME2 hybrid smoke run captured the native near pass in all 12 snapshots. It measured 5.42 ms median and 7.11 ms p90 render-thread work with a still head on the null runtime. The 144 Hz frame budget is 6.94 ms. Physical-headset pacing and comfort remain open, particularly at outer-field seams and around moving weapon effects. [Timing and smoke-run evidence](#cost-and-transfer-to-halcyon)

**Superseded on 2026-12-08:** pick up with [A moving head](#a-moving-head--2026-12-08). Mode 4's rejections are explained there, and mode 5 replaces it. The rest of this paragraph is the December 5 plan. The monolithic developer build uses `-DMEVR_HOT_RELOAD=OFF` and `-DMEVR_EXPERIMENTAL_AFW=ON`. The scripted sweep can reproduce the two-full-eye captures with `-Mode 2 -Recording` and the local `scratch/doorway-afw-20261205/me2-turn.mevrrec` trace. For the eventual headset comparison in Freedom’s Progress, match rates and resolutions for Hybrid Off and On. Hold still for the pistol sweep, then repeat while turning and leaning past an occluder. Record hybrid submit coverage, p95 render-thread work and compositor misses. [Headset runner](../tools/le2-halcyon-run/afw-headset.ps1) · [Scripted sweep](../tools/le2-halcyon-run/afw-sweep.ps1)

If ordinary motion forces frequent stereo fallback, supply the current destination-eye camera before requesting a clipped pass and keep the sequence and camera-cut checks. Compare the result against full stereo before using it in the performance mode. For a later ME1 port, begin with the existing doorway fixture and score both eyes against One Draw before measuring any savings.

### First physical-headset report · 2026-12-05

**Headset acceptance failed.** A normal build now ignores a saved AFW mode. The menu switch and AFW modes require a developer build. Clear the headset gate with sustained stereo while stationary as well as during movement before exposing the option in a player build.

On Quest 3 through Virtual Desktop XR, the player reported flat flashes while standing still with the pistol and a more stable picture while moving. The ME2 mode-4 run reported a 5120 × 2880 source and submit image. Across 18 logged windows, AFW completed one warp out of 4,203 candidate frames and counted 126 rejected hybrid attempts. The submit tally separately recorded 126 recovery frames with the head below the motion threshold. All 826 logged moving submits used normal stereo. The world stayed in VR presentation throughout the gameplay stretch. There was no recorded switch to the flat menu presentation during that stretch.

The renderer can discover after the opposite eye's clipped draw that the pair cannot be warped. Its recovery copies the full eye into both views for that frame, collapsing binocular depth. That fits the reported flashes. A following launch with Hybrid off still recorded second-eye no-op warnings, but the highest same-image fallback count in a logged one-second window fell from 22 to 2. Verify that rejecting a clipped pair preserves a valid stereo presentation before repeating the wearer test. Compare the reported 5120 × 2880 source and submit size and the headset runner's 2500 × 2500 control. [ME2 hybrid submit](../src/halcyon/le2/me2_xr.cpp)

#### Which check failed?

The physical log's 126 `rejected` events reached the clipped-pair branch with both depth cameras readable and the second camera recognized as near-clipped. The remaining checks require a stored full pair, a matching full-eye camera, a matching raster for the clipped eye, and valid warp inputs and camera inverses. The only success used the left source at 23:19:48.233. AFW switches the requested source eye after a successful warp and preserves that choice through failures, so subsequent attempts requested the right source. In the 1336 × 672 null headset control, five snapshots used the left source and seven used the right. The physical run's saved snapshot at 23:20:09.061 had the Display menu open and supplied no failing hybrid frame.

An offline run of the camera comparator reproduced a rejection from just 0.30 mm of translation along one axis. The origin check allows 0.25 mm per axis at 100 UU/m, while the headset log counts translation below 0.40 mm as still. A 0.20 mm control passed and both test poses counted as still. Changing only the near depth column passed the raster comparison. A changed horizontal matrix component outside its 0.0002 tolerance failed it. These tests establish possible camera failures. The physical log omitted the comparison inputs and cannot identify which check failed on the right-eye requests.

An offline D3D11 WARP test at 5120 × 2880 also completed both directions of the synthetic native-near pistol test. The native pistol mask matched the destination eye in both readbacks. This exercises the shader, resource size and both eye indices using synthetic inputs. The test uses no live engine depth capture or headset tracking. The local camera and large-raster probe sources are in `scratch/doorway-afw-20261205/afw-check-raster.cpp` and `scratch/doorway-afw-20261205/afw-check-5120.cpp`. [Original warp fixture](../tests/AlternateEyeWarpTests.cpp)

The developer path now logs `[AFW-CHECK]` for the first failure of each kind per requested source eye in a reporting window, with the colour capture sequence and camera delta where applicable. `[AFW-CHECKS]` reports the counts by requested eye. A full-eye projection, matrix or origin mismatch identifies the comparison against the stored source camera. A near-eye matrix or origin mismatch identifies the comparison against the opposite stored camera. Capture and warp failures have separate reasons. Collect these lines from a protected off-head run before changing camera tolerances. [ME2 checks](../src/halcyon/le2/me2_xr.cpp) · [Depth capture checks](../src/plugin/DepthCaptureSequel.cpp) · [Warp checks](../src/core/d3d11/AlternateEyeWarp.hpp)

## A moving head · 2026-12-08

**Mode 5 warps every frame on a tracked headset.** The test used the PS VR2 through SteamVR at 90 Hz, 5232 × 2944 per eye. Nobody wore it; it lay on a desk, and a replayed recording drove the turns. The scene was ME2's Freedom's Progress save with the pistol drawn. Mode 5 warped 178 to 180 of about 180 frames in each two-second window, both still and turning, with history on every warp. Mode 4 warped none of 5,204 eligible frames. The cost is under [Cost](#cost-on-the-ps-vr2). All runs went through `tools/le2-halcyon-run` with `prep.ps1 -RealHeadset`, which restores everything afterward. The image was judged from snapshots, not by a wearer.

### Why mode 4 never warps on a tracked headset

Mode 4 builds the clipped eye between the cameras of the last rendered stereo pair. It accepts a frame only if the current cameras match that pair within 0.25 mm per axis (`SameCamera`). On the PS VR2, all 509 attempts failed two checks: `full-eye-origin` and `expected-near-projection`. In every window the full eye's origin was 2.81 UU from the stored pair's on the vertical axis. A tracked head never holds a stored pose, so no tolerance makes mode 4 work. It needs this frame's cameras, which is what mode 5 uses. The 2.81 UU offset is systematic rather than tracking noise; it is listed under [Open](#open-on-mode-5).

### Mode 5: this frame's cameras

1. **Setup.** `[Stereo] alternateFrameWarp = 5` is read at launch (developer builds only until 2026-12-08; every build since, "AFW with DLSS" below).
   - Each frame the game thread draws one full eye at render index 0.
   - It draws the other eye's near range, through 125 UU, at index 1 (`SetAfwForegroundProjection`, `le2/calcview_hook.cpp`).
   - `MovingHybrid` (`le2/me2_xr.cpp`) warps the full eye into the near pass's camera.
2. **The destination camera.** The near pass changes only the depth column of its projection (p10, p14). Restoring the full eye's depth terms (`afw::WithDepthTerms`, `core/d3d11/AlternateEyeWarp.hpp`) therefore gives the destination eye's real camera. On the headset it matched the last rendered stereo pair's camera of the same eye within 1e-4.
3. **The composite.** The native near pass is used wherever it has depth. The warped full eye fills the rest. History fills what the full eye cannot see: the destination eye's own last real frame, pose-corrected.
4. **The game thread alternates the eyes** (`kAlternate`, `plugin/AlternateEyeExperiment.hpp`; `s_afwLastEye` in `le2/calcview_hook.cpp`).
   - The render thread's request answers the frame it has just seen, but the game thread has already drawn the next one.
   - An eye picked from the request alone therefore ran 0, 0, 1, 1: each eye was drawn twice in a row, and history existed on only half the frames. `ReportFailure("same-eye-twice")` still counts any repeat.
   - With the game thread taking the opposite of its own last eye, history was present on 180 of 180 warps.
5. **A third of each PS VR2 eye comes from history.** The PS VR2's eye projections are off-centre by about ±0.32 in normalized device coordinates. A point straight ahead lands at x = 2616 in one eye and x = 4296 in the other, out of 5232.
   - The outer ~1,670 columns of the warped eye lie outside the full eye's view, and history fills them.
   - Alternation keeps that history one frame old.
   - A scheme that always renders the same eye could never fill this band ([trilogy feasibility](78-afw-trilogy-feasibility.md), risk 7.7).
6. **The history search needs more than two steps at this resolution.** `[Stereo] alternateFrameWarpDebug = 1` tints each warped pixel by where it came from: red for history, blue for the native near layer, yellow for an extended edge, magenta where nothing was found.
   - With two fixed-point steps, the floor in the history band failed in rows that thickened toward the near layer. Nothing was found for 2.0% of the warped eye.
   - At this resolution, a floor point 2 m away moves about 9 px per UU of eye translation. A still headset's tracking noise alone defeats a two-step search.
   - The resolve now takes up to six steps and keeps the closest round trip within one pixel. That left 0.12–0.13% with nothing found, still and turning.
7. **The near layer and the warped source overlap.**
   - The native near layer is used only through 90% of its range. `NearLayer` now carries the near render's own depth terms, `a` and `b`; without them, as for modes 3 and 4, every pixel the near render drew is used.
   - The source is warped from 80% of the range outward (`SourceNear`).
   - Before, the two met at a single depth, and a black line ran along the near layer's top edge.
   - With the debug view the band's rim showed no fallback at all. The plain image still had a dark strip about 10 px high at the near layer's top edge. The near render darkens the floor within about the last 0.5 UU before its far plane (about 20 px per UU at that depth); it is probably its own screen-space ambient occlusion against the cleared depth beyond **[verify]**.
   - Taking the native layer only through 90% removes the strip. The darkest row near the edge, against the rows 15–40 px around it, was 52–55% darker before. It is 11–13% darker after, the same as rendered stereo's own floor at 9–12%.
8. **heldVisibility stands down while `alternateFrameWarp` is set** (`plugin/RenderLevers.cpp`, `gHeldOffForAfw`). Its sets are kept per render index, but AFW alternates the eye at index 0 and clips index 1. A full render after AFW stood down would therefore start from the near pass's few instances ([trilogy feasibility](78-afw-trilogy-feasibility.md), risk 7.1).
9. **The game's vignette is off** (`game/GameVignette`: `set SFXUberPostProcessEffect EnableVignette False` in each new world once it is drawn; logged `vignette: the game's vignette off in this world`). It first went off only under AFW. Since the owner's yes the same evening it is off in VR on all three games, which share the class and the switch.
   - ME2's uber post-process darkens each eye by its screen position. With the PS VR2's off-centre eyes, each eye's floor falls from about 100 in the middle to 52 at its outer edge, in both eyes' world images in mode 0 (8-bit snapshot means by tenth of the width).
   - Warped into the other eye, the source eye's darkening lands somewhere else. The outer third, drawn from the destination eye's own last frame, carries its own darkening. Where the two met there was a step: across the band edge the floor went from 86.7 to 67.6, while rendered stereo's same columns read 85.6 and 96.5.
   - With the console switch the step was gone in the warped eye, still and turning, and the real eye's outer floor read about 100 instead of 52.
   - This is a property of every screen-space effect drawn before the warp: anything that depends on the screen position, not the scene, is carried to the wrong place. Film grain is already off by the installer's default; the vignette was the only visible one here **[verify on other levels]**.
   - **All three games, measured on the PS VR2** (the same evening; one pose each, a world snapshot with the module's switch, one with `set ... EnableVignette True` from the console, one after `False` again; outer edge against the middle of the lower half). ME1 at the owner's Save 4 spot: 1.31 and 0.80 (left, right) against 0.98 and 0.58 with it back on. ME2 at Freedom's Progress: 0.92 against 0.52-0.54. ME3 in the Citadel hub (`-Fixture citadel-gameplay`): 1.08 and 0.87 against 0.59 and 0.49. The middle moved by under 1 in every pair.
   - **ME1's first try never sent it**: the module waited on `game/WorldDrawn`, which only the sequels tick (Mod.cpp). ME1 now sends once the console answers in a new world.
   - **ME3's Citadel hub never counts as drawn**: the player mesh's LastRenderTime does not move there, so `world_drawn::Now()` stays false and the game's own VR settings (`game/SystemSettings`) never applied in that run either (their `scale set` waited the whole run; an earlier ME3 run on Save 31 applied them). The vignette's line is a property write, not a `scale set`, so on a silent clock it goes after 10 s in the world all the same, again at 20 and 30 s. The clock also carries the old world's last draw up to 500 ms into a load: the module once sent 1.5 s after the load began and took it for the new world's line, so it trusts the clock only 2 s into a world. Both flaws are `game/WorldDrawn`'s and touch every `scale set` on the sequels **[follow-up]**.

Reproduction: the local `afw-psvr2.ps1` runner takes `-Modes` (pass the list in-process: through `powershell -File`, `0,5,0,5` binds as the number 505) and `-Debug`. It holds the run lock, calls `prep.ps1 -RealHeadset`, sets the keys, loads Save 4 and draws the pistol. It then takes perf probes still and under `look-10s.mevrrec`, plus one snapshot per phase, and finishes with `finish.ps1 -RealHeadset`. The camera log `[AFW-CAMERAS]` prints every 2 s the full, near, destination and history cameras and the last rendered pair's cameras. As of this note it prints origins to nine digits.

### Cost on the PS VR2

The runs alternated rendered stereo (mode 0) and mode 5, two rounds each. Each launch loaded the same save and spot and drew the pistol. Each round took one 15-second probe still and one under the replayed full turn (`look-10s.mevrrec`). The headset stayed in place on the desk throughout. Mode 0 ran with heldVisibility 2 (today's default); mode 5 ran without it (above).

The render-thread figure is its work without the XR waits.

| Per round | Rendered stereo | Mode 5 |
|---|---:|---:|
| Head still: render-thread work, median | 8.77, 9.42 ms | 6.32, 6.22 ms |
| Head still: render-thread work, p90 | 9.84, 14.31 ms | 7.28, 7.10 ms |
| Turning: render-thread work, median | 5.95, 6.11 ms | 5.06, 5.04 ms |
| Turning: render-thread work, p90 | 11.12, 11.09 ms | 7.44, 7.55 ms |
| Turning: worst frame | 15.98, 14.45 ms | 10.22, 11.84 ms |
| Frame intervals over 12 ms, still | 1.3%, 27.1% | 0.1%, 0.1% |
| Frame intervals over 12 ms, turning | 9.3%, 7.9% | 0.0%, 0.1% |
| Draws a frame, still / turning (median) | 6,481 / 3,264, 5,975 / 3,431 | 3,742 / 2,531, 3,742 / 2,566 |

The period is 11.11 ms. Rendered stereo's turning p90 sits at the period, so about one frame in ten is late. Mode 5's turning p90 leaves 3.6 ms in hand. In rendered stereo's second still round, 7.2% of frames missed a refresh outright: frames over 16.7 ms, with a worst interval of 40.6 ms. That round is a hitchy stretch rather than steady state, but mode 5 had none in either round. The GPU did not set the pace in either mode; the left eye's span was 2.7–3.3 ms in both. With the debug view on, mode 5's figures were the same within these rounds' spread.

### The floor lock anchored the first eye

The nine-digit camera log settled mode 4's `full-eye-origin component=2 delta=2.81`. The headset lay on the desk with a roll, so its two eyes sat 2.81 UU apart in height. In one mode 5 run:

| Frame | Eye B (x 1749.8) | Eye A (x 1744.1) |
|---|---|---|
| Rendered pair, B renders first | z 11927.99 | z 11925.18 |
| AFW, B full (index 0) | z 11927.99 | z 11925.18 |
| AFW, A full (index 0) | z 11930.80 | z 11927.99 |

The x positions were right in every frame; only the height followed the render index. The cause was the floor lock's seam, `MevrSeams::FloorViewTranslation`. It takes the camera's height (`-PreViewTranslation.Z`) and returns the move that puts that height at the player's real eye height; the second pass reuses the answer. ME1 calls it before the eye offset, with the pristine height. ME2's and ME3's `calcview_hook` call it from `ApplyHeadPosition`, after `MevrMetricView::ApplyEyeOffset` had already moved the camera to the eye. So the eye at index 0 was anchored, not the centre. In rendered stereo, with the left eye always first, that only shifted the view by half the height difference. AFW alternates the first eye, so the whole view rose and fell by the full difference every other frame, and mode 4's 0.25 mm camera match never passed.

The fix: `ApplyEyeOffset` reports the height of its move (`worldZ`), and both `calcview_hook`s take it back out of the seam's camera height (`t_mevrEyeWorldZ`, consumed once by `ApplyHeadPosition`).

After it, on the PS VR2 (2026-12-08 18:31):
- mode 5's full and near cameras matched the rendered pair's exactly whichever eye was first: eye B at 11929.40 and eye A at 11926.59 in every line;
- mode 4 warped for the first time on a tracked headset: 176-180 of about 180 frames each 2 s window with the head still, rejections 0-2, then 0 while turning (it needs the stored pair to match);
- one round each, the render thread's work: mode 4 still 6.12 ms median (p90 6.76), turning 6.03 (p90 10.99); mode 5 still 6.53 (7.66), turning 5.07 (7.47).

ME3 has the same caller and the same fix; it is built but not yet seen in the game.

### The hybrid's outer band

**What the owner saw (2026-12-08, 23:11-23:18, Quest 3 through Virtual Desktop, Hybrid with DLAA and without DLSS):** "the
issue at the edge of my eyes on the left and right side", with DLSS on or off: ghosting, and "the textures at the edges of my
periphery, if I quickly move my head, kind of snap into existence".

**The cause, measured on the fake headset (2026-12-08 23:25, `mevrfake` driver, profile `quest3-steamvr`: each eye 54 degrees
out, 40 in; build 67538790, 5232 x 2944 per eye, Freedom's Progress, `[Stereo] alternateFrameWarpDebug = 1`).** In gameplay the
eyes render in mode 2, each through its own off-centre frustum. The warped eye is built from the other eye's render of the same
frame. That render ends 40 degrees to the warped eye's outer side, so the warped eye's outer 14 degrees, 24% of its width in
tangent, lie outside it and are filled from that eye's own last frame, pose-corrected (red in the debug view). Under a
replayed sweep of +-30 degrees every 0.8 s (peak about 235 degrees a second), the warped eye's outer 1,046 columns were 100%
history and the next 523 about 46% (`tint-bands.py` over the world snapshots; the rendered eye 0% everywhere). So each eye's
outer quarter alternates every frame between a real image and a one-frame-old reprojection. Anything that moved in that frame
(the gun, people, the head's own turn where history ran out) shows twice: the ghosting. Content entering at the edge in the
turn's direction is missing from history and is filled by the edge search, then appears whole on the eye's next real frame:
the snap. A PS VR2 eye (61.5 out, 43.4 in) has a third of its width in that band.

**The fix (2026-12-08): under the moving hybrid both eyes render the union of the two eyes' horizontal views**
(`[Stereo] alternateFrameWarpUnion`, 1 by default; `MevrPlanStereo` in `src/halcyon/le2/me2_xr.cpp`). On the Quest 3 that is
+-54 degrees for both eyes, the symmetric window the CPU already culls with. Both wide images stay whole for the warp; at
submission each eye is cropped to its own view and declared at the crop's exact edges (`[AFW-UNION]` logs the rects once: on
the Quest 3 the left eye's columns 0-4211, the right's 1021-5232), on every runtime: Halcyon's `[LINKFOV]` crop runs only on
SteamVR and Oculus, never on Virtual Desktop. The full eye then holds the warped eye's whole view at this frame's time;
history fills only what neither eye sees (behind near objects, a thin parallax strip at the outer edge). The price is angular
resolution across: the same 5232 columns span 2.75 tangent units instead of 2.21, 1,901 pixels per unit instead of 2,362. The
headset's own recommended eye is about 1,213 per unit across, and the render keeps 1,230 per unit vertically, so the picture
stays well over the headset's resolution in both axes.

**Measured (2026-12-08 23:25-23:38, the same stretch, save and replays; `[Stereo] alternateFrameWarpUnion` 0 against 1).**

| | own frustum (0) | union (1) |
|---|---|---|
| warped eye's outer 1,046 columns from history, mid-sweep | 100% | 0-4% (a strip at the very edge) |
| next 523 columns | about 46% | under 1% |
| render thread's work (two 10 s rounds under the sweep) | 4.79, 4.84 ms | 4.57, 4.59 ms |
| GPU, whole frame at most | 7.25, 7.50 ms | 6.61, 6.64 ms |
| draws a frame | 2,063, 2,058 | 1,910, 1,912 |
| centre detail at the display size (2688 x 2880, Laplacian variance), still pose | 100% | 94.5-95.6% |

The union costs nothing; it measured cheaper. The likely reason is the warp: a history pixel runs up to six reprojection
gathers, and a pixel of this frame's render runs one. The fewer draws are not explained **[verify]**. The picture loses about 5%
of its finest centre detail once resampled to the display. The two launches' scenes also differ a little, so this is an upper
bound. Each eye still has 1.57 render columns per display column. Owner's verdict in the headset: open
(`notes/headset-checklist.md`).

### Open on mode 5

- **The black wedge.** This artifact predates AFW: it shows in ME2's right eye while the head turns, in mode 0 too.
  - A turning A/B with heldVisibility 2 and 0 showed it under both values, so today's default did not cause it.
  - In the debug view it sat in the native near layer, within 1.25 m, when the right eye was the clipped pass. It was black in the right eye's full render at index 0 when the right eye was the full eye.
  - So it belongs to the right eye's view, not to the second render. A likely cause is a mesh within 1.25 m of the right eye's camera during a turn, such as Shepard's own head or body **[verify]**.
- **The 2.81 UU vertical offset: found and fixed (ME2 and ME3).** See "The floor lock anchored the first eye" below.
- **Effects at the wrong depth.** Transparent effects and the weapon glow beyond 1.25 m are warped at the depth behind them, as in mode 4.
- **Per-eye view state.** With `perEyeViewState` 1, each eye's view state alternates between full and clipped renders, so its occlusion history after a clipped frame describes almost nothing beyond 1.25 m. Check for pop-in on full frames **[verify]**.
- **The owner's first look (2026-12-08, PS VR2, DLSS Quality with Hybrid, 735561c7): each eye's edges flicker, the middle
  is steady, and the picture is less clear than expected.** The logs show the hybrid working: 179-180 of 180 frames warped,
  each with its history. Each eye alternates a real frame and a warped one. On the warped frame, the outer part the other eye
  can't see is filled from that eye's previous real frame (history, red in the debug view) or by extending the nearest visible
  edge (yellow). The warp and the history read their source by nearest pixel (`colour[q]`, `historyColour[...]`). Clarity:
  DLSS Quality's input (3488 x 1960) is about the eye image's size, against the owner's usual 5232 x 2944 render (2.4 times
  the pixels). Next: the debug view and a flicker map at one pose (head still; snapshots of both frame parities, their
  difference by region), then the fix that map ranks **[verify]**.
  Why the outer edge: the PS VR2's eyes are lopsided and parallel (left eye 61.5 degrees out, 43.4 in; the right mirrored), so
  the outer 32% of each eye's width is outside the other eye's view and comes from history on every warped frame.
- **Broken on Quest 3 through Virtual Desktop (2026-12-08, the owner, 735561c7, DLSS Quality with Hybrid): each eye showed a
  different frame and the view froze ("I can't even look around"), strong enough to need a pause.** The same build was
  usable on the PS VR2 through SteamVR the same evening; mode 4 failed on Virtual Desktop too (2026-12-05, flat flashes,
  above). What the logs and one snapshot (21:02:28, during the session) show:
  - The game ran normally: 90 Hz (`XR_FB_display_refresh_rate`, runtime `VirtualDesktopXR`), presents 178-180 per 2 s, 180 of
    180 frames warped, all with history; DLSS 3488 x 1960 to 5232 x 2944; eye images 2688 x 1512.
  - The submitted pair was right: both eyes the same moment with correct parallax, both declared at the symmetric window
    (-54, 54, 57.1, -57.1 degrees; Virtual Desktop's own views are -54/40 and -40/54 horizontally, 44 up, 55 down).
  - The depth layer was submitted (DLSS takes its full Submit path): `XR_KHR_composition_layer_depth` on, a 2688 x 1512
    two-slice depth swapchain; SteamVR ignores it, Virtual Desktop may use it.
  - Virtual Desktop refused three of our swapchains at 20:59:47-52 with XrResult -2 (`XR_ERROR_RUNTIME_FAILURE`, not
    `LIMIT_REACHED`): the interaction label, a sight, the main menu; 8 of ours and 3 of Halcyon's live.
  - Not video memory: 10.9 of 24.5 GB used afterwards.
  So the break is most likely between the submitted frames and Virtual Desktop's compositor: the depth layer on hybrid
  frames, or the swapchain refusals. Next, with no headset: diff what a hybrid frame and a rendered-stereo frame hand to
  `xrEndFrame` (layers, depth info, swapchain indices) and log any `xrEndFrame` result other than success **[verify]**. Until
  that is found, the hybrid falls back to rendered stereo on `VirtualDesktopXR` or stays out of the release. The owner's
  ME2 settings went back to `alternateFrameWarp = 0` (DLSS Full eye kept).
  - **Not the hybrid (same evening, 21:06, Hybrid off, DLSS Quality kept): the same freeze and mismatched eyes**, about 5 s
    into gameplay. Virtual Desktop's own runtime log (`C:\ProgramData\Virtual Desktop\OpenXR.log`, rewritten at every app's
    start) names the failure: from 21:07:02 every `xrCreateSwapchain` failed in `ovr_CreateTextureSwapChainDX` with
    ovrResult -7000 (LibOVR's `ovrError_RuntimeException`, which LibOVR clears only by shutting down), returned as
    `XR_ERROR_RUNTIME_FAILURE`; no `xrEndFrame` failure was logged. Its only earlier texture-array swapchain was our depth
    swapchain (21:06:57, at gameplay's start). In both sessions the session broke 3-5 s into gameplay, the depth layer
    submitted all along (the first session's refusals came at 20:59:47, before the game's GUI mode 7).
  - **Not a swapchain limit, not depth alone** (`tools/swapchain-probe`, the game closed, the Quest on Virtual Desktop): 40
    swapchains of 64, 256, 1024 and 2048 squared each, no refusal; Virtual Desktop reports `max layers 16`. The probe's new
    `frames` mode sent mod-shaped frames for 12 s each (two 2688 x 1512 eye swapchains; the D32 two-slice depth swapchain on
    each view, depth 0..1, near 0.1 m, far 10000 m; the runtime's views or one symmetric window): 1068 frames each, every
    `xrEndFrame` a success, the session healthy throughout.
  - So something else in the game's frames trips it. The host now logs what each frame hands the runtime when the layer
    set changes (`frame layers: ...`: each layer, ours by name, Halcyon's numbered, rects, slices, each view's depth; at most
    8 lines a 10 s window) and every `xrEndFrame` result other than `XR_SUCCESS`; with Virtual Desktop's log beside it, the
    next failure shows the layer set it broke on **[verify]**. The owner's ME2 went to DLSS off as well (`dlssSr = 0`,
    `RenderW`/`RenderH` back to 5232 x 2944), which also takes the depth layer out.
  - **DLSS off plays on Virtual Desktop** (21:23, b1938d36): the whole session healthy, its frames a projection of Halcyon's
    5232 x 2944 eyes and up to seven of our quads (HUD panel, wrist and gun status, reticle, sights, squad wheel, power lock),
    the depth extension not even requested.
  - **Depth alone did not break it before.** The menu's reports keep two Quest 3 sessions on Virtual Desktop that handed
    depth every frame for minutes: ME1 on 2026-12-04 (DLSS evaluating, 1792 x 1920 to 2688 x 2880, depth 2688 x 2880) and ME2
    on 2026-12-06 (DLSS refused, spatial copies, depth 2688 x 1512). Tonight's broken ME2 session: DLSS evaluating
    3488 x 1960 to 5232 x 2944, Halcyon's eyes and the depth both 2688 x 1512 (matching rects), range near 0.1 m, far 10000 m,
    depths 0..0.999. The pause menu at 21:07:02.889 was most likely the owner's answer to the freeze, not its cause: the first
    refusal (21:07:02.916) is only the first swapchain made after the break, which came between 21:06:57.481 (the depth
    swapchain, the last one made) and then.
  - **The probe with DLSS** (`frames 15 depth|nodepth window steady dlss`, a tree configured with `MEVR_NGX_SDK`): DLSS on the
    session's own device at tonight's grid, its output copied into the eyes, with and without the depth layer, 1064 and 1073
    evaluations, every frame accepted, the session healthy. So neither DLSS on the device nor DLSS with depth breaks Virtual
    Desktop by itself; the game adds something.
  - **549fb1dc: DLSS keeps its depth in the mod** (`Settings::handToRuntime`, only `[Stereo] submitDepth = 1` hands it to the
    runtime). One difference fewer between the broken sessions and the healthy ones, not a proven fix. The next step is the
    game itself on Virtual Desktop with DLSS on, run by script (`prep.ps1 -RealHeadset`, the Quest awake and nobody wearing
    it): `submitDepth = 1` (depth handed, as tonight) against `submitDepth = 0` (kept), the frame-layer lines and Virtual
    Desktop's log copied after each **[verify]**.
  - **The owner played 549fb1dc with DLSS on (21:59 and 22:01): Virtual Desktop stayed healthy both times**, where it had
    broken within 5 s twice: DLAA 5232 x 2944 per eye for 1.5 min of gameplay (quit normally), then 3488 x 1960 to
    5232 x 2944 for 25 s; no -7000 in its log, no swapchain refused, the projection without depth in every frame-layer line.
    Two sessions, not yet a long one: the depth handed to Virtual Desktop under DLSS is the likely trigger **[verify]** over a
    longer session. Why it broke there and not on 2026-12-04/06 stays open.
  - **The second of them crashed, a separate fault** (22:02:10, 25 s into gameplay): `0xC0000374` (heap corruption) in
    `ntdll.dll+0x112fc5`, found when the game's main thread freed a block (ucrtbase `free` from `MassEffect2.exe`, d3d11.dll
    pointers on the stack; WER's dump `MassEffect2.exe.62152.dmp`, kept locally), so no breadcrumbs. 11 ms before it, at a
    switch to Halcyon's flat panel, the mod could not make a plain 3488 x 1960 RGBA8 texture (`blit: copy texture ...
    failed`, `CreateTexture2D`) and an eye copy was refused. No driver reset in the System log. Most likely the device ran
    out of video memory with DLSS's two 5232 x 2944 outputs on top of the game, Virtual Desktop and 5.4 GB used by other
    programs with no game running, and the game failed with it **[verify]**. Not the depth change (it only leaves a pointer out
    of the views). The DLSS-off session (21:22, 8 min, the same switches) never failed a copy. Note too: with DLSS on, the eye
    images sent to the headset are 2688 x 1512, while DLSS's output and the DLSS-off eyes are 5232 x 2944; DLSS's large output
    is downsampled at the eye copy.
  - **To settle the video memory guess** the mod now logs it (`core/d3d11/VideoMemory`, docs/systems/performance.md "Video
    memory in the log"): Windows' budget and this process's use every 10 s, a warning the first time it goes over, and the
    reading at any failed blit texture, depth copy or DLSS session. The next such crash says whether the card was full; the
    session judge flags both lines **[verify]** at the next DLSS session on Virtual Desktop.
  - **Out of memory is refuted for that crash** (checked 2026-12-08, 22:35, after the owner doubted it: 270 MB should not
    break a 24 GB card). The whole card held 5.7 GB with no game running (`GPU Adapter Memory` and nvidia-smi agree; Steam's
    10.8 GB "dedicated" figure in the per-process counter is a counting artefact: 11 MB local, 20 MB committed). The game had
    measured ~10.9 GB in play earlier that evening. The machine has 64 GB of RAM and a 152 GB commit limit, and the System log
    has no low-memory or display-driver event from 21:00 to 22:10. The dump's own counters (ProcessVmCountersStream): private
    commit 9.2 GB, peak 12.0 GB, working set 2.7 GB. So the failed `CreateTexture2D` and the refused eye copy most likely
    followed the heap corruption instead of causing it, and the corrupter is unknown. A one-off leak is not shown either: one
    dump has no trend, and the `video memory:` lines now give one. To find the writer next time, the owner's machine now
    keeps full dumps of the three games (WER LocalDumps, DumpType 2, two per game; the skill crash-triage step 6), so the
    next `0xC0000374` dump has the heap and its overrun block **[verify]** at the next such crash.
  - **Virtual Desktop's draws taken for the game's: the cause (found 2026-12-08, 22:40-23:30, after the owner's third broken
    session).** What the owner saw at 22:37 (build 079dc222, DLAA): within seconds of the first gameplay frame the left and
    right eyes showed different pictures, then the headset picture stopped while the game ran on (Halcyon's `[AERPACE2]` kept
    counting 87 presents a second; no TDR, no display-driver event). The mod's log in order: Halcyon's HUD redirect logged
    `[MEVR-HUD] UI draw to the HUD panel: ... target 2688x2880 fmt=91`, `HUD panel texture 2688x2880 fmt=91` (22:37:11.078),
    then `overlays: HUD panel texture 2688x2880 format 91 failed` (11.588) and both sizes failing (11.797), with 16 GB of
    video memory free. 2688 x 2880 is Virtual Desktop's recommended eye size, and B8G8R8A8_UNORM_SRGB is no target of the
    game's (its backbuffer is 3488 x 1960 R8G8B8A8_UNORM). Halcyon's `[ME2DISC] OMSetRenderTargets` census names the caller:
    `VirtualDesktop.LibOVRRT64_1.dll+0xB661` binds two 2688x2880 fmt 91 textures (bind 0x28) every frame, `+0xBA0B` unbinds
    eight, the runtime composing each eye. The game's hooks hear it because they sit on d3d11.dll's own functions (MinHook)
    and the immediate contexts' shared vtable, so every device in the process passes through them.
    - **Every saved session agrees.** A UI draw into a 2688x2880 target came in each broken session and in no healthy one:
      21:06 (4 such lines, a panel failure, the session the owner called the Virtual Desktop freeze), 22:01 (6, then
      `blit: copy texture 3488x1960 failed` and the `0xC0000374` crash at 22:02:10), 22:37 (4, three panel failures, the
      freeze); 21:22 and 21:59 had none and held. Virtual Desktop's own calls (136 in 21:59's Halcyon log) were there in every
      session: harmless until the HUD redirect took one.
    - **How it passed the UI test.** ME2's `IsUiDrawNow` (src/halcyon/le2/d3d_capture.cpp) checks the *recorded* bound target
      (`g_currentRtvFormat == R8G8B8A8_UNORM && g_currentRtvWidth == g_backbufferWidth`), globals every OMSetRenderTargets in
      the process writes, then `hud_panel::Redirect` reads the context's *real* target (Virtual Desktop's). A Virtual Desktop
      draw passes when the game's render thread bound its backbuffer between Virtual Desktop's bind and its draw, so Virtual
      Desktop draws on its own thread and device **[verify]: the `[MEVR-CTX]` line below names the thread and caller**. Then
      `hud_panel::Target` makes the panel texture on `context->GetDevice()` (Virtual Desktop's device) from that thread while
      the game's render thread resets and uses the same `gPanel` ComPtrs: textures of one device bound on another, creations
      failing, a data race on reference counts, the heap corruption. Virtual Desktop's eye lost that draw to our panel (the
      eyes differed) and its compositor stopped (the frozen picture) **[verify]**.
    - **The fix (2026-12-08):** only the game's immediate context is Halcyon's. Each context hook in the three trees
      (`src/halcyon/le1|le2|le3/d3d_capture.cpp`: draws, clears, copies, render targets, viewports, scissors, shader
      resources, dispatch, command lists; ME1's Map, Unmap, constant buffers and UpdateSubresource too) starts with
      `if (MevrForeignContext(ctx, _ReturnAddress())) { original(...); return; }`: another context's call goes straight to
      d3d11, untouched. The game's context is the swap chain device's immediate context, recorded before the hooks go in
      (`g_mevrGameImmediate` on the sequels, ME1's `g_gameContext`). Each new foreign context is logged once:
      `[MEVR-CTX] calls on another device context than the game's: <ctx> (the game's <ctx>), thread <id>, from <module+rva>:
      passed straight to d3d11`. Our draw replay (plugin/DrawReplay) records by thread (`t_recording`), so another thread's
      calls never reached it. Check in the next Virtual Desktop session: a `[MEVR-CTX]` line from VirtualDesktop.LibOVRRT64_1,
      no `HUD panel texture 2688x2880`, no `HUD panel texture ... failed`, the eyes alike and the picture live.
      docs/knowledge/gotchas/d3d11-hooks-hear-every-device.md.
    - **It held (2026-12-08, 23:05-23:15, the owner on Virtual Desktop, build 67538790): "Game is playing great."** Two launches
      (DLAA, then DLSS off). Each logged one `[MEVR-CTX]` context, on a thread of its own (47640, 37208), and no 2688x2880 UI draw
      or panel texture and no failed texture. The caller reads `d3d11.dll+0x195EA8`, an entry inside d3d11 that calls the hooked
      function, not Virtual Desktop's module: the return address names the nearest caller. To name the module behind it, walk the
      stack (`StackTag`) the one time the line is written.
  - **DLAA next to the picture without DLSS (2026-12-08, 23:05-23:15, the owner, same build): DLAA looked "not great" and ran
    slower; without DLSS the picture looked "pretty great".** From the two launches' logs:
    - **DLAA here renders as many pixels as no DLSS and adds DLSS's work.** Without DLSS each eye is drawn at 5232 x 2944 and copied
      as it is (`upscale: the eye images are 5232x2944 for a 5232x2944 picture`). That is about twice the width the headset
      suggests (2688 x 2880), a supersampled picture. DLAA evaluated `5232x2944 to 5232x2944 per eye`. Halcyon's frame interval
      (`[AERPACE2] avgMs`, 2 s windows with over 60 presents) had a median of 16.1 ms with DLAA (p25 14.7, p75 18.8; 30 windows)
      against 11.3 ms without (p25 10.1, p75 12.7; 27 windows). These are different places in one evening's play, not a same-pose
      pair, but they point the same way as the design: DLAA can only cost more here, and the picture was already supersampled.
    - **Why it looks worse, the candidates [verify by same-pose snapshots]:**
      - DLSS gets the game's finished 8-bit image after ME2's own anti-aliasing: `AntiAliasing=True` in ME2's GamerSettings.ini,
        which the mod leaves on under DLSS. DepthOfField=True and FilmGrain=True are there too. `tools/vr-game-settings.ps1`
        would write FilmGrain=False, but `game/SystemSettings` applies only DynamicShadows, MotionBlur and the foliage radius at
        runtime, so grain may be live in both pictures; a temporal pass smears grain where a single frame doesn't **[verify]**.
      - The motion DLSS gets is the camera's only (`TemporalGuideShader`: depth reprojected into the eye's previous frame). The
        gun, hands and people moving on their own have no vectors (research/116 "Motion vectors"), so their history smears or is
        thrown away.
      - DLSS's current models add no sharpening, and a temporal pass over a supersampled image softens it.
    - **Next, when the game is free:** a same-pose pair on the fake headset, DLSS off against DLAA (still and turning), then DLAA
      with the game's AntiAliasing off, judged by the snapshots (`tools/snapshot.ps1`, `perf-picture-diff.py`). Where DLSS can
      pay its way is its Quality tier: about 3488 x 1962 drawn, reconstructed to 5232 x 2944.
    - **The still pair, measured (2026-12-08 23:41-23:44, fake Quest 3, build 67538790 with NGX, Freedom's Progress Save 4,
      the same still replay; the left eye's world image, 5232 x 2944).** Fine detail as the variance of the Laplacian over the
      middle half of each axis:

      | picture | Laplacian variance | mean gradient |
      |---|---|---|
      | no DLSS (two frames 1 s apart) | 60.1, 60.5 | 1.30, 1.32 |
      | no DLSS, `scale set FilmGrain False` | 56.8 | 0.92 |
      | DLAA (DLSS 310.9.16, preset K by default) | 35.3 | 0.87 |
      | DLAA, `scale set AntiAliasing False` | 34.0 | 0.87 |
      | DLAA, AntiAliasing and FilmGrain off | 33.8 | 0.83 |

      DLAA keeps about 60% of the native picture's finest detail. The game's own anti-aliasing is not the cause: turning it off
      changed 24% of the pixels and none of the softness. Film grain is live in both pictures. Without DLSS it is a per-frame
      noise that raises the gradient by 40%. DLAA folds it into its history, which leaves a faint mottle in the still frames
      (1:1 crops of the door and crates). In motion that is the likely "boiling". So DLAA is softer because a temporal
      reconstruction of an already supersampled, unsharpened picture removes detail and aliasing together. Its other expected
      weakness, smearing on things that move by themselves (camera-only vectors), cannot show in a still pair. Levers, none
      applied, each the owner's call: a sharpening pass after DLSS (RCAS, as the FSR path has); FilmGrain off at runtime while DLSS
      runs (`tools/vr-game-settings.ps1` already writes it off, `game/SystemSettings` doesn't apply it); and DLSS's Quality tier
      instead of DLAA where frame time matters. All three are measured in "Exhausting DLSS" below (2026-12-09).
  - **Why DLAA looked soft (fixed 2026-12-08).** With DLSS on, `MevrSeams::EyeImageSize` made the eye images at the
    headset's recommended size (`render_target::DlssOutputSize`: Virtual Desktop's 2688 x 2880, cut to ME2's 16:9 = 2688 x
    1512), while `PrepareSr` reconstructed to the player's baseline (`[Stereo] dlssBaseWidth/Height`, 5232 x 2944) or, under
    DLAA, the game's own picture size. So the eye copy shrank DLSS's output to about half on each axis. The symmetric window is
    108 degrees wide, so that is about 980 px per tangent unit, against the headset's ~1210 and DLSS-off's ~1900 (its eyes are
    the picture's 5232 x 2944). Now `render_target::DlssEyeSize` gives the eyes what DLSS makes: DLAA the picture, a baseline
    that size, else the headset's as before (unit-tested in tests/Main.cpp). The eye swapchains grow by about 270 MB on ME2 at
    5232 x 2944 (three images per eye), as large as DLSS-off's; the `video memory:` lines show the headroom **[verify]** in the
    owner's next DLSS session.
- **Lights' flares.** Gone under mode 5 at Freedom's Progress, with DLSS ("AFW with DLSS" below); likely the alternating view state's occlusion queries **[verify]**.
- **The menu: fixed the same evening.** **Display → Experimental Hybrid Stereo** writes mode 5 now (it wrote 4), and reads 4 as on.
- **The owner's three PS VR2 findings (2026-12-10, build 9608ec8b, Hybrid on).**
  - (1) Texture tiles for a single frame in the upper view, against tall buildings: open, no fixture yet.
  - (2) A biotic's glow lit the other hand: fixed, f51d0e56 ("The effects' depth under the hybrid" below). The warped eye's
    floor light is still weaker than the full eye's (its depth is the near render's only): open.
  - (3) fpsVR's CPU spikes and the jitter with our menu open: fixed, b42ed507 ("The hybrid under our menu" below).
  - Both fixes are host code shared with ME3 (`plugin/DepthLayer`, `plugin/Seams`, `plugin/AlternateEyeController`), and
    measured on ME2 only. ME2 runs b42ed507 since 2026-12-10 14:42; ME3's install (310213ad) predates both.

### ME1 and ME3, and the "version 4 beta"

[The trilogy feasibility study](78-afw-trilogy-feasibility.md) found:

- **ME3 is ME2's port.** It has the same renderer shape: two engine Draws a frame and a metric latch per pass. It is also the larger prize, because ME3's render thread sets the pace on the PS VR2 (research/125).
  - First move ME2's controller (`AfwExperiment`) into one shared module behind a `MevrSeams` seam. Never copy it.
  - Then mirror the five seams.
  - Effort: about 1–1.5 days for the shared module, then 3–4 days.
- **ME1 already skips the second engine render.** One Draw replays the second eye in D3D11, so AFW there is a GPU lever.
  - The near pass would have to come out of the replay.
  - The work is staged over 2–3 weeks, and its last stage (classifying the player's own draws) is uncertain.

[The external study](78-afw-external.md) answers the "version 4 beta": most likely PureDark's **AFW: Alternate Frame Warping**. It is released as numbered betas for his REFramework and UEVR forks (v1.0-beta.4: 2026-04-28 for RE9, 2026-07-19 for UEVR; DX12 only on UEVR). It is a closed binary for other engines, which this project never runs. The second candidate is OFXR-Bridge v0.4.0 (GPL-3.0, beta, 2026-12-01), an OpenXR layer with its own stereo reconstruction.

Both published designs agree with mode 5 on two points:

- warp from the same instant every frame, not from a stored pose;
- use history only where the warp has no source.

OFXR's design notes are GPL-3.0 and can be read for the next steps: a background-mirroring hole fill, halo rejection at silhouettes, and per-eye view states.

## Effects that write no depth · 2026-12-09

**The owner's report** (2026-12-09, mode 5 on the PS VR2): an ammo power's effect on the gun "was hanging on the gun", and under Hybrid Stereo it "almost lays flat"; they expected other overlay effects to do the same.

### What the warp did

1. **Translucency writes no depth.** A glow, the flames an ammo power hangs on the gun and the power's activation hologram are drawn in UE3's translucency pass with depth tested but not written. In the full eye's colour they sit over whatever lies behind them, and its depth there is that background's.
2. **The warp moved them as background.** Project and Resolve (`core/d3d11/AlternateEyeWarp.hpp`) reproject each full-eye pixel by its depth. An effect on the gun was carried with the background's disparity instead of the gun's. In the warped eye it landed beside its true place, painted onto the wall or the ground behind.
3. **Each eye is warped every other frame**, so each eye saw the effect at the gun's depth one frame and on the background the next: a flat, doubled effect.
4. **Reproduced on the fake headset** (Freedom's Progress fight autosave, a pistol held up in view by a replayed recording, Incendiary Ammo equipped from the power wheel and cast; `hybrid-glow3.ps1` in the session scratchpad):
   - The snapshot JSON's `afw.actualEye` names the full eye of each frame.
   - On frames where the right eye was warped, a flame that sits at the gun's right edge in the left (full) eye appeared about 1290 px to the left in the right eye. That is the background's shift between the two eyes. The gun's own shift is about 1700 px, so the flame stood about 400 px off the gun.
   - The activation hologram (the flame icon) floats behind the gun. In the warped eye it came partly from history, which is right, and partly from the warp, at the background's depth.
   - With two full eyes (`alternateFrameWarp = 0`) the same hologram sits in the same place in each eye as in the full eye under Hybrid. The vertical dark line through the right eye is there too, so it isn't the warp's.
5. **The near render could not tell an effect from the background.** It draws the warped eye's near range (125 UU) and so has the effects at their true place. But where it drew no geometry it showed the scene colour's stale content, the other render's image blurred by the post-process, not black (`-afw-native-foreground.png`).

### The fix (`[Stereo] alternateFrameWarpEffects = 1`, the default)

1. **The near render starts black.** `plugin/RenderLevers.cpp`:
   - The render levers mark the near render in `SceneRenderHook` (index 1 with the 125 UU projection, `t_afwClearNear`) while the renderer asks for it (`alternate_eye::clearNearColour`, set by `Grant` in mode 5).
   - `PrepassHook` (the base pass, `RenderUmbraBasePass`) clears the scene colour to (0, 0, 0, 0) before the pass runs.
   - It learns the scene colour from the target the near render's base pass leaves bound: `gNearSceneColour`, kept with a reference, logged once.
   - `alternate_eye::nearColourCleared` tells the warp whether this frame's near render began on black. The first near render after a launch is never cleared, so it never claims to be.
   - The base pass hook is installed on ME2 when `alternateFrameWarp` and `alternateFrameWarpEffects` are set at attach. The menu's Hybrid Stereo takes a restart anyway.
2. **Effects over the warped background** (`WithEffects`):
   - Where the near render drew no geometry, its colour is its effects.
   - A pixel whose brightest channel, decoded to linear light, is above `effectFloor` (0.06) counts, fully from twice that. The warp's colour is `R8G8B8A8_UNORM` holding sRGB-encoded codes (`Warp::Ready`), so the decode matters: see "In the game" below.
   - It is laid over the warped or edge-filled pixel with a screen blend: added light, kept below white.
   - History pixels are left as they are, because history is this eye's own last full frame and already holds its effects.
3. **The full eye's effects are kept out of the warp:**
   - After each warp, `Effects` marks the 8-pixel tiles of the warped eye's near render that hold an effect pixel.
   - `Dilate` widens the marks by two tiles, against a frame's motion.
   - The next frame that eye is the full one. `SampleCurrent` refuses its marked pixels, and Resolve's history branch takes history wherever the full eye's pixel is marked (orange in the debug view; effect pixels laid on are green).
   - Without history (the first frame after a reset), an edge stands in.
4. **Offline** (`mevr-alternate-eye-warp-tests`, WARP): a 240-pixel glow beside the gun at the gun's depth, writing no depth, over the near render's background as ME2 draws it (dark blue, code 0.19, about 0.03 linear).
   - Without history, the plain warp showed none of it in place and the fix all 240.
   - With history, the plain warp showed the glow in place and a 240-pixel copy beside it, flat on the wall; the fix showed the glow and no copy.
   - The near render's background changed no warped pixel. With the floor read against the code (the first game run's bug), it changed 73,008 of 73,728.
   - The debug view's orange (history taken for an effect) covered 3,169 pixels round the glow, not the eye.
   - `Warp::Prepare` reset the whole object on its first device, so a debug view or floor set before the first warp was lost. The game sets the debug view before every warp and never saw it; the test did. Prepare now keeps the settings.

### In the game (2026-12-09)

ME2's Freedom's Progress fight autosave on the fake PS VR2 (5232 × 2944 per eye), a pistol held up by a replayed recording, Incendiary Ammo cast; a launch under Hybrid, then one with the debug view (`hybrid-glow4.ps1` in the session scratchpad).

1. **The near render starts black.** The render levers logged the scene colour once (`format 10`, R16G16B16A16_FLOAT, 5232 × 2944). Halcyon's `[AFW]` line counted `blackNearRenders=179` of 179 warped frames.
2. **What the black near render shows** (`afw-native-foreground.png`, the brightest channel decoded to linear):
   - Where it drew no geometry, the game's sky and fog are a dark blue. They are not black, because the fog and sky are drawn after the base pass. In frames without a near fire, 95-99% of the whole image (the dark hands and gun included) is under 0.05.
   - The effects (the flames on the gun, the hologram) lie mostly above 0.1.
   - A YMIR mech's flamethrower within the near range lit 37% of one frame above 0.06, with its bloom.
3. **The first run's mask covered the eye.** The debug view showed nearly the whole warped eye orange. The floor had been compared with the 8-bit code: the dark blue background (linear 0.013, code about 0.12) counted as an effect. The warped eye was its own last frame almost everywhere. It looked right in a still frame, but it was not the warp.
   - One frame gave it away: the full eye carried the red wash of the mech's flamethrower, and the warped eye, all history, did not.
   - Fixed by decoding the code to linear light before the floor; the offline test now fails without the decode.
4. **The second run** (the decode in): the ghost is gone.
   - In the warped eye, the flames hang at the gun's left edge, where the full eye has them; nothing lies on the wall 400 px off.
   - The debug view's orange is a few patches round the hologram and the flames' ghost place; green marks the flames laid on.
   - The warped eye's flames look a little softer and pinker than the full eye's: the near render's effects, with their bloom, screen-blended over the warped wall. The headset decides whether that shows (notes/headset-checklist.md).
   - Every warped frame's near render started black (`blackNearRenders=180` of 180).
5. **The cost** (`gpu-effects.ps1`: three launches, effects on, off, on; two 15 s captures each under the replayed head turn, `gpuStageHooks = 1`):

   | Launch | Warp span ("copies and quads") | The near render's base pass | Its other work (clears, resolves) |
   | --- | ---: | ---: | ---: |
   | effects on | 1.26, 1.26 ms | 0.15, 0.15 ms | 0.18, 0.19 ms |
   | effects off | 1.12, 1.04 ms | 0.22, 0.23 ms | 0.20, 0.20 ms |
   | effects on | 1.25, 1.23 ms | 0.15, 0.16 ms | 0.18, 0.19 ms |

   - The warp's two passes and the laid-on effects cost about 0.17 ms.
   - The clear itself costs nothing measurable: no stage grew.
   - The near render's base pass got 0.07 ms cheaper, on a target cleared just before it **[verify]** (a fast clear's compression, or the scene).
   - Net, about 0.1 ms of the 1.0 ms Hybrid saves. The whole GPU frame's medians (7.19, 7.45, 6.93 ms) follow the fight's draws (1826, 1947, 1754), not the setting.

## The effects' depth under the hybrid · 2026-12-10

**The owner's finding** (PS VR2 through SteamVR, build 9608ec8b, Hybrid on): a biotic's glow lights the off hand too, where
no glow is.

**The cause.** Our power VFX (`plugin/Vfx`, drawn into each eye at `MevrSeams::EyeEffects`) read the depth capture's pass by
the eye's number: pass 0 for the left eye, pass 1 for the right. That holds for a stereo pair. A hybrid frame is different:
pass 0 is the full eye's render, whichever eye that is (it alternates every frame), and pass 1 is the other eye's clipped
near render (`AlternateEyeController`'s `MovingHybrid` warps from `pass0`). On each frame where the right eye was full, the
left eye's effects took the right eye's whole depth, and the right eye's effects took the left eye's near render. Both were
another eye's viewpoint, and at hand distance the parallax is a hand's width. The effect's light on the room
(`vfx_draw::Inputs::roomLight`, from the depth's normals) therefore landed as hand-shaped blue ghosts on the floor beside
the real hands, and their occlusion was off by the same amount. With the left eye full the mapping happened to be right,
so the light flickered with the alternation.

**The fixture** (ME2, the fake PS VR2, Save 4 at Freedom's Progress, a replayed recording with both hands held in view,
`mevr vfx dash 1 at 0.15 40`: a test dash held at the player's feet, its light on the hands; snapshots with the frame's full
eye in their `afw.actualEye`). Before (build-trilogy at 73591649): left eye full, the hands lit in both eyes; right eye full,
blue hand-shaped silhouettes on the floor in both eyes, and the hands themselves mostly dark.

**The fix.** The controller's `Render` records, for each eye, the pass whose depth is that eye's own
(`alternate_eye::eyeDepthPasses`, rule `HybridEyeDepthPasses`, tests in `AlternateEyeWarpTests`). On a frame with the
near render, the full eye reads pass 0 and the warped eye reads its own near render, pass 1. That near render holds only its
hands and gun, so in the warped eye the light reaches nothing past the near range. On a hybrid frame that could not warp,
both eyes show pass 0 and read it. Any other frame keeps pass = eye. Both renderers reset the mapping with `frameEvidence`
at each frame's start, and `EyeEffects` passes the eye's mapped pass to `vfx::DrawEye`.

**After** (the same fixture, four snapshots, two with each eye full): no ghosts on the floor, and the hands are lit in both
eyes on every frame. Diffing the left eye full against the same eye warped, the hands are identical. What still differs is
the effect's light on the floor: the full eye lights it, and the warped eye cannot, because its own depth is the near render
(a bluish fraction of the floor in the diff, against the background's warp edges and the moving clouds). So a strong effect
near the floor still lights it in alternate frames per eye **[open]**. The fix would give the warped eye the warp's own
reconstructed depth: `projected` holds the destination's depth keys, and the near layer would go over them, converted to a
float depth with the destination's terms. Until then, that light is the residue to watch in the headset.

## The hybrid under our menu · 2026-12-10

**The owner's finding** (PS VR2, build 9608ec8b, Hybrid on): fpsVR showed CPU spikes, and the view felt jittery while our menu
was open. Their log (09:37:25-09:38:00, the menu open for 35 s) put the menu's own cost at 0.46-0.76 ms CPU a frame. fpsVR's
CPU frametime over the session was a median of 8.2 ms, p90 11.2 and p99 17.9.

**The cause.** The depth layer's capture-only path (`plugin/DepthLayer.cpp`, the frames where the layer itself is off) gates
the next frame's taps with `core::MayCapture`. That rule refuses a frame with a menu open, ours included, because the layer
never submits depth under a menu. The hybrid needs those taps to pair its two renders. With our menu open, every frame came
out "missing" (`[AFW-CHECK] ... check=depth-camera`), so the hybrid stood down and both eyes rendered in full, without the
levers a Hybrid-off frame has either. Our menu is a quad over a world still drawn in stereo, and the capture-only path
submits nothing, so it never needed the gate.

**The measure** (ME2, the fake PS VR2, Save 4, hands at the chest by a replayed recording, 20 s frame probes with the menu
closed and then opened by `mainmenu.request`, the machine quiet unless stated):

| | menu closed | menu open |
|---|---|---|
| Hybrid on, before (another session compiling: timings only indicative) | render work 9.57 ms, warping | 12.12 ms (+2.5), warped 0, every frame missing |
| Hybrid off | 4.16 ms | 4.28 ms, one 12.4 ms spike |
| Hybrid on, fixed | 3.57 ms, warping | 3.54 ms, warped 179-180 of 180; frame interval max 11.87 ms |

**The fix.** On the capture-only path, when the hybrid is on and the only menu is ours (`main_menu::IsOpen()` without the
renderer's own `frame.menuOpen`), the capture gate ignores the menu. Halcyon's menu still stops it, and the depth layer's own
submit path is unchanged. A snapshot with the menu open shows the panel and the world alike in both eyes.

## AFW with DLSS · 2026-12-08

**The owner's ask** (2026-12-08): AFW without fixed foveated rendering, ideally AFW with DLSS Super Resolution and, on hardware that has it, DLSS Neural Rendering; some players want 120 or 144 Hz with AFW.

**What blocked it was not foveation.** Only DLSS's fixed foveated mode (`dlssSr = 2`) needs the foveation source. AFW was kept apart from DLSS by three gates: the menu refused Hybrid while DLSS was on ("Set DLSS Super Resolution to Off"); DLSS turns the temporal guides and the jitter on at load (`depth_layer::LoadSettings`); and ME2's renderer ran AFW only with both off (`afwMode` in `le2/me2_xr.cpp`).

### How the hybrid takes DLSS

Mode 5 only: with DLSS's full eye (`dlssSr = 1`) any `alternateFrameWarp` runs as 5, the one that warps on a tracked headset. The menu's Hybrid button now writes 5, and its DLSS row keeps Full eye on offer while Hybrid is on.

1. **One eye a frame through DLSS.** Each frame the game renders eye E whole, jittered, and the other eye's near range. `depth_layer::AlternateEyeSr` reconstructs E alone (`dlss::Stereo::EvaluateEye`) with its own feature and history, the same DLSS instance as the rendered pair's (the grid is the eye images' size or the player's baseline, as `StereoDlssPair`'s), so a rendered pair between hybrid frames keeps it.
2. **Its previous image is two frames back.** The guides take a stride (`TemporalGuides::Draw(..., stride = 2)`), and the history resets whenever that eye's last reconstructed frame is not the guides' previous one.
3. **The frame's jitter** comes from the raster record (`capture::AlternateEyeGuides`, `MevrMetricView::MatchRaster`; both passes share it).
4. **The warp runs at DLSS's size.** Its colour is DLSS's output; depth and the near layer stay at the render's size. The shader reads them at each output pixel's unjittered place (`afw::RenderGrid`: the render's size and its jitter in render pixels, positive down; `RenderPixel` in `AlternateEyeWarp.hpp`), the near layer's colour bilinearly. The cameras lose the jitter exactly (`afw::Unjittered`): the jitter adds jitterNdc times the projection's W column to its X and Y columns (`WriteEyeFrustum`), so the view-projection carries the same multiple of its own W column.
5. **The jitter keeps going.** It used to stop one frame after the last pair reconstruction; AFW's frames now count too (`gAfwSrSubmit`). Its eight Halton(2,3) phases advance every second frame under AFW: each eye otherwise gets every second sample only, and x = 0, .25, .125, .375 covers half the pixel.
6. **A warped frame submits no depth, and the next frame still captures.** Its second render is the near pass, not an eye's whole depth, so `pairFresh` is false. Two things on such a frame had stopped the next frame's captures, so the hybrid warped one frame in six (the first two PS VR2 runs below). First, the near pass has depth terms of its own, so the pair's range never read valid and the next frame took no camera (`depth-camera`); `DepthLayerFrame::alternateEye` now lets it capture. Second, the depth layer learns the scene's size from the colour it is handed, which was the warp's output at DLSS's size, so the next frame's 3488-wide depth was refused as not the scene's (`depth-source`; the log line `depth layer: AFW pass N has no depth copy` gives the slot's facts). On a hybrid frame it is now handed the two renders. Without DLSS the warp's output was the render's size, which is why mode 5 alone warped every frame.
7. **The warp keeps DLSS's size on the rendered pairs** (`WarpSize`), so its history survives them.
8. **A failure** (`sr-raster-record`, `sr-guides`, `sr-...`) shows the full eye in both, as a failed warp does, and is counted in `[AFW-CHECKS]`.
9. **Fixed foveation stays apart.** DLSS mode 2 centres on each eye's forward point, which the one-eye path does not carry yet; with it the hybrid stays off and rendered stereo uses DLSS as before.
10. **DLSS Neural Rendering** (Cheeky's OpenXR layer, `plugin/NeuralRenderingOpenXR`) processes the submitted eyes after the game, so it sees AFW's output as it sees rendered stereo's. It needs an RTX 50-series GPU; this machine's 4090 cannot test it.
11. **GPU timing.** With `[Stereo] dlssSrTiming = 1` the 32-frame line now counts AFW's frames: `stereo SR timing: ... (32 frames, N of them one eye for the warp)`; on those, "guide" and "reconstruct" are the one eye's, "through eye copies" includes the warp.

### Measured on the PS VR2 (2026-12-08)

ME2, Save 4 at Freedom's Progress with the pistol out, the PS VR2 at 90 Hz with nobody wearing it (its eye images 3400 x 1912),
DLSS Super Resolution Quality on the owner's baseline (`dlssBaseWidth/Height` 5232 x 2944, the render 3488 x 1960 through
`MELE2VR.ini [VR] RenderW/RenderH`), each mode launched fresh: 15 s still, then 15 s of a replayed look turn
(`tools/make-look-recording.py`, a full turn every 10 s), a perf probe each, build-afw.

**In every build since the same evening.** The owner asked for AFW in the one-click installer. The compile-time switch
`MEVR_EXPERIMENTAL_AFW` is gone; every place it gated keys on `alternateFrameWarp` being non-zero, so a player who never picks
Hybrid runs as before and sees only the menu row. The gate the 2026-12-05 report set ("sustained stereo while stationary as well
as during movement before exposing the option in a player build") is met by script above; the worn check is the headset
checklist's.

| | Mode 0: DLSS on both eyes | Mode 5: the hybrid, DLSS on one eye a frame |
|---|---|---|
| Frames warped | - | 175 to 179 of 180 every 2 s, every one with its history (`[AFW] historyPairs`) |
| DLSS a frame (`stereo SR timing`) | guide 0.45, reconstruct 4.4, through the eye copies 5.0-5.3 ms | guide 0.22, reconstruct 2.0, through the eye copies and the warp 2.9-3.0 ms |
| GPU, whole frame, still | 8.14 ms median, p90 10.04 | 5.68 ms, p90 5.86 |
| GPU, whole frame, turning | 7.74 ms, p90 14.54 | 5.61 ms, p90 5.96 |
| Render thread's work, still | 9.25 ms, p90 10.49 | 6.98 ms, p90 8.25 |
| Render thread's work, turning | 6.60 ms, p90 13.95 | 5.49 ms, p90 7.86 |
| Frame interval, turning | 11.15 ms, p90 15.17 (missed frames) | 11.12 ms, p90 11.32 |
| Draws a frame, still | 6,498 | 3,738 |

The image: the same view and stereo as mode 0 and as sharp (eye snapshots at the same pose). The lights' flares (the soft
halos and the purple streak) are gone under mode 5, in the full eye too, whose render is an ordinary one. The likely cause is
"Per-eye view state" above: each eye's view state alternates between a full render and the near pass, where every light past
1.25 m is clipped, and UE3 fades a flare by its view's occlusion query. Nothing in the DLSS path touches the game's queries; the
run without DLSS caught the head at another pose, so whether mode 5 loses them without DLSS too is **[verify]**.

**120 and 144 Hz.** A frame has 8.33 ms at 120 Hz and 6.94 ms at 144 Hz. Mode 5's GPU frame (5.6-6.0 ms, p90 included) fits
both. The render thread's work fits 120 Hz (7.0 ms still, 8.25 at p90) but not 144 Hz: the CPU, not the GPU, is the limit
there (the game draws 3,700 objects a frame, the near pass included). This PS VR2 ran at 90 Hz; a run at 120 Hz needs its
refresh rate changed in SteamVR, which is the owner's setting.

**First tries.** At the owner's own render size (5232 x 2944, DLSS as DLAA) mode 0 took 12.6-13.2 ms a frame, over 90 Hz's
period. The first two hybrid runs warped one frame in six (item 6) and were slower than rendered stereo (14.3 ms turning), since
each failure costs about four frames: the game thread plans the eye one frame ahead and the hybrid is granted again only after a
rendered pair.

## Exhausting DLSS · 2026-12-09

The owner asked to try every DLSS and DLAA option before deciding whether DLAA stays ("or maybe remove DLAA altogether?").
Every untried lever is now a `[Stereo]` key, read again every second so one launch can measure several. None changes a default:

| Key | What it does | Where |
|---|---|---|
| `dlssSrSharpness` 0..1 | RCAS (FSR 1's sharpening, MIT) on DLSS's output, the same scale as `[Upscale] sharpness`: 1 full, 0.5 one stop back, 0 off | `core/d3d11/StereoDlss` (`rcasShader`, `SetSharpening`) |
| `dlssSrPreset` | NGX render preset for every tier: 0 the driver's (K at DLAA, Quality, Balanced), 10 J, 11 K, 12 L, 13 M, 5 E (deprecated CNN) | `StereoDlss::Open`, `Grid::preset` (a change makes the feature again, 1.7 s) |
| `dlssSrQuality = 4` | Balanced (58% per axis), added after DLAA so saved indices keep their meaning | `dlss::Quality::Balanced`, `render_target::HeadsetSize("dlss-balanced")` |
| `dlssMipBias` | added to the game's texture samplers while DLSS runs; `auto` is NVIDIA's log2(render / output) - 1 (-1 at DLAA, -1.58 at Quality) | `plugin/MipBias` |

The jitter now walks 8 x (output / render)^2 Halton(2,3) phases, as NVIDIA's guide asks: 8 at DLAA as before, 18 at Quality,
32 at Performance (`TemporalRasterOffset`).

**The mip bias needs an inline hook.** A patched `PSSetSamplers` vtable slot heard no call in 10 s: this game calls the context
through pointers it kept (Halcyon's ME2 hooks say the same of `ClearDepthStencilView`). `mip_bias::Install` MinHooks d3d11's
function and swaps in a biased copy only for calls from the exe's image on the game's context: about 5.6 million calls in 10 s,
8 distinct samplers, about 1,000 from d3d11 itself (passed through). A hash lookup per sampler cost the render thread about 1 ms
a frame (busy 8.06 and 8.60 s in 12 s against 7.09 and 7.31 without). A flat list brought that to nothing (6.81 and 6.83 against
6.83 and 6.84). Log `mip bias:` every 10 s while a bias is set.

**How it was measured.** Fake Quest 3 (`quest3-steamvr`), 90 Hz, ME2 Save 4 at Freedom's Progress, one still replayed pose, the
world paused, `scale set FilmGrain False` unless named, build 17148e35 and its parents in play-latest's NGX tree, six launches in
one locked stretch (00:06-00:33). The left eye's world image, 5232 x 2944. **Detail** is the mean gradient and the variance of the
Laplacian over the middle half of each axis, as a % of native's (no DLSS, no grain). **Closeness to native** (PSNR, SSIM) is only
comparable within one launch: plain DLAA scored 28.0 dB in the first and 37.9 dB in the fifth at the same pose. The detail figures
repeat across launches (plain DLAA 59.8% and 60.1%). DLSS's output sits on native's pixels (phase correlation: shifts under
0.03 px), so the jitter's sign and units are right. The DLSS cost is `stereo SR timing`'s "through eye copies" (both eyes, ms).

| Picture | Grad % | Lap % | DLSS ms | Notes |
|---|---|---|---|---|
| Native, no DLSS | 100 | 100 | - | the owner's render, 5232 x 2944, ~1.95x the headset's width |
| Native with film grain | 154 | 111 | - | grain is per-frame noise |
| DLAA (K) | 89 | 60 | 5.4-5.7 | |
| DLAA, grain on | 93 | 60 | | grain folds into the history |
| DLAA + RCAS 0.5 | 106 | 92 | +0.15-0.2 | no halos at 1:1; closeness unchanged in its launch |
| DLAA + RCAS 1.0 | 177 | 259 | | oversharpened, halos |
| DLAA + bias -1 | 96 | 73 | | closeness a little lower than plain (37.4 against 37.9 dB) |
| DLAA + bias + RCAS 0.25 | 108 | 99 | | native's detail |
| DLAA, preset J | 89 | 60 | 5.4 | the same as K |
| DLAA, preset E (CNN) | 95 | 68 | 3.6 | 1.8 ms cheaper; CNN ghosts more in motion (unseen in stills) |
| DLAA, preset M / L | 88 / 86 | 53 / 50 | 14-16 / 16-19 | unusable at this input size |
| Quality (3488 x 1962 drawn) | 70 | 22 | 4.4 | |
| Quality + RCAS 0.5 | 82 | 35 | 4.6 | |
| Quality + bias -1.58 | 79 | 33 | 4.4 | |
| Quality + bias + RCAS 0.5 | 97 | 61 | 4.6 | as much detail as DLAA; the closest to native of the Quality launch (35.3 dB, SSIM 0.978) |
| Quality, preset E / + RCAS 0.5 | 76 / 94 | 24 / 43 | 2.5 / 2.7 | |

The Quality tier needs `MELE2VR.ini [VR] RenderW/RenderH` at the tier's size (the menu writes it through
`renderer::SetRenderTarget`); with only `dlssSrQuality = 0` the game still drew 5232 x 2944 and DLSS ran 1:1.

**Frame time, same stretch** (`tools/perf-probe.ps1`, 12 s, two rounds each, medians; GPU span from the first draw to the frame's
end, its work at most):

| | GPU, whole frame | DLSS's copies and quads | Render thread's work | Frame interval, p90 | Draws a frame |
|---|---|---|---|---|---|
| Native | 6.22-6.28 | 0.30 | 4.95-4.99 | 11.37 | ~2,450 |
| Quality + RCAS 0.5 | 9.60-10.22 | 4.80-4.83 | 5.59-6.27 without the bias (the first bias hook added about 1 ms) | 11.36-11.39 | ~3,750-4,000 |
| DLAA + RCAS 0.5 (with bias) | 12.17-12.29 | 5.92-5.94 | 7.68-7.74 | 19.58-19.79 | ~5,400 |

DLAA runs the GPU past 90 Hz's 11.1 ms at this render size and misses frames (p90 19.6 ms). Quality fits. Native is the
cheapest by far, because the owner's render is already supersampled and DLSS's own pass costs 4.4-5.9 ms at a 5232 x 2944 output.

**DLSS doubles the game's draws: Umbra's occlusion fails open when its answers come late** (measured 2026-12-09, the owner's
ask). Native drew about 1,220 a pass, DLAA about 2,650, Quality 1,250 at the median and 2,900 at p90, with the same `sharePass 0`,
the same pose, the world paused; the render thread pays for it (4.95 against 7.7 ms). The draws are the game's own: Umbra reports
twice the visible instances (the `render levers: last 60 s` line's "per render N instances reported": 220-226 natively, 446-498
under DLAA, 280-380 under Quality). The second eye's occlusion reads say why ("query reads a frame: #1 ..."): natively it reads
about 97 results a frame and every one is ready; under DLAA it polls 1,800-3,600 times a frame and 1,600-3,300 of the polls find
no result, so its Umbra resolve gives up and counts those instances visible (`umbraShareResults` borrows the first eye's answer
for about 100 a frame, 90 of them raised to visible by research/102's rule). `heldVisibility` does not catch it: the enlarged
set is stable (43 new a render), not churning.

What makes the answers late is mostly the GPU's load at the frame's end, not the jitter as first guessed:
- One DLAA launch, the same 8-phase jitter and pose: preset K (5.6 ms of DLSS) left 1,160-1,590 unanswered polls a frame and
  400-440 instances; preset E (3.9 ms) 177-232 and 270-296; presets M and L (14-19 ms) 2,700-5,900.
- The jitter path without DLSS (`dlssSr = 0`, `submitDepth = 1`, `temporalGuides = 1`, `temporalJitter = 1`; the guides cost
  0.95 ms of GPU), against native in the same stretch: 9-254 unanswered polls (native 0), 251-271 instances (224-225), draws
  2,507 at the median (2,445) but 5,482 at p90 (2,469), the render thread busy 5.41 / 9.25 ms median / p90 (4.91 / 5.67), the GPU
  7.9 ms behind the CPU at the first eye at p90 (2.2). Probes `%LOCALAPPDATA%\MEVR\perf\2026-12-09_00-55-54-draws-jitter-alone`
  and `00-59-18-draws-native`; session `20261209-005441-021-LE2-dlss-draws`.

So any GPU work queued after the eyes' renders (DLSS's reconstruction, the guides and depth copies) pushes the second eye's
queries past the moment its next render reads them; past a point most are unanswered every frame and the game draws about twice
as much, which is more GPU work again: a loop at the GPU's limit. It is not DLSS's alone: any frame near the budget pays it,
which makes it a frame-timing lever in its own right. The jitter's own share is not separated from the guides' (a run with the
guides and no jitter would: [verify]). Where the "visible" comes from, and the fix: "Umbra under DLSS" below.

**What it settles.**
- DLAA can't pay its way at the owner's render size: it costs 5.4-5.9 ms of GPU and more draws, misses 90 Hz on a 4090, and gives
  60% of native's fine detail. With RCAS 0.5 it reaches 92% for 0.2 ms more, still at the same cost. Its one gain over native is
  temporal anti-aliasing (less shimmer in motion), which a still pair can't show. Proposed: take DLAA out of the menu (the ini value
  3 still works), the owner's call.
- DLSS's worthwhile tier is Quality with `dlssMipBias = auto` and `dlssSrSharpness = 0.5`: DLAA's detail at 44% of the pixels, and
  it fits 90 Hz. Proposed as the DLSS defaults, the owner's call; the bias may shimmer on fine textures in motion, the headset's
  check.
- Presets: J is K; M and L cost three times as much at this size; E (the last CNN) is 1.8 ms cheaper and slightly crisper but its
  known weakness is ghosting in motion. Leave `dlssSrPreset` at 0.
- Film grain: DLSS folds it into its history (+4% gradient, no detail). Turning it off under DLSS is a separate lever, not applied.

**Decided** (the owner, 2026-12-09: "Yes, please remove DLAA"): DLAA left the menu (`dlssSrQuality = 3` stays a file-only
tier; the menu shows a saved 3 as Quality and writes the tier when DLSS is turned on), and the DLSS defaults are
`dlssSrSharpness = 0.5` and `dlssMipBias = auto` on all three games. `auto` stays 0 under fixed foveated DLSS (`dlssSr = 2`,
ME1's mode on the owner's machine): DLSS does not reconstruct its periphery, so sharper mips there would only add shimmer.

## Umbra under DLSS, and where DLSS pays · 2026-12-09

**The owner's goal** (2026-12-09): DLSS's picture at lower render resolutions, without frame timing eating the gain. This
section is the fix for the doubled draws above, the measurements behind it, and the scenarios that decide what to build next.
Written so the next step can be taken from it alone.

### Where the "visible" answers come from

ME2's second eye borrows: `[Performance] umbraShareResults = 1` (ME2's and ME3's default since 2026-11-17) answers the second
eye's unready Umbra read with the first eye's result at the same position (`GetQueryDataInner` in `src/plugin/RenderLevers.cpp`).
Since research/102 a borrowed 0 ("hidden") is answered with a count Umbra takes as visible (`core/vr/BorrowedUmbraResult`),
because matching by position is wrong whenever the eyes' test lists differ, and a wrong "hidden" punched black holes. Natively
the second eye's reads are ready at the first try, so nothing is borrowed. Under DLSS they are not (the GPU is still on DLSS's
work and the first eye when the second eye's resolve reads), so about 100 reads a frame are borrowed and about 90 of them were
"hidden" turned "visible" (the levers line: `Umbra results from the first eye: 106 a frame (90.0 answered visible instead of
hidden)`). One Umbra occlusion answer can stand for a whole cell of the level, so the drawn instances doubled.

### The A/B (session `20261209-011442-760-LE2-umbra-late`)

Save 4 (Freedom's Progress), the world paused, `tools/perf-matrix.ps1` with its looping head turn (a full turn every 10 s), two
rounds of 15 s for each combination, alternated; the build c8eb5e00 (DLSS's defaults: RCAS 0.5, `dlssMipBias = auto`); the
fake Quest 3 at 90 Hz (11.1 ms). `[spread]` is the two rounds' range.

DLSS Quality at the owner's target, 5232 x 2944 (the game draws 3488 x 1960):

| combination | over budget | render thread med / p90 | GPU med / p90 | draws med / p90 |
|---|---|---|---|---|
| `umbraShareResults = 1` (as shipped) | 2.03% [1.39..2.68] | 4.10 / 9.09 ms | 10.17 / 11.83 ms | 1,278 / 6,176 [5,691..6,662] |
| `umbraShareResults = 0` | 1.19% [0.53..1.85] | 4.57 / 7.58 ms | 10.31 / 11.69 ms | 1,342 / 3,622 |
| `umbraShareResults = 0`, `flushFirstEye = 1` | 0.91% [0.76..1.06] | 4.30 / 6.84 ms | 9.74 / 11.04 ms | 1,442 / 3,134 [3,057..3,211] |

At the headset's own size, 2688 x 1512:

| | over budget | render thread med / p90 | GPU med / p90 | draws med / p90 |
|---|---|---|---|---|
| DLSS Quality (draws 1792 x 1008), share 1 | 0.07% | 3.66 / 5.78 ms | 5.91 / 8.70 ms | 1,133 / 3,012 |
| DLSS Quality, share 0 | 0.07% | 3.79 / 5.85 ms | 5.51 / 8.53 ms | 964 / 3,082 |
| no DLSS, share 1 | 0.00% | 3.63 / 5.96 ms | 5.64 / 9.03 ms | 1,130 / 3,035 |
| no DLSS, share 0 | 0.00% | 3.81 / 5.85 ms | 5.26 / 9.06 ms | 1,197 / 2,965 |

DLSS's own GPU time, both eyes (`stereo SR timing` with `dlssSrTiming = 1`): 5.7 ms to a 5232 x 2944 output (guides 0.42,
reconstruction 5.1), 1.8 ms to 2688 x 1512 (0.10, 1.55); the eye copies alone are 0.12 ms. About 0.2 ms per million output
pixels of both eyes on the 4090, whatever the tier.

**The fix, built** (`kLayout.ownUmbraAnswersUnderDlss`, `src/plugin/RenderLeversTable.hpp`; ME2 only, where it was measured):
while DLSS SR runs, an absent `umbraShareResults` means 0 and an absent `flushFirstEye` means 1. The second eye waits for its
own answers (the game's own behaviour) and the GPU is kicked after the first eye so they come sooner. A key in the file still
wins. The levers' log says `(auto: DLSS Super Resolution runs, ...)`. At the headset's size it changes nothing measurable, so
it costs nothing there.

**The rule itself, checked** (build af2be454, session `20261209-012840-361-LE2-umbra-auto`, same spot, Quality at 5232, three
rounds of 15 s alternated; the keys left empty, which reads as absent, against the old values written):

| | over budget | frame p99 | render thread p90 | GPU med / p90 | draws med / p90 |
|---|---|---|---|---|---|
| the rule (keys absent) | 0.37% [0.22..3.70] | 11.72 [11.66..22.58] ms | 6.28 ms | 9.56 / 10.39 ms | 947 / 3,123 |
| `umbraShareResults = 1`, `flushFirstEye = 0` | 1.93% [1.60..2.66] | 22.33 [22.25..22.41] ms | 9.28 ms | 9.84 / 10.87 ms | 1,434 / 6,180 |

The rule's one bad round (3.70%) was the run's first capture, right after the load. (The levers' 60 s lines mix the two
combinations here, so their instance counts are not quoted.)

### What the numbers say about DLSS on ME2

1. **DLSS's cost follows its output far more than its tier.** At a 5232 x 2944 output its pass is 4.8 ms under Quality and
   5.9 ms under DLAA (2.25 times the input pixels: the probe table in "Exhausting DLSS"); at 2688 x 1512, Quality's is 1.8 ms.
   A cheaper tier at the same output saves little of DLSS's own time.
2. **ME2 is cheap per pixel on a 4090.** No DLSS: 5.6 ms of GPU at 2688 x 1512 here, 6.2 ms at 5232 x 2944 (3.8 times the
   pixels; a perf-probe span in "Exhausting DLSS", a close but not identical measure). Most of the frame's GPU time does not
   scale with resolution, so drawing fewer pixels saves little: at the headset's size DLSS Quality costs what native does (5.9
   against 5.6 ms), at 5232 it costs about 4 ms more.
3. **So on ME2 DLSS buys the picture, not frames:** its temporal anti-aliasing in place of the game's FXAA and shimmer, at a GPU
   cost set by the output size. The way to have it without frame timing eating it is a moderate output, not a low input.
4. **Near the GPU's limit occlusion failed open**, which doubled the draws in exactly the frames that were already late. That is
   fixed for DLSS on ME2; the same mechanism waits on ME3 (same code, same default).

### Scenarios

Each: what sets the pace, what DLSS gives, what to do. Measured on the 4090 unless marked [estimate].

- **A. Strong GPU, supersampled target** (the owner: 4090, 5232 x 2944, Quality). The GPU, at 9.7-10.2 ms of 11.1 with DLSS's
  5.7 ms in it. With the fix 0.9% of frames over (2.0% before). What's left: a smaller output (DLSS's cost falls with it: about
  3.8 ms at 4352 x 2448 [estimate from 0.2 ms per million pixels]); preset E (1.8 ms cheaper at 5232, a CNN with known ghosting:
  "Exhausting DLSS"). Performance tier saves little, since the game's own share is small.
- **B. Strong GPU at the headset's size** (4090, 2688 x 1512). The render thread, at 3.7 ms; the GPU at 5.9. DLSS Quality costs
  what native does and gives DLSS's anti-aliasing. No occlusion failure. The sweet spot on this GPU is between B and A: an
  output a little above the headset's size with Quality, sized by a picture sweep (next steps, 4).
- **C. Mid-range GPU at the headset's size** (an RTX 3060 or 4060, a third to half of a 4090) [estimate]. Both the game's render
  and DLSS's reconstruction scale with the GPU: native about 11-17 ms, DLSS Quality about 12-18 ms, both over 90 Hz, DLSS's
  reconstruction alone about 3.5-5.5 ms. The occlusion fix matters most here (every frame is near the limit). DLSS would not
  win frames back; what would is cutting the fixed part of the frame (next steps, 2).
- **D. Virtual Desktop and other streaming runtimes.** Their encoder (and SteamVR's compositor) share the GPU, so the limit
  comes sooner than on the fake headset: A's margin is smaller in the owner's headset than measured here [verify].
- **E. ME3.** The same borrowing code and default (`umbraShareResultsDefault = 1`), so the same failure under DLSS is expected;
  `ownUmbraAnswersUnderDlss` stays off until its A/B (next steps, 1).
- **F. ME1.** `umbraShareResults` is already 0 there; its DLSS is fixed foveated (`dlssSr = 2`); nothing changes.

### Next steps, in order, each with its check

1. **ME3's A/B**: `tools/le2-halcyon-run` with `-Game LE3 -RendererPreview -Fixture citadel-gameplay`, DLSS Quality, then
   `tools/perf-matrix.ps1 -Game LE3 -Combos 'umbraShareResults=1','umbraShareResults=0;flushFirstEye=1' -Rounds 2 -Seconds 15`;
   if the draws' p90 and the frames over budget fall as on ME2, set `l.ownUmbraAnswersUnderDlss = true` in ME3's layout.
2. **Where ME2's fixed GPU time goes** at the headset's size (5.6 ms that hardly scales with pixels): GPU timestamps around the
   eye renders, the post chain, the shadows and the runtime's copies; the parts that don't scale are the levers for scenario C.
3. **A slower GPU on this machine**: lock the 4090's clocks low (`nvidia-smi --lock-gpu-clocks`, a system setting: the owner's
   yes first) and rerun B's matrix, to turn C's estimates into numbers.
4. **DLSS's output against the picture**: the "Exhausting DLSS" same-pose detail measure at outputs 2688, 3488, 4352 and 5232
   (Quality each), to find where the picture stops improving; that size is the cheapest good-looking default.
5. **The second eye's wait**: with its own answers the second eye's resolve waits for the GPU (render thread median 4.10 to
   4.30 ms at 5232, inside the spread). If scenario C makes that wait long, a mode that borrows only "visible" answers and
   waits for the rest keeps both properties.
6. **Fights without DLSS**: research/125 7d's draw bursts (eye renders with occlusion gone, 4-9 ms each, on ME2 and ME3) grow
   with the GPU's lag, which is when the second eye borrows. The same A/B in a fight (ME2's warehouse, ME3's Dagger) says
   whether the rule should hold whenever the GPU lags rather than only under DLSS (research/125 7d item 4, candidate 4).
   **Run 2026-12-09:** not the bursts' cause on either game (a fight borrows 6-14 answers a frame, not DLSS's ~100). ME2: no
   difference. ME3: its own answers cut the median render thread 5.80 -> 4.89 ms and the median draws 3,248 -> 2,590, past
   the spread, with the bursts unchanged. So ME3 may want `umbraShareResults = 0; flushFirstEye = 1` always, not only under
   DLSS; before that default: the same A/B at a calm spot and under DLSS on ME3, and the owner's yes.
   **ME3's calm spot, 2026-12-09** (the `citadel-gameplay` fixture, world paused, fake `psvr2`, 3072 x 2216, no DLSS, three
   rounds of 15 s; session `20261209-091854-751-LE3-me3-calm-native`): borrowing render thread median 5.65 [5.57..6.97] ms, draws
   median 2,908 [2,732..3,571]; own answers 5.04 [3.80..5.48] ms, 2,560 [1,900..2,625]: both past the spread, the same gain as
   in the fight. Frames over budget 9.11% [7.84..18.67] against 8.44% [4.86..10.75] (within the spread). **ME3 under DLSS is
   not measured** [verify]: an ME3 `-RendererPreview` stretch protects its whole `LE3MEVR.ini` (`Get-PreviewModConfig`,
   `Assert-PreviewConfig` in `tools/le2-halcyon-run/session-common.ps1`), so DLSS keys written after prep stop the launch
   ("Preview configuration changed since prep"); a prep option like `-SubmitDepth` would carry them. (Both tries also found
   fpsVR started by Steam as the stretch began, which started SteamVR outside the run and held its restore.)

### Ultra Quality · 2026-12-09

The owner asked for a gentler step than Quality's 67% per axis. **Built**: `[Stereo] dlssSrQuality = 5`, 77% per axis (1 / 1.3,
NVIDIA's and FSR's Ultra Quality ratio), first in the menu's DLSS quality row. DLSS SR has no Ultra Quality feature of its own
(NGX's `UltraQuality` value is not offered for SR), so `dlss::Stereo` creates Quality's feature when the driver's input range
admits the size and DLAA's otherwise (`src/core/d3d11/StereoDlss.cpp`). At the owner's 5232 x 2944 it draws 4024 x 2264.

Measured on ME2 at Save 4's spot (session `20261209-091115-768-LE2-dlss-tiers`, build d5cbe5c0, world paused; a still-head left-eye
snapshot per launch for detail, then perf-matrix's head turn, two rounds of 15 s):

| | drawn | DLSS a frame | GPU med / p90 | render thread med / p90 | over budget | frame p99 | detail: gradient / Laplacian |
|---|---|---|---|---|---|---|---|
| native | 5232 x 2944 | (0.23 copies) | 6.15 / 9.93 ms | 3.39 / 5.54 ms | 0.11% | 12.1 ms | (grainy reference) |
| Quality | 3488 x 1960 | 4.75 ms | 9.36 / 10.53 ms | 3.92 / 6.25 ms | 0.22% | 16.7 [11.6..21.8] ms | 65.0 / 56.4% |
| Ultra Quality | 4024 x 2264 | 5.10 ms | 9.48 / 10.75 ms | 3.70 / 7.67 ms | 0.58% | 22.2 ms | 75.7 / 100.4% |

The detail column is `compare.py` over the centre half against native, whose film grain inflates its own gradients, so the two
DLSS rows compare with each other, not with 100%: Ultra Quality keeps clearly more fine detail than Quality (the door's
lettering is crisper at 1:1), for 0.35 ms more of DLSS and a little less margin (0.58% of frames over against 0.22%).

### Does DLSS help on this machine?

Not for frame time. At the owner's supersampled 5232 x 2944 on a 4090, native costs 6.2 ms of GPU and DLSS 9.4-9.5 ms: DLSS's
own pass (4.7-5.1 ms at that output) is larger than what drawing fewer pixels saves, because most of ME2's frame doesn't scale
with resolution. Natively supersampled, the picture is already anti-aliased by the supersampling. DLSS's case is a smaller GPU
or an output too large to draw natively, where its reconstruction is cheaper than the pixels it replaces; on a 4090 at 5232 the
cheapest good picture is native.

## What MEVR already buys with One Draw

Life-size comes from agreement between the runtime eye separation, head translation, world units and hands. At 100 UE units per metre and neutral extra depth, a 63 mm eye separation becomes 6.3 game units. Each image must reach the matching eye with the pose, frustum and rectangle it was rendered for. The gameplay path can use asymmetric eye frusta. The symmetric-window path also retains geometric depth when UI needs it. A replacement should consume the existing latched stereo plan and pair metadata. Recomputing eyes at submit would risk attaching a newer head pose to older pixels. [Metric stereo, including sequel defaults](30-metric-stereo.md) · [Stereo plan implementation](../src/plugin/MetricStereo.cpp) · [Sequel eye pose tags](sequel-eye-pose-tags.md)

| Current gameplay path | Where the work goes | Consequence |
|---|---|---|
| ME1 One Draw, `sharePass=5` | UE3 prepares the scene once. MEVR builds the other view and reissues the recorded portion of the D3D11 stream with eye-specific constants. | Both eyes rasterize geometry. A draw omitted by the first view is unavailable to the replay. Screen-space constants and scissors can also encode the first eye. |
| ME1 two Draws, `sharePass=0` | UE3 prepares and renders each eye. | This supplies the reference for what the second eye should see, including UE3's own lighting decisions. |
| ME2 and ME3 | Each eye has an engine render. The shared code gates One Draw on verified per-game renderer support. The sequels have their own measured occlusion/query settings. | The sequel baseline has a different CPU cost and preserves per-eye shadow rendering. ME3's gameplay per-eye frustum also relies on its flare correction. |

Sources for the three paths are [RenderLevers](../src/plugin/RenderLevers.cpp), [per-game capability table](../src/plugin/RenderLeversTable.hpp), [draw recorder and replay](../src/plugin/DrawReplay.hpp), [sequel measurements](sequel-render-levers.md) and [ME3 flare and window tests](le3-flares-and-window.md).

## What prior experiments settle

- **The first CPU saving is already in the baseline.** At the heavy Eden Prime cell with the moving-head loop on the null headset, two Draws took 11.40 ms median / 13.14 p90 per frame. One Draw took 9.08 / 10.28 ms. An early breakdown attributed about 1.1 ms to recording and 1.4 ms to replay. Later recorder changes saved about 0.1–0.2 ms, with roughly 19,000 entries still recorded per frame in that test. Those are historical measurements. A partial conversion can recover only the work it displaces, and can add its own copies, state changes and GPU cost. [One Draw experiments and recorder accounting](37-single-pass-stereo.md)
- **A shared view has visible failure modes.** In the owner's headset a symmetric-window experiment dropped a floor mesh even in the first eye. Switching back to individual frusta restored it. At the Presidium, a character shadow stayed at nearly the same screen position in both eyes while the scene moved hundreds of pixels. Character shadows subsequently defaulted off under replay. Hardware that broadcasts a draw still needs correct visibility inputs and right-eye shadow constants. The project also reproduced and fixed a compute FXAA replay rejection. That pass belongs in the compatibility tests. [Visibility and shadow investigations](37-single-pass-stereo.md) · [FXAA reproduction and fix](61-vdxr-replay-rejections.md)
- **Several tempting options already have an answer.** Earlier work covered UE3 split screen, generic instanced duplication, alternate-eye rendering, depth synthesis, DXVK, foveated shading and spatial upscaling. The latter two can relieve GPU pressure. Alternate-eye sacrifices simultaneous updates, and single-image depth synthesis lacks surfaces hidden behind the near gun or a doorway. The neural-rendering study concerns appearance after the scene render. None supplies the missing per-eye scene decisions. The new question here is how much of a real pass Halcyon can send to both eyes together. [Performance levers](22-performance-levers.md) · [UE3 stereo survey](32-ue3-vr-performance.md) · [Attempt log](35-performance-attempt-log.md) · [Preset measurements](60-performance-modes.md) · [Neural rendering](77-dlss5-neural-rendering.md)

## Three ways to draw geometry for both eyes

**D3D11 instanced stereo fits the existing renderer.** Microsoft's sample uses two instances per object, a view-projection matrix per eye and a two-slice render target. A feature query determines whether the vertex shader can select the slice directly. Other devices can use a pass-through geometry shader where the pipeline permits it. The CPU can issue one draw for the pair. Both instances still transform geometry and shade the pixels visible in their respective eyes. The method itself predates this project. Its advantage here is that it works at an API boundary Halcyon already owns. [Microsoft D3D11 stereo sample and capability check](https://learn.microsoft.com/en-us/windows/mixed-reality/develop/native/rendering-in-directx)

For MEVR, converting a pass means identifying its shaders, supplying both complete eye transforms, preserving the original object instance and per-instance vertex data, and routing every colour **and depth** attachment to matching eye slices. Subsequent lighting must read the corresponding eye's depth and G-buffer. A shader that also computes an eye-space vector or samples screen space can produce wrong lighting even when its final vertex position is correct. Existing geometry shaders, indirect draws, queries and unordered writes need explicit handling before a pass containing them is eligible. Halcyon can keep its existing OpenXR eye copies for an initial experiment. The significant change is upstream of those copies.

**NVIDIA Multi-View Rendering could improve geometry throughput on supported cards.** Pascal Single Pass Stereo limits the projection difference to X. Turing MVR supports position-independent projections, including canted displays, and NVIDIA lists a D3D11 path. This matters if MEVR eventually carries each eye's full orientation through render and submit. MVR alone cannot correct a camera plan that assumes parallel eyes. It also requires compatible shaders and render targets, and pixel-heavy lighting still runs for both images. Consider a vendor-specific trial only if the portable pass works and GPU geometry time is a material remaining cost. [NVIDIA architecture and programming model](https://developer.nvidia.com/blog/turing-multi-view-rendering-vrworks/) · [VRWorks API availability](https://developer.nvidia.com/topics/ai/xr/vrworks)

**D3D12 view instancing and Vulkan multiview make sense if Halcyon gains a stereo-aware backend for other reasons.** D3D12 tier 1 permits draw-level looping. Tier 3 can share work before the shader first depends on the view. Vulkan broadcasts eligible draws to the attachment layers selected by a view mask and exposes the view index to shaders. Both APIs require the renderer to describe the views and their resources. A stock D3D11 translation layer receives MEVR's existing commands without that relationship. A custom backend would still need to discover per-eye constants, attachment lifetimes, clears, resolves and pass boundaries. The previous DXVK timing comparison therefore neither validates nor rules out custom multiview. Its engineering cost makes it a poor first experiment for this mod. [Microsoft view-instancing tiers](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ne-d3d12-d3d12_view_instancing_tier) · [Khronos multiview render-pass semantics](https://docs.vulkan.org/spec/latest/chapters/renderpass.html)

## The experiment that would change the decision

1. **Price the opportunity before modifying shaders.** Use the same save, pose recording, render dimensions, effects and runtime for interleaved One Draw and two-Draw runs. At Eden Prime's heavy cell, attribute recorder and replay CPU time to pass families and count transformable draws. Repeat with a Citadel head turn. Record render-thread busy time, GPU span, frame interval and missed refreshes separately. If removing *all* recording and reissue for the largest eligible pass would save less than the observed run-to-run spread, stop there. Citadel garbage collection and time waiting in OpenXR have separate causes. [Head-turn evidence](63-head-turn-performance.md) · [Citadel matrix and sampled hitches](66-citadel-performance-matrix.md)
2. **Prove one complete pass offscreen.** Select a frequent opaque static-mesh shader family from those measurements. With a frozen pose and asymmetric PS VR2 frusta, render both eye slices to diagnostic colour/depth targets. Compare each to its own two-Draw reference, then repeat with a leaned and rolled head, a near occluder and a mesh visible only at the right edge. This distinguishes wrong projection from a missing draw. If the reference has geometry absent from the input list, address conservative visibility separately before expanding coverage.
3. **Measure a real substitution.** In a development Halcyon build, use the paired pass in place of both its normal first-eye work and its replay. Preserve downstream resource contents and per-eye ordering. Select the existing path before the pass starts whenever its inputs are unsupported. A diagnostic that draws the pass a third time proves geometry only. Compare median and p95 render-thread busy time, GPU span and the share of frames beyond the target period (11.11 ms at 90 Hz) across repeated, alternated runs. Count how much of the workload actually took the new path.
4. **Check the player's view before widening it.** Match near weapon/scope registration and far disparity to the two-Draw reference, then inspect character shadows with identical settings, light edges, transparency, HUD, transitions and compute FXAA in both eyes. Include head turns on a physical headset. Advance only if CPU savings exceed baseline variation, GPU or compositor time does not consume the gain, and the moving stereo pair remains visually correct. Evaluate the sequels against their own two-render baselines if a port is later proposed.

**Decision today:** retain One Draw for ME1 and the per-eye engine path for the sequels. A pass-level cost breakdown would justify or retire the portable D3D11 experiment cheaply. If the immediate priority is a missing visual effect, the existing two-Draw shadow comparison can isolate it without waiting for a multiview backend. The alternatives above are architecture proposals. This investigation added no renderer code and produced no new runtime or headset timings.

## December 5 follow-up on One Draw

**I would keep one UE3 scene traversal and spend second-eye work where it changes the picture.** Consider a person behind a doorway. The right eye can sometimes see a shoulder past the jamb while the left eye sees only the wall. If UE3 discarded the entire person before issuing a mesh draw, rendering the surviving draws twice, even with perfect matrices, produces two pictures of the wall. If UE3 *did* issue the mesh draw, ordinary replay with correct per-eye depth should reveal the shoulder. Those cases look similar in the headset and require different fixes. The current source offers a way to distinguish them. [One Draw visibility findings](37-single-pass-stereo.md) · [Renderer and query hooks](../src/plugin/RenderLevers.cpp)

### Which part already works

At the Presidium, a person near the outer right edge disappeared with `otherEyeWedge=0`. Mode 1 conservatively kept objects whose query boxes fell in the other eye's wedge. Mode 2, now the source default, uses an occlusion query around boxes already redrawn during replay. If the result is unavailable it keeps the object visible without waiting. In the December 4 fake-headset run with recorded Quest frusta, mode 2 matched mode 1's paused image, tested 3.7 of roughly ten marked queries per frame, and found 2.8 hidden. The remaining queries were primarily Umbra boxes issued before recording starts. The two mode-2 p90 render-thread measurements were 10.09 and 10.25 ms, against 9.80 and 10.18 for mode 1. This established a reduction in forced-visible objects at that spot. A headset frame-time win remains unverified. [Presidium measurements and physical-headset comparison](111-chora-cpu-and-head-turn-stutter.md)

The wedge covers an angular region unique to the right frustum. A shoulder behind a nearby jamb can lie **inside both frusta**. That overlap case is the test I would add. First establish that the two-Draw right eye actually shows geometry absent under mode 2. Use identical asymmetric frusta, a paused scene, a fixed lateral lean, and two successive reference captures to establish the scene's own variation. Compare right eye to right eye, with the left eye as a control. Move the head sideways through the reveal in a second run. [Earlier doorway limitation](37-single-pass-stereo.md) · [Eye-stream comparison tool](../tools/eye-diff.ps1) · [Disparity check](../tools/stereo-check.py)

### A selective fix for missing geometry

1. **Find the first decision that differs.** For the missing reference mesh, identify its depth/colour draw and trace back to the visibility decision that admits it. Match draws using mesh/index range, shader and object transform where available. Pointer values can change between runs. If One Draw issues the draw, inspect right-eye transforms, depth and scissor at that draw. If the draw is absent, distinguish a rejected query from an object never submitted to Umbra. The existing query hook can affect only the former.
2. **Prove a single rejection matters.** In a development build, override only the identified query group to visible and capture the same reveal. UE3 can then issue the mesh once and each eye's depth test can decide which fragments appear. Verify the left eye still shows the jamb and the right eye gains precisely the missing shoulder. If overriding the group leaves the reference gap, the decision is earlier or the bound covers another object. Stop expanding the override until the causal link holds.
3. **Bound the CPU cost before generalizing.** For right-only groups currently forced visible before the recording boundary, one possible Halcyon change is to retain their small query-box batches at `EndDrawUpHook`, associate them with the *whole* query group at `EndOcclusionQueryHook`, and test them against a matching right-eye occluder depth buffer. The hooks already inspect these vertices while valid. A prototype would need owned copies, stable query generations and a bounded pool. The critical unknown is the depth buffer: final right-eye scene depth can include the candidate itself or occluders drawn later. First compare proposed hidden results against two-Draw visibility, logging disagreements without suppressing any draws. On stale poses, changed bounds, camera cuts, pending results or exhausted storage, keep the group visible. Never stall the render thread for a query. This extends mode 2 only if it safely avoids enough expensive groups to repay its work. It does not identify overlap candidates by itself. [Existing wedge hooks and second-eye replay](../src/plugin/RenderLevers.cpp)
4. **Handle the overlap case only on evidence.** If the doorway test identifies a first-eye occlusion decision in the shared frustum, use that fixture to evaluate a conservative candidate rule near occluder silhouettes. Start by counting how many groups the rule would retain during a head turn. A rule that retains much of a crowded room recreates the measured CPU regression of forcing visibility. If the mesh never reaches the query stream, the required Halcyon change is earlier candidate collection for the union of the two eyes. That is a larger UE3 integration and the criterion for ending the query-only experiment.

### Character shadows and CPU stability have different acceptance tests

For the sliding shadow, compare the **same right eye** at the Presidium with `sharePass=0` and 5 and character shadows explicitly enabled in both. Isolate the draw that first darkens a small receiver patch. Compare its bound shadow texture, depth input, viewport/scissor and actual constant-buffer bytes. If both paths use the same shadow map but the right-eye projection differs, correct that identified shader's receiver transform and restore its first-eye buffer after replay. If the input map or caster is already absent, a matrix edit cannot restore it. The existing GPU test proves matrix substitution and buffer restoration on a controlled shader. The earlier gameplay investigation did not identify the draw producing Shepard's shadow. Restoring that draw and watching its contact point stay attached during a head turn would be the evidence for re-enabling the effect. [Shadow investigation](37-single-pass-stereo.md) · [GPU replay tests](../tests/DrawReplayGpuTests.cpp)

For CPU stability, the December recorder census found 27,285 redundant state sets in 43,190 recorded entries in one Presidium frame. Optional `replayElide=1` reduced DrawReplay's sampled share of the render thread from 28.5% to 24.5% in the within-run comparison, estimated at roughly 0.4 ms/frame. The direct timing rounds varied by more than the effect. I would use both elision settings as controls before attributing savings to instancing. Instrument only the eligible opaque pass, including the cost of handing its colour and depth back to the rest of the renderer. Advance to instancing if that residual cost exceeds repeat-run variation and the pass can leave replay without duplicating its work. Validate p95 busy time, missed 90 Hz periods and visible errors on an identical moving-head trace. A lower draw count or better stationary median alone cannot establish smoother turns. [Recorder census and measured limits](118-recorder-rework.md)

**Priority at this revision:** retain mode 2 for the known outer-edge case. Use the doorway comparison to decide whether a broader visibility change is justified. Use the shadow draw comparison for the lighting defect. Reserve instanced stereo for a measured CPU bottleneck that remains after recorder elision. This follow-up is a source-based design against `bff2dc7e`; the doorway case, additional query batches and shadow repair have no new in-game result here.

### Doorway experiment runbook

**Hypothesis.** One Draw can omit a mesh visible to the right eye inside the area covered by both frusta because the engine used the first eye's occlusion result. The decisive observation would be a reversible change to one visibility decision that restores the reference silhouette. Run the image experiment first. Time only a candidate that passes it.

1. **Choose the scene using two Draws.** Start from a reproducible gameplay save with a nearby doorframe and a distinctive, stationary opaque object behind it. A bright sign or fixed piece of furniture is easier to compare than an animated character. Keep the feature near the middle of the image. With yaw fixed, move the head sideways until the reference right eye first sees it. Save the level, pawn transform, recording with asymmetric eye FOVs, build, settings and eye dimensions. Use three held poses along the same movement: both eyes blocked, right eye just clear, both eyes clear. Confirm the expected pattern in the world images. The fixture is usable only if reloading and replaying produces that pattern again. The known Presidium outer-edge person is a separate control. [Pose replay](../tools/replay.ps1) · [Snapshot capture](../tools/snapshot.ps1)
2. **Compare the two renderers.** A is two full engine Draws (`sharePass=0`). B is current One Draw (`sharePass=5`, `otherEyeWedge=2`). Use the same build and explicit effect settings in both, particularly character shadows. Fix resolution, AA, scaling, extra depth and recorder elision. Reload or reset identically, warm each run with the same approach to the doorway, and verify the effective path in the log, including that B stayed out of fallback. Capture A–B–B–A at the held poses with repeated snapshots. Match pose, FOV, eye rectangle and render scale from the metadata. Keep diagnostic capture separate from timing.
3. **Score the reveal.** Before seeing B, mark a crop and several sample points along the exposed silhouette in A's right-eye world image. Compare the same eye across runs. Record the visible edge position and exposed width in pixels at each held pose, alongside reference-to-reference variation. A repeatable B discrepancy exceeding that variation at the middle pose, with both endpoint controls intact, merits a draw trace. If A varies too much, choose a steadier feature. If B matches A, record the negative result for this fixture and stop. A screenshot showing that the two eyes differ is expected even with perfect rendering.
4. **Intervene on one cause.** Trace the first reference draw that contributes the exposed feature. Compare its presence, depth and scissor in B. The existing eye-diff command temporarily selects a shared-renderer diagnostic frame, so preserve the uninstrumented A images as ground truth. Targeted per-draw inspection or a query override would require development instrumentation. If a query rejected the missing mesh, compare B → B with only that group forced visible → B, starting with identical visibility history each time. Require the right-eye silhouette to return to the A range only with the override, the left eye to retain its occlusion, and the missing silhouette to recur when the override is removed. If the draw was present or the override fails, follow the depth/state or earlier candidate-collection branch above. [Eye-diff behavior](../tools/eye-diff.ps1)
5. **Price the generalized fix.** Once a rule finds the group without a hand-picked object ID, run current One Draw against the candidate on the doorway lean and a busy Presidium turn. Use identical recorded motion at 90 Hz, warm up, then alternate the order across at least three paired one-minute runs per scene with snapshots and draw tracing off. Record newly retained groups and draws, p95/p99 render-thread busy time, GPU span, and fraction of frame intervals over 11.11 ms. Track compositor misses separately where the runtime reports them. Compare paired differences with repeated baseline spread. A clear regression on the busy turn rejects that rule even if the doorway looks right. If variance hides a difference, report timing as inconclusive. Physical-headset confirmation covers both the reveal during motion and turn smoothness. [Perf probe](../tools/perf-probe.ps1) · [Presidium baseline](111-chora-cpu-and-head-turn-stutter.md)

## December 5 doorway and AFW results

**Keep ME1's existing visibility rule for this case. Advance pose-corrected eye history to ME2's held-out AFW mode.** A ceiling lamp behind a Citadel doorway gave us an independently verifiable right-eye reveal. ME1 One Draw rendered it correctly. AFW could recover it from a previous real right-eye render, and the camera pose stored with that render mattered during a turn. A separate test identified the first reveal that neither input contained. [Per-frame measurements](78-afw-doorway-samples.csv) · [Tested shader and camera-history patch](78-afw-pose-history.patch)

### Did One Draw lose geometry?

The fixture uses ME1 `BIOA_STA00`, pawn position approximately (−9524.1, −2650.3, −31360.7) UU, pawn yaw −36132 UU, replay yaw 180°, pitch 0°, 64 mm IPD and 100 UU/m. The null headset replay used asymmetric Quest-style frusta (left eye −54°/+40°, right eye −40°/+54°, both +44°/−55° vertically). The lamp is about 28 m away, behind an edge at approximately 5.3 m, within the area both eye frusta cover. The fixture holds the world paused and moves the head. Its distances put both surfaces beyond the AFW prototype's 1.25 m native foreground range.

The first control ran the installed player build `1e88c9edf4` in A–B–B–A order. A rendered each eye with its own UE3 Draw. B used One Draw with `sharePass=5`, `otherEyeWedge=2` and `replayElide=0`. Both ran with character shadows disabled. The diagnostic scored the same per-eye region, selected from the A scouts, in 1912 × 1952 world images. A pixel counted when all three colour channels exceeded 180/255.

| Lateral head offset | What two Draws saw, left / right bright pixels | What One Draw saw, left / right | Right-eye exposed width |
|---|---:|---:|---:|
| +15 cm | 0 / 0 | 0 / 0 | 0 px |
| +9 cm | 0 / 17 | 0 / 17 | 5 px |
| +3 cm | 16 / 22–23 | 16 / 22–23 | 7 px |

The render log covering the B captures counted 6,148 recorded second-eye replays and zero replay fallbacks. Four further 240-pair captures swept the head between 0 and 18 cm. Matching by direction and position within 0.5 mm gave right-eye p95 mask differences of 2–3 pixels across One Draw versus two Draws, and 3 pixels between the two independent reference runs. These observations give no missing draw to trace at this doorway. The known outer-frustum case and the character-shadow defect retain their existing tests.

### What AFW can recover

A private diagnostic ran the ME2 prototype's D3D11 AFW kernel on real ME1 frames. Each frame supplied one eye's current colour, world/foreground depth and both rendered camera transforms. The source alternated left/right. The other eye's current render was withheld for scoring. Only a previous **real** opposite eye could provide history. The diagnostic kept both rendered eyes and copied the results for analysis. It exercised the warp directly, independently of ME2's host eligibility rules.

Five runs captured 180 consecutive render pairs each. The first pair had empty history. A reveal required zero bright pixels in the source and at least four in the held-out eye. At the fixed +9 cm pose, 89/89 reveals survived with history and 0/89 survived without it. Across the four lateral sweeps, the totals were 75/77 and 0/77. Neither path produced a four-pixel lamp on any of the 82 moving reverse-eye controls where the reference was fully blocked and the source contained the lamp. These are repeated observations of one feature. [Sample-level counts and mask comparisons](78-afw-doorway-samples.csv)

To test the limit directly, we replayed archived 1792 × 1920 source colour, depth and camera matrices. At +9 cm the reference right eye contained 11 bright **source-grid** pixels. Seeding history with a real right eye from the same pose recovered all 11 at their exact positions. Seeding it from +15 cm, where the lamp was still behind the jamb, recovered zero with either history lookup. Marking the warp's output by provenance showed that all 11 locations used the farther-edge fill. In that constructed 6 cm jump, 33.4% of the full right-eye 16 × 16 tiles contained at least one edge-fill pixel. A hole flag found the missing feature, but an unconditional fallback on any flagged tile would trigger even in ordinary frames. The tile count includes the asymmetric outer field. It measures coverage, not the cost of rerendering those tiles.

### What changed during a turn

The current AFW kernel reads the previous destination eye at the current pixel coordinate. During rotation a stationary lamp moves on the image plane. The experimental patch stores the camera that produced each real eye. At a hole it maps the destination pixel back to that camera, reads the stored depth, and projects the sample forward again. It accepts a sample landing within 0.75 px on each axis, with at most two lookups, then applies the existing source-depth occlusion check. It adds no compute dispatch. The experiment enabled history only for consecutive pairs and supplied fresh destination matrices on every pair. [Patch against the measured kernel](78-afw-pose-history.patch)

Both lookups ran side by side on identical frames with the same available history. Each turn oscillated around the +9 cm reveal. The table uses the 89 eligible right-eye reveals per turn. Mask error counts pixel locations where the reconstructed bright silhouette disagrees with the reference. A plausible bright spot in the wrong position therefore incurs error.

| Head motion | Visible with current / corrected lookup | Mean mask error, current → corrected | Median centre error, current → corrected |
|---|---:|---:|---:|
| Held pose | 89 / 89 | 0.83 → 0.83 px | — |
| ±1.5°, 1.0 s cycle | 89 / 89 | 6.42 → 3.19 px | 0.60 → 0.24 px |
| ±1.5°, 0.33 s cycle | 87 / 89 | 14.36 → 3.21 px | 1.53 → 0.24 px |
| Same fast turn, independent repeat | 88 / 89 | 14.97 → 3.43 px | 1.60 → 0.25 px |
| ±2.5°, 0.4 s cycle | 75 / 89 | 18.57 → 3.52 px | 1.92 → 0.31 px |

![Horizontal position error of the reconstructed lamp during a turn. Same-pixel history trails the reference by up to four pixels and loses the lamp on 14 reveals. Pose-corrected history keeps it visible on all 89.](img/78-afw-doorway-turn.png)

Centre error includes frames where both methods produced at least four bright pixels. On the wider turn the corrected method improved mask overlap on 82 reveals, tied on six and worsened one. Changing the brightness threshold to 150 or 210 preserved the direction of the effect. The corrected lookup and the current lookup had identical lamp-mask scores on the separate slow and fast straight leans. In the whole 320 × 192 crop on the wider turn, mean RGB error fell only from 2.58 to 2.50 on the 0–255 scale. Most of that crop was already drawn correctly.

### Cost and transfer to Halcyon

An isolated D3D11 benchmark on the RTX 4090 timed the original kernel and the patched kernel against the same frozen inputs with valid history. Each trial used 40 warm-up calls per kernel, then four A–B–B–A rounds of 48 warps per block. D3D11 timestamps bracketed the complete warp. Two trials on the ME1 image gave median times of 0.156 → 0.160 ms and 0.146 → 0.148 ms. Two trials on a real 2160 × 2160 ME2 archive gave 0.201 → 0.203 ms in both. Across the paired blocks the additional GPU time was about 0.001–0.003 ms.

**Steady-state CPU.** A separate ME1 build ran one warp per frame with all image readbacks disabled. Both eyes continued to render. We replayed the wider turn on an i9-12900K and measured ten 25-second windows. Two warp-off controls bracketed four original/corrected pairs, with order reversed in two pairs. All ten used the same depth-enabled One Draw path. Across 34,804 eligible frames, the four paired differences in p95 render-thread work, corrected minus original, were −0.394, −0.022, −0.148 and +0.016 ms. The bracketing warp-off controls themselves moved from 2.749 to 2.483 ms. Intervals beyond 11.11 ms occurred on 15/13,921 original frames and 14/13,929 corrected frames. The null runtime produced approximately 7.2 ms median intervals. This test found no repeatable steady-state CPU penalty attributable to the lookup. Physical compositor misses and the CPU saving from skipping an engine render require a headset test of the substituting ME2 path. [In-game timing by run](78-afw-doorway-timing.csv)

**First use.** The first call in the live instrumented renderer took 90 ms for the original warp and 123 ms for the candidate, before the steady-state windows. In an isolated test, the corrected warp's first call took 112.19 ms median. Calling its existing `Ready` method in advance moved 110.80 ms into preparation and reduced the first subsequent call to 0.018 ms. Compiling the project and resolve shaders took approximately 11 and 100 ms respectively.

**A verified fix for that hitch.** A second Halcyon build embedded both compiled shaders. We alternated six fresh warp objects per method in the running game using the same corrected algorithm and eye dimensions. Median CPU time for the first call fell from **109.95 ms to 0.62 ms**. The six embedded trials ranged from 0.59 to 0.70 ms. In a separate archive replay, the source-compiled and embedded versions produced byte-identical full-resolution output in both eyes. This removes a measured first-activation cost and can be adopted independently of the moving-camera policy. The build patch generates the bytecode from the same HLSL and passes it to the LE2 renderer. Apply it after the pose-history patch as supplied. [Build-time shader compilation patch](78-afw-precompile.patch)

ME2's AFW prototype checks both cameras before it reuses history in held-out mode. The single-render and native-near paths also use saved camera references. A moving-head trial needs the *current* opposite camera and the pose of the last real eye image. Simply increasing the existing camera tolerance can grant a warp with stale transforms. Keep sequence, eye identity, projection, render-size and camera-cut checks. Deliberately feeding the corrected lookup ME2 archive images seven seconds apart with a camera-position change raised whole-image mean RGB error from 15.46 to 18.89 versus same-pixel history. That deliberately invalid sequence establishes a reason to retain the reset.

Use mode 2 with both native eyes available to test a doorway reveal, moving characters and a near weapon. Score native foreground, newly exposed background and the outer field separately. Promote the lookup to a path that skips an engine render only after its eligible moving frames reproduce that quality and a timed matched run shows a benefit to p95 render-thread work or missed refreshes. Where neither eye image contains the newly revealed surface, native geometry remains the reference solution.

### ME2 integration and the first gameplay comparison

The experiments used the ME2 AFW development checkout based at `97078497`. The source integration is `40b7a795`. The Release build embeds bytecode generated from the AFW kernel. Mode 2 reprojects the previous real eye through the current pair's cameras and uses consecutive capture IDs, a 100 ms maximum gap, matching image size and projection, and pose discontinuity checks to discard history. The render-skipping modes use their existing stationary-camera policy. The D3D11 WARP regression exercised the embedded shaders, including native foreground composition, a translated-camera reveal and history reset. [ME2 renderer behavior](../docs/systems/stereo-and-image.md#me2-alternate-frame-warping-experiment)

The first protected ME2 run used the Freedom's Progress save, a moving pistol, a ±2.5° yaw scan and 4.5 cm lateral motion around the centre of the lean. It retained two engine renders at 1208 × 672 and saved 12 pairs of native and reconstructed images. The renderer admitted history on 5,832 of 5,880 reconstructed pairs across the logged windows, with 5,204 beyond its stationary-camera tolerance. These are eligibility counts. The shader can still reject individual history samples. At matched pixels, the median mean RGB difference was 8.46/255 over the whole image and 7.03/255 in the central 80% of width and height. The median fraction above 24/255 in any channel was 12.31% over the whole image and 8.33% in the central region. The images show outer-field seams, displaced gun glow and changes around the hands. This was a comparison against the native reference. An original-kernel run on the exact same frames would be necessary to attribute those whole-image differences to the new lookup.

The final build replayed that motion with an abrupt 28° jump added at each second boundary. Across 18 steady gameplay windows, 4,934 pairs reconstructed, 4,891 qualified to reuse history and none missed a capture. Each two-second window dropped history on two or three frames. That count is consistent with the scripted discontinuities, including one-frame sampling differences at window boundaries. It also shows history resumes on subsequent ordinary movement.

The final build also completed a mode-4 smoke run at 1336 × 672, including a 64-pixel guard on each side. It reported 5,752 hybrid frames across the logged windows and preserved the native near-eye attachment in all 12 snapshots. This exercises the embedded shaders in the hybrid path. It leaves the moving-head quality and timing of the render-skipping modes open. The protected runner restored the player files and settings by hash and returned SteamVR to its original stopped state.

The capture recipe and paired visual evidence are in `scratch/doorway-afw-20261205/`. Use the recorded motion with the AFW checkout's `afw-sweep.ps1 -Mode 2 -Recording` option. The native reference is saved beside the reconstructed source at each snapshot.

### Reproduction and local evidence

- The ME2 source was the AFW development checkout at base `97078497` with working-tree changes. The exact baseline `src/core/d3d11/AlternateEyeWarp.hpp` had SHA-256 `0229E1132FFCFB825400E7D86CF5736E2CC1E920686430A18A588E73FA9A58C6`. The linked patch applies to that header. In a diagnostic caller, the final `Run` argument enables pose-corrected history. The default retains the original lookup.
- Local evidence is in `%LOCALAPPDATA%/MEVR/doorway-20261205/`. It includes the pose recordings, 12 A/B snapshots with metadata, three archived depth/colour pairs, source and build receipts, and raw paired captures. The project-local `scratch/doorway-afw-20261205/` holds a side-by-side image and a ZIP of the measurement scripts and receipts. The image shows the held pose and a fast-turn frame selected by median improvement. `abba.csv`, `native-motion-scores.csv`, `gap-results.csv`, `coverage-results.csv`, `gpu-*.csv` and `first-use-live.csv` support the individual controls.
- Skip the initial licence comment when reading the CSVs programmatically. In the sample CSV, `afw*` captures compare same-pixel history with history disabled. `pose*` captures compare pose-corrected and same-pixel history. Each 320 × 192 crop is centred horizontally at 50.5% of the left source width or 26.2% of the right, and vertically at 34.2%. The first comparison scored crop columns [137,183), rows [62,90). The turning comparison widened the columns to [90,226) to retain the moving lamp. Exclude sample zero when scoring valid history. [Per-frame CSV](78-afw-doorway-samples.csv)

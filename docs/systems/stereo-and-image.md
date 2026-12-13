<!-- SPDX-License-Identifier: MIT -->
# Stereo and the eye images

How each eye is rendered and what is done to its image before it is submitted. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Life-size stereo

- LE1 life-size stereo ([research/30](../../research/30-metric-stereo.md), `MELEVR.ini sfr2Metric`, on in our deploy):
  each Stereo 2 pass renders from its eye's real place (`xrLocateViews`, at the view's units per metre: Halcyon's
  50 x lean gain, life-size at 100), no convergence shift, swap ignored (pass 0 = left). In gameplay with the HUD
  panel taking the UI (mode 2) the GPU matrix gets each eye's own off-centre frustum and the submit declares it;
  the CPU matrices (culling, Umbra, HUD markers) keep Halcyon's symmetric window. Where UI is in the eye images
  (VR cine, panel off) it stays on the symmetric window (mode 1). Upstream's swap-on convergence was divergent
  (1.27 deg per eye: far things beyond infinity, a pistol at 0.5 m read at 0.68 m). Mode 2 misplaces what the CPU
  projects through the symmetric window (the sun's sprite and glare: in one eye only near the edges, research/37
  2026-10-25 18:22), the same with two Draws as with one. Plan and logs
  `plugin/MetricStereo` (`[MEVR-STEREO]`), math `core/vr/MetricStereo` (unit-tested), render seams `render_hook`
  `SetSfrMetric` / records by head-look arm; snapshot `"stereo"`; `sfr2MetricDepth` ("Extra depth"),
  `sfr2MetricEyeFrustum = 0` for mode 1 only; `tools/stereo-check.py` measures far-scenery disparity.

## Colour per headset, the HDR tonemap

- LE1 colour per headset ([research/27](../../research/27-colour.md)): brightness and RGB gains, contrast,
  saturation, mid-tones (gamma) and black level, all on sRGB-ENCODED values, plus a ±0.5-step triangular
  dither (`core/vr/Colour`, unit-tested; `tools/colour-preview` checks the shader against the CPU reference:
  ctest `mevr-colour-shader`). It goes on the world eye images (the end of Halcyon's eye blit shader:
  `[MEVR] colour` seams, `MevrBridge::EyeColour*`, variants compiled from its source with our prelude) and
  the game's UI (HUD and wheel panels), not on our own quads or Halcyon's menu. Neutral is today's path
  exactly (Halcyon's own bytecode, its raw copy); when on, a same-size eye takes the blit instead of the
  raw copy. The headset (`xrGetInstanceProperties` runtime, `xrGetSystemProperties` system; the user's PS
  VR2 is `SteamVR/OpenXR : playstation_vr2`) picks the profile Auto means: "quest" for streamed Quests,
  "neutral" otherwise. `[Colour]` / `[Colour.<headset>]` in `ASI\LE1MEVR.ini` (`plugin/Colour`): `profile =
  auto|neutral|quest|vivid|custom`, the custom values per headset, `compare`, `dither`; our menu's Display
  page (and the VR hands tab's Colour section) edits them live; holding A there is `colour::HoldCompare()`. Log
  `[MEVR-COLOUR]` / `colour:` (the GPU cost every 10 s); snapshots show the corrected picture (`"colour"`).
  **HDR tonemap** (research/27 section 7b, 2026-10-23): with the game in its HDR range
  (`tools/vr-game-settings.ps1 -Hdr`: `[HDR] DesiredRange = DynamicRange_HDR10_Float`, a float scRGB backbuffer;
  `-Sdr` back), Halcyon's blit maps the scene's paper white to 1.0 and `[Colour] tonemap = aces | hable |
  reinhard` (`exposure` stops, `white`) takes the place of its per-pixel clip (`MEVR_TONE` in `ToEye`, the
  `[MEVR]` seam; `clip` = Halcyon's own). An 8-bit source never gets a curve. No headset we have takes HDR
  output (the PS VR2's PC adapter has none): the gain is the gradation above paper white, not brightness. The game
  makes the float backbuffer only where the display answers HDR-capable (`IDXGIOutput6::GetDesc1`'s colour space;
  windowed, an HDR range falls back to SDR otherwise), which is Windows HDR on for the monitor the game window sits
  on; **`[Colour] hdrDisplay = 1`** (research/27 section 7c, 2026-10-25) answers HDR10 for an SDR display instead (a
  `[MEVR]` seam on the output vtable Halcyon's `d3d_capture` already patches, slot 27, `MevrBridge::HdrDisplayDesc`;
  log `hdr display:`), so the float backbuffer comes with Windows HDR off: the same frame as with the Windows switch,
  nothing measurable on the GPU, one Draw healthy on it, the flat window on the monitor a normal picture. ACES gives a
  warmer, deeper, unclipped frame against the game's SDR tonemap. `hdrDisplay = 0` passes the display's own answer
  through; **`-1`, the default since 2026-11-14 (as ME2's), answers SDR for an HDR display**, so with Windows HDR on the
  game keeps its 8-bit frame whatever `DesiredRange` says (the owner: players with HDR monitors had trouble launching ME1;
  an old file's `0` moves to -1 once, `hdrDisplayMoved`; gotchas/windows-hdr-desktop). **The curve is applied hue-preserving** (research/27 section 7d, 2026-10-26): on the pixel's
  largest channel with the pixel scaled by the ratio (`[Colour] toneHue`, 1; 0 per channel as before), a path to white
  for pixels far above the curve (`toneDesat`, 0.15: the sun white, not pink), and the scene's chroma scaled before
  the curve (`toneSat`, 0.7: the game's own SDR pass's saturation at Eden Prime, measured; 1 the scene's), because the
  per-channel ACES fit turned the frame's oranges red at saturation 0.77 and the float frame is more saturated than
  the game's SDR pass leaves it. **Verdict at the same pose (research/27 section 7d): the game's own SDR pass keeps
  more gradation at both ends** (the sky at the sun 50,000 distinct colours against 19,000, the darkest patch 5,900
  against 400 with 9% black) and carries the artists' grade; the float path is not an improvement over it until it
  carries the game's own toe and grade. `hdrDisplay = -1` (or 0 with Windows HDR off) is the game's SDR pass.

**The game's vignette is off in VR** (the owner, 2026-12-08; `game/GameVignette`, every game). The uber post-process
darkens each eye by its position on the image, centred on the image rather than where the eye looks. In ME2 on the PS VR2
each eye's floor fell from about 100 in the middle to about 52 at its outer edge (8-bit snapshot means), and the same
place in the world was darkened differently in each eye. On every tick in VR the mod clears `SFXUberPostProcessEffect`'s
`EnableVignette` directly through reflection on `Engine.DefaultPostProcess`, `LocalPlayer.PlayerPostProcess` and
`LocalPlayer.PlayerPostProcessChains` (ME1's `TouchPlayerPostProcessChain` forces `EnableVignette` back on whenever it
rebuilds `PlayerPostProcess` after level load or transitions, caught on `BIOA_UNC20`, 2026-12-11), logging
`vignette: cleared EnableVignette on ...`; it also sends `set SFXUberPostProcessEffect EnableVignette False` once per new
world once it is drawn (ME1, ME2 and ME3 share the class and switch) for the class default and unattached chains, logging
`vignette: the game's vignette off in this world`. On the sequels "drawn" is `game/WorldDrawn`'s clock; where it stays silent (ME3's Citadel hub, whose
player mesh never moves its LastRenderTime) the line goes after 10 s in the world all the same, and again at 20 and 30 s
(a property write, never a `scale set`). Measured on the PS VR2 at one pose each, the outer edge's brightness against the
middle's with the module's switch and with the vignette put back on: ME1 1.31 and 0.80 (left, right) against 0.98 and
0.58; ME2 0.92 against 0.52-0.54; ME3 1.08 and 0.87 against 0.59 and 0.49. The middle was unchanged. Our own comfort
vignette while turning is separate (docs/systems/input-and-movement.md).

## Eye upscale (FSR)

- LE1 eye upscale ([research/32](../../research/32-ue3-vr-performance.md), `[Upscale]` in `ASI\LE1MEVR.ini`, `method = fsr` by default
  since 2026-11-05 with the render target at 0.85 of the eye; before that off by
  default): with `method = fsr` and the stereo target below the headset's eye size (`tools/vr-game-settings.ps1
  -Scale 0.75`, or the main menu's Display > Render resolution below 100% and Upscale > FSR), Halcyon's eye blit scales each 8-bit eye up with FSR 1 (EASU into an intermediate, RCAS into the
  eye, the colour correction at the end; `sharpness` 0..1, 0.5 by default since 2026-11-23, `denoise` RCAS's own option, both rows
  in Advanced > Performance: research/87) instead of its bilinear fill: seam `[MEVR] upscale` in
  `BlitTextureToEyeWithFill`, `MevrBridge::EyeUpscale` in `plugin/Upscale`, the math and shader text in
  `core/vr/Upscale` (unit-tested), AMD's MIT headers in `external/fsr1` embedded at build time. Offline look and
  check: `mevr-upscale-preview` (PNGs; `--check` is ctest `mevr-upscale-shader`; `--bench` times an eye). Log
  `upscale:`; the probe JSON's `"upscale"`. **One eye-image pipeline on all three games** (2026-11-16, lane EY,
  [research/27](../../research/27-colour.md) section 9): the sequels' `plugin/EyeCopy` runs the same colour, dither, tonemap and
  FSR code with the same `[Colour]`/`[Upscale]` keys and defaults, and the common seam `MevrSeams::EyeImageSize` makes
  their eye images the headset's size when FSR is on (else the backbuffer's, a raw copy); one `hdrDisplay` policy
  (`hdr_display::Answer`). LE1 still reaches the shared code through its own blit seams (section 9.3 says how to move it).

## DLSS Super Resolution's levers

- With the DLSS plugin installed (`ASI\ngx\MEVR-DLSS.dll`, since 0.5.5 in every build: `plugin/DlssLoader`,
  docs/systems/installer-and-release.md; `tools/play-latest.ps1 -Dlss` locally) the host reconstructs each eye with DLSS
  (`core/d3d11/StereoDlss` in the plugin, `plugin/DepthLayer`;
  [research/116](../../research/116-dlss-super-resolution-and-foveation.md)): `[Stereo] dlssSr` 1 full eye, 2 fixed foveated;
  `dlssSrQuality` 0 Quality, 1 Performance, 2 Ultra Performance, 3 DLAA, 4 Balanced, 5 Ultra Quality (77% per axis, on
  Quality's NGX feature or DLAA's where Quality's range stops short; research/78 "Ultra Quality"); the menu offers 5, 0, 1, 2. **DLAA
  left the menu** (the owner, 2026-12-09: at the owner's 5232 x 2944 it missed 90 Hz and kept 60% of native's detail, research/78
  "Exhausting DLSS"); 3 and 4 are file-only, and the menu shows a saved 3 as Quality and writes the tier when DLSS is turned on.
  `dlssBaseWidth/Height` the output. The render size of a tier is Halcyon's `RenderW/RenderH`, which the menu writes.
- Levers, file-only, read again every second (research/78 "Exhausting DLSS", measured 2026-12-09; the defaults the owner's,
  2026-12-09): `dlssSrSharpness` 0..1, default 0.5 (RCAS after DLSS, `[Upscale] sharpness`'s scale; 0 off), `dlssSrPreset`
  (the NGX render preset, 0 the driver's, the default), `dlssMipBias` (default `auto` = log2(render / output) - 1, held at 0
  under fixed foveated DLSS, whose periphery DLSS does not reconstruct; 0 off, or -4..0) on the game's samplers through
  `plugin/MipBias`'s inline hook on d3d11's `PSSetSamplers`. Logs `stereo DLSS: preset ..., RCAS ..., texture mip bias ...`, `mip bias:`,
  `stereo SR timing:` with `dlssSrTiming = 1`. The jitter walks 8 x (output / render)^2 Halton phases.
- **Occlusion under DLSS** (ME2, 2026-12-09, research/78 "Umbra under DLSS"): while DLSS SR runs, an absent `[Performance]
  umbraShareResults` means 0 and an absent `flushFirstEye` 1 (`kLayout.ownUmbraAnswersUnderDlss` in `plugin/RenderLeversTable.hpp`):
  the second eye waits for its own Umbra answers instead of borrowing the first eye's, whose borrowed "hidden" turns "visible"
  and doubled the draws in head turns. The levers' log says `auto: DLSS Super Resolution runs`; a key in the file still wins.
  **ME3** waits for its own answers always, DLSS or not (`umbraShareResultsDefault = 0`, `flushFirstEyeDefault = 1`; the
  owner, 2026-12-09): 0.6-0.9 ms off the render thread's median at the Citadel and in a fight; under DLSS not measured.

## Per-eye depth for runtime reprojection

- **Per-eye depth for runtime reprojection** (lane DEP1, 2026-11-21, [research/78](../../research/78-depth-layer.md); a spike, off
  by default: `[Stereo] submitDepth = 1`, file-only): with sharePass 5 each eye's scene depth is copied out of its render
  (`DrawReplay`'s depth-clear tap, `RenderLevers`' eye-render tap), resampled onto the colour's grid into one depth swapchain
  and chained as `XrCompositionLayerDepthInfoKHR` on the world layer's views, the range read off the engine's projection each
  frame (`core/vr/DepthLayer`, `plugin/DepthLayer`, `[MEVR]` seams in xr_session.cpp); only plain on-foot Stereo 2 frames.
  Logs `depth layer:`; snapshots `"depthLayer"`, `<stamp>-left-depth.png` and the alignment in `snapshots\depth\`. Both eyes
  aligned (0, 0) on the fake headset (research/78 runs 5-6). **ME2 too** (lane DEP4, 2026-11-21, [research/80](../../research/80-depth-layer-sequels.md)
  section 11; built, not run): `plugin/DepthLayer` is the shared module, each game's capture behind `plugin/DepthCapture.hpp`
  (`DepthCaptureLe1`, `DepthCaptureSequel`: RenderLevers' depth taps on every eye render, the clear seam and the left-eye
  snapshot's pair latch), the seams `MevrSeams::DepthLayer*`; `[Stereo.LE2] submitDepth = 1`, a run `prep.ps1 -SubmitDepth`.
  **ME3 on the same capture** (lane DEP5, research/80 section 13; built, not run): le3's tree calls the four seams (`[MEVR]
  research/80`), `[Stereo.LE3] submitDepth = 1`, a run `prep.ps1 -Game LE3 -RendererPreview -SubmitDepth`.

## ME2 alternate frame warping experiment

The first physical-headset run (mode 4, 2026-12-05) failed with repeated losses of stereo depth during still-head gameplay,
so AFW was held to developer builds (`-DMEVR_EXPERIMENTAL_AFW=ON`). Mode 5 (the moving hybrid, below) since warps every
frame, still and turning, on the PS VR2 by script, and on 2026-12-08 the owner asked for it in the one-click installer: every
ME2 build has it now, off by default (`[Stereo.LE2] alternateFrameWarp = 0`), and **Display → Experimental Hybrid Stereo**
selects mode 5 after restart. MEVR Setup, the release package and `tools/play-latest.ps1` carry it like everything else. Hybrid takes DLSS Super Resolution's Full eye (2026-12-08): each frame DLSS reconstructs the one
whole eye the game rendered, with that eye's own history, and the warp runs at DLSS's output size
([research/78 "AFW with DLSS"](../../research/78-metric-stereo-multiview.md#afw-with-dlss--2026-12-08)). Fixed foveated
DLSS and Hybrid stay apart. Without DLSS, Hybrid uses the current render resolution. Under Hybrid both eyes render the
union of the two eyes' horizontal views (`[Stereo] alternateFrameWarpUnion = 1`, the default; 0 gives each eye its own
frustum), and each is cropped to its own view at submission: the warped eye's outer band (a quarter of a Quest 3 eye) comes
from this frame's render instead of that eye's last frame, which ghosted and let the periphery snap in on fast turns
([research/78 "The hybrid's outer band"](../../research/78-metric-stereo-multiview.md#the-hybrids-outer-band)).
[Physical-headset report](../../research/78-metric-stereo-multiview.md#first-physical-headset-report--2026-12-05)

**Menus and effects under Hybrid (2026-12-10).** The game's own menus stand the Hybrid down (both eyes render in full). Our
menu does not, since b42ed507: it is a quad over a world still drawn in stereo. The depth layer's capture-only path ignores our
menu's `menuOpen` while `alternateFrameWarp` is on. Before that fix, opening our menu cost the owner's PS VR2 its frame
([research/78 "The hybrid under our menu"](../../research/78-metric-stereo-multiview.md#the-hybrid-under-our-menu--2026-12-10)).
Each eye's power VFX read the depth of that eye's own render, through `alternate_eye::eyeDepthPasses`, set from each frame's
full eye. The warped eye's depth is the near render's only, so its room light on the floor is weaker
([research/78 "The effects' depth under the hybrid"](../../research/78-metric-stereo-multiview.md#the-effects-depth-under-the-hybrid--2026-12-10)).

**ME3 (2026-12-10):** the same Hybrid, off by default (`[Stereo.LE3] alternateFrameWarp = 0`, the same menu row). The
controller is one host module for both sequels, `plugin/AlternateEyeController` (moved out of ME2's renderer); ME3's renderer
has ME2's seams: the draw request in its `DrawDetour` (on foot only: game mode 0, no first-person conversation, no 3D screen),
the plan swap and the near render's projection in `CalcViewDetour`, the union window and the submit in `me2_xr.cpp`. A run:
`tools/le2-halcyon-run/prep.ps1 -Game LE3 -RendererPreview -PreviewAlternateFrameWarp 5` (research/78-afw-trilogy-feasibility
section 10).

`[Stereo] alternateFrameWarp = 1` enables the D3D11 prototype. It uses successive rendered stereo pairs to establish a stationary
camera, alternates the engine-rendered eye, and reconstructs the other from the current scene colour and composed depth. The
other eye's last real image can fill background hidden from the current eye. The prototype excludes nearby history to avoid
carrying an old hand or weapon through that path. A camera change, missing capture, or unsupported mode cancels the next
single-eye draw request. The experiment requires unjittered metric stereo. The default setting is `0`.

`alternateFrameWarp = 2` reconstructs an eye while retaining both engine renders for diagnosis. It uses the current
opposite-eye camera and the camera that produced its previous real image to reproject background history during
head motion. A missed pair, a pause in capture, a projection or render-size change, or a large pose jump discards that
history. Modes 1, 3 and 4 still use the existing camera eligibility checks for skipping or clipping an engine render.
The LE2 build compiles the two AFW compute shaders and embeds their bytecode.

The protected `tools/le2-halcyon-run/afw-sweep.ps1` runner uses the same saved scene and controller recording in AFW or
rendered stereo (`-Mode 0`). Supply `-Recording` to replay a different pose trace. It saves GPU and render-thread
timings. Eye snapshots record the real eye and engine render count in `afw`. In mode 2, compare
`afw-native-reference.png` with the source image for the opposite eye from `afw.actualEye` in the same snapshot.
`historyPairs` and `movingHistoryPairs` count eligible history on continuous pairs and the subset beyond the
stationary-camera tolerance. Physical-headset review covers what the null runtime cannot show, including comfort
during relocalization and how the runtime presents the synthesized eye.

The 2026-12-05 Freedom's Progress pistol sweep used the same build, save, FSR setting, 1208×672 eye source, and 1912×1064
eye output. Median render-thread work was 12.01 ms in rendered stereo and 6.48 ms with AFW. The p90 was 16.11 ms and
7.43 ms, respectively. The warp ran on 1,315 of 1,362 eligible frames in the timed windows. The captured reconstructed eye
showed seams where the two views had no overlap, duplicate forearm fragments, and shifted weapon glow. The image comparison
used a stationary head pose with moving controllers. Physical-headset comfort is unverified.

`alternateFrameWarp = 3` retains a native render for the opposite eye through a 125-unit far plane, about 1.25 m at the
tested metric scale. The warp omits that near range from the reconstructed background. It selects native colour wherever
the opposite eye's near depth records geometry, including the tracked gun and hands. The experiment also preserves nearby
scene geometry. Post-processing and transparent weapon glow extend beyond that depth mask. Snapshots save the raw second
pass as `afw-native-foreground`. The sweep runner accepts `-RenderSize 2500x2500` to set both game resolution and the renderer's
target for the protected session.

`alternateFrameWarp = 4` uses the same native near render with an extra distance cull on Umbra's visible-instance callback.
It rejects instances whose bounding sphere lies beyond an enclosing sphere for the clipped eye frustum. The hook requires
an exact executable match and filters only the second, clipped render.

The same Freedom's Progress sweep at 2500×2500 per eye produced these 12-second null-headset measurements. The ranges
show two separate launches of each control.

| Mode | Median render-thread work | Median GPU frame span |
| --- | ---: | ---: |
| Rendered stereo | 6.98–7.51 ms | 4.44–4.85 ms |
| AFW only | 2.72–2.80 ms | 1.60–1.69 ms |
| AFW with native near render | 6.71 ms | 4.71 ms |
| AFW with native near render and distance cull | 5.31 ms | 2.77 ms |

The distance cull rejected about 500 instances per frame during the sweep. The hybrid retained 40–46% of the AFW-only
render-thread saving and 59–66% of the GPU-span saving across the two control pairs. The native near pass restored the
main hand and gun silhouettes in the sweep. Some captures still showed a forearm fragment at a warp seam and duplicated
blue weapon effects.
The test held the head still while moving the controllers. Head movement and physical-headset comfort remain unverified.

**Mode 4 warps only while the head is still.** It accepts a frame only when the current cameras match the last rendered pair's within 0.25 mm. On the PS VR2 it first warped none of 5,204 eligible frames; the floor lock's eye heights (below) were the cause.

`alternateFrameWarp = 5`, the moving hybrid (2026-12-08), warps between this frame's cameras instead. Each frame it renders one full eye and the other eye's near range through 125 UU. It warps the full eye into the near pass's camera, with the full eye's depth terms restored (`afw::WithDepthTerms`), and composites three sources:

- **The native near layer**, through 90% of its range.
- **The warped full eye**, from 80% of that range outward.
- **History** for what the full eye cannot see: the destination eye's own last real frame, pose-corrected. A third of each PS VR2 eye lies outside the other eye's view, so history fills it.

The game thread alternates the eyes itself (`kAlternate`), so every warp has one-frame-old history. heldVisibility stands down while `alternateFrameWarp` is set, because its sets are per render index. The game's screen-space vignette is off in VR on every game (below); warped, it would land in the wrong place and leave a step at the history band's edge.

**Both eyes at their own heights** (2026-12-08, ME2 and ME3). The floor lock now anchors the eyes' common centre, as ME1's caller always did. Before, it anchored whichever eye rendered first: `MevrMetricView::ApplyEyeOffset` reports the height it moved the camera, and the caller takes it back out of the seam's camera height. With a rolled head the eyes sit at different heights, so AFW, which alternates the first eye, raised and lowered the whole view by the difference every other frame; in rendered stereo the view sat half that difference off. That was what kept mode 4 from ever warping on a tracked headset. Since the fix mode 4 warps about 180 of 180 frames with the head still and stands down while it turns, as designed.

On the PS VR2 at 90 Hz in Freedom's Progress, mode 5 warped every frame, still and turning. Against rendered stereo:

- The render thread's work fell from about 9.1 to 6.3 ms median with the head still.
- Its turning p90 fell from 11.1 to 7.5 ms.
- Frame intervals over 12 ms fell from 8–9% to 0.1% or less while turning.

**Effects that write no depth** (2026-12-09, the owner's ammo glow lying flat). Translucency (a glow, the flames an ammo
power hangs on the gun, a power's hologram) writes no depth, so the full eye's effects warped with the background's depth
and lay flat on it beside their place. `[Stereo] alternateFrameWarpEffects = 1` (the default, per game, read at launch):
the render levers clear the near render's scene colour to black before its base pass (`plugin/RenderLevers.cpp`
`PrepassHook`), so where it drew no geometry its colour is its effects; the warp lays those over the warped eye (a screen
blend), and the full eye's pixels in the 8-pixel tiles where that eye's last near render found effects (two tiles round
them) are not warped: history or an edge stands in. It costs about 0.1 ms of GPU a frame net (the warp's passes 0.17 ms, the
near render's base pass 0.07 ms cheaper on the cleared target). `0` warps them as before. The log says `render levers: the hybrid's near
render starts black` and the scene colour it learned; Halcyon's `[AFW] mode=` line counts `blackNearRenders=`.
[research/78 "Effects that write no depth"](../../research/78-metric-stereo-multiview.md#effects-that-write-no-depth--2026-12-09)

`[Stereo] alternateFrameWarpDebug = 1` tints each warped pixel by where it came from: red for history, blue for the native near layer, yellow for an extended edge, magenta where nothing was found, orange for history taken because the full eye had an effect there, green where the near render's effects were laid over. ME2's right eye shows a black wedge while turning; it predates AFW and also appears in mode 0. [Measurements, the debug view and what is open](../../research/78-metric-stereo-multiview.md#a-moving-head--2026-12-08) · [ME1 and ME3](../../research/78-afw-trilogy-feasibility.md)

`tools/le2-halcyon-run/afw-headset.ps1` runs the physical-headset test with a monolithic LE2 build from `build-afw-live`
or `-BuildDir` (build-mono serves since AFW is in every build). With the headset on and ME2 closed, it loads the Freedom's Progress save and verifies 2500×2500 for both
rendering and submission. The protected session temporarily turns off DLSS and FSR and restores the installed files and saves
on exit. Use the controllers and head directly during the timed window. The report counts hybrid, full-stereo and recovery
submits in two head-motion bands. It saves the per-second counts, summary and renderer log in the specified `-Output` folder.

The ME2 hybrid can also render a horizontal guard band. Run the same pistol sweep at `-RenderSize 2500x2500` with
`-Mode 4 -GuardPixels 128`. The runner sets `[Stereo] alternateFrameWarpGuard = 128` and uses a 2756×2500 render target. Both eye
frusta extend by 128 pixels on each side. The warp uses the full width, and OpenXR gets the original 2500×2500 aperture
with matching FOV. The option is off by default.

In a fresh pair of 12-second null-headset sweeps, render-thread median was 3.86 ms without the band and 4.00 ms with it.
Median GPU span was 6.62 ms and 6.96 ms. SteamVR paced both sessions at roughly 32 app frames per second. Across five
pose-matched captures, median RGB error against rendered stereo fell 40% in the outer 625 pixels on either side of the
reconstructed eye, measured between rows 500 and 1550. Three captures improved on that metric and two worsened. The band
often narrowed the visible side seams. Duplicated blue glow, occasional forearm fragments, and some background seams remained.

## The game's lens effects (depth of field, bloom)

Off in VR on all three games (the owner, 2026-12-10, after ME2's skycab chase looked blurry: "for VR it's not helpful";
extended 2026-12-12 after ME1's vendor shop opened from a conversation still blurred the room with conversation DOF and
film grain). `game/LensEffects` (`TryStartup()` / `Shutdown()` wired in `Mod.cpp`, ticked once a second on the game
thread) suppresses lens effects across three layers without disabling tonemapping:

- **World & volume settings:** zeroes `DOF_MaxNearBlurAmount`, `DOF_MaxFarBlurAmount` and `Bloom_Scale` in
  `WorldInfo.DefaultPostProcessSettings`, every PostProcessVolume's `Settings` (`HighestPriorityPostProcessVolume` down
  `NextLowerPriorityVolume`), and `LocalPlayer.CurrentPPInfo.LastSettings` / `PostProcessSettingsOverride`, keeping the
  game's original values per world and restoring them when VR is off or the setting says so.
- **Camera-mode post-processing (`ModifyPostProcessSettings` post-handlers):** hooks `SFXCameraMode`,
  `BioCameraBehaviorConversation` (and `InternalModifyPostProcessSettings`), `BioCameraZoom` on all three games, plus
  game-specific aim/interpolate modes (LE1 `SFXCameraMode_Interpolate` / `SFXCameraMode_TightAim`, LE2
  `SFXCameraMode_SniperZoom`, LE3 `SFXCameraMode_TightAim` / `SFXCameraMode_SniperAim`). Strips `DOF_MaxNearBlurAmount`,
  `DOF_MaxFarBlurAmount`, `Bloom_Scale`, `bEnableFilmGrain` and `bEnableVignette` on transient `PPSettings` out-params
  before the engine blends them — including when a vendor shop opens directly out of a conversation and leaves
  `BioCameraBehaviorConversation` as `CurrentCameraMode` after `ConversationWorld` restores `DepthOfField=True`.
- **Active-chain film grain (`[Display] filmGrain = 0`):** clears `SFXUberPostProcessEffect.EnableFilmgrain` and
  `UberPostProcessEffect.EnableNewFilmGrain` on `DefaultPostProcess`, `PlayerPostProcess` and `PlayerPostProcessChains`,
  catching ME1's `TouchPlayerPostProcessChain` rebuilds on conversation/shop transitions and restoring each effect's
  original value on `mevr lens game` or VR off.
- **Never through the engine's `DepthOfField` key** (`scale set`, `[SystemSettings]`): on ME2 and ME3 that picks the
  uber post-process permutation without tonemapping and the picture comes out flat
  ([gotchas/depth-of-field-off-drops-tonemapping](../knowledge/gotchas/depth-of-field-off-drops-tonemapping.md)). The
  amounts keep the permutation, so the grade stays.
- Settings: `[Display] depthOfField = 1` / `bloom = 1` / `filmGrain = 1` keep the game's (all default 0: off). Console
  (development builds): `mevr lens off` / `game` (an override, at once: the test loop's A/B), `settings` (back to the
  settings), `status`. Log `lens:` once per world (how many settings, camera hooks, the world's own amounts), once per
  first stripped camera mode and separately for `BioCameraBehaviorConversation`. ReflectCheck's `CheckLensEffects`.
- Measured same-pose, game against off (fake headset):
  - 2026-12-10: ME2's skycab chase far field sharper by a Laplacian x4.4 / x5.5 (left / right), contrast +1.6%, mean -5%
    (bloom's glow), not washed out; ME1's Mako at UNC20 x1.2, median -2%, the cockpit's light panels white without bloom's
    warm glow; ME3's Citadel unchanged (its settings had the amounts but nothing visible drew from them).
  - 2026-12-12: ME1's Emporium shop opened directly from `sta20_emporium_shopkeep_dlg` with `BioCameraBehaviorConversation`
    still active behind the shop (`was near blur 0.9, far blur 0.8`): world Laplacian sharper by x2.29 / x2.25
    (left / right: 533.0 / 522.7 against 232.8 / 232.0), contrast +3.0% (std 44.1 / 44.2 against 42.8 / 43.0), mean -1.9%
    (93.9 against 95.8), `EnableFilmgrain: false` and `EnableNewFilmGrain: false` on the rebuilt
    `SFXUberPostProcessEffect`, colour grade intact.

## One eye against the other (the eye-pair check)

- **A picture problem in one eye only, judged by script** (2026-12-03, [research/112](../../research/112-eye-pair-check.md), after
  the owner's ME2 wheel report and [research/108](../../research/108-me2-left-eye-flicker.md)): `tools/eye-burst.ps1 [-Count 8]
  [-Interval 0.25] [-Tag x] [-Holder <you>]` takes a burst of eye snapshots on any of the three games and runs
  `tools/eye-pair-check.py` on it: one eye changing while the other holds (`one-eye-unstable`), a frame with the other eye's
  picture or view (`eye-swap`), content in one eye only (`one-eye-only`), a dark eye, and from the snapshots' JSON a submitted
  eye pose or one-eye quad (the cinema screen's pair) that moves while its partner holds (`eye-pose-unstable`,
  `quad-pose-unstable`). Frames where the head moved are dropped. `eyes.json` (top-level `verdict`, `clean` when nothing,
  `findings[]` each with `verdict`), one line `eyes: <verdict> ...`, exit 0 clean, 1 a finding, 2 unusable. In the scene
  runners: `conversation-walk.ps1 -EyeBurst` (ME2/ME3, `scene-reach.ps1 -EyeBurst`) and `conversation-sweep.ps1 -EyeBurst`
  (ME1) take it at each scene's first wheel. It judges what the mod submits, not what the runtime composes from it
  (research/112 section 6). ctest `mevr-eye-pair-check` on synthetic eyes.

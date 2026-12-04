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

## Eye upscale (FSR)

- LE1 eye upscale ([research/32](../../research/32-ue3-vr-performance.md), `[Upscale]` in `ASI\LE1MEVR.ini`, `method = fsr` by default
  since 2026-11-05 with the render target at 0.85 of the eye; before that off by
  default): with `method = fsr` and the stereo target below the headset's eye size (`tools/vr-game-settings.ps1
  -Scale 0.75`, or the main menu's Display > Headset × 0.75 / × 0.85 and Upscale > FSR), Halcyon's eye blit scales each 8-bit eye up with FSR 1 (EASU into an intermediate, RCAS into the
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

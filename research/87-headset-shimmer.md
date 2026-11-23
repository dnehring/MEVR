<!-- SPDX-License-Identifier: MIT -->
# 87. Shimmer in the headset: what makes ME1's textures and geometry crawl, measured

2026-11-23. The owner: "we are getting shimmer in headset from some of the textures and geometry". Measured on ME1 on the fake
headset (SteamVR's null driver), with a measure of our own (section 2). No code changed except the run tool (section 6).

## 1. Short answer

- **The biggest single cause is the upscale path's sharpening.** At the shipped Balanced settings the game renders 0.85 of
  the eye (2284x2448 for a Quest's 2688x2880) and FSR 1 scales it up: EASU, then RCAS at `[Upscale] sharpness = 0.9`
  (0.2 stops, near RCAS's strongest). That picture crawls the most of everything measured.
- **The calmest picture is the headset's full size** (no upscale): 44% less shimmer by the mean, 81% fewer pixels that
  flicker by more than 8 levels. That is the menu's existing **Quality** mode (Display > Performance), measured in
  [research/60](60-performance-modes.md) at about +1.3 ms of GPU at the median, the p90 barely higher.
- **At 0.85, RCAS 0.5 instead of 0.9** takes 26% off the mean and 60% off the flickering pixels and keeps three quarters of
  the crispness (section 3.2).
- **FXAA (the game's AntiAliasing) must be on:** off, 8-30% more shimmer at every size. Ours is on only because the owner's
  `settings.ini` has `[SystemSettings.LE1] AntiAliasing=True`; nothing ships it for players (section 4).
- **What no setting fixes:** geometry thinner than a pixel (railings, trims, ledge lines) and alpha-tested leaves. Only more
  samples per pixel help: full size, supersampling with a proper downsample, or temporal AA ([research/83](83-fsr3-temporal-upscale.md)).
- **Not causes:** small-mesh culling (`minScreenRadiusPx` 8 against 0: no difference); the eyes (the replayed right eye
  measures as the left within 0.01).

## 2. The measure

`shimmer.py` (scratchpad, not in the repository; the method is short enough to rebuild):

1. The world paused (`tools/console.ps1 pause`), the head held still by a replayed recording
   (`make-look-recording.py out.mevrrec 4 90 --yaw <deg>`), one snapshot per held yaw, 9 yaws 0.02 degrees apart (about a third
   to half a pixel), at three base directions 120 degrees apart. 24 picture pairs per configuration.
2. Each eye's world layer (`-left-world.png`), resized to one grid (1912 wide, Lanczos) so different eye sizes compare, the
   middle 50%, luma.
3. For each consecutive pair, the second picture shifted back onto the first by the translation that minimises the
   difference (integer phase-correlation peak limited to 3 px, then golden-section searches in x and y, Fourier shift).
4. What is left is what a band-limited picture would not do under that motion: edge crawl, texture and specular shimmer.
   Reported: the residual's mean (0-255), and the share of pixels over 8, 16, 32. Checked on synthetic pictures first: a
   smooth one shifted 0.4 px leaves 0.08, an aliased one 19.8.

A heat map per configuration (the largest residual per pixel) shows where it shimmers.

## 3. Results

### 3.1 The fake headset's own size hides the problem

The null headset's eye follows the player's SteamVR per-app scale for ME1: 46% on this machine (the PS VR2 setup), so
1912x1952, **smaller** than the game's 2284x2448 render. The eye image is then scaled down by Halcyon's bilinear fill and
FSR 1 never runs. In that run (the docked Normandy) every option measured alike (mean 2.1, pixels over 8 levels 0.5%).
`tools/fake-headset-session.ps1 -AppResolutionScale 100` (new) gives the full 2824x2880 eye: the upscale path a Quest's
2688x2880 eye takes.

### 3.2 The Presidium, the owner's path and the alternatives

Spot: `mevr stream touch BioTriggerStream_92`, `god`, `ghost`, `set SFXPawn_Player Location (X=-2464,Y=1088,Z=300)` from the
save the session continues (BIOA_STA00): trees, railings, benches, wall panels, bright. Render 2284x2448 throughout; the
eye's size set by the per-app scale. Left eye (the right eye within 0.01):

| Configuration | Eye | Mean | p99 | >8 % | >16 % | Sharpness (mean gradient) |
|---|---|---|---|---|---|---|
| **Balanced as shipped**: 0.85, FSR, RCAS 0.9, FXAA on | 2824x2880 | 4.26 | 18.6 | 12.5 | 1.51 | 14.7 |
| RCAS 0.5 | 2824x2880 | 3.16 | 15.1 | 5.0 | 0.88 | 11.1 |
| RCAS 0 (2 stops, the least) | 2824x2880 | 2.87 | 14.0 | 3.7 | 0.74 | 10.7 |
| RCAS 0, FXAA off | 2824x2880 | 3.08 | 17.7 | 4.8 | 1.21 | 11.1 |
| **Full size** (render = eye, no upscale), FXAA on | about 2284x2329 (65%) | 2.37 | 12.0 | 2.4 | 0.53 | 9.0 |
| Full size, FXAA off | the same | 2.56 | 15.4 | 3.2 | 0.93 | 9.6 |
| Render 1.19x the eye (Halcyon's bilinear downsample), FXAA on | 1912x1952 (46%) | 2.56 | 13.3 | 3.0 | 0.67 | 9.2 |
| The same, FXAA off | the same | 2.84 | 17.4 | 4.0 | 1.16 | 10.0 |

An earlier run (run 2) without the common grid gave the same order: RCAS 0 3.27, FXAA off (RCAS 0.9) 5.78, Halcyon's bilinear
upscale instead of FSR 2.53.

Reading it:
- **RCAS 0.9 is most of the shimmer at 0.85.** Its "sharpness" is partly the crawl itself (the gradient measure counts both).
- **The upscale itself adds some** (RCAS 0 still above full size), EASU being an edge-sharpening upscale too.
- **Supersampling 1.19x didn't beat full size** here: Halcyon's downsample is bilinear, which aliases at that ratio. A real
  downsample filter (box or Lanczos over the source) would be needed before supersampling is worth its GPU cost [verify].
  Caveat: the common grid's Lanczos resize filters the larger eyes more, which favours them a little.
- **FXAA helps at every size**, most on near-horizontal edges (the heat maps' dotted crawl along ledges without it).

### 3.3 Where it shimmers (heat maps)

- Thin geometry: the railing's top, thin vertical trims, ledge lines: bright in every configuration.
- Alpha-tested leaves (the trees): their cut-out edges in every configuration; their insides too without FXAA.
- Texture noise over whole surfaces: lifted by RCAS 0.9 and by FXAA off, lowest at full size.

### 3.4 The FSR 1 sweep: sharpening, RCAS's denoise, the render ratio (2026-11-23 afternoon)

The same spot, measure and grid, one launch per eye size; the development key `[Upscale] denoise` (RCAS compiled with AMD's
`FSR_RCAS_DENOISE`, `plugin/Upscale`, off by default) built for it. A second number per configuration, **stable detail**: each
base's nine frames registered onto the first and averaged (shimmer is incoherent across the sub-pixel shifts and averages out;
real detail stays), the mean gradient of that average. Left eye, 24 pairs each; the render 2284x2448 throughout.

| Eye (render ratio) | Configuration | Shimmer mean | >8 % | >16 % | Stable detail | Shimmer / detail |
|---|---|---|---|---|---|---|
| 2824 (0.81) | RCAS 0.9 (shipped) | 4.13 | 11.4 | 1.44 | 8.04 | 0.514 |
| | RCAS 0.75 | 4.15 | 9.1 | 2.42 | 7.05 | 0.589 [an outlier: p99 28 against 18; a frame changed by something else, rerun before relying on it] |
| | RCAS 0.5 | 3.15 | 4.9 | 0.86 | 6.77 | 0.466 |
| | RCAS 0.25 | 2.98 | 4.1 | 0.77 | 6.52 | 0.457 |
| | RCAS 0 | 2.81 | 3.6 | 0.73 | 6.37 | 0.441 |
| | denoise, 0.9 | 3.52 | 7.0 | 1.03 | 7.28 | 0.484 |
| | denoise, 0.5 | 3.03 | 4.4 | 0.80 | 6.59 | 0.459 |
| 2604 (0.88) | RCAS 0.9 | 4.38 | 13.4 | 1.63 | 8.29 | 0.528 |
| | RCAS 0.5 | 3.23 | 5.4 | 0.89 | 6.85 | 0.471 |
| | denoise, 0.5 | 3.13 | 4.8 | 0.82 | 6.67 | 0.470 |
| 2446 (0.93) | RCAS 0.9 | 4.53 | 14.7 | 1.79 | 8.52 | 0.532 |
| | RCAS 0.5 | 3.23 | 5.4 | 0.92 | 6.91 | 0.468 |
| | denoise, 0.5 | 3.11 | 4.8 | 0.85 | 6.70 | 0.464 |
| about 2284 (1.0) | full size, no upscale | 2.39 | 2.3 | 0.52 | 5.75 | 0.416 |

Reading it:
- **The sharpening is the lever.** 0.9 to 0.5 halves the flickering pixels (11.4% to 4.9%) for 16% less stable detail;
  further down each step buys little (0.25: 4.1%, 0: 3.6%).
- **Denoise is a middle point, not a free gain.** At 0.9 it takes the flicker to 7.0% and keeps more detail than 0.75 or 0.5
  (7.28); at 0.5 it is about RCAS 0.25. Its shimmer-to-detail ratio is a little better than plain RCAS at the same flicker.
- **The render ratio matters less than the sharpening** (0.81 to 0.93 at RCAS 0.9: 11.4%, 13.4%, 14.7%). Across eye sizes the
  common grid's resize filters the larger eyes more, so read these columns within an eye size first.
- **Full size is still the calmest** (2.3%) and the best ratio. It is also the softest by this measure (5.75): FSR 1's EASU and
  RCAS add edge contrast the full-size picture doesn't have, much of which reads as crawl in motion.

## 4. FXAA for players

`game/SystemSettings` applies `[SystemSettings]` keys from `settings.ini` (`scale set AntiAliasing True` when the file has it).
Nothing ships `AntiAliasing=True`: a player gets whatever the game's own options left in BIOEngine.ini (this machine's
`[SystemSettings] AntiAliasing=False` there). FXAA replays correctly under One Draw since research/61 (compute FXAA's UAV clears
recorded). Its GPU cost at VR sizes is not measured here [verify: `perf-ab` with `scale set AntiAliasing`].

## 5. What to do

**Applied 2026-11-23 (the owner: "go with your proposal for defaults and allow people to tweak their own FSR settings"):**
`[Upscale] sharpness` 0.5 by default (`core/vr/Upscale.hpp`, `plugin/Upscale.cpp`, the menu's slider), and `[Upscale] denoise`
a row of its own in Advanced > Performance (off by default). A sharpness a player set before is kept. FXAA as a shipped default
waits for its GPU cost (item 2).

The options as they were put:

1. **Now, in the menu:** Display > Performance > **Quality** (full size; about +1.3 ms GPU at the median, research/60). Or keep
   Balanced and set Advanced > Performance > FSR sharpness to 0.5.
2. **Defaults (the owner's yes needed):** `[Upscale] sharpness` 0.9 -> 0.5 (`vu::Settings::sharpness`, `core/vr/Upscale.hpp`,
   the `L"0.9"` default in `plugin/Upscale.cpp`, the menu's row; section 3.4: half the flickering pixels for 16% less detail),
   or 0.9 with `denoise = 1` as a gentler step (7.0% flicker, 9% less detail); `AntiAliasing = True` shipped in
   `[SystemSettings]`'s defaults (game/SystemSettings), after its GPU cost is measured.
3. **Later, for what no setting fixes:** a proper downsample in the eye blit (then a supersampled mode), or temporal AA
   (research/83's FSR 2 stage, its ghosting risk).
4. **Not measured here:** Virtual Desktop's own share (its video encoder and Space Warp both add crawl on fine detail; a
   sharper, noisier picture costs the encoder more), the sequels (their eye images go through the same `plugin/Upscale`
   with the same keys: the same advice should hold [verify]), and the owner's eye. `notes/headset-checklist.md` has the
   headset check.
5. The textures' `MipFilter=Point` in BIOEngine.ini's texture groups: with `MinMagFilter=Aniso`, UE3's D3D11 renderer is
   expected to make an anisotropic sampler, which always blends between mips, so it should be harmless except for
   `TEXTUREGROUP_Effects` (linear, point mips) [verify in Ghidra: the RHI's filter translation; the project was locked by
   another session on 2026-11-23].

## 6. Reproduce

```
tools\fake-headset-session.ps1 -Tag shim -NoDeploy -IgnoreSlot -AppResolutionScale 100 -Run <run script>
```
The run script (scratchpad `run-shimmer3.ps1`): go to the spot (section 3.2), `pause`, for each configuration set the lever
(`[Upscale] sharpness`/`method` through `ASI\LE1MEVR.ini`, which the host takes into settings.ini within 2 s; `scale set
AntiAliasing`), replay each held yaw, `snapshot.ps1 -Delay 0.3`, **copy each picture into the session folder at once** (the
snapshot folder's 2 GB cap deleted half of run 2; `[Debug] snapshotsMB = 0` for the run). Runs: sessions
`2026-11-23_09-46-08-shimmer` (Normandy, 46%), `_10-09-08-shimmer2` (Presidium, 100%, half lost), `_10-39-25-shimmer3-s100`,
`_10-57-53-shimmer3-s65`, `_11-07-22-shimmer3-s46`. Every run put the saves, inis, settings.ini and SteamVR's settings back.

<!-- SPDX-License-Identifier: MIT -->
# 94. The sequels' performance pass: the heavy places, ME3's render thread, the levers and the modes (2026-11-28)

Lane BETA11, beta blocker B4 ([the beta workstream](../docs/knowledge/workstreams/sequels-beta.md); docs/trilogy-plan.md T07,
T08, T10, T17). Where ME2's and ME3's frames go at the heavy places of a player's first hours, what ME3's render thread
spends its 10.7 ms on (research/49 "The sequels' cost"), what each existing lever and performance mode saves per game, and
the cheap fixes. Everything below was measured on this machine by script (the skill `sequel-run`, the skill
`perf-measurement`); nothing player-facing was changed. Run data (never in the repository):
`%LOCALAPPDATA%\MEVR\beta11\runs\<GAME>-<what>\`, one folder per place with `entries.json`, `summary.json`, every probe's
text, the stretch's mod log and `transcript.txt`.

## 1. The answer in five lines

1. **The sequels' render thread is mostly visibility, not drawing:** the occlusion step (`FSceneRenderer::InitViews`: Umbra's
   resolve and the engine's own query reads) is 64-81% of each eye's scene render on both games, the draws (base pass and
   lights) 26-54% (section 5).
2. **Most of that visibility time is a wait for the GPU, caused by when the frame waits for the runtime.** Both sequel
   renderers call `xrWaitFrame` late (at Present, after the game rendered the frame; ME1 waits early for every headset but a
   streamed Meta one). With the late wait the GPU starts a frame's work a whole runtime period after the CPU issued it
   (the runtime holds the GPU after `xrEndFrame`), so every occlusion read of the next frame spins on queries the GPU hasn't
   run, and the ones that time out count as visible and are drawn.
3. **`[Performance] earlyFrameWait = 1` (ME1's value off a streamed Meta headset) halves the render thread on both sequels
   at every heavy place**: ME2 Lazarus 9.8 -> 5.2 ms, Freedom's Progress 8.0 -> 3.8; ME3 CIC 6.4 -> 3.4, Firebase Dagger
   9.9 -> 5.1, **Earth 31.6 -> 7.3**; the frames whose render work passes 11.1 ms go to 0-1% everywhere, p99 from 35-39 to
   7-11 ms, a quarter to a third fewer draws (the game's own culling, as on a monitor). It is the owner's open question
   (T10, BETA2): recommended for headsets that aren't streamed Meta ones; for a streamed Quest it needs the headset run.
4. **"ME3's 10.7 ms" is the CIC's heavy half (about 7,000 draws), not a fault:** with the early wait ME3 costs 1.2-1.7 us
   a draw plus 1.3-1.8 ms a frame (ME2 0.8-1.2 us); research/49's capture is 3.77 ms + 0.95 us x 7,414 draws. Its top
   costs, the levers that reach them and what they save: section 5.
5. **The other levers and the modes move little on the render thread** (0.3-1.2 ms), the render size and ambient occlusion
   only the GPU, which isn't the limit on this machine; FSR never runs on ME2 at its 16:9 sizes (section 6). No cheap fix
   that is pure waste was found besides the frame wait's timing (section 8).

## 2. What these numbers can and can't say

- **The fake headset ran at 30.6 fps throughout** (every capture: frame interval 32.3-32.8 ms, `xrWaitFrame` holding 19-27 ms):
  the skill `fake-headset-run`'s known "about 31 fps" with nobody at the machine (the user's last input 14 h before; holding
  `ES_DISPLAY_REQUIRED` through `SetThreadExecutionState` didn't change it). So **the frame rate and the share of missed
  refreshes are meaningless here**; read the render thread's work (the probe's "busy, without the XR waits"), the draws, the
  share of frames whose work alone passes 11.11 ms (`over %`: those would miss at 90 Hz), p90 and p99.
- **The GPU ran at its P3 state, 705 MHz median** (`nvidia-smi` every 2 s, 2,901 samples, `beta11\runs\gpu-clocks.csv`;
  a 4090 boosts to about 2.7 GHz): GPU spans are 2-2.3x lab values (Freedom's Progress 8.9 ms against lane SP2's 4.26 at
  90 Hz at a 6% smaller size), and the waits on GPU results are longer than at 90 Hz. Compare GPU spans only within one
  table. The CPU-side numbers (draws, Umbra's instance steps, the per-draw cost with the early wait) are the robust ones.
- **At 90 Hz the late wait's GPU lag is smaller** (research/49's ME3 capture: 5.1 ms at the first eye, not 31), so the early
  wait's saving there is smaller than here; how much is the owner's Quest run (section 10).
- Every capture: 2 rounds of 10 s under the 10 s head turn (`look-10s.mevrrec`, one full turn a round), the combinations
  alternating within a round (`tools/perf-matrix.ps1`), 0 compilers unless the table says otherwise (one ME2 survey
  capture had 7: repeated quiet in the levers run). "Spread" is [lowest..highest round].

## 3. The places, and how each is reached by script

| game | place | how | world |
|---|---|---|---|
| ME2 | Freedom's Progress spaceport (`fp`) | `load.ps1` (VR Shepard's Save 4, the default) | `BioP_ProFre` |
| ME2 | Lazarus, the server room (`laz35`), the catwalk (`laz65`), the control room (`laz82`) | the fixtures `%LOCALAPPDATA%\MEVR\beta-fixtures\ME2\lazarus-{35-server-room,65-catwalk,82-control-room}.pcsav` copied as `John_32_Vanguard_261126_4c6fa39\Save_0991..0993.pcsav` (free runner slots; `restore.ps1` moves them aside), `load.ps1 -Save <that>`, `mevr god on` | `Biop_Procer` |
| ME2 | the Normandy (`nor`) | `load.ps1 -Save John_12_Soldier_190924_4ee650d\Save_0036.pcsav` | `Biop_Nor` |
| ME3 | the CIC (`cic`) | `load.ps1 -Game LE3 -RendererPreview -Save John_12_Vanguard_021024_46e6e39\Save_0031.pcsav` | `BioP_Nor` |
| ME3 | Firebase Dagger's fight (`dagger`) | `me3-combat.ps1` after Save 31 (`open BioP_SPDish`, the squad screen's own `FinalizeParty`, god on) | `Biop_SPDish` |
| ME3 | Earth, the prologue's first gameplay (`ear`) | `open BioP_ProEar` from the CIC, each wheel answered with `mevr convo pick` (research/81 9.9.1's way), about 8 min to game mode 0, then `god` | `Biop_ProEar` |

ME3 ran in the runner's renderer preview at 3072x2216 (mode 2, ME3's default size, research/30 9.5); ME2 at the installed
`MELE2VR.ini`'s 4352x2448 (0.85 of a 2880-high eye: the owner's Quest's first start, Balanced).

## 4. The places (the shipped defaults, the late wait)

`render` is the render thread's work a frame (ms, median [spread] / p90 / p99), `over` the frames whose work alone passes
11.11 ms, `GPU` the GPU span at P3 clocks, `game` the game thread's work, `#0`/`#1` each eye's scene render from the levers'
10 s lines (`tools/perf-levers-log.py`). In the `early` columns the same place with `earlyFrameWait = 1`.

**ME2** (`LE2-survey`, `LE2-levers`):

| place | render | over | GPU | game | draws med / p90 | `#0` / `#1` (its results read) | early: render, over, draws med / p90 |
|---|---|---|---|---|---|---|---|
| fp | 8.03 [7.88..8.19] / 12.92 / 35.90 | 26% | 8.90 | 3.06 | 1,214 / 6,375 | 4.25 / 4.28 (0.80) | **3.79** [3.78..3.81] / 5.63 / 6.69, 0%, 1,142 / 2,902 |
| laz35 | 7.56 [7.50..7.61] / 10.31 / 36.65 | 8% | 7.24 | 2.28 | 1,851 / 6,146 | 3.49 / 3.98 (1.93) | - |
| **laz65** | 9.80 [9.52..10.08] / 12.32 / 37.71 | 25% | 8.64 | 3.06 | 4,431 / 6,290 | 4.80 / 4.67 (1.84) | **5.16** [5.15..5.17] / 5.95 / 7.55, 0%, 3,302 / 4,018 |
| laz82 | 7.97 [7.91..8.03] / 31.86 / 36.92 | 13% | 7.39 | 2.53 | 2,238 / 4,306 | 3.47 / 5.61 (3.53) | - |
| nor | 9.40 [9.36..9.44] / 10.86 / 37.50 | 7% | 8.57 | 2.51 | 3,221 / 6,079 | 4.90 / 3.77 (1.05) | - |

**ME3** (`LE3-survey`, `LE3-ue3wait`):

| place | render | over | GPU | game | draws med / p90 | `#0` / `#1` (its results read) | early: render, over, draws med / p90 |
|---|---|---|---|---|---|---|---|
| cic | 6.35 [6.24..6.47] / 14.74 / 38.39 | 25% | 5.52 | 2.42 | 1,043 / 6,412 | 3.87 / 4.37 (1.94) | **3.37** [3.36..3.38] / 6.40 / 7.39, 0%, 987 / 3,319 |
| dagger | 9.87 [9.24..10.50] / 17.74 / 39.23 | 41% | 5.55 | 2.59 | 2,792 / 9,214 | 4.75 / 4.06 (0.81) | **5.11** [5.04..5.18] / 9.29 / 11.08, 1%, 2,397 / 6,061 |
| **ear** | **31.59** [31.57..31.61] / 32.99 / 34.55 | 100% | 9.19 | 2.72 | 4,396 / 5,875 | 3.94 / **20.89** (3.16; instances 14.42) | **7.31** [7.23..7.39] / 9.00 / 10.38, 0%, 3,490 / 4,178 |

- The heaviest: ME2's catwalk at Lazarus (`laz65`, 4,400 draws in the median frame), ME3's Earth (31.6 ms: the second eye's
  render 20.9 ms). Firebase Dagger is a live fight (troopers, a turret): its rounds scatter up to 2.6 ms.
- ME3's Earth with the late wait: the second eye reads 17,000 Umbra results a frame without a result (`Umbra results from the
  first eye: 139 a frame, 16,803 a frame waited past its count`: `umbraShareResults` answers the reads the first eye had, the
  rest wait), and the engine's own per-primitive occlusion reads inside Umbra's instance call
  (`FSceneViewState::UpdatePrimitiveOcclusion` -> `GetQueryData`, 34% of the samples) spin until the GPU, held by the runtime,
  gets there: 91% of the render thread's samples are in the scene render, 5% in the runtime's wait.
- The like places, the two Normandys: ME2's (`nor`) costs more than ME3's CIC (9.4 against 6.4 ms, 3,221 against 1,043 draws
  in the median frame); ME3's heavy half (render p90 14.7) is its galaxy-map side of the room.

## 5. ME3's render thread: what its 10.7 ms are

The render thread by function (`tools/sample-render-thread.ps1 -Game LE3 -Seconds 10 -Top 45` under the head turn; the
inclusive share of the samples in each step, as a share of the scene render's own; `b11-shares.py` in the lane's scratch
tools, names from `tools/ghidra/symbols-le3.csv`):

| sample | the runtime's wait (all samples) | scene render (all samples) | visibility (`InitViews` 0x361630) | Umbra resolve (0x3E5890) | Umbra results read (0x3D8C90) | `GetQueryData` | base pass (0x365940) | lights (`DPG pass` 0x366F20) |
|---|---|---|---|---|---|---|---|---|
| ME3 cic, late | 65% | 34% | 74% | 53% | 28% | 20% | 20% | 10% |
| ME3 dagger, late | 54% | 43% | 80% | 50% | 22% | 15% | 30% | 12% |
| ME3 ear, late | 5% | 91% | 81% | 64% | 12% | 43% | 16% | 11% |
| ME3 ear, early | 60% | 37% | 64% | 32% | - | - | 30% | 19% |
| ME3 dagger, early | 71% | 25% | 73% | 35% | - | - | 38% | 16% |
| ME2 nor, late (the like place) | 64% | 34% | 73% | 47% | 18% | 15% | 26% | 12% |
| ME2 laz65, late | 60% | 37% | 65% | 44% | 26% | 14% | 21% | 17% |

(`-`: under the sampler's top 45. ME2's functions: `InitViews` 0x345040, Umbra 0x3F8380, its results read 0x3DB960,
`GetQueryData` 0x986790, base pass 0x3491B0, `DPG pass` 0x34A660 in `tools/ghidra/symbols-le2.csv`.)

The per-draw fit with the early wait (the probe's `game busy = a + b per draw`, r2 0.79-0.97): ME3 Earth 1.28 ms + 1.68 us,
Dagger 1.78 ms + 1.18 us, the CIC 1.49 ms + 4.08 us (607-3,534 draws); ME2 Lazarus 2.12 ms + 0.80 us, Freedom's Progress
1.48 ms + 1.24 us. Research/49's 90 Hz capture at the CIC's heavy pose: 3.77 ms + 0.95 us x 7,414 draws = 10.8 ms.

So the 10.7 ms, top costs first, and what reaches each:

| cost | share | the lever or fix that reaches it | what it does here |
|---|---|---|---|
| waits for occlusion results the GPU hasn't run (Umbra's results read and the engine's `GetQueryData`) | 20-55% of the scene render with the late wait | **`earlyFrameWait = 1`** (ME1's for headsets that aren't streamed Meta ones) | all of it: render work -45 to -77%, draws -14 to -35% |
| | | `umbraQueryWait = 0`, `ue3QueryWait = 0` (an unready result counts as visible) | some of it, at the price of draws: Earth 31.6 -> 19.5 (ue3) and 13.2 (both), draws 4,396 -> 5,516 and 6,377 (p90 16,874); the CIC 6.35 -> 5.28 (both); not a fix |
| the rest of the visibility step (Umbra's traversal and instance marking, the view relevance) | 30-45% of the scene render with the early wait | `minScreenRadiusPx` (not on the sequels: `umbraInstanceVerified` false, research/sequel-render-levers.md R09); `windowEyes` | the cull unmeasured (a try build); `windowEyes` no saving (section 7) |
| draws: the base pass and the lights, two eyes | 1.2-1.7 us a draw, 26-54% of the scene render | fewer draws: one-Draw stereo (T08 R02, "not now"), the culling window (`windowEyes`, section 7), shorter grass (no grass at these places) | one-Draw would save the second eye's draws minus the replay's cost (ME1: 25-30% of the first render to record and replay); at the CIC's heavy half (7,000 draws) the render thread is about 10.5 ms even without waits |
| the HUD's movie and our quads | outside the scene render: the frame's rest (render work minus `#0`+`#1`), 0.2-0.5 ms | none needed | |

**The answer to "why ME3's render thread sits at 10.7 of its 11.1 ms":** at the CIC's galaxy-map side ME3 draws about 3,700
meshes per eye, at about 1 us each on the render thread, plus about 3.8 ms of visibility a frame; nothing there is wasted
except the waits, which the early frame wait removes. One-Draw (post-beta) is the only lever measured anywhere that halves
the draws; with the early wait the CIC's heavy half has 1.5 ms of headroom at 90 Hz on this CPU (render p90 6.4 here).

## 6. The levers and the modes per game

At the heaviest place of each game (ME2 `laz65`, ME3 `ear`; Freedom's Progress and Firebase Dagger as the second), render
work's median [spread], ms; GPU at P3 clocks (`LE2-levers`, `LE2-size-*`, `LE3-levers`, `LE3-ue3wait`):

| lever (one change from the defaults) | ME2 laz65 | ME2 fp | ME3 ear | ME3 dagger |
|---|---|---|---|---|
| the defaults | 9.80 [9.52..10.08], GPU 8.64 | 8.03 [7.88..8.19], GPU 8.90 | 31.73 [31.65..31.80], GPU 9.03 | 9.46 [8.15..10.76], GPU 5.35 |
| `earlyFrameWait = 1` | **5.16** [5.15..5.17] | **3.79** [3.78..3.81] | **7.49** [7.45..7.53] | **5.10** [5.03..5.17] |
| `umbraShareResults = 0` (before 2026-11-17) | 21.31 | 16.27 | 31.68 | 17.66 |
| `umbraQueryWait = 0` | 8.95 (draws +3%) | 6.78 (+4%) | 31.62 | 8.23 (+3%) |
| `ue3QueryWait = 0` | - | - | 19.48 (draws +25%) | 9.88 |
| `DynamicShadows = False` | 9.73, GPU 8.63 | 8.03, GPU 8.98 | 31.76 | 9.45 |
| `AmbientOcclusion = False` | 9.47, GPU 8.09 | 7.91, GPU 8.96 | 31.69, GPU 8.90 | 10.78 (noise) |
| grass `FoliageDrawRadiusMultiplier` 0.35 / 0.75 (default 0.5) | 9.57 / 9.32 | 8.02 / 8.00 | 31.70 / 31.69 | 11.03 / 10.20 (noise) |

The modes (research/60 "The sequels' modes": the render size, FSR, grass, ambient occlusion). ME2 at the owner's eye (a
2880-high eye: Quality 5120x2880, Balanced 4352x2448, Performance 3840x2160; one launch per size, `b11-size-le2.ps1`):

| ME2 mode | laz65 render / GPU | fp render / GPU |
|---|---|---|
| Quality (5120x2880, grass 0.75, AO on) | 10.10 [10.06..10.14] / 10.18 | 8.38 / 10.05 |
| **Balanced** (4352x2448, grass 0.5, AO on: the shipped defaults) | 9.80 [9.52..10.08] / 8.64 | 8.03 / 8.90 |
| Performance (3840x2160, grass 0.35, AO off) | 9.03 [8.99..9.07] / 7.10 | 7.90 / 7.75 |
| any mode with `earlyFrameWait = 1` | 5.19 at each size | 3.48-3.58 |

- **FSR never runs on ME2** (the probe's `upscale ... active False` in every capture): `plugin/EyeCopy` hands a picture to FSR
  only when it is smaller than the eye images in both axes (`upscale: the eye images are 4352x2448 for a 4352x2448 picture (the
  headset recommends 1912x1952 ...): the picture's own size, copied as it is`), and ME2's picture is at least 16:9 at 0.75-1.0
  of the eye's height (`core/vr/RenderTarget`), so wider than any eye narrower than 4:3 (a Quest 3's or a PS VR2's is about
  square). So the modes' FSR is moot on ME2. ME3 has no aspect rule: its 0.85 and 0.75 sizes are smaller than the eye, so FSR
  runs there (section 7). (The null driver recommends 1912x1952 here because SteamVR's per-application resolution for the
  game is 46%: `steam.app.1328670` `resolutionScale` in `steamvr.vrsettings`, the owner's setting, left alone.)
- ME3's modes: section 7.

## 7. ME3's render window and its Performance size

**The eyes' render window** (`[Stereo] windowEyes = 1`, the owner's question 17 (b); measured through the development
build's `%LOCALAPPDATA%\MEVR\stereo.measure` `[Stereo] window = eyes`, read at the renderer's start, one stretch, the log's
`[MEVR-STEREO] ... the render window is the eyes' union, each axis on its own`; `LE3-windoweyes`): **no measurable saving**.
The CIC 6.25 [6.14..6.36] ms against 6.35, draws 1,082 / 6,438 against 1,043 / 6,412; Dagger 9.61 against 9.87 (a fight's
spread); with the early wait 3.29 and 5.25 against 3.37 and 5.11. Each eye already culls with its own frustum in mode 2, so the
taller window costs nothing on the render thread; question 17 (b) stays a HUD and sharpness question.

**ME3's sizes** (`-PreviewRenderSize`, one stretch each; `LE3-survey` 3072x2216, `LE3-size-2016x2160`; GPU at P3):

| ME3 | CIC render / GPU / draws med | Dagger render / GPU |
|---|---|---|
| 3072x2216 (the preview's default) | 6.35 / 5.52 / 1,043 | 9.87 / 5.55 |
| 2016x2160 | 8.14 [8.06..8.21] / 8.07 / 1,082 | 9.17 [8.81..9.53] / 7.56 |
| 2016x2160, ambient occlusion off and grass 0.35 | 7.44 / 7.48 | 9.01 / 7.22 |
| 2016x2160, `earlyFrameWait = 1` | 3.32 [3.18..3.46] / 7.58 | 4.69 [4.58..4.81] / 7.25 |

The smaller picture was not cheaper here: its GPU span is longer at P3 clocks (the GPU's clock state, not the work: the same
place's spans moved 5.3-12.7 ms between combinations of one stretch at Dagger), and the render thread is the same within the
spread. At 2016x2160 FSR still didn't run (the picture is bigger than the null driver's 1912x1952 eye).

**FSR on ME3** (`LE3-size-1624x1656`: 0.85 of the null driver's eye, Balanced's size for it): it runs (`upscale: the eye images
are 1912x1950 for a 1624x1656 picture ...: FSR 1 scales each eye up at the copy`, `eye copy: FSR 1 scales the game's picture
(1624x1656, format 28) up into the images (1912x1950, format 27)`). Its GPU cost is inside the noise at P3: the CIC 9.39 ms
with it against 9.18 off, Dagger 8.79 against 9.01. **Another session built through this stretch (17-25 compilers at the
captures)**, so its render-thread numbers are not timings; FSR is GPU-only work anyway.

**The early wait's picture**: at Dagger with the world paused and the head held still (`b11-still.ps1`: `console pause`, a
still recording at yaw 0, two snapshots a second apart per value, `tools/perf-picture-diff.py`; `LE3-still-dagger`), the late
and the early wait differ in 0.020% (left) and 0.027% (right) of the pixels, under the late wait's own two snapshots' 0.246%
(the fight's particles move while paused): **no picture cost**.

## 8. The cheap fixes: what was looked at

| candidate | found | done |
|---|---|---|
| a wait for queries never ready | the second eye's Umbra reads past the first eye's count and the engine's own occlusion reads wait for a GPU the runtime holds (section 4) | not waste on its own: answering them as visible (`umbraQueryWait = 0`, `ue3QueryWait = 0`) costs up to 2.9x the draws at Earth and leaves 13-19 ms; the waste is the frame wait's timing, whose fix is an existing setting and the owner's question (section 9) |
| a pass drawn twice | ME2's HUD: Halcyon's two Draws each draw the game's UI and the HUD panel keeps the later batch (`MELE2VR_Log.txt`: `N UI draws before the renderer's left-eye capture (replaced by the later batch)`, 46,900-58,800 per 30 s at Freedom's Progress and Lazarus, about 55 a frame) | its cost isn't separable in the samples (Scaleform's functions have no names); skipping the first batch is inside Halcyon's Draw replay: left for a later lane, not built |
| a capture with no viewer | no third scene render at any place (`third renders 0.0%`) | nothing to do |
| a setting the game resets on a level change | the mod's `scale set` line after every load at each place (`system settings: scale set DynamicShadows True, MotionBlur False, FoliageDrawRadiusMultiplier 0.5 ...`) | nothing to do |

## 9. The recommendation (the owner decides; nothing switched)

| game | lever | saving at the heavy places (this machine, 30 fps) | picture cost | recommendation |
|---|---|---|---|---|
| ME2, ME3 | `earlyFrameWait` auto for a headset that isn't a streamed Meta one: early (ME1's) instead of the sequels' late | render work -4.6 ms at Lazarus, -4.2 at Freedom's Progress; ME3 -3.0 CIC, -4.8 Dagger, -24.3 Earth; frames over 11.1 ms 25-100% -> 0-1%; p99 35-39 -> 7-11 ms | none: at a still pose the two waits differ in 0.02-0.03% of the pixels, under one setting's own noise (section 7) | **yes**: `src/plugin/HalcyonSequelBridge.cpp` `EarlyFrameWait(false)` -> `(true)` (ME1's policy; `vr::quest_pacing::EarlyWait` already tests both). **Built 2026-11-28, the owner's answer to question 21** |
| ME2, ME3 | `earlyFrameWait` on a streamed Meta headset (the Quest over Link or Steam Link) | unmeasured: ME1's late wait there is the owner's QA of 2026-11-07 (the early one dropped the Quest to half rate after a load) | | keep the late wait until the Quest run (section 10) |
| ME2, ME3 | `umbraShareResults = 1`, ME2's `sfrReplayRetry = 0` | 0 would cost 7-12 ms | | keep (the 2026-11-17 defaults) |
| ME2, ME3 | `umbraQueryWait`, `ue3QueryWait` = 0 | -0.9 to -1.3 ms on ME2; on ME3's Earth -12 to -18 ms but draws +25-45% and still 13-19 ms | none (more drawn) | no: the early wait does more with fewer draws |
| ME2, ME3 | `DynamicShadows` (on since 2026-11-17) | within the spread everywhere | the characters' shadows | keep on |
| ME2, ME3 | ambient occlusion off | -0.1 to -0.3 ms render, up to 6% GPU at P3 | contact shadows lost | keep on in Balanced (Performance's off as built) |
| ME2, ME3 | grass 0.35 / 0.75 | nothing measurable (no grass at these places) | shorter grass | keep 0.5 |
| ME2 | the modes' render size | GPU -18% (Performance) / +18% (Quality); render work -0.8 / +0.3 ms | sharpness | keep Balanced; the GPU isn't the limit on a 4090 |
| ME2 | the modes' FSR | none: it never runs on ME2 | | the row could say so (an owner's wording call) |
| ME3 | `windowEyes = 1` (question 17 (b)) | nothing measurable (each eye culls with its own frustum) | the HUD's place (unchecked) | decide it on the HUD and sharpness, not on cost |
| ME3 | the modes' size and FSR | section 7 | sharpness | keep Balanced |

## 10. For the owner's headset

The fake headset can't show a streamed Quest's pacing or the 90 Hz GPU lag; the lines are in notes/headset-checklist.md
section 8 ("B4, the sequels' performance").

## 11. Reproduce

```powershell
# ME2 (one stretch): the places, then the levers, then the sizes (b11-*.ps1 are the lane's scratch wrappers around these)
tools\le2-halcyon-run\prep.ps1 -Holder <you> -Tag perf; tools\le2-halcyon-run\launch.ps1 -Holder <you>
tools\le2-halcyon-run\load.ps1 -Holder <you> -Save John_32_Vanguard_261126_4c6fa39\Save_0992.pcsav   # the catwalk fixture, copied first
tools\game-watch.ps1 -UntilWorld -TimeoutS 180; tools\console.ps1 'mevr god on'
tools\perf-matrix.ps1 -Game LE2 -Tag laz65 -Combos 'flushFirstEye=0','earlyFrameWait=1','umbraQueryWait=0','SystemSettings.AmbientOcclusion=False' -Rounds 2 -Seconds 10
tools\sample-render-thread.ps1 -Game LE2 -Seconds 10 -Top 45      # with tools\replay.ps1 -Path ...\look-10s.mevrrec -Loop running
tools\le2-halcyon-run\finish.ps1 -Holder <you>
# ME3: -Game LE3 -RendererPreview on every runner command; Save_0031 for the CIC; me3-combat.ps1 for Dagger;
# tools\console.ps1 'open BioP_ProEar' then 'mevr convo pick 0' at each wheel (game mode 7) until game mode 0 for Earth.
```

## 12. Not verified

- Anything at 90 Hz: the fake headset sat at 30.6 fps and the GPU at 705 MHz the whole day (section 2).
- The early wait on a streamed Meta headset; ME2's Omega, Illium or the Citadel (no save reaches them); ME3's Mars and Menae.
- The ME2 HUD's first batch's cost (section 8).

## ME3 at the shipped settings, 90 Hz on the fake PS VR2 (2026-12-24)

Main at `763b6a62` (build-trilogy), `prep.ps1 -FakeDriver mevrfake -HeadsetProfile psvr2 -FakeGpuLoadMs 5` (the GPU held at each
present as a wired headset's runtime does), 3072x2216 an eye, the 10 s head turn, two rounds of 10 s a setting, no compilers, the
combinations alternating within a launch; Hybrid needs its own launch. `tools/le2-halcyon-run/frame-places.ps1 [-Combos ...]`.
Frames a second over each round (all frames / seconds; that driver shows a late frame at the next refresh, so a frame just past
11.1 ms costs a whole one), and the render thread's work, median / p90:

| place | shipped | query waits off | Hybrid (AFW 5) | Hybrid, waits off |
|---|---|---|---|---|
| the CIC | 72, 71 (7.8 / 11.7 ms) | 73, 74 (4.0 / 12.3) | 83, 82 (7.0 / 9.6) | 79, 75 (4.3 / 11.5) |
| Menae's south camp fight (`BioP_KroGar:16`) | 86, 82 (7.8 / 9.3) | 88, 89 (6.2 / 8.5) | 86, 89 (7.2 / 8.4) | 87, 90 (6.2 / 7.6) |
| the Citadel coup's first fight (`BioP_Cat002:10`) | 73, 70 (8.8 / 11.1) | 71, 77 (7.7 / 10.8) | 79, 59 (8.7 / 11.4) | 79, 79 (7.6 / 10.2) |

- **No setting reaches 90 at all three places.** Hybrid helps the CIC most (+11), beyond the rounds' spread; in the fights its gain is
  within it. The waits off (`umbraQueryWait = 0;ue3QueryWait = 0`, ME2's automatic value on a wired SteamVR headset) save 1-4 ms of
  median work but draw about half as much again (8-19% more at the CIC under Hybrid), and the CIC's heavy half gets no faster. No default was changed.
- **A launch differs from the next by as much as a lever:** the same fight at the shipped settings in the launch before (minutes earlier) had a p90
  interval of 22.3 ms in both rounds against 11.6-13.1 here. Compare only within one launch.
- The CIC's cost is its heavy half (p90 4,800-5,700 draws, sections 1 and 5). London's saves (`BioP_End001:19`, `:23`) open squad
  selection instead of their checkpoint (game mode 9, `BioH_SelectGUI` loaded; research/135 section 6), so its fights are not measured.
- Only frame time was compared: no same-pose picture of Hybrid against the shipped stereo was taken here.
- The owner's own headset sessions of 2026-12-20 and -22 (eight reports, all Earth) say 87-90 fps. The CIC and a fight in the real
  headset are the open numbers: `tools/fpsvr-session.py` or a menu report made there.

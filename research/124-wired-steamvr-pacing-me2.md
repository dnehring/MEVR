<!-- SPDX-License-Identifier: MIT -->
# 124. ME2 on wired SteamVR headsets: frame pacing and draws (2026-12-07; its mechanism withdrawn, see the correction; a 31 fps fake-headset run rules out the eyes and the motion; a 90 Hz one on our own driver rules out the timing)

**Correction, the same night: the mechanism below is not supported by the PS VR2 capture itself.** Before building the GPU
hold, the capture's GPU rows were compared with the Quest's at the same map:

| at Freedom's Progress | PS VR2, SteamVR | Quest 3, SteamVR | Quest 3, VDXR |
|---|---|---|---|
| GPU behind the CPU at the 1st eye, median (p90) | 2.51 (5.64) ms | 2.77 (3.43) | 3.51 (7.02) |
| first eye's draws, median / p90 / max | 4149 / 4483 / 4541 | 1712 / 3462 / 4400 | 1490 / 3826 / 4601 |
| second eye's draws, median / p90 | 3989 / 7294 | 2267 / 3992 | 2672 / 4099 |
| GPU span "copies and quads" after xrBeginFrame | 5.34 ms | 0.31 | 0.73 |

- The GPU was no further behind on the PS VR2 than on the Quest, so the next frame's occlusion results had no more reason
  to be unready there. The unpaced-early-wait explanation does not fit.
- The first eye alone drew a steady 4,150 (p90 4,483). It never fell to the Quest's median, and it matches what the Quest
  drew at its p90 to max, when its turn faced the heavy way. A heavy view held for 20 s would explain it, but **the owner
  ran around the landing area the whole time** (2026-12-07), the same area as the Quest captures. A count pinned near the
  Quest's maximum while the view moves reads as occlusion culling hiding almost nothing on the PS VR2 [verify]. The
  fake headset replaying a PS VR2's eye FOVs culled normally (the matrix below), so if it holds, it comes from something
  only the real PS VR2 session had: the runtime's eye poses or projections, or occlusion results never ready in time.
  The session's 10 s lever lines (`#0`/`#1` resolve, `#1 unrdy`, `visible`) would say which; they were overwritten.
- Not explained, and worth its own look: the PS VR2's GPU spends 5.3 ms in "copies and quads" (the eye copies into the
  swapchain and our quads) against 0.3-0.7 ms on the Quest.
- So the GPU hold (option 1 below) is not built: nothing in the data says it would help. What would settle the wired case:
  a minute of the PS VR2 at Freedom's Progress's landing area with a 20 s `tools/perf-probe.ps1`, then the game closed and
  its `LE2MEVR.log` lever lines read before the next launch overwrites them. The fake-headset matrix below still
  stands as a measurement of the two waits on the null driver.

## The fake headset made closer (2026-12-07): at 31 fps it can rule out the eyes and the motion, not the timing

**Read this section as half an answer.** The run was made at the null driver's 31 fps (nobody at the machine), which gives
every occlusion query a whole 32 ms to be ready: a cause that depends on the frame's timing cannot show at that rate. It was
run anyway; it should have waited for a fake headset that holds 90 Hz (the owner, 2026-12-07). The numbers below say only that
the PS VR2's eyes, picture size, IPD and a moving player do not by themselves pin the draws.

The owner asked whether the fake headset could behave more like the real one, with the head moving instead of only the stick.
`tools/make-walk-recording.py` gained `--eye-fovs`, `--ipd` and `--look-around YAW[:PITCH[:SWAY]]` (a player's looks, sway
and walking bob on top of any stick plan; 50f4a994). One run on the null driver (main 16eebc2e's build-trilogy, Save 4 at
Freedom's Progress, the frame wait on auto = early, as the PS VR2 ran), matched to the PS VR2 session: its picture size
3400x1912 (MELE2VR.ini RenderW/RenderH), its eye FOVs and SteamVR's 59 mm IPD (`vrserver.previous.txt`: `initial ipd: 59`).
Three motions, 2 rounds of a 20 s `tools/perf-probe.ps1` each (`%LOCALAPPDATA%\MEVR\perf\2026-12-07_09-4*-closer-*`, the run
folder `perf-regress\runs\20261207-094029-LE2-closer-fake`):

| motion (recording in `%LOCALAPPDATA%\MEVR\recordings`) | first eye's draws, median / p90 | whole frame, median | copies and quads |
|---|---|---|---|
| a full head turn in place (`psvr2-turn-in-place`) | 789 / 1583, 749 / 1573 | 2166, 2084 | 0.24 ms |
| the head alone: looks to 75 deg, 25 up and down, 0.3 m sway (`psvr2-head-only`) | 1476 / 1693, 1326 / 1670 | 3082, 2845 | 0.26 |
| a stick run with right-stick turns, the head looking around to 60 deg (`psvr2-stick-run-look`, `-Inputs`) | 1264 / 1735, 1110 / 1588 | 2681, 2469 | 0.24 |
| the real PS VR2, the owner running around the landing area (2026-12-06) | 4149 / 4483 | 8119 | 5.34 |

- The first eye culled normally under every motion. (The second eye's Umbra reads in the 10 s lever lines: 522-983 of
  630-1,080 a window unready under the turn, 33-286 of 116-437 while looking or running.) The PS VR2's pinned first eye
  did not come back with its eyes, size, IPD and a moving player.
- The PS VR2's 5.3 ms of "copies and quads" is not the picture's size either: the same 3400x1912 costs 0.24 ms here. It
  comes from the PS VR2's SteamVR path (its swapchains or compositor) [verify].
- What the fake still cannot copy: the runtime's timing. The run sat at 31 fps with the GPU at its idle clock (nobody at the
  machine: gotchas/fake-headset-thirty-fps-gpu-idle-clock), so every frame's queries had 20 ms to be ready; the PS VR2 ran
  82 fps with xrWaitFrame returning at once. And no real step moves Shepard yet (room-scale is designed, not built:
  docs/systems/hands-and-body.md), so "the head alone" is looks and small steps, not walking the room.
- So the cause sits in what only the real PS VR2 session had. A minute of it with the probe and its 10 s lever lines still
  settles it; a recording of that minute (`tools/record.ps1`) would let the fake replay its exact eyes and movement after.
- The test bed that could answer it offline is planned in research/125: our own SteamVR driver in driver direct mode, its
  vsync from a timer (the null driver is the only SteamVR display mode whose xrWaitFrame blocks and that needs the desktop).
- **Answered there the same day (research/125 section 7, gate C):** the same run on that driver at a true 90 Hz, with
  xrWaitFrame returning at once as on the PS VR2, culled normally. The first eye drew 693-1,399 (median), the whole frame
  1,891-2,880, the render thread worked 3.6-4.8 ms and the copies and quads took 0.12 ms. The PS VR2 had 4,149, 8,119,
  11.5 ms and 5.34 ms. So the timing is ruled out too; what is left is the hidden-area mesh, the compositor's pose path
  and a real PS VR2 minute.
- **Then with the head through SteamVR** (the driver playing each recording's head, the mod replaying only the hands):
  the same numbers (first eye 692-1,396, whole frame 1,922-2,891, 3.7-4.8 ms). The pose path is ruled out, and the
  hidden-area mesh by reading (nothing in `src/` asks for it). Left: SteamVR's own direct mode, the build of that night,
  and where the owner ran; a real PS VR2 minute (research/125 section 7).

The owner's question (2026-12-06): why is ME2 draw-bound on wired SteamVR headsets (PS VR2 on this PC; a Bigscreen Beyond
on the second PC: 20-25 ms SteamVR CPU frame time, 60 fps at 90 Hz) and fine on a Quest, and what would make it run well
on wired headsets. research/123 "The captures afterwards" has the real-headset captures this note starts from.

## What was measured

Real headsets, this PC (RTX 4090, i9-12900K), ME2 main e20ff8c9, 90 Hz, Freedom's Progress, `tools/perf-probe.ps1` 20 s:

| | PS VR2, SteamVR | Quest 3, VDXR | Quest 3, SteamVR |
|---|---|---|---|
| frame wait (auto) | early (a wired headset) | late (a streamed Meta headset) | late |
| frame rate | 82.5 fps | 89.9 | 89.9 |
| draws a frame, median | 8119 (never under 4352) | 3718 | 3968 |
| render thread work | 11.50 ms | 7.02 | 7.43 |
| Halcyon's hold before xrBeginFrame | 0.05 ms | 4.63 | 1.39 |
| xrWaitFrame, wall | 0.02 ms | 0.01 | 0.02 |

- The runtime is not the cause: the Quest gives the same numbers on VDXR and on SteamVR.
- The field of view is not the cause. The Bigscreen Beyond's is smaller than a Quest 3's and shows the same symptom. On
  the fake headset a PS VR2's eyes (from `recordings\fxr-psvr2-still-level.mevrrec`: each eye 61.5/43.4 deg out/in,
  53 up/down) draw 16-27% more than a Quest 3's (54/40, 44 up, 55 down), not twice.

Fake headset (SteamVR null driver), the same save and place (`tools/le2-halcyon-run/load.ps1`, Save 4), a full head turn
every 10 s replayed with each headset's eye FOVs (`make-look-recording.py --eye-fovs`, `perf-matrix.ps1 -Fovs`), 2 rounds
of 20 s per setting, no compilers. The machine sat at 31 fps (nobody in the headset: gotchas/fake-headset-thirty-fps-gpu-
idle-clock), so read the render work and the draws, not the rate. Matrices:
`%LOCALAPPDATA%\MEVR\sp-lane\matrix\20261206-235502-quest3-fov` and `...-235727-psvr2-fov`.

| eyes, `earlyFrameWait` | render work, median | over budget | draws median / p90 | 2nd eye's unready Umbra reads |
|---|---|---|---|---|
| Quest 3, 0 (late) | 10.26 ms [9.95..10.58] | 42.8% | 1950 / 7627 | 47,368 |
| Quest 3, 1 (early) | 4.17 [4.16..4.18] | 0.2% | 1697 / 3140 | 295 |
| PS VR2, 0 (late) | 10.00 [9.50..10.51] | 44.5% | 2477 / 8131 | 41,774 |
| PS VR2, 1 (early) | 4.49 [4.46..4.51] | 0.0% | 2022 / 3223 | 261 |

The late wait's signature on the fake headset is the PS VR2's on the real one: draws up to 8,100 and the render thread over
budget. research/94 §1 explains it: when the CPU starts the next frame while the GPU is still behind, the next frame's
occlusion reads spin on queries the GPU hasn't run, and the ones that time out count as visible and are drawn.

## The mechanism (code read; the real-headset half is [verify])

- Halcyon's ME2 present pacing, `PaceDisplayLockedAer` (`src/halcyon/le2/me2_xr.cpp`, about line 1734), holds each Present
  until one display period has passed since the last (Sleep(1), then a QPC spin). It is the 1.4-4.6 ms "hold" on the Quest.
- Under the early wait it stands down (`me2_xr.cpp` about line 2023, `[MEVR]`, research/22 T10): "a frame ME1's early wait
  ... already waited for ... was paced by the runtime's xrWaitFrame: the lock at one period stands down for it".
- On a wired SteamVR headset that assumption fails: SteamVR's xrWaitFrame returns at once (0.02 ms in the PS VR2 capture;
  research/22, PS VR2 2026-10-22: "xrWaitFrame itself still returns at once"; research/35: "SteamVR never paces us"). The
  throttle works through the GPU instead (the compositor holds it 4.9 ms after xrEndFrame under the early wait).
- So on a wired headset under the early wait nothing holds the render thread. It starts the next frame while the GPU still
  works on this one, the occlusion results aren't ready, and everything they would hide is drawn. 8,100 draws at about
  1.25 us each fill the 11.1 ms frame, frames miss, and SteamVR's GPU hold grows.
- On the fake headset the null driver's xrWaitFrame does block (27 ms a frame at 31 fps), so the early wait gives the GPU
  its whole lead there. That is why every measurement behind the early wait (research/94: Freedom's Progress render work 8.0
  -> 3.8 ms) shows a large gain that the PS VR2 did not get.
- [verify] The PS VR2 session's own 10 s lever lines (`#1 unrdy`, the second eye's unready reads) weren't kept: its log was
  overwritten by later launches. The next report from a wired headset carries them: the zip has `LE2MEVR.log`, and
  `perf/recent-frames.json` (research/123) has the frames.

And the late wait is no answer on SteamVR: on the PS VR2 it locked ME1 at 45 fps (research/22: the GPU held 13.5 ms after
each xrEndFrame), and the owner saw it stutter badly.

## What would make wired headsets run well, by cost

1. **Hold the render thread for the GPU under the early wait (small: Halcyon's frame loop plus a seam).** When the early
   xrWaitFrame returned without blocking (under about 1 ms), wait before the next frame starts until the previous frame's GPU
   work is done, bounded by one display period. The wait belongs *before* the early xrWaitFrame (at RunFrame's end, before
   `MevrSeams::EarlyFrameWait`'s wait), so the predicted display time it hands out stays fresh: the plain QPC lock between
   the wait and xrBeginFrame would age the prediction (why it stands down today). Two ways to know "the GPU is done":
   - a D3D11 event query (`D3D11_QUERY_EVENT`) issued right after the frame's last submission, polled with `GetData` (no
     flush), with Sleep(0)/yield;
   - or the simplest first cut: run `PaceDisplayLockedAer`'s one-period lock before the early wait instead of skipping it.
   Expected: the PS VR2 frame looks like the fake headset's early column (about 3,200 draws at p90, render work about 4-5
   ms). Risk: input latency rises by the hold (at most a period); it is what the Quest already runs with.
   Check: the 2x2 matrix above cannot show it (the null driver blocks). Use a wired headset at Freedom's Progress, the new
   mode against auto, `tools/perf-probe.ps1` 20 s each, and read the draws, `#1 unrdy`, the hold and the frame rate. The
   PS VR2 on this PC is enough; the Beyond confirms. One setting, off by default until the owner says otherwise.
2. **One-Draw on ME2 (large: docs/trilogy-plan.md T08, the session card of 2026-12-06).** The second eye replayed instead of
   rendered: "the only lever measured anywhere that halves the draws" (research/94 §5). Helps every headset, and it is what
   the Quest at 120 Hz (8.3 ms) needs too. Every LE2 address is found and verified (research/sequel-render-levers.md); four
   Halcyon changes and the host's wiring are left, and the replayed depth clears are its main unverified risk.
3. Not worth it on wired headsets: the field of view (16-27% of draws, not the doubling), the resolution (it moves the GPU,
   not the draws), `umbraQueryWait = 0` and `ue3QueryWait = 0` (more draws, research/94 §9), `minScreenRadiusPx` (lights
   vanish at 8 px), `umbraNeverHide` (more draws).

Untested ideas the repo already names that touch this: `frameLoop = full` on live runtimes (research/22), xrWaitFrame on
its own thread (research/22), the PS VR2 at 120 Hz with a 60 fps lock.

## Also checked in this run

The reports' frame timing (research/123) worked in the game: the menu's bug report on the fake headset wrote
`perf/recent-frames.json` into the zip and REPORT.md's "Frame rate" section judged "the frame waits outside the game"
(31 fps, the render thread 4.8 ms, 27 ms a frame in xrWaitFrame), which is right for the idle null driver.

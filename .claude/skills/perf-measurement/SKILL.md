---
name: perf-measurement
description: Measures VR frame time in the running game (ME1, ME2 or ME3) without a person and judges a performance change by same-pose numbers - a frame-breakdown capture that says whether the render thread, the GPU or the game thread sets the pace, an A/B of one [Performance] lever under a replayed head turn, a matrix of lever combinations with rounds and spread, a survey of heavy spots, the render thread's stacks in slow frames, the picture damage a lever does, and what fpsVR recorded in the player's own headset sessions. Use when a change might cost or save frame time, when choosing a lever's default (per game), when the owner reports stutter, half rate or a heavy place, or before claiming a performance gain.
---

# Measuring frame time (any game, fake headset)

**The owner's rule: same-pose numbers judge a change, not a headset impression.** Every claim of a gain is two captures of
the same place under the same replayed head motion, alternated in rounds so scene drift shows as spread, not as a difference.
Background: research/22 (LE1's frame), research/35 (the measuring loop, attempts 40-46), research/32/37 (the levers),
research/sequel-render-levers.md "Performance research" (ME2/ME3, per-game defaults).

## Which tool answers which question

| Question | Tool |
|---|---|
| Who sets the pace: render thread, GPU or game thread? | `tools/perf-probe.ps1 [-Seconds 20 -Delay s -Tag x]`, then `python tools/perf-probe.py --latest` (or a `-probe.json` path; `--all` every frame) |
| One lever, A against B | `tools/measure-levers.ps1 -Key <k> -Values 0,1 -Rounds 2 -Seconds 10 [-Game LE2] [-Recording <rec>] [-Inputs] [-Section Sights]` (loops a replay around `perf-ab.ps1`); `tools/perf-ab.ps1 -Key <k> -Values 0,1 -Rounds 3` with the view already held still or replayed |
| Several levers together, with rounds and spread | `tools/perf-matrix.ps1 -Game LE2 -Tag fp -Combos 'perEyeViewState=1;umbraQueryWait=1','perEyeViewState=1;umbraQueryWait=0' [-Rounds 2] [-Seconds 20] [-Snapshots 2]`; it runs `tools/perf-matrix.py <entries.json> --log <log copy>` itself |
| The render levers' own 10 s lines (each eye's scene render, Umbra's parts, query reads) | `python tools/perf-levers-log.py <log> [--from HH:MM:SS --to HH:MM:SS] [--last N]` |
| Where is a place heavy? | `tools/console.ps1 "mevr density 2000"` / `"mevr crowd 1000"` / `"mevr loc"` for places, then `tools/spot-survey.ps1 -Spots "-31000 145000 900", "-33000 147000 400" [-Seconds 6] [-Tag x]` (a fourth word: a streaming volume to touch first, `mevr stream list`) |
| Where does the render thread's time go? | `tools/sample-render-thread.ps1 [-Seconds 20] [-Under 0x76EE20] [-Game LE2 -Top 40]`; regroup or drill with `python -I tools/stack-functions.py <raw.txt> --under <RVA> --game LE2` |
| What makes the slow frames slow? | `tools/perf-spike-stacks.ps1 -Game LE2 -Seconds 15 [-Percentile 90]` (+ `perf-spike-stacks.py`) |
| Does the lever damage the picture? | world paused, head held still, two snapshots per value, `python tools/perf-picture-diff.py <a-left.png> <b-left.png> --out diff.png` |
| Does the second eye's replay match the engine's own? (sharePass) | `tools/eye-diff.ps1 [-Tag x]` (LE1; run it before trusting a replay lever's numbers) |
| Whole-GPU load next to the game | `tools/perf-monitor.ps1 [-ProcessName MassEffect2]` (nvidia-smi + busiest thread; prints medians at exit) |
| What did the player's real headset show? | `python tools/fpsvr-session.py` (sessions, newest first), `python tools/fpsvr-session.py 0` (one in full); its CPU frametime is the probe's `poses -> submit, wall` row |
| Halcyon's fps per VR/flat stretch (LE1) | `python tools/perf-summary.py [--session N]` (`[GPU] avgMs` there is the frame interval, not GPU busy time) |

`sample-render-thread.ps1` and `perf-spike-stacks.ps1` need `mevr-stack-sampler`:
`cmake --build build --config Release --target mevr-stack-sampler`.

## The measuring loop

1. **One game run at a time.** `tools/le2-halcyon-run/run-lock.ps1 -Status`, then `-Take -Holder <session> -Note perf` and
   `-Release -Holder <session>` at the end (an LE1 run through `tools/fake-headset-session.ps1` does not take it: take it by hand around the run; ME2/ME3
   runs through `prep.ps1`/`restore.ps1`). Back up saves before a run (skill `fake-headset-run` does it for you).
2. **Fake headset:** `tools/fake-headset.ps1 -On` (null driver at 90 Hz, period 11.11 ms; `-Off` gives the real headset back).
   For timing, `-Driver mevrfake -HeadsetProfile psvr2` (our driver, research/125; build the CMake target `mevr-fake-headset`
   first; `prep.ps1 -FakeDriver mevrfake`): 90 Hz with nobody at the machine while the frame fits the period. A frame past
   the period runs at 45 fps there (driver direct mode), where a real wired headset runs it free; no driver setting changes
   that. The test bed itself: `mevr-pace-probe` (`tools/pace-probe`, no game). **The wired headsets' unready occlusion reads:**
   `-GpuLoadMs 5` (`prep.ps1 -FakeGpuLoadMs 5`) holds the GPU at each present as a wired headset's runtime does
   and matches the real PS VR2's draws on a fresh load (research/125 7b; not the pinned state of 2026-12-06); alternate it
   live with `tools/fake-headset.ps1 -SetGpuLoadMs 0|5` (research/125 "Late frames").
   Launch with `tools/launch-game.ps1 -Steam` (or inside `tools/fake-headset-session.ps1`), reach gameplay.
3. **The players' build reads no request files** unless `[Debug] requests = 1` is in its settings (`ASI\<GAME>MEVR.ini`):
   set it when measuring a `build-mono` deploy. Development (hot-reload) builds read them always.
4. **A replayed head turn so every direction counts:** `python tools/make-look-recording.py %LOCALAPPDATA%\MEVR\recordings\look-10s.mevrrec 10`
   (a full turn every 10 s: each 10 s levers window is one whole turn). `perf-matrix.ps1` makes and loops it by default;
   for `perf-ab.ps1` loop it yourself: `tools/replay.ps1 -Path <rec> -Loop` ... `tools/replay.ps1 -Stop`. A still view hides
   occlusion and draw-count effects. `-Inputs` (measure-levers) replays walking and shooting too.
5. **Same pose:** the same place every capture (`set SFXPawn_Player Location (X=..,Y=..,Z=..)` after `god`/`ghost`, or the
   spot survey), the same save. `tools/console.ps1 pause` freezes the world but keeps rendering (the replay still moves the view).
6. **A quiet machine:** no `cl`, `link`, MSBuild, `ctest` or `mevr-tests` during a capture. `perf-matrix.ps1` records them
   per capture (`compilers`); a capture with any is not a timing. Builds while a game runs: Idle priority, half the cores
   (CLAUDE.md "Build", docs/systems/build.md).
7. **Read the right number.** At 90 Hz a frame that fits is presented at 11.1 ms, so a frame-interval median of 11.1-11.3
   cannot show a further gain (and with nobody at the machine the null driver sits at about 31 fps with the GPU at its P3
   clock, `mevrfake` does not: docs/knowledge/gotchas/fake-headset-thirty-fps-gpu-idle-clock.md; log `nvidia-smi` clocks beside the run and compare
   GPU spans only within one stretch): compare the render thread's work (busy without the XR waits), the GPU span, the share of frames
   over the period (`over %`), p90 and p99, and the levers' per-render ms. Busy much less than wall = waiting, not working.
8. **Picture check** for any lever that culls or replays: pause, `python tools/make-look-recording.py <file> 10 --yaw <deg>`
   looped, `tools/snapshot.ps1 -Delay 2 -Tag a` per value, then `perf-picture-diff.py`. The same setting's two snapshots differ
   in 0.000% of pixels, so every difference is the lever's.

## Levers and settings

- The `[Performance]` keys (`sharePass`, `umbraQueryWait`, `perEyeViewState`, `keepBoundShaderStates`, `minScreenRadiusPx`,
  ...) are per game (`[Performance.LE2]` in the shared `%LOCALAPPDATA%\MEVR\settings.ini`; the tools write the game's
  `ASI\<GAME>MEVR.ini`, which the host takes within a couple of seconds). `perf-ab.ps1`/`perf-matrix.ps1` put every key back
  as it was; another section: `-Section Sights` or `Section.key=v` in a combo (`SystemSettings.DynamicShadows=True`).
- A sequel's default for a lever is one line in its `kLayout` (`plugin/RenderLeversTable.hpp`) and **the owner's call**:
  bring the numbers, don't change it.
- The probe's files: `%LOCALAPPDATA%\MEVR\perf\<stamp>[-tag]-frames.csv`, `-ticks.csv`, `-probe.json` (written last). The
  first and last frames include a GPU drain (the clock sync). Matrix runs: `%LOCALAPPDATA%\MEVR\sp-lane\matrix\<stamp>-<tag>\`.
  Run data and captures never go in the repository.

## Reporting

Give the median with the spread [lowest..highest round], p90/p99, `over %`, the draws, the place, the save, the recording,
the build hash and the compilers count. Say which thread sets the pace before and after. A change is real only if its
difference is larger than the spread of two rounds of the same setting (about 0.3 ms with the 10 s turn).

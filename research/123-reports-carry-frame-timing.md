<!-- SPDX-License-Identifier: MIT -->
# 123. Bug reports carry their last 30 s of frame timing (2026-12-06)

## Why

The owner's 0.5.2 report from a second PC (RTX 5090, SteamVR with a lighthouse headset at 90 Hz, Mass Effect 2 at Freedom's
Progress) said the game was unusable: SteamVR's CPU frame time was "absurd", and even our menu was laggy. The zip held the
logs and settings, but nothing that said who set the pace. It took an hour of inference to get this far:

- Halcyon's ME2 `[PERF]` line (present to present): `avg=16.7ms max=18.7ms`, a steady 60 fps against 90 Hz; the mod's
  heartbeat 56.9 and 59.7 fps.
- The render levers' per-render times: 1.57 and 1.30 ms per eye. That looked like a render thread mostly waiting; it was a
  wrong inference: those lines time only part of each eye's render (see "The captures afterwards").
- ME1 on the same PC ran at 90 (`[PRESENTHZ]`).
- Ruled out from the files: BIOEngine.ini's `SmoothFrameRate` cap (the owner checked: off on that PC), upstream's desktop
  mirror cap (`[MIRRORTHROTTLE]`, active: the streamer view was off), the SteamVR smoothing switch (it only writes
  `motionSmoothingOverride`). SteamVR's half-rate lock (research/22 finding 1) gives 45 at 90 Hz, not 60.
- Still open: what held it at 60. The report could not say, and the menu's 20 s frame-breakdown capture was greyed out on
  ME2 and ME3 and had to be taken before the report anyway.

So every report now carries the frames before it, with a verdict, whatever the game and with nothing to switch on.

## What was built

- `core/vr/RecentFrames` (pure, `tests/Main.cpp` `TestRecentFrames`): two fixed rings (8192 frames, 8192 ticks), `Summarize`
  over the last 30 s, `Judge` and the file's JSON.
  - Per frame (xrEndFrame's return to the next one's, on the submitting thread): the interval, the display period xrWaitFrame
    handed out, the wall time in xrWaitFrame (its own and, with the early wait, the next frame's) and in xrEndFrame, and
    the thread's own CPU time (`QueryThreadCycleTime` against `__rdtsc` over the same span).
  - Per engine tick: the interval, the engine's own tick and the whole hook (engine and ours).
- `Judge`, in this order:
  1. under 30 frames or 1 s: **no frames** (a load, the flat front end, the headset asleep);
  2. at least 95% of the headset's rate and under 5% of frames over 1.5 periods: **full rate**;
  3. half the frames or more handed a period of 1.5 headset periods or more: **the runtime throttled** (the headset's
     period is the 5th percentile of the periods handed out);
  4. the render thread's median CPU time at 85% of the median interval or more: **the render thread** (its own work, or a
     driver spinning for a held GPU: research/22's first measurement saw the latter, so the sentence says so);
  5. the game thread's hook at 85% of its tick interval or more: **the game thread**;
  6. else **outside the game**: the GPU, the runtime's compositor, the desktop window or a frame limiter.
- `plugin/RecentFrames` (every host): fed by `plugin/PerfProbe`'s wrapped xrWaitFrame and xrEndFrame (each renderer's bridge
  installs them) and the engine tick hook's `perf::GameTickBegin` / `EngineTickBegin` / `EngineTickEnd` / `HostTickEnd`.
  Cost: three clock reads around each wrapped call, one ring write (an uncontended lock) a frame and a tick.
- `plugin/ReportRequest`: every report from the game (the menu's bug report and the Diagnostics page's Report) writes
  `%LOCALAPPDATA%\MEVR\reports\recent-frames.json` and logs `report: the last 30 s of frame timing: <verdict>`; the request
  names the file (`recentFrames`).
- MEVR Setup (`tools/setup/Main.cpp`, `install/Report`): the file goes into the zip as `perf/recent-frames.json` (then it is
  deleted); its verdict is REPORT.md's "Frame rate (the 30 s before the report)" section, a "Frame rate:" line of the issue
  summary, and `framesPace` / `framesVerdict` in the local inbox's `report.json`.

## What it does not do yet

- No GPU time: only the 20 s capture times the GPU. A render-thread verdict cannot tell its own work from a driver spin.
- No SteamVR side: the compositor's own frame timing (OpenVR `IVRCompositor::GetFrameTimings`: reprojected and dropped
  frames, the throttle level), `steamvr.vrsettings`' section for the game, the monitor's refresh rate and Windows HDR, and the
  game's `GamerSettings.ini` / `BIOEngine.ini` would have settled the 2026-12-06 report without asking the owner.
- The menu's "Measure frame timing" and the report's two toggles are still greyed out on ME2 and ME3 (`data-class-disabled="le2"`
  in `assets/menu/main.rml`; the measure button's code is `MEVR_MENU_LE1` only), though the sequels' hosts have the probe.

## The captures afterwards (2026-12-06, this PC, the owner playing; `tools/perf-probe.ps1` 20 s, main e20ff8c9)

| | PS VR2, SteamVR, Freedom's Progress | Quest 3, VDXR, Lazarus | Quest 3, VDXR, Freedom's Progress |
|---|---|---|---|
| eye image | 3400x1912 | 5232x2944 | 5232x2944 |
| frame interval, median | 12.12 ms (82.5 fps) | 11.12 / 11.11 ms (90) | 11.12 ms (90) |
| draws a frame, median (p90) | 8119 (8808), min 4352 | 3874 (8312) / 3649 (6016) | 3718 (7756) |
| render thread busy without the XR waits | 11.50 ms (p90 13.54) | 6.48 / 5.68 ms | 7.02 ms (p90 10.91) |
| game busy per draw (fit) | 1.25 us | 0.87 / 0.99 us | 0.99 us |
| GPU, whole frame | 11.63 ms (lags the CPU 1.5 ms: starved) | 10.36 / 10.59 ms | 11.00 ms (the pace) |
| Halcyon's hold before xrBeginFrame | 0.05 ms | 5.33 / 6.07 ms | 4.63 ms |
| poses -> submit (SteamVR's "CPU frame time") | 12.08 ms | 0.46 / 0.22 ms | 1.12 ms |

The levers were the same in every capture (sharePass 0, minScreenRadiusPx 4, umbraQueryWait 1...). On SteamVR the render thread
was draw-bound: both eyes are full engine renders on ME2 (no one-Draw: docs/trilogy-plan.md T08). On VDXR the same build at the
same map holds 90 with half the draws, the GPU setting the pace. Not separated yet: the runtime, the headset (field of view)
and where the player stood and looked. The open capture is the Quest through SteamVR at the same spot; the render thread's
stacks on VDXR (`tools/sample-render-thread.ps1 -Game LE2`) spread over the engine, nvwgf2umx and d3d11 with no hotspot.
An earlier fake-headset run under SteamVR at Freedom's Progress (the null driver, the replayed look turn) had a median of
1216 draws, so SteamVR alone does not double them. Continued in research/124 (its pacing mechanism withdrawn the
same night: the PS VR2 most likely faced a heavy view the whole capture; the render thread was draw-bound there, not unpaced).

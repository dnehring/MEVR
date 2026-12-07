---
type: Gotcha
title: The fake headset runs at 31 fps and the GPU at its idle clock while nobody is at the machine
description: With the user away, SteamVR's null driver paces every game at about a third of its 90 Hz and the GPU stays in P3 (about 705 MHz), so frame rates, missed-frame shares and GPU spans from an unattended run are not lab values; the late frame wait's GPU lag is then a whole period.
tags: [fake-headset, steamvr, performance, test-loop, perf-probe]
status: stable
timestamp: 2026-11-28T12:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-28T12:30:00Z }
bitten: [2026-11-09, 2026-11-13, 2026-11-28, 2026-12-06, 2026-12-07]
---

# Symptom

| where | words |
|---|---|
| `python tools/perf-probe.py` on any game | `frame interval median 32.6 ms (30.6 fps)`; `everything fits in one period ... yet frames take 2.9 periods: the runtime throttles the game (SteamVR's half-rate lock), or the wait holds it` |
| the same | `xrWaitFrame, wall 19-27 ms`, `held after xrEndFrame 23 ms`, `lag behind the CPU at the 1st eye 30 ms` (with the sequels' late wait) |
| `nvidia-smi --query-gpu=clocks.gr,pstate --format=csv` during the run | `705 MHz, P3` while the game renders |
| the `quest pacing: heartbeat` lines | about 306 frames a 10 s window |
| a perf lane's numbers | GPU spans 2-2.3x those of a run with the owner at the machine; the render thread's waits on GPU results longer |
| `python tools/perf-probe.py`, LE1 (2026-12-06, research/111 issue 7) | `frame interval 108.7-109.0 ms`: about 9 fps, every probe, early and late wait alike, in the evening with the owner away from the machine |

# Cause

Not fully debugged (the owner, 2026-11-13: likely the monitor asleep while nobody is at the machine). The null driver's
compositor presents through the desktop; with the user idle for hours it paces the session at a third of its 90 Hz, and the
GPU, about a third busy at that rate, never leaves its P3 state. Holding the display on from a script
(`SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED)`) did not bring 90 back (2026-11-28).

# Check

```powershell
python tools\perf-probe.py --latest            # the frame interval line
nvidia-smi --query-gpu=clocks.gr,utilization.gpu,pstate --format=csv -l 2   # during a capture
```

A frame interval at 32-33 ms with the render work far under it, and P3 clocks, is this.

Without a game (research/125 step 2): `tools\fake-headset.ps1 -On`, then `build\Release\mevr-pace-probe.exe --seconds 60
--cpu-ms 3 --gpu-ms 3 --runtime <SteamVR>\steamxr_win64.json`. With the desk idle 13-16 minutes it gave 29.4 fps with
**xrWaitFrame 30.5 ms**, the monitor on or off (2026-12-07).

# Fix in place

**Our own driver: `tools\fake-headset.ps1 -On -Driver mevrfake -HeadsetProfile psvr2`** (research/125, 2026-12-07). It runs
in driver direct mode with a timer for the vsync. With the desk idle and the monitor off it held 90.0 fps for 5 minutes at 3
and at 8 ms of GPU load (p99 11.5 ms, no frame over 1.5 periods, the GPU in P0 under the 8 ms load). **Its limit:** a frame
longer than the period is held in xrEndFrame and runs at 45 fps. The real PS VR2 and Beyond (SteamVR's own direct mode)
let such a frame run free (82.5 fps at 11.5 ms of work). So it is the test bed for frames that fit the period; a question
about late frames' pacing (ME2 on a wired headset, research/124) is not answered on it (research/125 section 7).

With the null driver (still `-Driver`'s default; the only SteamVR display mode that goes through the desktop): measure around it. Compare the render thread's work, the draws, `over %` (work alone past 11.11 ms), p90 and p99, and
GPU spans only within one stretch; never the frame rate or the missed-frame share. Log the GPU clock beside a performance run
(`nvidia-smi ... -l 2 -f <file>`) and say in the note that the numbers are from this state (research/94 section 2). A headset
check (fpsVR, the menu's "Measure frame timing") answers what 90 Hz does.

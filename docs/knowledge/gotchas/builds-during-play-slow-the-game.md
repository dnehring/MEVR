---
type: Gotcha
title: Another session's build while the owner plays slows the game more and more, whatever its priority
description: A build at Idle priority on every logical processor still takes the P-cores' SMT siblings, the cache and the turbo budget from the game; ME2 fell from 76 to 22 fps over three minutes, every step of the render thread slower with the same draws, and the owner took it for the map or a screen he had just opened. tools/build.ps1 holds builds to the E-cores while a game runs.
tags: [performance, build, cpu, owner-report]
status: stable
timestamp: 2026-12-10T21:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-10T21:00:00Z }
bitten: [2026-12-10]
---

# Symptom

| where | words |
|---|---|
| the owner's report from the game's menu (ME2, Biop_Nor, 2026-12-10 20:30) | "CPU frames ... going absolutely berserk", "CPU utilization is also very high", blamed on opening and closing the galaxy map and the private terminal |
| `LE2MEVR.log` `quest pacing: heartbeat frames=` | 90, then 76-84 fps on the Normandy, then 74, 63, 51, 42, 30, 22 fps a 10 s window: a slope, not a step |
| `render levers: last 60 s` | per scene render 3.6, 5.3, 7.5, 10.6, 13.4 ms; the Umbra resolve 0.76 to 2.59 ms with the same number of calls |
| Halcyon's `[UIGATE] calls=` | the draws a frame unchanged (4000-8000) |
| the report's frame capture | render thread 16-21 ms median, the game thread's tick 3.6-5.6 ms: the whole process slower |

# Cause

Two trees (`build-trilogy`, then `build`) built by `tools/build.ps1` at Idle priority, 4 projects x 8 compilers each, on all 24
logical processors of the dev machine's i9-12900K. Idle priority only orders the run queue: a compiler on a P-core's SMT
sibling still halves that core's throughput for the game's thread on it, and the shared cache, memory bandwidth and the
package's turbo budget aren't priorities. The frame rate fell exactly while the builds' outputs were written (20:28-20:34);
between the map's closing and the build's start it was 76 fps, as before the map.

# Check

```powershell
# build outputs written in the minutes the frame rate fell
Get-ChildItem build,build-trilogy -Recurse -File -Include *.obj,*.lib,*.dll | Where-Object { $_.LastWriteTime -ge '20:24' -and $_.LastWriteTime -le '20:35' } |
  Group-Object { '{0:HH:mm}' -f $_.LastWriteTime }
```

A frame-rate slope in the heartbeat lines with the same draws, every render step slower in proportion, and build outputs in
those minutes, is this. Check it before blaming the feature the owner had just used.

# Fix in place

`tools/build.ps1` (2026-12-10): while a game runs (or with `-Low`), the build runs at Idle priority **held to the efficiency
cores** (`Get-BuildCores`: the lowest efficiency class of the CPU sets, logical processors 16-23 here, mask FF0000; the upper
half on a CPU without E-cores) through `start /low /affinity`, which MSBuild, cl and link inherit; `--parallel 2` with a
compiler per E-core, and ctest the same. By hand: the command in docs/systems/build.md. A build that bypasses build.ps1
(play-latest.ps1, package-release.ps1, the qa scripts) still takes every core: run those with the game closed.

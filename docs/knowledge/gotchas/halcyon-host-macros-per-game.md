---
type: Gotcha
title: MEVR_WITH_HALCYON is ME1's host only; the sequels' hosts define MEVR_WITH_HALCYON_LE2 and _LE3
description: Code in a host file guarded by `#if defined(MEVR_WITH_HALCYON)` compiles out of ME2's and ME3's hosts without a warning, so a feature meant for every game does nothing on the sequels and a measurement of it measures nothing; guard with all three macros or ask plugin/Renderer's Capabilities().
tags: [build, sequels, host, preprocessor]
status: stable
timestamp: 2026-11-23T21:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-23T21:30:00Z }
bitten: [2026-11-23]
---

# Symptom

A host change for every game works on ME1 and does nothing on ME2 or ME3: no log line it prints once, the same numbers
with the feature on and off. On 2026-11-23 the streamer view's occlusion-wait skip (research/49 "The sequels' cost") was
built twice and measured twice on both sequels before anyone noticed: phase B (the new default) equalled phase C (the
control), 71 fps both, and the host never logged `render levers: the streamer view is capturing`.

# Cause

`CMakeLists.txt` gives ME1's host `MEVR_WITH_HALCYON` (with `MEVR_WITH_PERF_PROBE`); ME2's and ME3's Halcyon hosts get
`MEVR_WITH_HALCYON_LE2` and `MEVR_WITH_HALCYON_LE3` instead. Files shared by the three hosts (`plugin/RenderLevers.cpp`,
`plugin/TestLoop.cpp`, `plugin/ModLoader.cpp` ...) mix all three guards, and a new block copied next to an ME1-only one
inherits its guard.

# Check

```
grep -n "defined(MEVR_WITH_HALCYON)" src/plugin/<file>.cpp
```

For each hit inside new code: is it meant for ME1 alone? A one-time log line in the new path, then the sequel's log
(`<ME2|ME3>\Binaries\Win64\Logs\LE?MEVR.log`) after the run, tells at once.

# Fix in place

Guard shared code with `#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)`
(RenderLevers' `SpectatorSkipsQueryWait`), or ask `renderer::Capabilities()` (`plugin/Renderer.hpp`) where a behaviour
differs by renderer. Give every new cross-game path a log line that runs once, and look for it on each game.

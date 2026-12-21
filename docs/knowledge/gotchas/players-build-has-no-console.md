---
type: Gotcha
title: The players' build (build-mono) answers no console.request since 2026-12-18, so an LE1 session run on it never starts
description: Since 4ea3217b `build-mono` is configured with MEVR_DEV_TOOLS OFF, which compiles the console.request dispatcher out; tools/fake-headset-session.ps1 deploys build-mono by default and waits for a console answer, so the run ends "no player in the world after 180 s" with the game sitting at its title. Deploy the development tree instead (-BuildDir build).
tags: [fake-headset, build, test-loop, console]
status: stable
timestamp: 2026-12-20T23:10:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-20T23:10:00Z }
bitten: [2026-12-20]
---

# Symptom

`tools\fake-headset-session.ps1` (LE1) with its default `-BuildDir build-mono`:

    22:59:23 in the game:
    22:59:23 the run stopped: no player in the world after 180 s (see launch.log)

while `launch.log` says `READY: gameplay at ...` and the game is up. The run script's console lines get no answer.

# Cause

Commit 4ea3217b (2026-12-18, "gate MEVR_DEV_TOOLS") made `option(MEVR_DEV_TOOLS ... ${MEVR_HOT_RELOAD})`: the players' tree
(`-DMEVR_HOT_RELOAD=OFF`) builds without the console.request dispatcher. `[Debug] requests = 1` still turns the other request
files on (snapshot, record, replay, perf, eyediff), but not the console, and the session tool drives the game through it.

# Check

The run's `LE1MEVR.log`:

    dev channels: the developer request files (snapshot, record, replay, perf, eyediff (console.request compiled out)) are read

and `build-mono\CMakeCache.txt` has `MEVR_DEV_TOOLS:BOOL=OFF`.

# Fix in place

None in the tools yet. Run the session on the development tree: build `MEVR-LE1 MEVR-LE1-mod` in `build`, then
`tools\fake-headset-session.ps1 ... -BuildDir build`. To test the players' build itself, use a run that needs no console, or
configure a tree with `-DMEVR_HOT_RELOAD=OFF -DMEVR_DEV_TOOLS=ON`.

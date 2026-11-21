---
type: Gotcha
title: The players' build's request switch lives in the shared settings.ini, not in the game's ASI ini any more
description: A run on the players' (monolithic) build sends console, snapshot and replay requests that nobody answers: `[Debug] requests = 1` in ASI\LE1MEVR.ini is read no more since the settings moved to %LOCALAPPDATA%\MEVR\settings.ini; the switch goes in [Debug.LE1] there (tools/fake-headset-session.ps1 adds it for the run).
tags: [test-loop, settings, fake-headset, tools]
status: stable
timestamp: 2026-11-21T12:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-21T12:00:00Z }
bitten: [2026-11-21]
---

# Symptom

A `tools/fake-headset-session.ps1` run on `build-mono` (or on any installed players' build) launches, the game reaches gameplay,
and every `tools/console.ps1` line answers `No result within 10 s (is the game running, with a player, and the mod loaded?)`;
`game-watch` adds `its host hasn't reported the world yet (no "world" in testloop.status: ... a players' build without [Debug]
requests = 1)`. The session tool's own check passed: `ASI\LE1MEVR.ini` has `requests = 1`.

# Cause

The players' build reads the request files only with `[Debug] requests = 1` (`core/DevChannels`, read every 2 s from the settings
file in use). Since 2026-11-18 (research/25 section 20) that file is `%LOCALAPPDATA%\MEVR\settings.ini`; the game's old
`ASI\LE1MEVR.ini` was taken into it once and marked `[Settings] shared = 1`, and is not read again. `[Debug]` is a per-game
section, so the switch belongs in `[Debug.LE1]` of the shared file. The session tool still checked the old ini.

# Fastest check

`Select-String "$env:LOCALAPPDATA\MEVR\settings.ini" -Pattern '^\[Debug|^\s*requests'`: no `requests=1` under `[Debug]` or
`[Debug.LE1]`, no answers.

# Fix in place

`tools/fake-headset-session.ps1` (2026-11-21) adds `requests=1` under `[Debug.LE1]` after it backed up `settings.ini` for the run
(its put-back restores the file). By hand: add the line there; the build picks it up within 2 s, no restart.

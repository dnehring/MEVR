---
type: Gotcha
title: A sequel run reads only its own ASI ini, so a setting put in settings.ini never reaches the game (the Hammerhead's cockpit stayed off)
description: tools/le2-halcyon-run's prep writes [Debug] shared = 0 into Win64\ASI\LE2MEVR.ini, so the host and the mod read that small file alone; a key added to %LOCALAPPDATA%\MEVR\settings.ini during a run does nothing. The Hammerhead's cockpit, off unless [Experimental] HammerheadFirstPerson = 1, never attached; prep -HammerheadCockpit now writes it.
tags: [test-loop, sequel-run, settings, le2, hammerhead]
status: stable
timestamp: 2026-12-17T00:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-17T00:00:00Z }
bitten: [2026-12-16]
---

# Symptom

| where | words |
|---|---|
| the view in a Hammerhead run (`BioP_N7DriveBy`, game mode 4, `SFXVehicleHover_Content_DLC_00_Shared` the pawn) | the chase camera behind the vehicle, never the cockpit, whatever `settings.ini` says |
| `%LOCALAPPDATA%\MELE2VR\MELE2VR_Log.txt` | no `[MEVR] Firewalker cockpit attached` line; since 2026-12-17 `[MEVR] Firewalker cockpit not attached: the setting is off ([Experimental] HammerheadFirstPerson)` |
| `mevr hhscope status` | `the cockpit isn't drawn` |
| the mod's log at launch | `settings: [Debug] shared = 0 in ...\ASI\LE2MEVR.ini: this session uses that file a...` |

One evening's Hammerhead zoom check (2026-12-16) ran from the chase view and a v055 against v056 relaunch was spent before
the cause showed; `[Experimental.LE2] HammerheadFirstPerson=1` and an added `[Experimental]` block in `settings.ini` changed
nothing.

# Cause

`tools/le2-halcyon-run/prep.ps1` writes `Win64\ASI\<GAME>MEVR.ini` with `[Debug] shared = 0` (research/25 section 20): the run
reads that file alone, the code's defaults and the few keys prep puts there, and nothing reaches the player's shared file. Since
2026-11-28 (c17777c9) the Hammerhead drives from the chase camera unless `[Experimental] HammerheadFirstPerson = 1`; the owner's
`settings.ini` has it, a run's file did not. The Hammerhead cockpit validations up to v050 (2026-11-26) predate that default.

# Check

The mod log's `settings:` line names the file in use. For the cockpit, the host's gate line in `MELE2VR_Log.txt` (above) names the
gate that holds it.

# Fix in place

`prep.ps1 -HammerheadCockpit` (LE2 only) writes `[Experimental] HammerheadFirstPerson = 1` into the run's file. Within an open
stretch, append a key to the run's `Win64\ASI\LE2MEVR.ini` (the restore puts the file back); the host re-reads it every second.
Any other setting a run needs goes the same way, never into `settings.ini`. The host logs why the cockpit is not attached when
the reason changes (`src/halcyon/le2/engine_probe.cpp` `NoteCabinGate`).

# Citations

- [The Hammerhead's gun-camera zoom](../../systems/mako.md#the-hammerheads-gun-camera-zoom).
- [tools/le2-halcyon-run/prep.ps1](../../../tools/le2-halcyon-run/prep.ps1), [The shared settings file](../../systems/settings-file.md).

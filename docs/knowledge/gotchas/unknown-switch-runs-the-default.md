---
type: Gotcha
title: A run script without CmdletBinding swallows an unknown switch and runs its default, a game run
description: tools/scene-check.ps1 -Help (no such switch) ran the default, every game's check; ME1 launched on the fake headset and the caller's stop killed the driver before its finally, leaving the deploy, the fake headset and the lock behind; a script that can start a game must carry [CmdletBinding()] so a mistyped switch is refused
tags: [tooling, test-loop, powershell]
status: stable
timestamp: 2026-12-06T12:20:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-06T12:20:00Z }
bitten: [2026-12-06]
---

# Symptom

A command meant to print a script's usage (`tools\scene-check.ps1 -Help`) printed the change list instead ("LE1: full (changes since
...)") and went on: a fake-headset session folder appeared (`sessions\<stamp>-audit`), ME1 started, and the lock read `held by
'scene-check'`. Stopping the calling shell killed the script's PowerShell before its `finally`, so ME1 stayed up on the fake headset
with the run's deploy in its ASI folder and the lock held with no restore command.

# Cause

A PowerShell script whose `param()` block has no `[CmdletBinding()]` accepts any unknown `-Name` into `$args` without a word. With
no recognised switch, scene-check.ps1 does its default: what the change calls for on every game, which here was a full set.

# Check

`Get-CimInstance Win32_Process -Filter "Name='powershell.exe'"`: no scene-check or fake-headset-session process left, only
`run-watchdog.ps1 -Holder scene-check`; the lock file's `restore` is empty (so the watchdog will stop the game but put nothing back).

# Fix in place

scene-check.ps1 carries `[CmdletBinding()]` (2026-12-06): `-Help` is refused ("A parameter cannot be found"). Read a script's header
for its usage (`Read` the first lines), never call it with a guessed `-Help`. Recovering a killed ME1 session:
`tools\fake-headset-session.ps1 -Restore %LOCALAPPDATA%\MEVR\sessions\<stamp>-audit` (it quits the game, turns the fake headset off,
puts back the saves, inis, settings.ini and the installed build), then `run-lock.ps1 -Release -Holder scene-check`.

# Citations

- `tools/scene-check.ps1` (its header), `tools/fake-headset-session.ps1` (`-Restore`), `tools/le2-halcyon-run/run-watchdog.ps1`.

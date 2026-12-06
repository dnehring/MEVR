---
type: Gotcha
title: The tests start a fake MassEffectLauncher.exe, and a launch running then refuses to adopt the game
description: ctest's mevr-setup-updates (tools/setup/test-updates.py) runs a copy named MassEffectLauncher.exe from a %TEMP%\mevr-updates-* fake game; launch.ps1 scanning for the launcher at that moment stops with "Unexpected live process; not adopted" and leaves the real game running unowned until the watchdog ends it; don't run the tests while a stretch launches
tags: [test-loop, tooling, sequel-run]
status: stable
timestamp: 2026-12-06T11:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-06T11:30:00Z }
bitten: [2026-12-06]
---

# Symptom

`launch.ps1` (ME2 or ME3) stops right after the launch with `Unexpected live process; not adopted (pid=... path='C:\Users\...\AppData\
Local\Temp\mevr-updates-xxxx\game\Mass Effect Legendary Edition\Game\Launcher\MassEffectLauncher.exe' ...; expectedPath=...steamapps...)`.
`finish.ps1` then refuses to stop the game ("Unowned or changed process") and the restore waits ("A game is running"): the session
and the lock stay open with the real game running.

# Cause

`tools/setup/test-updates.py` (ctest `mevr-setup-updates`, part of `tools/build.ps1 -Test`) builds a disposable game folder and
runs a process named `MassEffectLauncher.exe` from it to test that the updater waits for the game's launcher. The launch's
adoption (`session-common.ps1` `Step-RunAdoption`) sees every live process of that name and refuses a foreign one.

# Check

The refused path is under `%TEMP%\mevr-updates-*`, and a `build.ps1 -Test` (or ctest) was running at that minute.

# Fix in place

None in the tools yet: don't run the test suite while a stretch is between `prep.ps1` and the game's adoption (build at will;
test before the take or after the launch line). If it happened, leave the game alone: the lock's watchdog stops it after 10
minutes with no world drawn and restores; then run the stretch again.

# Citations

- `tools/setup/test-updates.py` (the fake launcher), `tools/le2-halcyon-run/launch.ps1` (adoption).

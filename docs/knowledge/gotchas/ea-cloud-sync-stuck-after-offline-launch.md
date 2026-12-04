---
type: Gotcha
title: A launch while the EA app is offline leaves its cloud sync stuck, and every later launch queues behind it
description: Steam's launch reached the EA app before it was online; its pre-launch cloud sync failed with ConnectionError and the app's launch state machine stayed in cloudSyncBefore, so every later launch logged "Add game" and never started the game until the EA app was restarted.
tags: [launch, ea-app, steam, test-loop]
status: stable
timestamp: 2026-12-04T13:35:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-04T13:35:00Z }
bitten: [2026-12-04]
---

# Symptom

| where | words |
|---|---|
| `tools/le2-halcyon-run/launch.ps1` (ME3, three tries in a row) | `Asked Steam for LE3 at ...`, then `No MassEffect3 within 240 seconds; keep the session locked and inspect it` |
| processes after the timeout | `EASteamLauncher` and `EASteamAuthHelper` from the launch still alive; no `MassEffectLauncher`, no `MassEffect3` |
| the EA app's window | nothing visible on the desktop (its cloud-sync error waits in the app, not as a dialog in front) |

# Cause

The EA app had just been restarted and spent about six minutes offline. A launch in that window ran the app's pre-launch
cloud sync (`ProcessCoordinator::FsmHost::doSyncSaveDataBeforeGameOpen`), which failed with `ConnectionError`. The app's
process coordinator then stayed in its `cloudSyncBefore` state, waiting for the player to answer the failure. When the
launcher was killed, the log said `EASteamLauncher.exe disconnected: currentState[cloudSyncBefore]`. Later launches, with
the app online and authenticated, were approved (`Launch request approved`, `Successful launch`) and logged
`ProcessCoordinator::handleLaunchGame ... [GAME] Add game`. They then never reached `Processing launch request` or a
cloud sync, because the coordinator was still busy with the dead launch.

# Check

In `%LOCALAPPDATA%\Electronic Arts\EA Desktop\Logs\EADesktop.log` (UTC timestamps), for the EA app's current PID:

```powershell
Select-String -Path "$env:LOCALAPPDATA\Electronic Arts\EA Desktop\Logs\EADesktop.log" -Pattern 'ProcessCoordinator' | Select-Object -Last 8
```

A healthy launch reads `Processing launch request`, `Cloud Sync entry point pre game launch`, `Cloud sync completed
successfully`. A stuck one shows `Cloud sync failed to complete ... error [ConnectionError]` or `currentState[cloudSyncBefore]`,
and the newest launch only shows `Add game`.

# Fix

Restart the EA app once it can be online, outside our job object, and launch only after it reports authenticated:

```powershell
Get-Process EASteamLauncher,EASteamAuthHelper,EADesktop,EALocalHostSvc -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Process explorer.exe -ArgumentList '"C:\Program Files\Electronic Arts\EA Desktop\EA Desktop\EADesktop.exe"'
# wait for 'DesktopFSM[authenticated]' from the new PID in EADesktop.log, then launch.ps1 again
```

Starting it through Explorer keeps it out of the shell's job ([ea-launcher-in-a-job-object](ea-launcher-in-a-job-object.md)).
On 2026-12-04 the restarted app was authenticated within 5 s and the next launch went through. Don't launch into an EA app
that has just started and isn't yet authenticated: wait for the line first.

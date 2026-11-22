---
type: Workstream
title: Release and the installed build
description: The 0.4.0 release, the players' build installed on this machine's three games through MEVR Setup (a patch of 0.4.0), what the owner sees of later landings, and the open install findings.
tags: [release, installer, setup, process]
status: draft
timestamp: 2026-11-22T15:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-22T15:00:00Z }
---

# The owner's request (2026-11-21)

"I want to commit everything we have and 'install' the mod so it behaves similar to everyone else, though we'd be on a patch of
the recent release I assume." Then "Reinstall now" after the hand fix.

# State

- 0.4.0 was cut 2026-11-20 (8d630b37); CHANGELOG entries since go under "## Unreleased" (never edit 0.4.0's entry).
- **Installed on ME1, ME2 and ME3: 0.4.0+031e2d324a** (lane INST1, `tools/package-release.ps1 -Games LE1,LE2,LE3 -Zip`, then
  `MEVR-Setup.exe --install --for LE1|LE2|LE3`, as a player does). The backup of the development deploys from before:
  `%LOCALAPPDATA%\MEVR\install-backup-2026-11-22_08-45-36`. The owner's settings.ini and calibration.ini unchanged, 45 saves
  unchanged.
- **Landed since and not installed:** FPC9's formation and the clouds fix (56728be3), remote shots on the 3D screen
  (d90d0d1e). The owner sees them only after a re-package and reinstall.
- After the 2026-11-22 stop, ME1's ASI folder was put back to 0.4.0+031e2d324a (121 files, every hash equal); ME2 and ME3
  were not touched by the stopped lanes.

# Known findings

- MEVR Setup's `--launch` fails on a stale `HKCU\Software\Valve\Steam\ActiveProcess\pid` (`src/install/Launch.cpp`
  SteamRunning): fix offered, not done.
- The 0.4.0 package's `cockpit.txt` lacked the auto-turret switch lines; fixed in new packages; a 0.4.1 was offered.
- Development leftovers in the game folders (`LE2MEVR.modpath`, `LE3MEVR.modpath`, `*_mod.dll`) are ignored by the players'
  build; an uninstall on ME2/ME3 would put the development hosts back from Setup's backups.

# Citations

- [research/33](../../../research/33-installer.md); [docs/release-checklist.md](../../../docs/release-checklist.md); [CHANGELOG.md](../../../CHANGELOG.md).

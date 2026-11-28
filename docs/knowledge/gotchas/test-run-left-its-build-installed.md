---
type: Gotcha
title: An ME1 test run left its own build installed in the owner's game
description: tools/fake-headset-session.ps1 deployed the lane's build into the owner's ME1 and put back only the saves and the inis, so after the run the owner's game ran a branch build (mevr-status "NOT on main (a branch build)", "-dirty"); since 2026-11-28 the session keeps the installed build's files and puts them back.
tags: [fake-headset, deploy, test-loop, me1, install]
status: stable
timestamp: 2026-11-28T15:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-28T15:00:00Z }
bitten: [2026-11-28, 2026-11-28]
---

# Symptom

| where | words |
|---|---|
| `tools\mevr-status.ps1` after a lane's ME1 run | `le1: 0.4.1+e0943cd834-dirty, installed 63 min ago, NOT on main (a branch build)` |
| a lane's report | "The ME1 session installed my branch build"; "the lane restored ME1's ASI folder by hand (fake-headset-session.ps1 doesn't put the deployed ASI back)" |
| the session's `backup\ASI` | only `LE1MEVR.ini`, `MELEVR.ini`: no copy of the binary that was replaced |

# Cause

`tools/fake-headset-session.ps1` runs `deploy-asi.ps1 -Game LE1` into the owner's install (the only ME1 there is) and its
`Put-Back` restored the saves, the ASI folder's inis and the shared settings, never the host, the mod, their PDBs, the
`.modpath`, the menu or the voice DLL the deploy replaced. The skill's landing step then said to deploy main's build, which is an
install the owner didn't ask for. Lane BETA8 put the folder back by hand; lane BETA10 didn't, and the old binary was gone.

# Check

```powershell
powershell -NoProfile -File tools\mevr-status.ps1     # the le1: line before and after the run
Get-ChildItem "$env:LOCALAPPDATA\MEVR\sessions\<run>\backup\installed"   # the kept build (since the fix)
```

# Fix in place

`tools/installed-build.ps1` (`Save-InstalledBuild`, `Restore-InstalledBuild`; ctest `mevr-installed-build`): the session keeps
what `deploy-asi.ps1` writes (the ASI folder's own files, `fonts\`, `menu\`, `audio\`, `voice\` itself; not the inis, the voice
models or the installer's `MEVR-backup\` and `cockpit\`) in `backup\installed` before the deploy, and after the game quit puts
changed files back and moves files the deploy added to `made-by-the-deploy` (never deleted). `-Restore <session>` does the same
for a run stopped half way. The skill `fake-headset-run` installs nothing after a landing unless the owner asked
(`tools/play-latest.ps1`).

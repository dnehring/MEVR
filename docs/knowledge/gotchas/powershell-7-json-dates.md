---
type: Gotcha
title: PowerShell 7.5+ reads a session file's times back as dates, and the sequel runner refuses its own processes
description: Under pwsh 7.5+ ConvertFrom-Json turns an ISO time string into a DateTime of Kind Utc; tools/le2-halcyon-run compares those values as strings or re-parses them, so launch.ps1 refuses the SteamVR helpers it just started. Run the runner under Windows PowerShell 5.1.
tags: [tooling, powershell, game-runs]
status: stable
timestamp: 2026-12-21T03:10:00Z
bitten: [2026-12-20, 2026-12-21]
generated: { by: claude-code, at: 2026-12-21T03:10:00Z }
---

# Symptom

`launch.ps1 -Game LE3 -RendererPreview` after a clean `prep.ps1` fails with one of these:

- `Unexpected live process; not adopted (pid=... vrcompositor.exe startedUtc='02:54...Z'; ... requestedUtc='09:54...Z')`:
  the requested time is later than the real one by the time zone's offset.
- On a retry: `Unowned or changed process: refusing to stop it`.

SteamVR is left running from the first attempt.

# Cause

Since PowerShell 7.5, `ConvertFrom-Json` returns an ISO 8601 string as a `DateTime` of Kind `Utc`. Windows PowerShell
5.1 returns the string. The runner was written against 5.1:

- `[DateTime]::Parse($open.previewStartedUtc)` converts that `DateTime` to text without its kind. `ToUniversalTime()`
  then shifts it a second time.
- `$process.StartTime....ToString('o') -ne $recorded.startedUtc` compares an ISO string with a `DateTime`, so it never
  matches.

The two re-parses were fixed on 2026-12-20 (`ConvertTo-RunUtc` in `session-common.ps1`, used by `restore.ps1` too). On
2026-12-21 the string comparisons bit (`Unowned or changed process: refusing to stop it`) and were fixed as well: the process
checks compare `ConvertTo-RunUtcText`, which gives the same text for either type (`test-session.ps1` reads a record back
through JSON). There are about 90 `ConvertFrom-Json` reads in `tools/le2-halcyon-run`; the others were not checked.

# Check

`$PSVersionTable.PSVersion` in the shell that runs the scripts. Claude's PowerShell tool is pwsh 7.7.

# Fix

Run every runner script through Windows PowerShell 5.1:
`powershell -NoProfile -ExecutionPolicy Bypass -File tools/le2-halcyon-run/launch.ps1 -Holder <you> ...`. Do the same for
prep, load, finish, console.ps1 and snapshot.ps1 within one stretch. A prep made under pwsh is fine: the session file holds
plain strings. After a refused launch, `finish.ps1` under 5.1 stops the SteamVR it started and restores.

# Citations

[1] [tools/le2-halcyon-run/session-common.ps1](../../../tools/le2-halcyon-run/session-common.ps1), `ConvertTo-RunUtc`
and `Assert-RunProcess`.

---
type: Gotcha
title: A log line's JSON with two keys that differ only in case can't be read by Windows PowerShell, and a runner that swallows the error loses the measurement
description: PowerShell 5.1's ConvertFrom-Json is case-insensitive and refuses "walkInGuards" next to "walkInGuardS"; tools/conversation-from-save.ps1 caught the error silently, so every ME1 scene's live audit (the hands, the body, the eyes) read "NOT MEASURED"; keys are linted now (ctest mevr-json-key-case) and the runner says UNREADABLE
tags: [powershell, json, audit, tools]
status: stable
timestamp: 2026-12-04T04:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-04T04:00:00Z }
bitten: [2026-12-03]
---

# Symptom

| When | Wording |
|---|---|
| 2026-12-03 (the ME1 audit set, 22 plays) | `NOT MEASURED: no conversation was shown in the world: the live rules never ran` under every scene of tools/audit-report.py's report, while the same run's stance records judged the same conversations in the world |

# Cause

Commit 8142e04e added a count `walkInGuards` and a duration `walkInGuardS` to the conversation summary (`convo: summary {...}`,
`game/ConversationContinuityLe1.inc` and `game/SequelContinuity.inc`). JSON allows both; Windows PowerShell 5.1's `ConvertFrom-Json`
compares keys without case and throws ("the duplicated keys 'walkInGuards' and 'walkInGuardS'"). `tools/conversation-from-save.ps1`
read each summary inside `try { ... } catch { }`, so the scene's record had no summaries and the report said nothing was shown in
the world. Python's `json` reads the line fine, so the Python judges never noticed.

# Check

`python -I tools/check-json-key-case.py` (ctest `mevr-json-key-case`): every `\"key\":` of the format strings under `src/`, two
spellings equal lowercased reported. By hand, one line:
`(Select-String -Path <log> -Pattern 'convo: summary' | Select-Object -First 1).Line -match 'summary (\{.*\})'; $Matches[1] | ConvertFrom-Json`.

# Fix in place

The count is `walkInGuardCount` (2026-12-03). The check fails the build's tests on a new pair; `conversation-from-save.ps1` prints
`UNREADABLE: a conversation's summary line (<the error>)` instead of dropping it. Name a count and a duration so they differ in more
than case (`...Count`, `...S`).

---
type: Gotcha
title: Quitting ME1 with a conversation up can fault in the game's own SFXGameModeManager.DisableMode during the teardown
description: A null read at MassEffect1.exe+0x12DF33 on the game thread, 1-7 s after the quit, inside the second DisableMode call on the player controller's mode manager (the first returned right after PreExit); our two frames on its stack are the host's and Halcyon's pass-through ProcessEvent hooks; seen only with a conversation up, never during play; not a regression of the change a run tests. Cause open.
tags: [exit, crash, le1, conversations]
status: stable
timestamp: 2026-12-03T20:20:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-03T20:20:00Z }
bitten: [2026-11-12, 2026-11-13, 2026-12-03]
---

# Symptom

| wording | where |
|---|---|
| `exception 0xC0000005 (access violation) at MassEffect1.exe+0x12DF33, reading 0x0`, script frame `#0 Function SFXGame.SFXGameModeManager.DisableMode` on `BioPlayerController_<n>.SFXGameModeManager_<n>` | `%LOCALAPPDATA%\MEVR\crash-breadcrumbs.txt` |
| "quitting the game from inside Kirrahe's scene faults in the game's own `SFXGameModeManager.DisableMode` (a null read at exit, both times)" | research/69, audit passes 2026-11-12 |
| "the game thread's null read at `exe+0x12DF33` during the teardown ... 6 of the 48 sessions since 11-12, all in conversation scenes" | research/36, quit sessions 2026-11-13 |
| a fake-headset session's console `exit` with Ashley's scene up, then fresh crash files in `tools/mevr-status.ps1` | walk-in runs `ashley-walk2` (11:14) and `ashley-walk4` (12:16:25), 2026-12-03 |

# Cause

Not known yet. What is known:

- The game thread faults while the game is quitting, before the ExitProcess hook runs (so `crash::NoteProcessExit` has not run and it
  goes to `crash-breadcrumbs.txt` and the crash offer, not to `crash-exit.txt`).
- The ProcessEvent list shows `SFXOnlineSubsystem.Exit`, `GameInfo.PreExit`, the viewport's `GameSessionEnded`, the data stores
  unregistering, a first `DisableMode` that returns, then about 0.9 s later a second `DisableMode` from native teardown code
  (exe+0xC7E8B0, exe+0xB587C8 ...) that never returns.
- Our frames on that stack only pass the call on: `LE1MEVR.asi` resolves (build-mono's PDB, `tools/resolve-native-symbols.py`)
  to `host::process_event::ProcessEventHook` (`ProcessEventHook.cpp:159`, the call to the original) and Halcyon's
  `ProcessEventHook` (`pchud.cpp:2003`, `original(...)`). No mod handler and no mod write runs in that second.
- Only ever with a conversation up. The open question (research/36): does a game mode the mod holds (the conversation world's,
  Thespian's) outlive the controller, or does the vanilla game do the same?

# Check

`crash-breadcrumbs.txt`: line 3 names `exe+0x12DF33`; the script frame is `DisableMode`; `GameInfo.PreExit` is among the last
returned calls. Any other address, a fault before PreExit, or one outside a conversation is something else: triage it (skill
`crash-triage`).

# Fix in place

None. The session tools restore the machine whatever the quit did. A run that ends with this fault has not shown a regression of
the change it tested; say so in its report and keep the fault's dates here.

# Citations

- [research/36](../../../research/36-crash-breadcrumbs.md) "Not covered" (the 2026-11-13 quit sessions).
- [research/110](../../../research/110-walk-ins.md) section 10 (the 2026-12-03 runs, frames resolved).
- [Every quit crashes in a lock the game's teardown deleted](quit-time-fault-in-a-deleted-lock.md): the other quit-time fault,
  after the ExitProcess hook.

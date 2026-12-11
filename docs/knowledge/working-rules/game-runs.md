---
type: Playbook
title: Game runs on the shared machine
description: The rules for driving the one game install from scripts - the run lock and its caps, holding it only for the capture, stopping when it is refused, backing up and restoring the player's saves, scripts instead of clicks, sampled runs, attributing failures, and keeping the GPU free - each with the day it was set or bit and why.
tags: [process, game-runs, test-loop, run-lock, shared-machine]
status: living
timestamp: 2026-12-07T02:09:43Z
generated: { by: claude-code/opus-5.5, at: 2026-12-07T02:09:43Z }
---

# The setting

There is one game install, one GPU and one owner, shared by every session, lane and subagent working on the project at
the same time. A game run is the scarcest thing on the machine: every minute one agent holds the game, nobody else can
check anything in it. The procedures live in the skills ([fake-headset-run](../../../.claude/skills/fake-headset-run/SKILL.md)
for ME1, [sequel-run](../../../.claude/skills/sequel-run/SKILL.md) for ME2 and ME3,
[agent-workflow](../../../.claude/skills/agent-workflow/SKILL.md) section 2) and in
[tools/le2-halcyon-run/README.md](../../../tools/le2-halcyon-run/README.md). This page keeps the rules behind them and
what each one cost. Lanes and landing: [How lanes are run and landed](../workstreams/how-we-run-lanes.md).

# One game run at a time, and stop when the lock says no

**Take the run lock before touching the game; if it is refused, stop: nothing of the run may go out.**

- Bit 2026-11-23: a capture script ran its steps after a refused `prep.ps1`. `tools/console.ps1`, `tools/replay.ps1` and
  `tools/snapshot.ps1` only write request files (`%LOCALAPPDATA%\MEVR\*.request`), and whatever game is running obeys
  them, so another agent's ME3 check received power wheel equips, an AI activation, a teleport, 90 s of replayed hands and
  pause toggles.
- How: `tools/le2-halcyon-run/run-lock.ps1 -Status` first. Chain the run's steps so a failure ends it (`&&` in Bash, or
  `$ErrorActionPreference = 'Stop'` and a `$LASTEXITCODE` test in PowerShell), never `;` or separate calls that run
  regardless. In a capture script, check that the expected game process (`MassEffect2`, say) is running before the first
  request. To wait for a held lock: `run-lock.ps1 -Take -Wait -Holder <you> -Note <why>` with `run_in_background`; never a
  loop of `-Status`.
- A game running with no lock held belongs to the owner or another agent: leave it alone.

# Every run is capped

**A take of the lock gives 30 minutes; `-Extend` adds 15 while the run makes progress, never past an hour; a watchdog ends
the run at the deadline or after 10 minutes without a drawn world, and restores the machine.**

- Set by the owner on 2026-11-29 ("a reasonable cap for how long a session can drive so we're not wasting time/hanging on
  failure"), after lanes held the game for over an hour while one step kept failing (an ME3 docking scene that never
  picked a reply, a lane stuck at an intro scene). The owner noticed before the agents did.
- How: built into `run-lock.ps1` since commit 4706691f (`-MaxMinutes 30`, `-HardMinutes 60`, `-Extend -Minutes 15`,
  `run-watchdog.ps1`; a take by hand around another runner names its restore with `-Restore '<command>'`). Put the caps in
  every lane brief as well: one launch about 30 minutes; about 8 minutes without progress counts as a failure (restore,
  release, report); no third try of the same step; a total game budget for the lane.

# Hold the lock only as long as the capture needs

**Prepare everything before taking the lock, take it right before the launch, release it right after the restore, and
analyse afterwards.**

- Set by the owner on 2026-12-04: if something can be captured in seconds or minutes, hold the lock that long, so other
  sessions get their work done. A lock held through builds, analysis or padding blocks every other run.
- How: build, copy the private build and write the run script first; only then `-Take -Wait` in the background. Size the
  run to its question (a stage-0/1 measurement in research/118: launch, load, five probes, one 20 s stack sample, restore,
  about 5 minutes). Release in a `finally` right after the restore; read logs and stacks after the release. The 30-minute
  cap is a limit, not a budget to fill.

# Sample, don't sweep; stop when the question is answered

**Before a long in-game run, say what question it answers; classify first, run every unusual case and a few of each plain
kind, and stop once it has answered.**

- Set by the owner on 2026-11-09 and 2026-11-10 during the conversation sweep ("Ensure that your runs aren't wasteful and
  consider sampled runs for more basic experiences"; of an hour-long reach matrix: "what are you expecting from this?").
  An hour spent on timeouts or near-identical simple scenes is an hour nothing else can use.
- How (conversations): `python tools/conversation-sweep.py predict` for each scene's kind and shape, then
  `plan ... --sample [--per-shape N] [--per-place N] [--reach <file>]`; widen a class only when its samples disagree;
  re-run only what a fix touches plus the canary set. `tools/scene-check.ps1` runs only what a change calls for (skill
  [first-person-scene-audit](../../../.claude/skills/first-person-scene-audit/SKILL.md)). The same reading applies to any
  batch validation in the game. Keep failure timeouts short.

# Back up the player's saves and settings; restore at the end of the stretch

**Before a game run, back up the save folder and the game's settings; the run tools do it for you, so use them rather than
launching by hand. Restore when the stretch ends, not between the runs inside it.**

- Bit 2026-11-05 and three times on 2026-11-06 ([gotcha](../gotchas/test-runs-overwrite-saves.md)). "Never save the game in
  tests" is not enough: opening a map, a party pick, the Mako drop and level transitions autosave by themselves. A run that
  opened a map and dropped the Mako wrote an autosave over the owner's real Eden Prime autosave, the one "Resume" loads,
  and rewrote the profile; another session restored it from its own backup.
- Also bit 2026-11-06: the game's console `set <Class> <prop> <value>` writes a config file (`set BioWeaponRanged ...`
  created a 27 KB `BioGame\Config\BIOWeapon.ini` that was not there before). Use `mevr setprop <n> <field> <value>` for one
  object instead, and compare `BioGame\Config` before and after a run.
- The owner, 2026-11-14 ("Is there a reason that we restore after every run?"): keep the deployment, the settings and the
  fake headset in place between runs of one stretch; back up once at its start. Since the caps (2026-11-29) and the lean
  lock rule (2026-12-04), a stretch is one take of the lock, so in practice the backup is per stretch: `prep.ps1` backs up
  on the first prep of a holder, later preps only redeploy, and `finish.ps1` (stop, then restore, hash for hash) ends the
  stretch in a `finally`. `tools/fake-headset-session.ps1` does the same for ME1 in one command, including putting the
  installed build back ([gotcha](../gotchas/test-run-left-its-build-installed.md), 2026-11-28).
- Always restore before handing the machine back: a deployed loader starts VR on the owner's next play, and the fake
  headset keeps the real one off.

# Never return the game slot without asking

**`tools/game-slot.ps1 return` rolls the ME1 saves, `BioGame\Config` and the ASI folder back to the time of the `take`;
never run it over a slot the owner played under.**

- Found 2026-11-11 while cleaning up after a run (the return was not run): a slot taken on 2026-11-10 and held through the
  owner's own headset sessions would have overwritten their newer saves and settings. `return` only moves files that are
  new; every file that differs goes back.
- How: before `return`, compare the backup's time with the save timestamps since. If the owner played, restore only what
  the runs changed (the career's quick and auto saves, the test keys, the players' build) and ask the owner first. Never
  use the slot while a run-lock stretch is open.

# Drive the game by script, not by clicking

**Launch, load, act and observe through the repository's scripts; a step no script reaches gets a script.**

- Set by the owner on 2026-11-14 ("Yes, script it"). Scripts repeat, cost less and don't steal the desktop's focus; clicks
  had landed in other windows. The last clicking step (picking ME2's save from its Load menu) became
  `tools/le2-halcyon-run/load.ps1`.
- How: ME1 through `tools/launch-game.ps1` (or the session tool), saves through a rewritten quicksave and the console;
  ME2 and ME3 through `launch.ps1` and `load.ps1`; actions through `tools/console.ps1`, the test loop's request files and
  `tools/replay.ps1 -Inputs` (skill [test-loop](../../../.claude/skills/test-loop/SKILL.md)). Judge a load by the drawn
  world (`tools/game-watch.ps1 -UntilWorld`), never by the console answering
  ([gotcha](../gotchas/console-answers-during-a-stuck-load.md)).
- For a scripted walking comparison, verify that Shepard's pawn traversed the intended route, including any door
  interaction, and that the test uses the intended eye height. The owner stopped the 2026-12-04 Citadel DLSS run after
  seeing apparent camera-only movement, an overly tall viewpoint and a door the script had left closed. A camera sweep
  can test view motion. Use pawn movement and the completed route to judge gameplay traversal.
- Pressing Play in Steam by hand (desktop control): on 2026-10-28 the owner asked that an agent press Play itself instead of
  asking them when the scripted launch failed (EA's launcher refused to start the game from inside a job object). Since
  2026-11-03 `tools/launch-game.ps1 -Steam` asks the running Steam for the launch, which is what Play does, and the
  remaining failures have scripted or documented fixes ([gotcha](../gotchas/ea-launcher-in-a-job-object.md),
  [gotcha](../gotchas/ea-cloud-sync-stuck-after-offline-launch.md)). Desktop control is a last resort: say in one line what
  the clicks are for, then `tools/launch-game.ps1 -Attach`. If access is declined, ask once for the Play press; don't
  retry the dialog.

# A failed run may be someone else's

**Before fixing a run failure, find out what the build carried and who else was running.**

- Said by the owner on 2026-12-04, when a scene sweep started 5 of 15 ME2 scenes and 0 of 9 ME3 scenes: other sessions
  develop in the shared checkout, so a build tree (and any snapshot of it) carries their uncommitted host and mod changes,
  and they deploy and run the game too. A failure blamed on the wrong cause sends the fix to the wrong place.
- How: `git status` / `git diff --stat` for files in other sessions' areas (`src/halcyon`, `src/plugin`,
  `src/game/ConsoleRequest.cpp`), compare with the same scenes' earlier attempts, and prefer a rerun from a clean worktree
  build at a committed hash. `tools/mevr-status.ps1` says what each game has installed and who holds the game.

# The GPU: model training and the game don't mix

**Train the voice model only with the game closed; pause a training at a checkpoint when someone needs the game.**

- Bit 2026-11-05 (three false starts in one evening): the game holds 5-8 GB of the 24 GB card and the trainer 11-16 GB;
  together they spill into system memory and a step goes from 1.4 s to 30-120 s. A peer's game sat on the fake headset,
  even idle, and the training looked at fault.
- How: check that no game runs (`tools/mevr-status.ps1`) and ask whoever holds or waits for the game to close it (not
  leave it idle); say how long the run takes (about an hour). `tools/voice-model/pipeline.py` checkpoints every 250 steps
  and resumes from the newest (commit d65dd9c): to free the GPU, stop the trainer at or after a checkpoint and later start
  the same pipeline command again.

# Citations

- [CLAUDE.md](../../../CLAUDE.md) "How we work" and "The test loop"; [research/93](../../../research/93-agent-workflow.md)
  (seven weeks of agent transcripts measured).
- `tools/le2-halcyon-run/run-lock.ps1`, `prep.ps1`, `finish.ps1`, `restore.ps1`, `load.ps1`;
  `tools/fake-headset-session.ps1`; `tools/game-slot.ps1`; `tools/launch-game.ps1` (its header has the launch chain).
- Gotchas: [test runs overwrite saves](../gotchas/test-runs-overwrite-saves.md),
  [a run left its build installed](../gotchas/test-run-left-its-build-installed.md),
  [an unknown switch runs the default](../gotchas/unknown-switch-runs-the-default.md),
  [the tests' fake launcher during a launch](../gotchas/tests-fake-launcher-during-a-launch.md),
  [run data fills the disk](../gotchas/run-data-fills-the-disk.md).

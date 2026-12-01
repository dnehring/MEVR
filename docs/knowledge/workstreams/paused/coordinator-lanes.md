---
type: Report
title: The coordinator's lanes - what is open
description: What the lane coordinator left open on 2026-11-30 after landing every lane - follow-ups found by the lanes, unlanded and stale branches, the owner's open decisions, and how to resume each.
tags: [status, coordination, conversations, height, walk, scene-audit]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# State

- **Every coordinator lane is landed; none runs.** Main 913f6d02 holds them all; the players' build of it,
  0.5.0+913f6d024e, is installed on ME1, ME2 and ME3 (`tools/play-latest.ps1`, backup `%LOCALAPPDATA%\MEVR\play-backup\
  2026-11-30_18-40-24`). The run lock is free.
- The last round, 2026-11-29/30 (all landed, both build trees 98/98): POSE1 24249eb8 (the continuity layer), CENSUS1 b5f6640d and
  CENSUS2 2ba85e1a (the pose census from the game files), STAGE1 4ec40e80 (stage once), ME1CONT 55fddafa (ME1 on the continuity core
  and the sequels' walk), TOOLS1 585c3a14, WALK2 199badca (one walk guard for three games, the ledge stop), the installer exit race
  e5aed680, HEIGHT1 f986f41d (held views at the player's height), RUNS2 8ba0b131 and HEIGHT2 764348b1 (merged in 913f6d02).
- The coordinator's running log is outside the repository (its session's notes, `trilogy-lanes.md`): this page is what a new
  coordinator needs from it.

# Open follow-ups (found by the lanes, not fixed)

Each names the lane that found it and where its evidence is. Order is the coordinator's recommendation.

1. **ME3: the conversation walk lifts Shepard onto furniture** (HEIGHT2, research/69 item 50 section 4). The runner's stick pushes
   put his pawn +0.45 m, then +0.54 m over four frames at Aria's booth, +0.99 m in one frame at Avina's kiosk (-0.98 m back); the
   walk's own audit counted no ledge. The held height follows the floor, so the view jumps with it. Owner: the shared walk guard
   (`core/vr/WalkGuard`, `game/ConversationWalk`): a rise past a step height on a pawn move should be refused like a ledge.
   Check: `tools/sequel-conversation-audit.ps1 -Game LE3 -StandEye 1.869` on Aria and Avina, the audit's `eye-height` rule quiet.
2. **The sequels' seated held view was never reached** (HEIGHT2): Aria's seated lines not reached, every detected sit false (the old
   rule's seat detection flickered 18 times at Aria). ME1's dancer seat at Chora's Den (`sta60_stripperseat`) is unreachable by
   script: the launcher's Shepard falls through an unloaded chunk (research/69 item 50 section 3, research/76 section 11). Needs a
   seat fixture per game.
3. **ME3 moments have no live audit**, and in HEIGHT2's run the Purgatory drink said its stand but the host drew no held frame
   (cut by the run cap before a second try). Next: replay it once and read `floor lock: a held view stands` / `the held view
   ended` in the host log.
4. **The ME3 audit set's Avina route is a bad fixture** (HEIGHT2): it puts Shepard's pawn 0.95 m above the floor (SetLocation
   refuses the floor height there). The audit says +0.86 m, HeldWatch 0.000 (HeldWatch cannot see a wrong floor). Kept because its
   baseline was recorded from it; documented in `tools/conversation-audit-set-le3.json`. Fix: a new route from the ride's arrival
   point and a new baseline.
5. **RUNS2's step 3 is partial** (research/98 section 12): ME3's repeated runs stopped at 19 plays of 6 scenes (the owner's beta
   test took the machine); ME2's honest set rerun not played. Resume: `research/98` section 12.3 lists what was played.
6. **What reset ME2's DesiredRange to Auto** (HUD1, 2026-11-29): GamerSettings and BIOEngine read Auto although MEVR Setup wrote
   SDR on 2026-11-26. Unknown source; ME2's float swap chain follows it (gotchas/me2-float-swap-chain).
7. **The pose census** (CENSUS1/2, research/103): rule 8 (dialogue gestures) is seen on one scene only: confirm on
   `noras_starter_h`; the non-human rig (the mech) misses; ME3 scenes never checked in the game.
8. **The true walk-in skip** (STAGE1): `worldPoseWalkIn hold` is an A/B (Jacob's feet 392 -> 72 cm), not the default; skipping the
   walk-in outright is not built.
9. **ME1's conversation audit baseline**: two "regressions" every run since 2026-11-21 (the asari scientist's faces 13 -> 22 degrees,
   Liara's intro "Shepard's head from the eyes"), not any lane's; rewrite the baseline with `tools/conversation-audit.ps1` once
   the owner agrees.

# Waiting on the owner

- **The headset**: everything above and all of `notes/headset-checklist.md`; the evening of 2026-11-30 is the owner's first look at
  this round (dialogue on all three games).
- **World-mode keys on by default in first person, for a yes** (research/69 section 21, docs/systems/conversations-world.md "Keys"):
  POSE1's continuity keys, `worldStageOnce` (1), `worldPlaceGlide`, `worldMoveTriggers` on ME1. Options, off by default:
  `worldPoseWalkIn = hold` (the A/B), `worldSquadFallback` (0).
- **Branch cleanup**: delete the stale branches below (they are on main by patch)?
- **The 16 unread bug reports** from the game's menu (`tools/mevr-reports.ps1`, newest 2026-11-29 LE2).

# Branches not on main

| branch | what | state |
|---|---|---|
| `hand-wip` | Biotics: the left trigger primes, the hand glows, the wrist's ring is the timer (2026-11-23) | 1 commit; see the biotic targeting session's page if it has one |
| `left-hand-mode` (worktree `.claude/worktrees/left-hand`) | Left-hand mode stages 1-2 (2026-11-06) | 3 commits; lowest priority, not for release (memory: left-hand-mode-branch) |
| `worktree-agent-ae65d5f83933166e5` | WIP docs for R11, G30, T11, T45; ledger regenerated (2026-11-16) | 4 commits; likely superseded by later ledger work: diff before reuse |
| `backdrop-game-art` | Backdrop art, parked (2026-11-06): the deck's D3D texture isn't reachable the scope capture's way | 2 commits, parked |
| `gf2-land2` | a merge of gf2-land1 (2026-11-16) | 1 merge commit; nothing of its own |

Stale, fully on main by patch (`git cherry main <branch>` shows nothing new): 11 `codex/*`, 63 `work/le2-*`, `work/le3-body-pose`,
`shadow-shaders`, `worktree-agent-aec31a463858e8928`. Safe to delete with the owner's yes.

# How to resume

1. Read [How lanes are run and landed](../how-we-run-lanes.md) and the skill `agent-workflow`.
2. `powershell -NoProfile -File tools\mevr-status.ps1 -Has <main>`: the machine, the installed build, the lock.
3. Pick a follow-up above; brief a lane with the skill's template (section 7), at most two at a time, one game run at a time
   (`tools/le2-halcyon-run/run-lock.ps1 -Take -Wait`, 30 min a take).
4. Land: both trees `tools\build.ps1 -Tree build-trilogy -Test` and `-Tree build-mono -Test`, then `python tools/land-on-main.py
   <old-main> <commit>`; update this page and its index row in the same landing.

# Citations

- research/69-conversations-everywhere.md item 50 (HEIGHT1, HEIGHT2); research/98-scene-ledger.md section 12 (RUNS2);
  research/103 (the pose census); docs/trilogy-plan.md T49; docs/trilogy-parity-ledger.md G15, G36.

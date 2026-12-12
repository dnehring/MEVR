---
type: Playbook
title: First-person dialogue - start here
description: The entry point for any session or agent that touches first-person conversations and scenes on ME1, ME2 or ME3 - what the system is, who owns it, what to read for each kind of task, and the rules of engagement before changing it.
tags: [conversations, first-person, onboarding, me1, me2, me3]
status: living
timestamp: 2026-12-12T00:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-01T18:30:00Z }
---

# Current work

The [offline director simulator](../../director-simulator.md) is the primary
workstream as of 2026-12-12. Resume with the missing movement of the second
squadmate and verify the same approach on unrelated conversations. Preserve
the uncalibrated prediction and use separate recordings for calibration and
comparison. The [execution plan](../../first-person-director-plan.md) lists
the remaining runtime checks.

# What it is

First-person dialogue (the code says "conversations in the world") lets the player stand inside a conversation or
scripted scene instead of watching it on the 3D cinema screen. The player stands where Shepard would, head-tracked, both
eyes, full rate; the game's people keep their places, look at whom they talk to, and are drawn without the pops the
director's camera cuts used to hide. It is **experimental and off by default on all three games** (the default is the 3D
screen); the player turns it on in our menu, Comfort > Conversations > First person, which writes `[Cinematics]
conversations = world` to `%LOCALAPPDATA%\MEVR\settings.ini`.

It is **one system for the trilogy**: the rules live in a shared core (`src/core/vr/`), ME1 runs them through
`game/ConversationWorld` and the sequels through one module, `game/SequelConversationWorld`, with a per-game reader
([Architecture](architecture.md)). ME2's and ME3's first-person conversations are release scope since 2026-11-19.

# Who owns it

- **One agent at a time owns all fine-tuning** (the owner, 2026-12-01: two sessions editing game/ConversationWorld,
  game/SequelConversationWorld and core/vr/* collide). From 2026-12-01 to 12-12 it was the session "First person dialogue
  fine-tuning" (`local_6a7fb00c-f033-4671-a25d-8df8ff0d897e`); on 2026-12-12 the owner said another agent will continue, and
  that session handed over with nothing in flight ("Resume here" below). The agent the owner names next owns it; any other
  session that wants to change how scenes are staged, drawn or walked sends the change to that agent instead of editing.
- The trilogy coordinator ("ME Unification") ran every dialogue lane until then (FPC1-10, POSE1, CENSUS1/2, STAGE1,
  ME1CONT, WALK2, HEIGHT1/2, RUNS2, SEAT2) and handed over with nothing in flight.
- Adjacent streams with their own hand-over pages, asked before touching their files: ME2's black box and per-shot lighting
  ([page](../workstreams/paused/me2-convo-black-box-and-lighting.md)), ME2's intro Thespian lines and Shepard's body in held
  moments ([page](../workstreams/paused/me2-intro-thespian-and-body-in-moments.md)), seats like the Mako
  ([page](../workstreams/paused/seats-like-the-mako.md)), Thespian mode
  ([page](../workstreams/paused/thespian-names-and-menu-toggle.md)).

# Resume here (hand-over of 2026-12-12)

Follow the [trilogy execution plan](../../first-person-director-plan.md) from 2026-12-12.

Codex took over dialogue tuning on 2026-12-12. Start with the [debriefing height review](../../../research/normandy-debrief-height.md).
The installed ME2 build changed during another agent's run. Recheck status before any capture.

Everything the last owner knew is in the repository; nothing lives only in a session's memory or scratchpad.

- **State on 2026-12-12:** [Execution results and next controls](../../first-person-director-plan.md#first-execution).
  [ME3 cast correction](../../first-person-director-plan.md#cast-correction) refreshed the shared scanner,
  plain ME3 scans and ledger. Check the elevator's target timing before tuning bearing rules.
  The slot 999 run verified the plot write and fell back to cinema before dialogue. The protected run ended
  with zero restoration differences. ME2 returned to `30b33a1b81`. Recheck with `tools/mevr-status.ps1`.
- **What is owed, in one list:** [Open issues](open-issues.md) "Owed from the block of 2026-12-06 to 12-11", each row with the
  check that closes it. The owner approved on-foot setup on 2026-12-12. Use the development DLL and
  [the trigger procedure](../../../research/normandy-debrief-height.md#on-foot-setup). The decision pack remains open.
- **The owner's newest rules:** [Owner rules](owner-rules.md) "The people" (2026-12-11: a person held in the director's pose
  is not turned; a look is owed only within its front).
- **The data the tools read** (scans, doors, scene ledger, reach routes, cutscene census, the runner's history):
  `%LOCALAPPDATA%\MEVR\scene-data`, `python -I tools/scene_data.py status` (all three games rebuilt 2026-12-11; ME3's runner
  history was lost in the 2026-12-05 cleanup). Never keep data a tool reads again in `scratch\` (working-rules).
- **The time audit:** `tools/session-ledger.py` (research/119), its ledgers in `%LOCALAPPDATA%\MEVR\session-ledger` since
  2026-12-12. Block `block-20261206` is still the open one, with no open problem and SWITCH PHASE due; `report --out <file>`
  lists every problem and the parked ones (the dialogue ones are all in Open issues; the skycab rows are another stream's).
  Start a new block with `open <id>`, or keep this one.
- **Tools made in the last block:** `tools/scene-rejudge.py` (the judge before and after a change over every recorded play),
  `tools/scene-ab.ps1` with `tools/scene-ab-plans/` (an A/B of a setting in one stretch; the talk-walk plan still to run),
  `tools/scene-trail-replay.py` (an owner's scene trail replayed through the rules offline), `tools/le2-save.py` (an ME2 save
  that starts a scene), `tools/scene_data.py`.

# Read this for your task

| task | read, in order |
|---|---|
| Any change at all | [The owner's rules](owner-rules.md) (binding), [Architecture](architecture.md), then the matching section of [docs/systems/conversations-world.md](../../systems/conversations-world.md) |
| Tune a value | [Settings](settings.md) (the keys, their defaults from the code, which wait on the owner's yes), then [Testing](testing.md) |
| A report from the owner about a scene | [Open issues](open-issues.md) (is it known?), `tools/mevr-reports.ps1 -Show <id>` and its `scene/scene-trail.json`, then [Testing](testing.md) "Reproduce a scene" |
| Port or fix something on ME2 or ME3 | [Architecture](architecture.md) "ME1 against the sequels", the system's row in [docs/trilogy-parity-ledger.md](../../trilogy-parity-ledger.md), [docs/trilogy-plan.md](../../trilogy-plan.md) T49 |
| Who stands where (circle, squad, formations) | [First-person conversations: composition](../workstreams/first-person-conversations.md), [ME1's contracts](../me1/conversations-and-scenes.md) |
| Spin up a lane or subagent | [Lane brief](lane-brief.md) |
| Judge many scenes at once | the skill `first-person-scene-audit`, [Testing](testing.md) "Offline first" |

# Rules of engagement

1. **The owner says yes before any new player-facing default** (memory: first-person-scene-staging, ask-before-interaction-
   designs). Build it behind a key, off or as an A/B, and ask with options.
2. **One shared core, a thin adapter per game.** Never a game-specific copy of a rule (a "fork" in the parity ledger); a
   rule ME1 has goes to the sequels through `src/core/vr/`.
3. **Prove ME1 unchanged** when a change is meant for the sequels only: compare ME1's compiled objects before and after
   (ME1's `.obj` files built from main and from the change in the same tree, COFF sections without the debug ones, COMDATs
   matched by symbol; research/le2-conversations-in-world.md section 21). The lanes' comparer was private scratch and is gone
   (2026-12-01): write one under `tools/` the next time it is needed.
4. **One game run at a time across sessions.** Take `tools/le2-halcyon-run/run-lock.ps1 -Take -Wait` in the background;
   the request files (`console.request`, `snapshot.request`) reach whatever game is running, even another session's: check
   the lock first and stop when it refuses. 30-minute cap per take.
5. **Back up saves before a run** (the game autosaves into the owner's career); restore once at the end of the task.
6. **Measure, don't ask.** Judge by the live audit, the records and snapshots; bring the owner in once, to confirm a fix
   the numbers already passed (memory: judge-by-snapshots-not-owner, measurements-over-eye).
7. **Sampled runs.** Classify first (the scene ledger), play one of each kind plus the canaries, stop a run once it has
   answered its question.
8. **Document in the landing.** The system doc (`docs/systems/conversations-world.md`), T49 and CHANGELOG are append-only;
   update [Settings](settings.md) and [Open issues](open-issues.md) here in the same commit; regenerate the parity ledger
   (`python tools/parity-ledger.py --write`) after touching a gate or seam.

# Citations

- [docs/systems/conversations-world.md](../../systems/conversations-world.md) (the long form, every key and log line);
  research/59 (ME1's design), research/69 (ME1's items 1-50), research/le2-conversations-in-world.md (the sequels, sections
  1-23), research/96-99 and 103 (audits, ledger, reach, census).
- [Paused work](../workstreams/paused-work.md) and [the coordinator's lanes](../workstreams/paused/coordinator-lanes.md)
  (the state on 2026-11-30).

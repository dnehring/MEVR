---
type: Playbook
title: First-person dialogue - briefing a lane or subagent
description: A brief template for spinning up a session, lane or subagent on first-person dialogue - the context it must read, the constraints, the caps, the checks and the hand-back the owner of dialogue tuning needs - so a new process is useful in its first ten minutes.
tags: [conversations, first-person, lanes, onboarding, template]
status: living
timestamp: 2026-12-04T01:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-01T18:30:00Z }
---

# When

Any time work on first-person conversations is handed to another process: a background worktree lane, a subagent, a new
session, or a peer session that only needs to know enough not to break dialogue. The skill `agent-workflow` section 7 is the
general template; this page is its dialogue-specific fill. A read-only question (where is X, which scenes do Y) needs only the
first block.

# The brief (copy, fill the angle brackets, cut what does not apply)

```
You are working on first-person dialogue (conversations in the world) of the MEVR mod, repository H:\ME VR Attempt.
Goal: <one sentence: the behaviour to change or the question to answer, with the owner's words if any>.
Done means: <the audit line / number / test that shows it, on which game(s)>.

Read first, in this order (about 15 minutes):
1. docs/knowledge/first-person-dialogue/start-here.md, then owner-rules.md (binding) and architecture.md.
2. The section of docs/systems/conversations-world.md for <area>; settings.md for the keys you will touch.
3. open-issues.md row <n> if this is one of them; the report <id> via tools/mevr-reports.ps1 -Show <id>.
4. The skill agent-workflow (build, status, logs, waiting), and <first-person-scene-audit | sequel-run | fake-headset-run>.

Constraints:
- One shared core (src/core/vr) plus thin adapters (game/ConversationWorld for ME1, game/SequelConversationWorld and its .inc
  files for ME2/ME3). Never a game-specific copy of a rule.
- New player-facing behaviour goes behind a [Cinematics] key, off or as an A/B; do not make it a default. Report options.
- Engine access through src/ue3 with a ReflectCheck row; every write into engine memory journalled (write_journal::Wrote).
- Never call ProcessEvent off the game thread; never write Shepard's Camera or God bone.
- If ME1 must not change: prove it by comparing ME1's compiled objects before and after (testing.md step 3).
- Files you may edit: <list>. Do not touch: <other streams' files>.

Game runs (only if needed; say what question each answers):
- tools/le2-halcyon-run/run-lock.ps1 -Take -Wait in the background; 30 min a take, -Extend +15, 1 h max; stop when it refuses.
- Back up saves first; restore once at the end. Request files reach any running game: check tools/mevr-status.ps1 first.
- Sampled: one scene of each kind plus the canaries; move with the stick as a player would.
- Regression check before landing: tools\scene-check.ps1 -Plan, then tools\scene-check.ps1 (it picks per game what the change calls
  for, takes the lock and restores by itself; run it in the background). Rewrite a baseline (-WriteBaseline) only for a change
  the owner or the dialogue tuning owner accepted, and commit it with the change.

Build and land:
- Worktree: tools/worktree-init.ps1; tools/build.ps1 -Tree build-trilogy -Test and -Tree build-mono -Test, both green.
- Append (never rewrite) docs/systems/conversations-world.md, docs/trilogy-plan.md T49 and CHANGELOG; update
  docs/knowledge/first-person-dialogue/settings.md and open-issues.md; python tools/check-okf.py docs/knowledge.
- <Land with tools/land-on-main.py | hand the commit back unlanded>.

Hand back (one message): the commit(s) and whether landed; what changed for the player; keys added and their defaults;
the numbers before and after (audit lines, ledger diff); what was not verified and why; questions for the owner as options.
```

# Who receives the hand-back

The session that owns dialogue tuning ([Start here](start-here.md) "Who owns it"). It merges, updates the pages here, and asks
the owner; the lane never asks the owner for a default directly.

# Citations

- The skill `agent-workflow` (the general brief and the hand-off); [How lanes are run and landed](../workstreams/how-we-run-lanes.md).
- Memories: cap-game-runs, back-up-saves-before-runs, stop-when-lock-refused, lanes-must-be-fast, ask-before-interaction-designs.

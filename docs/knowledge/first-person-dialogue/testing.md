---
type: Playbook
title: First-person dialogue - how to check a change
description: The ladder for checking a first-person dialogue change from cheapest to dearest - unit tests and the offline predictors, then the fake headset (reach a scene, the regression sets, the canaries, the walk runner, records), then one owner confirmation - with the tools, the proofs a landing needs and the traps that bit.
tags: [conversations, first-person, testing, audit, fake-headset]
status: living
timestamp: 2026-12-04T01:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-01T18:30:00Z }
---

# The ladder

Climb only as far as the question needs; say what question a game run answers before starting it, stop once it has.

1. **Unit tests** (seconds): the rules are pure. `tools/build.ps1 -Tree build-trilogy -Test` and `-Tree build-mono -Test`
   (both before landing). Dialogue tests: WalkGuardTests, StageOnceTests, SceneTrailRingTests, the conversation-world tests,
   ctests `mevr-scene-predict`, `mevr-stage-once-plan`, `mevr-pose-census`, `mevr-sequel-scene-census`, `mevr-scene-canaries`,
   `mevr-le1-save`.
2. **Offline predictors** (minutes, no game; game data never goes into the repository. The inputs they read again (scans,
   doors, the ledger, the reach routes, the cutscene census, the runner's history) live in `%LOCALAPPDATA%\MEVR\scene-data`:
   `python -I tools/scene_data.py status | rebuild`, never `scratch\`, which any cleanup may empty; the skill
   `first-person-scene-audit` walks through them):
   - `python -I tools/scene-ledger.py run --game LE1|LE2|LE3 --scans <scan folder> --doors <door dump>`: every scene's
     predicted findings, the error rate per kind and rule, the play-next list; `diff <before> <after>` after a rule change.
   - `python -I tools/pose-census.py run --game ...` (research/103): every line's pops; `scene <key>` one scene.
   - `python -I tools/stage-once-plan.py run --game LE2|LE3 ...`: every re-stage judged by stage once.
   - `tools/conversation-scan` + `tools/conversation-scan.py` (`--verdicts`, `--set-pieces`, `--flow-list`): the classification
     and the generated tables; `tools/sequel-scene-census.py` for the sequels.
   - **How a scene flows** (research/110 section 11): `python -I tools/scene-flow.py graph|plan|targets|report --scans <scan
     folder> ...`. `targets --predicted <stage-once-plan's plan.jsonl> --event carry` lists the scenes whose predicted lines a
     runner can reach from their first start; `plan --scene <key> --out <file>` the pick plan toward them (and the lines a `cover`
     runner should play; a line only another start reaches is named); after a run, `report --scene <key> --log <LE2MEVR.log>`
     the lines shown (the scene trails), the loops, the replies offered and never taken, and each predicted walk-in and re-stage
     against what the log says happened. `timeline --trail <ring file> --scans ... --log ...` the scene line by line (each
     person's place, walk, jumps, walk-ins, facings; `!` flags), positions for the trail's last 30 s only; a scene on the 3D
     screen (no trail): `report ... --runner <conversation-walk folder>` infers its lines from the log and the runner's picks.
3. **ME1 unchanged** (minutes): for a sequels-only change, compare ME1's compiled objects before and after (both built in the
   same tree, COFF sections without the debug ones, COMDATs by symbol; the lanes' private comparer is gone, so no tool exists
   yet); for a core change, ME1's regression set below.
4. **The fake headset** (15-30 min a take; the skills `fake-headset-run` for ME1 and `sequel-run` for ME2/ME3): take the run
   lock in the background, back up saves, deploy, play, restore.
   - **Reach a scene:** ME1 `tools/conversation-launch.ps1 <name> [-World on] [-Snapshot]` (any conversation, no save; `-Save
     <career> [-Rewind beat.json]` from the career's plot through `tools/le1-save.py`); ME2/ME3 `tools/scene-reach.ps1 -Holder
     <you> -Game LE2|LE3 -Scene <ledger key>` (research/99). Its wheels are answered `-Picks cover` (since 2026-12-03: the reply
     taken the fewest times, so a hub wheel's replies each play instead of the first one looping), steered by `-FlowPlans
     <folder>` (`<key>.json` from `scene-flow.py plan`); `conversation-walk.ps1` keeps `-Picks first` unless asked, and ME1's
     `conversation-from-save.ps1 -Picks cover [-FlowPlan <file>]` takes cards by the stick (`mevr thespian stick`).
     - **A line only another start reaches:** `-StartAt <entry>` (scene-reach, conversation-walk) or the console's `mevr convo
       startat <conversation> <entry>` before the start (ME2/ME3): that start plays first if its own condition holds; the list is
       put back as the conversation ends. The plan for it: `scene-flow.py plan --start <entry>`.
     - **The 3D screen instead of the world:** scene-reach prints `presence at the opening: world | 3d-screen? ...` before the
       scene (Shepard over worldAbsentM 15 m from the owner and out of its sight plays on the screen); `-NearScene` walks the
       player to the scene's people instead of where the start fires.
   - **Regression sets, through `tools\scene-check.ps1`** (2026-12-04, research/114 section 9): `-Plan` says per game what the
     change since its baseline calls for (nothing; the judge alone judged again from the baseline's run in about 5 s with no
     game; a smoke of the set's first scene; the whole set: ME1 about 26 min, ME2 13, ME3 21 at the 5 s pace), then it runs
     just that, one game at a time under the lock. `-WriteBaseline` re-records the baselines once a change is accepted (commit
     them with it). The skill `first-person-scene-audit`, "The loop for a dialogue change", is the step-by-step. By hand: ME1
     `tools/conversation-audit.ps1` (set `tools/conversation-audit-set.json`, baseline `conversation-audit-baseline.json`);
     ME2/ME3 `tools/sequel-conversation-audit.ps1 -Game LE2|LE3 [-StandEye 1.869]` (sets `conversation-audit-set-le2.json`,
     `-le3.json`, their baselines).
   - **A sampled look across many scenes:** `tools\scene-sweep.ps1 [-Games LE1,LE2]` (5% of the scenes proven to start, plus one
     unproven a game; ME1 about 17 min, ME2 13): for a change that could move many scenes, not after every change.
   - **Canaries:** `tools/scene-audit-canaries.ps1 -Game LE1|LE2|LE3`: each audit rule's broken run must fire; a rule that
     stays quiet on its canary is blind.
   - **The walk:** `tools/le2-halcyon-run/conversation-walk.ps1 -Holder <you> -Game LE2|LE3 -Start ... -Stances` pushes the
     test stick as a player would (never an automatic walk).
   - **Judge:** the live audit lines (`conversation world: audit: <rule>` on the sequels, `convo:` on ME1), the end's summary
     JSON, the records judged by `tools/scene_audit.py`, `python tools/conversation-session.py [--game LE2|LE3]` over a session,
     eye snapshots (`tools/snapshot.ps1`, the skill `test-loop`). After any action that can start a load, `tools/game-watch.ps1
     -UntilWorld` (the console answers on a loading screen).
5. **The owner** (once): a confirmation of what the numbers already passed, with a line in `notes/headset-checklist.md` saying
   exactly what to look at, where (save slot), and what good looks like.

# Reproduce a scene the owner reported

1. `tools/mevr-reports.ps1 -Show <id>`: the words, map, log tail; `scene/scene-trail.json` is the last 30 s of each person
   (place, yaw, pelvis and head at 10 Hz, every pose jump and facing decision, the absorbed events).
2. Find the scene's key (the trail's lines, the log's `conversation world: <n> <name>` or `convo:` lines) and look it up in the
   ledger and census (is it predicted? which rule?).
3. Reach it (above) and record; reproduce the finding as an audit line before changing code; the fix is done when the line is
   gone and the canary still fires.

# What a landing needs

Both trees `-Test` green; `tools\scene-check.ps1` green for what the change calls for (and the baselines rewritten and
committed when the change moves them on purpose); the scene ledger diff where placement moved; ME1 unchanged proven (or its set played); the system
doc section appended, T49 appended, CHANGELOG appended, [Settings](settings.md) and [Open issues](open-issues.md) updated;
`python tools/check-okf.py docs/knowledge`; `python tools/parity-ledger.py --write` if a gate or seam moved; land with
`python tools/land-on-main.py <old-main> <commit>` (worktree lanes) or commit on main by path (shared checkout: never `git add
-A`).

# Traps that bit

- **`build-trilogy` is configured with `MEVR_BUILD_TESTS=OFF`** (2026-12-01): its `-Test` says `RESULT ok ... tests=?` and ran
  nothing. The unit tests (`mevr-tests`, "conversation world tests: ok") run in `build-mono`: `tools/build.ps1 -Tree build-mono
  -Target @('mevr-tests') -Test` (through `-Command` or in-process: a comma list through `powershell -File` is one string and
  msbuild says "Project file does not exist").
- **The shared checkout holds other sessions' unfinished edits**: a whole-tree build can fail in a file you never touched (2026-12-01:
  `RenderLevers.cpp`'s shadowed `perFrame`, `Addresses.hpp`'s render-lever rows). Build your own targets, leave theirs alone, and
  say which failures are not yours.
- **Request files reach any running game**, even another session's. Check `tools/mevr-status.ps1` and the run lock first;
  stop when the lock refuses.
- **Players' builds ignore the request files** unless `[Debug] requests = 1`.
- **ME1's dancer seat at Chora's Den is unreachable by script** (Shepard falls through an unloaded chunk; the scene goes to the
  3D screen). No seated sequel scene has been reached by script either.
- **John02 slot 89 is a letterboxed cinematic**, not on foot. `procer_techpwrs_tutor_a` cannot be reached by script.
- **ME3's Avina route is a bad fixture**: it puts the pawn 0.95 m above the floor (kept because its baseline was recorded from
  it). The audit says +0.86 m while HeldWatch says 0 (HeldWatch cannot see a wrong floor).
- **Before HEIGHT2 the runner stopped replays early**: frame counts in older records are short.
- **The census**: two refits were fitted on the same plays; rule 8 (dialogue gestures) is [verify], seen on one scene;
  non-human rigs (the mech) miss.
- **ME1's audit baseline** showed two "regressions" every run from 2026-11-21 (the asari scientist's faces, Liara's intro):
  gone since the three baselines were rewritten at the 5 s pace with every play (2026-12-03, `c6f52d63`). A regression now is new.
- **Where a scene starts decides its staging findings** (research/98 section 11.3): a sweep or reach run whose walk-in a door
  stopped (Lazarus's shuttle bay, 4 of 4 walks on 2026-12-04) starts the scene from elsewhere, and `in-a-line`,
  `speaker-hidden`, `squad-behind` follow from that, not from the change.
- **Never** `streamlevelin` (froze the game); `mevr convo pick` only with the wheel up (a pick between lines crashed).
- **ME2's `open BioP_X` lands on the squad screen** (2026-12-03: five open-late routes, the player frozen in game mode 7, every
  approach "moved 0 units"). After it come the loadout and, on a mission, its landing conversation. scene-reach's `Reach-OnFoot`
  plays all three as a player would. An approach "stuck" with 0 units moved means the game isn't on foot: read `mevr state`'s
  game mode before blaming the floor.

# Citations

- [Attention and census comparison](../../../research/normandy-debrief-height.md#attention-across-scenes).
  `python -I tools/scene-attention.py build-trilogy/Release/mevr-scene-predict.exe` uses a fresh state per
  recorded body. Replay the time-dependent boundaries with `tests/SceneIntentTests.cpp`.

- [docs/scene-confidence-plan.md](../../scene-confidence-plan.md) (the steps: reach, rules and canaries, repeated runs, headset
  pass, ME1's batch); research/98 (the ledger, sections 10-12), research/99 (reach), research/103 (the census), research/96 and
  97 (the sequels' audits).
- The skills `first-person-scene-audit`, `fake-headset-run`, `sequel-run`, `test-loop`, `agent-workflow`.

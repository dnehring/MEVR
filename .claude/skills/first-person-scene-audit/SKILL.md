---
name: first-person-scene-audit
description: Checks and audits first-person conversations and scripted walks on ME1, ME2 and ME3. After any dialogue, judge or runner change, tools/scene-check.ps1 runs only what the change calls for (the judge alone re-judged in seconds with no game, a smoke, or a game's whole set), -WriteBaseline re-records accepted baselines, and tools/scene-sweep.ps1 samples many scenes unattended. Offline, the scene ledger predicts every scene's findings and a play-next list. In the game, scenes play on the fake headset with overhead stance records, judged for where people stand, face and look against the player's eyes; a fix is A/B'd in one run. Use before landing any first-person dialogue change, when the owner asks which scenes are troublesome or reports odd heads, facing, composition or movement, when a change to the conversation-world code could move people or looks, or to check every kind of scene for a regression.
---

# Auditing first-person scenes from above

The audits of 2026-11-12 (research/69 "Stances from above", "Heads that look past the player", "Heads at the drawn eyes",
"Auditing scenes by rule") are the templates. Runs go through the skill **`fake-headset-run`** (`tools/fake-headset-session.ps1`);
this skill is what to run and how to read it. **Start offline with the scene ledger (section 00)**: it says which scenes to play.
Context first: `docs/knowledge/first-person-dialogue/start-here.md` (who owns dialogue tuning, the owner's rules, the code map,
the settings and the open issues); a fix found here goes to the dialogue tuning owner.

## The loop for a dialogue change (2026-12-04; research/114 section 9)

Every check below is a script: no agent drives the game. Run each in the background (`run_in_background`) and wait for its
notification; each takes the run lock itself (one game run at a time across sessions, the 30 min cap) and restores the saves and
the installed build in a `finally`.

1. **Offline first** (seconds to minutes): the unit tests (`tools/build.ps1 -Tree build-mono -Target @('mevr-tests') -Test`), and for
   a change to where people stand or the opening, the ledger diff (section 00).
2. **Ask what the change calls for:** `tools\scene-check.ps1 -Plan` (no game). Per game it prints `none`, `judge`, `smoke`, `full`
   or `judge+smoke` and the changed paths behind it (`tools/scene-select.py`, rules in its head; tests/SceneSelectTests.py).
3. **Run it:** `tools\scene-check.ps1` (`-Games LE2` to narrow; `-Full` every set whole). What each costs (2026-12-03, the 5 s
   pace, one play a scene unless the first calls for a second):

   | What changed | What runs | Time |
   |---|---|---|
   | docs, research, tests, other tools, the baselines | nothing | 0 |
   | `tools/scene_audit.py` or `tools/conversation-stance.py` alone | the baseline's own run judged again, no game | about 5 s |
   | a game's runner scripts | a smoke: its set's first scene | one launch, load and play a game (not timed yet) |
   | a game's set, or the scene code it runs | its whole set | ME1 about 26 min, ME2 13, ME3 21 |
   | other mod code (src/ outside the scene code, CMake) | a smoke on every game | three of the above |

4. **Read a regression before acting on it.** A finding in one play of two is flaky (the replay rule played it again for that);
   one in every play is the change's or the scene's. A staging rule (`in-a-line`, `speaker-hidden`, `squad-behind`...) that says
   `the staging differs from the baseline's` is about where the run started, not the change: **the start decides** (research/98
   section 11.3; 2026-12-04: Lazarus's door stopped the sweep's walk-in, and `procer_vixen_intro_d` from there shows three findings
   its set start never has). `hands-off-controllers` (severity 3) is never excused by a baseline.
5. **Accept a change:** `tools\scene-check.ps1 -WriteBaseline [-Games LE2]` plays the sets whole, every play, and writes the
   baselines with their run (`since`, `until`, `pace`); commit the baseline files in the change's commit, since the next check
   counts its changes from the baseline's last commit. A baseline from a run already played: `conversation-audit.ps1` /
   `sequel-conversation-audit.ps1 -Judge <since> -JudgeUntil <until> -WriteBaseline -LineSeconds 5`.
6. **A wider look, when a change could move many scenes:** `tools\scene-sweep.ps1 -Games LE1,LE2` (section 000; ME1 about 17 min
   and ME2 about 13 for a 5% sample of the scenes proven to start). Not after every change: it is a sample, not a regression check.
7. **Hand back** the check's verdict per game, its time, and any finding left open (with the scene, the rule, the plays it showed
   in). A judge change also needs its case in tests/SceneAuditTests.py.
8. **Last, after every game run of a scene (a check, a sweep, a reach run, the owner's own report reproduced): feed it back to the
   offline model** (the owner, 2026-12-06: "anytime we do these manual runs, we just augment the offline scene"). The run's stance
   records are what the ledger calibrates against, so: rerun the ledger (section 00, about 4 min a sequel; it reads every record in
   `%LOCALAPPDATA%\MEVR\stances`), then `python -I tools/offline-gap.py --games <g>` (no `--ledger`: the ledger's default
   `--out`, the scene tools' durable home `%LOCALAPPDATA%\MEVR\scene-data\<game>\ledger`; `--ledger <folder holding le2\, le3\>` for
   another, where a folder named otherwise reads as no scenes and prints nothing) and read the run's scenes in it. Each miss on a played scene is (a) the player's place, (b) the people's places or (c) the rule or the model:
   a (c) the run explained (a rule found, an owner's ruling) goes into the predictor's input or model (`tools/scene-ledger.py`
   `scene_input`, `tools/scene-predict/Main.cpp`) with its case in tests/ScenePredictTests.py, in the same landing as the mod's
   change, and `scene-ledger.py diff` says how many scenes it moves (the count the owner gets). Example: Miranda's first meeting
   (2026-12-06), the director's placement kept: the mod's `PutBackSquad` and the ledger's `kept` people / `directorKept` landed
   together. Note what moved in the session ledger (`tools/session-ledger.py note`).

**Traps that bit (2026-12-03/04):**
- The live audit's per-look list names a person by the **pawn's id** (`BioPawn_2`), the records by name: a rule that matches a
  person uses `scene_audit.same_person`, and a finding is reported through `person_name` (Opold's hanar exemption never matched
  until `aa52418e`).
- A scene proven to start can still fail (`cha00_quarian_tali`, "no conversation", 1 in 6 on 2026-12-04): the report keeps those
  apart as the runner's, not the mod's.
- **ME2's proven pool is 9 scenes, all on Lazarus** (2026-12-04): its sweep shares say little until scene-reach proves more.
- The second play costs a whole play when the first's findings are stable ones (ME2's two Miranda scenes, 4 min for nothing new);
  not yet skipped by rule.

## 000. The unattended way: the scene sweep (research/114)

One command, no agent needed while it runs: a sampled percentage of each game's first-person scenes, chosen per kind and per what
holds the player (a seat, a ride, a black screen, a walk-and-talk, a far scene: every sweep has some of each), played on the fake
headset stretch by stretch under the run lock, then judged as a sample.

```powershell
tools\scene-check.ps1 [-Plan]                                # after a change: only what it calls for, game by game (below)
tools\scene-sweep.ps1 -Plan                                  # the samples and their cost, no game (default: 5% a stratum, 1 h a game)
tools\scene-sweep.ps1                                        # ME1, ME2, ME3 (about 3 h of the game, plus the waits for the lock)
tools\scene-sweep.ps1 -Games LE2 -Percent 10 -Hours 0 -Plays 3 -AllPlays -Eyes
tools\scene-sweep.ps1 -Report %LOCALAPPDATA%\MEVR\scene-sweep\<sweep>   # judge again, no game
```

**The fast defaults** (research/114 section 9, the owner's yes 2026-12-03), in the sets, scene-reach and the sweep alike:
- **A second play only when the first calls for it** (`-Plays` 2 is the most; `conversation-stance.py --replay-check`: a regression,
  a finding the baseline's plays split on, no baseline record, nothing judged; in the sweep a severity-2 finding; after two, plays
  that disagree). `-AllPlays` plays every one.
- **Lines move on after 5 s** (`-LineSeconds 5`; 0 every line its length; a set entry's `lineSeconds: 0` for a scene whose finding
  needs its lines). ME1 never skips while someone walks; the sequels end a scene once its conversation is over. The pace goes into
  a written baseline; a baseline of another pace is noted in the comparison.
- **After a change, `tools\scene-check.ps1`**: `tools/scene-select.py` classes what changed since each game's baseline: the judge
  alone, its baseline's run judged again (no game); a game's runner, a smoke (its set's first scene); its set or scene code, the
  whole set; other mod code, a smoke everywhere; words and other tools, nothing. `-Full` plays every set whole;
  `-WriteBaseline` plays them whole, every play, and writes the baselines (commit them: the next check counts from there).
- **The sweep samples scenes proven to start in the world** (`scene-sweep.py proven()`), plus `-Explore 1` unproven a game reported
  apart; `-Unproven` samples every startable scene.

Run it in the background (`run_in_background`) and wait for its notification; it waits for the lock itself (`run-lock.ps1 -Take
-Wait`), keeps the cap (no scene starts unless it fits before the hard cap; the deadline pushed after each scene) and restores in a
`finally`. Read `report.md` in the sweep folder: per kind the share of plays with a finding of severity 2 or more, its 95% interval
and the scenes in the whole game it stands for (the trend against the previous sweep beside it); per rule the plays and scenes; the
scenes whose findings varied from play to play (`-Plays 2`); the scenes the runner did not reach (the runner's failure, not the
mod's: kept apart); the eye checks (`-Eyes`, tools/eye-pair-check.py); the seated scenes. `tour-candidates.json` feeds the headset
tour (tools/headset-tour.py plan --from-sweep). Exit code 1 when a play had a severity-3 finding. The regression sets (section 0)
gained `-Plays N` too: a regression then says how many plays showed it, and `-WriteBaseline` merges the plays (what any play showed
is excused: `scene_audit.merge_plays`).

## 00. Offline first: the scene ledger (research/98)

The owner's question "which scenes are troublesome, without playing them" has one command per game:

```powershell
python -I tools/scene_data.py status                      # what the durable home holds (%LOCALAPPDATA%\MEVR\scene-data)
python -I tools/scene_data.py rebuild --games LE2          # makes the scans, doors, ledger, routes, cutscene census that are missing
python -I tools/scene_data.py rebuild --games LE2 --only ledger --force    # the ledger again after a change to the mod's rules
```

(By hand: `python -I tools/scene-ledger.py run --game LE2 --scans <home>\le2\scan --doors <home>\le2\doors.txt [--out <folder>]`.)
Never keep the chain's data in `scratch\`: a drive cleanup took it on 2026-12-05 (gotchas/scene-data-lost-in-a-cleanup).

It needs the plain scans with `pawn` records and `stageNodes` (the scanner since research/98: build it privately, skill
`game-data-census`; base and each DLC, one file each, research/98 section 2), the doors' class dump (`SFXDoor`; ME1 `BioDoor`) and
`mevr-scene-predict` (`tools/build.ps1 -Tree build -Target mevr-scene-predict`; the ledger runs the newest of build, build-mono,
build-trilogy). It prints, and writes into
`%LOCALAPPDATA%\MEVR\scene-data\<game>\ledger` (game data):
1. **the predicted error rate** per kind and rule over the scenes shown in the world (`too-close`, `speaker-hidden`, `in-a-line`,
   `doorway`, `unreachable`, `walk-out`, the opening's `cut`, and the scene-intent model's `face-off-you` and `speaker-behind`:
   `core/vr/SceneIntent`, research/117 section 5): the mod's own `cw::` functions over the scene's places from the files;
2. **the calibration**: per rule, hit and false-alarm rates over the scenes that were played (the stance records through
   `scene_audit.py`, the logs through `conversation-session.py`; a scene has a rule when it shows in half its plays), the places'
   errors (Shepard's mark, the people, where the player engages), and each rule only the game shows with its per-scene frequency;
3. **play next**: the riskiest scenes shown in the world, the unplayed first; `ledger.csv` one row per scene.

Read the calibration before believing a rate (and research/117 for why each miss happens: `tools/offline-gap.py --ledger <run>`
reruns the predictor on the records' places and splits the misses into the player's place, the people's, who moves and the rules'
definitions; on 2026-12-04 the player's engage place was the largest, and the face forecast caught nothing until it is known;
research/117 section 6: the engage place by how the scene starts, and the place rules `unreachable`/`cut` calibrated only on plays
begun where a player engages, so their counts are small until the runner begins scenes by A from the ledger's place): on 2026-11-28 the places were trustworthy (Shepard's mark exact on ME2 and ME3, the
people 83-95% within 1.5 m) and the composition rules were not (their findings come from the AI's arrivals, the squad's and the
player's walks; research/98 section 5). **Before and after a change** to the circle, the opening or the walk: run into two folders
(rebuild `mevr-scene-predict` between) and `python -I tools/scene-ledger.py diff <before>\ledger.jsonl <after>\ledger.jsonl`
(exit 1 when a scene rose); play the risen scenes and two fallen ones (section 0). `inventory` counts what was ever played and
judged. A headset session on ME2 or ME3: `python -I tools/conversation-session.py --game LE2|LE3` (the sequels write ME1's summary
with its `audit` at each held conversation's end since research/98).

## 00b. Offline first, for motion: the continuity census (research/103)

Before playing a scene to see people pop (a line's start pose metres off the pawn, a facing set at once, a re-stage; lane POSE1's
layer, research/le2-conversations-in-world.md section 21), ask the census, which predicts every line's pops from the game files:

```powershell
conversation-scan <ME2>\BioGame scratch\pose-census\le2.jsonl --game LE2 --pose-census --threads 6        # the facts, seconds
conversation-scan <ME2>\BioGame scratch\pose-census\le2-rigs.jsonl --game LE2 --rig-census --threads 6    # each person's mesh
python -I tools/pose-census.py run --game LE2 --census scratch\pose-census\le2.jsonl --scans %LOCALAPPDATA%\MEVR\scene-data\le2\scan --doors %LOCALAPPDATA%\MEVR\scene-data\le2\doors.txt --rigs scratch\pose-census\le2-rigs.jsonl [--tick 0.0111]
python -I tools/pose-census.py scene --census scratch\pose-census\le2.jsonl <scene key> [--scans ...] [--rigs ...]   # one scene, line by line
python -I tools/pose-census.py calibrate --census scratch\pose-census\le2.jsonl --logs <LE2MEVR.log ...> [--rigs ...]  # against the game (ME1: le1.jsonl and a session's LE1MEVR.log, --trails "")
```

`run` prints how many pops each of the layer's tools takes (blend, root lock, over 3 m; facings kept, eased, past the measure), in how
many lines and scenes, **what the player still sees after the layer** at its defaults (a port of ik::inertial's root lock and blend
and cw::StepSceneFacing over each line: gaps drawn as is, blends over 1 s, root locks with their walk-ins played on the spot, facings
eased in view; research/103 section 9), the people by rig (section 10: a person whose mesh the census can't compose is listed, not
counted) and the jumps past 3 m by kind (scene change, real move, shuffle: section 11), then the play-next list. Files in
`scratch\pose-census\<game>`: `walkins.csv` (every root lock: the walk-in's steps on the spot, and `set`/`seq`/`frame` where the root
reaches the pawn), `far.csv` and `far-scenes.csv`. Use the headset's tick (`--tick 0.0111`) for what a player sees; the default 33 ms
is the calibration runs'. The scans need the stage nodes' yaws (the plain scan since research/103) for re-stage turns. Trust: POSE1's
two scenes within 1.2 cm and the facings exact; out of sample, research/103 section 3.1. To judge a change to the layer's thresholds,
change the limits in the tool's head and rerun (seconds), then play one or two of the scenes it moved. **Measure with the ring**: a
development machine keeps each ended scene's trail in `%LOCALAPPDATA%\MEVR\scene-trails` (the newest 50); `calibrate` reads it by
default. With the layer on, its absorbed events (root locks, blends, facings at once, with their raw sizes) cover the whole scene;
with it off, only the trail's last 30 s of jump events (in sight and out of it) and the log's in-sight `pose jump` lines: play the
first 25 s of a scene (scene-reach's `-Seconds`; the scene ends when the runner leaves) or play it with the layer on. In the ledger:
`scene-ledger.py run ... --pose-census <facts> [--rigs ...]` adds `pose-jump` (what the layer still lets the player see) and
`pose-raw` (a pop the layer must absorb), each calibrated per play over the lines it showed.

## 01. Reaching a scene: any ledger row by one command (ME2, ME3; research/99)

A scene the regression sets don't hold is reached by its route, never by a hand-made save:

```powershell
# offline, once per game (tools/scene_data.py rebuild makes the scans, doors and routes; the nav graphs are scanned on demand)
python -I tools/scene-reach.py routes --game LE2                 # again after a run learned arrivals (the durable home's paths)
python -I tools/scene-reach.py sample --game LE2 --per 2        # per kind and per hold (black, ride, seat, a walk-and-talk)
python -I tools/scene-reach.py route --game LE2 --scene <key>    # one route as JSON (what the runner will do)
# in the game (the run lock taken first: tools\le2-halcyon-run\run-lock.ps1 -Take -Wait -Holder <you>, in the background)
tools\scene-reach.ps1 -Holder <you> -Game LE2 -Scene <key>[,<key>...] [-NoPrep] [-Seconds 45] [-NoFallback] [-Plan]
python -I tools/scene-reach.py tally --game LE2                  # started / why not, per kind and hold
```

A route is the save (or fixture, or a ride's `mevr convo pick n`, or `open <BioP_>` from a career's save: the game's own load)
that brings the start's package, the nav graph's walk from a door marker or a node 6-20 m up the floor to where the player stands,
and how a player starts it (A at the event's originator; the trigger walked into; else the level's script fired from its event's
first action, then the start action). The runner checks `mevr stream chunks` before putting the player anywhere (never into a level
that isn't drawn), `mevr setloc` only to the walk's first point, then walks with the stick (`walk:X,Y` lines), faces the thing
(`face:<yaw>`), presses A, and plays the scene with `conversation-walk.ps1 -Stances` (the walk check at each wheel). Each run is one
line of `%LOCALAPPDATA%\MEVR\scene-data\<game>\reach\results.jsonl` (outcome and why; history nothing can make again); what each ride or `open` streamed is learned into
`arrivals-seen.json` and used by the next routes (run `routes` again). Never a romance scene (refused by rule); never
`streamlevelin` or `mevr stream touch`. The failure classes and the counts per kind: research/99.

## 01b. How the scene flows, not only how it starts (research/110 section 11)

A run that answers every wheel with its first card loops on a hub wheel and never plays the other branches (Lazarus's
`procer_vixen_intro_d`: E9-E11 three times in each of three runs, its other replies never taken; Miranda's carry behind another
start). `tools/scene-flow.py` reads the conversation's graph from the plain scans and the per-line predictions of
`stage-once-plan.py` (`plan.jsonl`):

```powershell
python -I tools/scene-flow.py targets --scans %LOCALAPPDATA%\MEVR\scene-data\le2\scan --predicted scratch\walkins\le2-walk2\plan.jsonl --event carry
python -I tools/scene-flow.py plan --scans %LOCALAPPDATA%\MEVR\scene-data\le2\scan --scene <key> --predicted <plan.jsonl> [--toward E5,E7] --out scratch\scene-flow\le2\plans\<key>.json
tools\scene-reach.ps1 -Holder <you> -Game LE2 -Scene <key> -NoPrep -Seconds 120 -Picks cover -FlowPlans scratch\scene-flow\le2\plans
python -I tools/scene-flow.py report --scans %LOCALAPPDATA%\MEVR\scene-data\le2\scan --scene <key> --predicted <plan.jsonl> --log <LE2MEVR.log> [--plan <plan.json>]
```

`targets` ranks the scenes by whether their predicted lines (a carry, a stand, a re-stage) are reachable from the first start;
`plan` prints the lines a `cover` runner should play, its picks, and a target only another start (the scene played again) or a
reply's later entry (a condition) reaches; `report` reads the scene trails (`%LOCALAPPDATA%\MEVR\scene-trails`, the entries as
shown) with the log: the lines, the loops, the replies the wheels offered and the run never took, where it left the plan, and
each predicted event against the log's verdict at its entry (`as predicted`, `NOT CARRIED`, `not reached`). The runner's rule
(`-Picks cover`) and `choose()` are one rule: the fewest taken, then the plan's rank, then the wheel's order; once every card was
taken, a reply that ends the conversation.

- **A target only another start reaches** (`plan` names it): `scene-reach.ps1 ... -StartAt <entry>` with the plan from `plan
  --start <entry>`; the verb is `mevr convo startat <conversation> <entry>` (ME2/ME3, before the start; put back as it ends).
- **A scene that went to the 3D screen** (no trails, no records): scene-reach prints `presence at the opening: ...` before it; a
  `3d-screen?` there means Shepard stands over 15 m from the owner. `-NearScene` walks the player to the scene's people instead.
- **ME1:** `tools\conversation-from-save.ps1 ... -Picks cover [-FlowPlan <plan.json>]` (cards taken by the stick, `mevr thespian
  stick`; `scene-flow.py plan --scans %LOCALAPPDATA%\MEVR\scene-data\le1\scan`).
- **The walk-in rules** in `scene_audit.py`: `walk-on-spot` (legs on the spot 0.5 s+), `walk-in-off-mark` (a carry 50 cm+ off its
  mark); canary `walkin-on-spot` in ME2's set (none yet for the mark: no scene the set reaches carries in the game). Under any way
  but `lock`, ScenePose's on-the-spot guard holds legs that would step in place (research/110 section 12): a `walk-on-spot` there
  is the guard missing a case; the canary's `walkin lock` turns the guard off so the legs step.
- **The scene line by line:** `python -I tools/scene-flow.py timeline --trail <ring file> --scans <scans> --log <LE2MEVR.log>
  [--json [<out>]]`: each line's start, length, speaker, the wheel's reply; each person's place, walk, jumps, walk-ins, re-stages,
  facings; `!` flags (a jump over 1 m across a line's start, a walk-in's body still over 1 s, 3 s with no spoken line). The trail
  keeps positions for its last 30 s only. A scene with no trail (the 3D screen): `report ... --runner <conversation-walk folder>`
  infers its lines from the log and the runner's picks.

## 0. The quick way: the regression set and the rules

1. After a change, start with `tools\scene-check.ps1` (the loop above): it runs the sets below only when the change calls for
   them. By hand, ME1's set: `tools\conversation-audit.ps1 -IgnoreSlot` (about 26 minutes at the 5 s pace; `-Long` adds Virmire's 3-minute scene; `-Only <keys>` a few; `-Plan` prints what it would play). It plays the ten
   scenes of `tools/conversation-audit-set.json`, prints the rules' findings and compares with `tools/conversation-audit-baseline.json`
   (exit code 1 on a regression). A change judged good: `-WriteBaseline` makes its numbers the baseline (commit it); or
   `-Judge <since> -WriteBaseline` from a pass already played. A set entry's `before` is a console line before its scene (the
   scripted walks walk along: `mevr convo follow on`; with the player standing still they wait for him, 120 s). The baseline
   keeps the latest play of each scene since `<since>`, so a pass that only replays a few scenes can replace just those.
   **Read its first block before the findings** (`tools/audit-report.py`, research/69 "Seeing the body in the audit"): per scene,
   how long arm IK drove the body, how long Shepard's drawn hands were read, in view and off the controllers, the snapshots'
   verdicts, the scene's own expectations (`expect` in the set: a console line and a regex, at a time), and the lines starting
   `NOT MEASURED`: a scene whose body was not measured, or whose expectation failed, makes the run fail whatever the baseline.
   Then open `contact-sheet.png` in the session folder (`%LOCALAPPDATA%\MEVR\sessions\<stamp>-audit`): every snapshot of every
   scene, the replayed hands held up in front of the eyes, framed green when both drawn hands are in view and on the
   controllers, red when not, blue outside a scene. A red frame is a body not where the player is: look at that picture first.
   Since item 38 (research/69 "Obvious bugs, measured") the block also says per scene: `drawn:` (the body in view and the people
   in sight, seconds not drawn; the near plane), `the stick:` (replies picked with it held, right-stick holds and how far they
   turned), `conversations played:` (and `WRONG SCENE` when the save played another one or another part), `pictures:` (a flat eye,
   a black HUD panel, a wheel reply cut at its edge). Any rule of `FAIL_RULES`, picture check or wrong scene fails the run.
1b. **The audit's own check: broken runs** (`tools\conversation-audit.ps1 -Canaries -IgnoreSlot`, about 15 minutes, each in a game of
   its own; research/69 "Broken runs the audit must catch"). Each brings a fixed bug back (`mevr convo bodyaway off`, `mevr convo
   showearly off`; and in one shared game, `"game": "opold"`: `hide body on`, `hide person on`, `nearplane off`, `sticklatch off`,
   `stickturn off`) or takes away what the audit needs (no hands), and must be caught; a `BLIND` line means the audit would pass that
   bug. Run them after changing the audit, the runner or the set. **Every bug the owner finds that the audit missed becomes a broken
   run** (a test switch in the mod, an entry in the set's `canaries`) next to its fix.
1c. **A canary for every rule, per game** (lane RULES1, research/98 section 10): `tools/scene-audit-canaries.json` names, for each rule
   of `tools/scene_audit.py` and each game, the broken run of that game's set that must find it, or why none can.
   `tools\scene-audit-canaries.ps1 -Check` holds the table to the rules, sets and baselines (offline; ctest `mevr-scene-canaries`:
   **a new rule needs its row**, a canary on a scene whose baseline already holds the rule proves nothing).
   `tools\scene-audit-canaries.ps1 -Game LE2|LE3 -Holder <you> [-NoPrep] [-Rule <rules>]` plays them (the run lock first) and prints
   `rule -> canary -> fired`; exit 1 when a rule stays quiet. ME1: `-Game LE1` (through `conversation-audit.ps1 -Canaries`, a game
   each). A sequel canary takes `entry` (which entry of a key) and `set` (the entry's fields for the run: a push `walk`, `hands`
   `view`, `walkCheck` false). The walk guard's rules (`walk-through-wall`, `walk-off-ledge`, `walk-across-trigger`) read the
   records' `player.walk.audit` (the sequels' walked path traced apart from the guard); their broken runs switch one guard check
   off (`mevr convo walktriggers off`, `walkguard doors off`, `walkguard floor|walls off`) and push the stick (`mevr convo walk
   toward <yaw> s`, `walk to <x> <y> s`, or the entry's `walk`). **A stick sent before a scene that opens with a cut is held all
   scene** (the walk rule's latch): send it once the scene runs with the entry's `during` (lane RUNS2). eyes-off-body's broken run on
   the sequels is `bodyaway off` + `walkpin hold` + `headdrive off` (the body follower otherwise draws the body under the view).
   Two set entries of one conversation each carry an `id`: the judge keys that conversation `<key>#<id>` from the runner's windows
   (`%LOCALAPPDATA%\MEVR\audit-entries.jsonl`), and an entry the baseline lacks regresses on its findings. Canary plays are left out
   of the ledger by those windows; `python -I tools/scene-ledger.py plays --game <g> --since <t>` gives step 3's tables.
1d. **Faces are judged per look, not per record** (2026-12-03, research/110 section 13). A record catches a head wherever its turn
   happens to be: Lazarus's Miranda read 38 or 75 degrees off the eyes by which side Jacob, the look she turned from, stood on, and
   the old median compare called that a regression. The mod follows each look meant for the player at 10 Hz (`cw::LookAuditSample`,
   the three games) and writes `looks` into every record and the summary: per look `fromDeg`, `settleS`, `allowedS` (0.5 s plus the
   turn at 45 deg/s), `nearestDeg`, `driftS`, `awayS` and a verdict (settled, slow, drifted, off, near, short). `face-off-you` is
   now a look that never turned toward the player (less than half its turn in its time: Wilson's gun pose), stayed past 35 degrees
   for a second after its turn's time, or turned off the eyes for 5 s once on (`aversionS` since 2026-12-04: shorter is gaze
   aversion, part of speaking; older records' `drifted` under 5 s is re-judged as settled). Only looks owed to the player count
   (`cw::LookOwedToPlayer` / `scene_audit.owed_look`, the owner's 2026-12-04 "don't go too wild with the ruleset"): the speaker's
   and the one spoken to, a bystander's within 70 degrees of its body, never one the scene faces to another of its people
   (`cw::AddressesAnother`: Udina speaking to the Council though the game names the player his listener); `face-slow` (minor) one from past 35 degrees
   that arrived late (Miranda's 106 degrees in 3.8 s). A look that ends still turning is `short`, not judged. The baseline counts `looksOff`; records without `looks` (older builds) keep the old two-records rule and the
   median. A regression of a rule that depends on where people stand (`STAGING_RULES`) carries `the staging differs from the
   baseline's: <who>` when the run's people stood 45 degrees or a metre from the baseline's.
2. Any records, any time, no game: `python tools/conversation-stance.py --findings --since <time>` (rules: `tools/scene_audit.py`),
   `--baseline-compare <file>`; `tools\conversation-audit.ps1 -Judge <time> [-JudgeUntil <time>]` judges an earlier run again
   (the sequels: `sequel-conversation-audit.ps1 -Game LE2|LE3 -Judge ...`).
3. A headset session: `python tools/conversation-session.py` lists, per scene, the mod's live audit (`audit:<rule>`: the same rules,
   measured ten times a second in every scene in the world; the summary's `audit`; `convo: audit:` lines).
4. Only when a rule finds something new, read on: `--heads` for that scene, then its sheet, then (below) the by-eye procedure. A
   new kind of fault becomes a rule in `tools/scene_audit.py` with a case in tests/SceneAuditTests.py, a number in `StepAudit`, and
   its row in `tools/scene-audit-canaries.json` (a canary per game, or why none: 1c).

## 1. What the records are

`mevr convo stances on` (the runner's `-Stances`) makes the mod write a JSON per moment to `%LOCALAPPDATA%\MEVR\stances`:
`begin`, `after-dip`, `opening` (2 s), after each walk, whenever someone moved a metre or turned 40 degrees, `line-<entry>` (runner
`-Lines N`), `turned-90/180/0` (runner `-TurnAt N`), `settled`, `end`; in a scripted walk `moment-begin`, `moment` every 1.5 s,
`moment-end`. `mevr convo stance <tag>` writes one now.

| Field | Meaning |
|---|---|
| `player.at` | the held place: **the game's camera**, not the eyes |
| `player.eyes` | where the eyes are drawn: the held place plus the host's view offset (0.43 m back, 0.18 m down) and the head's tracking. "You" in every judgement |
| `player.bodyFromEyesM` | Shepard's head bone from the eyes, flat. 0.06-0.17 m when his body is under the player; more is a fault or a view that walks apart (`detached`) |
| `people[].face` | the head bone's first axis: `toYouDeg` (off the drawn eyes), `toShepardDeg` (off his head bone), `toHeldDeg` |
| `people[].gameLook` | the game's look-at target (`Shepard`, `you` = the eyes stand-in, a name), its rank (99999 = the game's or authored, 100 ours), `aim` (a point along the look, not on the target) |
| `people[].role` | speaker / listener / bystander this line; `owner`, `squad`, `hidden`, `walk`, `held` |
| `others`, `walls`, `circle`, `ahead` | bystanders within 20 m, ray scans at knee and chest, the conversational circle, what will still move |

**The rule the records taught: the player is `PlayerEyes()`, never `gC.hold`** (docs/knowledge/gotchas/held-place-is-not-the-eyes).

## 2. The tools

- `python tools/conversation-stance.py --audit --since <time>`: a row per scene: Shepard's head from the eyes (range), looks meant
  for the player (game target Shepard or the stand-in), how many faces point at the player / at his body / elsewhere, the face's
  median angle off the eyes, the aim's, and the worst. **Start here.**
- `--heads`: every moment, whom each face points at with both angles and the body gap. Then the sheets
  (`conversation-stance.py --since <time>`, PNGs beside the records; Read them): the player up the page, faces cyan, the game's
  aim dotted pink, Shepard's body grey when apart, walls and low things, walks and held places.
- `tools/conversation-from-save.ps1`: `-All -Career John02 -List %LOCALAPPDATA%\MEVR\save-dictionary-list-John02.json
  -FirstSlot 80 -Only 82,85 -Pace full -Seconds 90 -Stances -Lines 6 [-TurnAt 7] [-WanderAt 9] [-EndAfter 4] [-Before "mevr ..."]`.
  `-Before` runs a console line before each scene (an A/B switch). A static scene ends itself once its `settled` stance is written
  (after `-Lines` and `-TurnAt`).
- Console: `mevr convo stance|stances on|off|ahead|turn <deg>|goto [x y]|walk x y s|eyes on|off|follow on|off|pick n|skip|end`,
  `mevr moment`. In a scripted walk `follow on` is a player walking along (the simulated stick after Shepard's pawn); the
  moment records' `walkAlong` says whether the walk is paused for the player, the gap, who is beside Shepard, a line playing.

## 3. The scenes, one per kind (sample; never sweep everything)

| Kind | Save | Notes |
|---|---|---|
| plain stage, the mark a step away (stay) | John02 82 Opold | Opold is a hanar: his head bone's axis is no face (90 degrees always); judge by the game's aim |
| a mark across the room (walk-in) | John02 83 Anoleis | good for `-TurnAt` |
| an NPC's authored walk | John02 84 Wrex on the beach | did not start from its save (plot) |
| a trigger's scene, several people | John02 86 Benezia's death | her own dying animation turns her head |
| framed, in the world | John02 87 Wrex at Fist's | no looks meant for the player |
| staged, cut to Shepard's mark | John02 88, or `%LOCALAPPDATA%\MEVR\squad-saves\John02_70.pcsav` (Kirrahe, Virmire) | `-Save <path> -Action Plot_CH2_Virmire_Rendezvous_20.jug20_sal_captainkirrahe_dlg.BioSeqAct_StartConversation_1 -Class BioSeqAct_StartConversation -Seconds 175` (black screen at 135 s) |
| the baseline wheel conversation | John02 85 Chorban, 89 Avina | |
| the Council (staged; a moment, then the hearing) | John02 80, 81 | `-Pace skip` or `-EndAfter`; long |
| moments (scripted walks) | John02 80, 81 (walk-ins), 90 (Chellik on foot), 91-93 (touches) | records `moment-*` |
| the squad, a walk-in by the view | John00 squad saves 80 (Girard: the body stays on its mark), 84 Zabaleta, 81 Dr. Michel | `-Career John00 -List %LOCALAPPDATA%\MEVR\squad-saves\list.json -SaveDir %LOCALAPPDATA%\MEVR\squad-saves` |

## 4. The procedure

1. **Make the question a number** before running: "a face meant for the player points at his eyes within ~20 degrees, and never
   nearer Shepard's head bone when that is 0.3 m or more away"; "Shepard's head within 0.2 m of the eyes after a turn".
2. **Run once with the current build and the new measure** (add the field to the record first if the question needs one: a
   record field costs nothing and makes every later audit cheaper). One scene per kind; `-Lines` so heads are seen per line.
3. **Read**: `--audit`, then `--heads` for the rows that look wrong, then the sheet. Separate artefacts from faults:

   | Looks wrong, isn't | Why |
   |---|---|
   | a constant 90 degrees for one person | a skeleton whose head bone axis isn't the face (hanar); check the pink aim |
   | one line 50-85 degrees off | the line's own authored gesture (Girard's line 38 in every run) |
   | 0.4-0.6 m for half a second at a cut | the view settling after the opening's dip |
   | someone "at his body" with no look target on Shepard | facing someone who stands near the hidden mark (Garrus toward Girard, 2 m from it): check `gameLook.target`; the real fault is a target `Shepard` while `bodyFromEyesM` is 0.5 or more |
   | someone in their own animation | Benezia dying; seated people |
   | far people "at his body" | 10 m away the eyes and his head are the same bearing: look at the angles, not the label |
   | aim 20-25 degrees off in every scene | the aim is the last link's point along the look, not the target |

4. **Fix, then A/B in one run**: give the fix a console switch (as `mevr convo eyes on|off`) and run the scenes twice with
   `-Before`; or rerun only the scenes that failed. Compare the `--audit` rows of the two passes (split them by time).
5. **Write it down**: research/69 (an item in the status list, a section with the run tables, a log line), docs/systems/conversations-world.md
   (names and rules), CHANGELOG (in the player's words), notes/headset-checklist.md (what the owner should
   see), and docs/knowledge/gotchas if the same cause bit twice. Then land and install (`fake-headset-run`).

## 5. Normal numbers (2026-11-12)

- Shepard's head bone 0.06-0.09 m from the drawn eyes when the player stays or walks in with the body, 0.09-0.14 m after a staged
  cut; the eyes do not move when the right stick turns.
- A face meant for the player: median 6-11 degrees off the eyes, up to about 22 (the look-at chain's reach and the game's
  nods); a body re-faces only past 80 degrees for a second.
- A walk-in by the view (the body on its mark, `detached`): the eyes stand-in is on (`his looks moved to your eyes`), the
  person spoken to faces the player (`facingsToEyes`), faces 7-14 degrees off the eyes.
- A moment: Shepard's hidden pawn walks the track (the gap grows to many metres while the player stands still); the people near
  have **no look-at target** (`gameLook` null): their faces are the matinee's animation, so "Looks meant for you" is 0 and a face
  "at his body" is the animation's, not a look. The stand-in has nothing to move there (A/B identical, 2026-11-12).
- The live audit in the summary (`audit`): `gapMaxM` 0.07-0.13, `faceOffMeanDeg` 7-12 in plain scenes; known findings, in the
  baseline (2026-11-12): Benezia's `face-off-you` (her dying animation, mean 46), the hearing's `eyes-off-body` (0.70 m for
  1.3 s, 2.5 s in), Ashley's `speaker-behind` at Kirrahe's camp (her stage mark, minor), Tali's `squad-behind` at Zabaleta's
  (at the rule's edge), Girard's `face-off-you` near the quarter line (his line 38's gesture); `faceAxisUnknown` 1 for Opold.
  Since the per-look judge (2026-12-04): Opold clean (the hanar exemption matched by the pawn's id); Girard's and Benezia's
  `face-off-you` stay (their lines' gestures turn the head 86-89 degrees off while the game's look stays on the player).
- A crash during a load after a scene: read `crash-breadcrumbs.txt` and symbolize it with the deployed PDB (`ASI\LE1MEVR.pdb`,
  copied before the next deploy overwrites it) by `python tools/resolve-native-symbols.py <copy of the ASI> <rva...>`.
- A gap of 0.3 m or more that stays after a cut is a placement fault: check the log for `the opening's eyes were drawn` and the
  record's `player.at` against `player.eyes` (they must be the view offset apart, about 44 units back and 18 down).

Not covered by the records: scenes on the 3D screen (no first-person eyes) and flowed scenes on foot (no conversation mode;
Shepard's body is the player's there).

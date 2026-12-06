<!-- SPDX-License-Identifier: MIT -->
# The second first-person block: quality on the scenes a player meets (proposed 2026-12-05)

**Status: running since 2026-12-06 01:18 (the owner's yes: "Yes, run it"; 16 hours, the landing rule as written).** Its ledger is
`scratch/session-ledger/block-20261206.jsonl`; the report will be research/120. The same goal as the night of 2026-12-04/05 ([research/119](../research/119-night-2026-12-04.md)):
the best first-person experience in VR, scenes the player walks into as Shepard and watches play out. A block of 12 to 24 hours.
This plan replaces that night's plan; its record stays in research/119.

## 1. What failed last night, and why it was not mitigated in time

Outcome: **0 scenes made playable by the mod** in 12.6 hours; 32 commits, most of them in the test runner.

| # | What failed | The numbers | Why it was not mitigated inside the night | What changes |
|---|---|---|---|---|
| F1 | **The plan aimed at the wrong bottleneck.** It assumed most scenes were not playable. | Of 72 distinct scenes judged since 11-28, 66 are playable by the owner's metric (ME1 26 of 27, ME2 28 of 30, ME3 12 of 15). | The count by distinct scene was first made at 09:20, hour 8. The ledger's ticks counted attempts and starts, so "playable" never showed as already high. | Baseline the metric before any work (phase 0); the ticks count clean scenes by distinct scene. |
| F2 | **Reach: every runner fix exposed the next failure class.** | 117 scene attempts in 8 h, 53 started; the proven pool ME2 17 to 19, ME3 6 to 6 (targets 30 and 20). Classes in turn: off-foot arrival, level not streamed, walk stalled, start gated by plot state, load failed, spawn in the wrong volume, spawn behind a wall, spawn before the level is in. | Each class is a different mechanism, found only by a 25-minute stretch. The root cause (scenes played outside their place in the game: a late save, `open <map>`, no plot state) is not a runner patch. | No new runner mechanism in this block (section 5). |
| F3 | **The levers were measured on a pool that cannot start.** | 265 presence-table scenes: 144 are barks (11 of 12 fired with nothing beginning); ME3 only by direct fire, which hides the stunt actors. No lever reached 10 plays. | The pool's make-up was looked at after three lever stretches, not before. | A pool is checked offline (does it start by a player's action, from an arrival that has its state) before game time goes to it. |
| F4 | **Fixes built on an untested cause.** | in-a-line: the walk fix works, the line did not move (the cause is the stage or formation). Vantage: a feature of hours, 1 place found in 5 far openings. | No step required the cause to be shown from the records before code. | Diagnose first, with a gate (section 4, phase 3). |
| F5 | **Judge artifacts took the quality phase.** | 71 of 140 authored-motion plays were the runner's missing body base; Liara's eyes-off-body was a black frame; 4 of 6 eyes-off-body scenes were fixed before the night. | Findings were ranked by count, not first sorted into real, artifact, already fixed. | Triage each class from records and one eye sheet before a fix. |
| F6 | **The time audit caught overruns, not direction.** | The ledger booked 316 of 756 minutes (42%); several problems were entered after the work (0 minutes); kinds were self-labelled (feature 203, runner 52) while most code was the runner's. The oversight session caught the drift, and its guard (no second runner change) was broken twice. | The ledger had no measure of what a commit touches and nothing forced `start` before work. | The ledger sorts minutes by the files a problem's commits touch; a game run is refused with no open problem (phase 0). |
| F7 | **Tool slips cost stretches.** | A pinned build (fixes not in the runs), a sweep that sampled 0 scenes (`-Retry`), two parse errors committed, three wrong spawn places. About 10 to 25 minutes each. | Each was found by running it in the game. | Dry run before the lock; the run build follows main (`-Follow`, done); a parse check in ctest. |
| F8 | **Nothing built reached the player.** | Four things wait for a yes: the provisional body base (authored motion 0 of 5 with it, 3 of 3 without), the moment-end pop-in, the vantage, the levers. | Decisions were listed in a report at the end; nothing made them quick to take. | A decision pack with eye sheets, sent in hour 2 (phase 1). |
| F9 | **ME1 was left out**, the game with the best reach (96 proven scenes, about 30 scenes an hour against 7 starts an hour on the sequels). | 0 ME1 plays in the night. | The plan chose the sequels by their first-person share. | ME1 is the first test bed of every shared rule. |

## 2. What the findings say

- By rule the width is there: scenes shown in the world ME1 296 of 309, ME2 468 of 581, ME3 599 of 757 (on the sequels inside the
  experimental first-person mode, off by default).
- In the scenes the runner reaches, the hard faults are few: 6 of 72 scenes unplayable (eyes-off-body 3, person-not-drawn 3,
  look-at-body 2, vanished-in-view 1, hands-off-controllers 1; a scene can have two).
- What a player would notice is composition: of the 66 playable scenes, **11 have a face turned past the player, 9 have people in a
  line, 8 have someone within half a metre, 4 a speaker behind** (some play of the scene; severity 2, outside the playable metric).
- The offline predictor cannot stand in for the game: it predicted 1 of 17 observed in-a-line scenes and 0 of 19 face-off-you
  (`scratch/scene-ledger/<game>/ledger.jsonl`, predicted against observed). A fix is verified by plays.
- The large gap left is not quality: 265 sequel scenes on the 3D screen by the presence table and ME3's 39% of scene time on the
  screen (546 cutscenes with no track for Shepard). Both are gated on reaching scenes in their place in the game (section 5).

- **The widest fault is one the judge has no rule for: people relit.** The owner, 2026-12-06: when a dialogue starts after an
  earlier camera-framed scene, each of the squad and the NPCs stands in custom lighting, "incredibly distracting"; the level's own
  ambient light should be what lights them. The mod's own log agrees (`X's light:` lines, `game/SceneLighting` Watch, 47 ME2
  scenes kept from 12-04/05): **46 of 47 scenes have someone in custom light** (109 of 216 person-states: a rim light 109, a
  tinted fill 87, a tinted key 68, a rim aimed from the director's camera 33; the player's own body 24). Examples at a
  conversation's first tick: Wilson key (2.0, 1.5, 0.0) and a 5x rim, locked; Tali's fill (0.4, 0.2, 0.1) and an 8x rim from the
  camera. The fix of 12-03 (`scene_lighting::Hold`) stops new keys and writes back "the light from before the key", and that
  light is the leftover of the earlier scene: its log says `0 people's light from before kept (0 writes)`. ME1 and ME3 have no
  `light:` line in any kept log: unmeasured.

So this block goes to **depth on the scenes that can be reached**: the lighting first (the widest), the hard faults, composition
by class, then the walk-in.

## 3. Roadblocks I expect

| # | Roadblock | How likely | Tripwire | Response |
|---|---|---|---|---|
| R1 | A class's cause is the scene's authored staging, not the mod's rule (in-a-line last night). The fix is then a new behaviour (people moved), which needs the owner's yes. | High for in-a-line, medium for too-close | The diagnosis puts under half of the class's scenes on one cause of ours | Built behind a key, on only in runs, proposed with numbers; no default changes. |
| R2 | The sample is too small to prove a fix: 4 to 11 scenes a class, and a finding can show in 23 of 28 plays or 1 of 80. | High | Fewer than 3 plays before and after for a scene | Before = the play history; after = 3 plays a scene; reported by distinct scene with the play counts. |
| R3 | A finding is the judge's or the runner's artifact (three times last night). | Medium | The eye sheet of the finding's frame shows nothing wrong | The judge is corrected with a test; the class's count drops; no mod change. |
| R4 | Sequel people do not walk when asked (18 of 44 goal walks stalled). | High | A fix needs an NPC to walk on ME2 or ME3 | Prefer rules that turn or place at the opening over rules that walk; a walk rule is ME1's first. |
| R5 | The game is taken (other sessions hold the lock; one did last night), or a failure comes from another session's uncommitted work. | Medium | The lock refused; a failure not reproducible from the run build | Offline diagnosis of the next class meanwhile; runs only from the run worktree's build. |
| R6 | A hard-fault scene cannot be reached to check its fix (ME3's Earth opening). | High for ME3's two | One try of 20 minutes | Parked with the scene named; no reach work. |
| R7 | A shared-core change regresses ME1. | Medium | `scene-check.ps1` after each change; the ME1 audit set at the end | Reverted, not debugged inside the block. |
| R8 | The numbers improve and it feels worse (a head snapping to the player). | Medium | Not measurable on the fake headset | Eye sheets for each fixed scene; a headset-checklist line; new behaviours wait for the owner. |
| R9 | I drift into the runner again, or onto one stubborn class. | High | Runner files past 10% of booked minutes; a class past 2 h | The ledger stops it (phase 0); park and take the next class. |
| R10 | The first mod rebuild between scenes fails (`-Follow` has only shown "current" and "deferred" there). | Medium | `BUILD failed` in a sweep | Builds at stretch boundaries only. |
| R11 | The owner's decisions stay open, so the installed game does not change. | Medium | No answer by the report | The report lists each with its sheet; nothing is switched on without a yes. |
| R12 | Lighting: the game writes the light again natively each tick (the cinematic state of `BioDynamicLightEnvironmentComponent` is native and unread), so a written value does not hold. | Medium | The log shows the same person's light written every tick, or the eye sheet unchanged with the numbers neutral | Write each tick while it differs (the module already does); if the picture still differs, 30 minutes of Ghidra on the component's tick, then parked with what was read. |
| R13 | Lighting: in a dark set the director's key light is what makes a face readable; in ambient light the person is too dark. | Medium | A person's face region in the eye sheet below a luminance floor (set from the same person on foot in a lit room) | Reported per scene with its sheet; no relighting of our own without the owner's yes. |
| R14 | Lighting: ME3's key adds a real light rig (`SFXLightRig`, 4,789 of them), and ME1 has no lighting track at all (its relighting is native). One rule may not cover three games. | High for ME3, unknown for ME1 | ME3: neutral numbers and a lit rig still in the sheet; ME1: the measurement shows custom light with no track to switch off | ME2 first (measured), then each game by its own measurement; a game not covered is reported as open, with its numbers. |

## 4. The plan (16 hours; section 6 extends it to 24)

Measured per game by distinct scene, from the stance records: **playable** (the owner's metric) and **clean** (playable, and a
play with no face-off-you, in-a-line, too-close or speaker-behind). Baseline: playable 66 of 72, clean 60 of 72.
Target: no person in custom light in a scene held in the world on ME2 (46 of 47 scenes to 0), ME1 and ME3 measured and fixed or
reported open; the 6 unplayable scenes each fixed or explained by a rule; each composition class at most half its scenes (11, 9,
8, 4 to 5, 4, 4, 2); no ME1 regression.

| Phase | Hours | Game time | What | Stop rule |
|---|---|---|---|---|
| 0. Baseline and the audit's repairs | 1.0 | none | In this order: (1) `tools/scene-scoreboard.py` and the baseline numbers (playable, clean and class counts by distinct scene, per game; the ledger's tick prints them); (2) the ledger books minutes by the files a problem's commits touch (runner, mod, judge) and calls a stop at the runner's 10% and at a class's 2 h; (3) `scene-sweep.ps1` refuses to take the lock when this session's ledger has no open problem (in the sweep's own script, keyed on `scratch\session-ledger\current.txt`: not in `tools/hooks/rules.json`, which every session's runs go through); (4) ctest `mevr-ps1-parse`. | 1 h hard: what of (2) to (4) is not done then is dropped, not resumed. |
| 1. The decision pack | 1.0 | 1 stretch | Eye sheets for the four waiting decisions (the provisional base on and off in a first scene, Tali's return at the moment's end, the vantage marker and its walk, a presence scene overheard), each with its numbers and options; sent to the owner, not waited for. | One stretch. |
| 2. Lighting: the level's own light on everyone | 2.5 | 3 stretches | The steps of section 4a. | 2.5 h, one resume; a game not covered is reported open. |
| 3. Hard faults | 2.5 | 2 stretches | The five rules that make 6 scenes unplayable, a class at a time: sorted from the records and one eye sheet into real, artifact, already fixed; a real one fixed by a rule with a unit test; its scenes replayed. | 45 min a class; an unreachable scene is parked after one try. |
| 4. Composition | 5.0 | 5 stretches | face-off-you, in-a-line, too-close (speaker-behind in the extension), 100 min each: (1) 30 min offline: for each scene of the class, who, by how much, when, and whether the mod or the scene put them there; (2) the gate: a fix only if at least half the scenes share a cause of ours; else R1; (3) the rule in `core/vr` with a test fed the recorded places; (4) A/B on ME1 (the class's scenes and 10 others, 3 plays), then on the sequels' scenes; (5) by distinct scene, an eye sheet for each fixed scene. | 100 min a class, one resume. |
| 5. The walk-in | 1.5 | 1 stretch | A count from the logs of every reached scene: walk-in openings that ended in the world, were cut, or walked on the spot; the vantage's option C (reach relaxed) measured in runs only, for the owner's decision. A fix of the largest failing class moves to the extension. | Two still ticks. |
| 6. The gate and the report | 1.5 | 2 stretches | ME1's audit set and the sequels' baselines (`scene-check.ps1`), the three build trees and the tests; `research/120`; headset-checklist lines; the decisions with their sheets. | Fixed. |
| Reserve | 1.0 | | Refused locks, a crash, a failed build. | |

### 4a. Phase 2: lighting (the owner's ask, 2026-12-06)

The rule: **while a scene is held in the world, and on foot afterwards, every person the player can see (the speakers, the
squad, bystanders, the player's own body) is lit by the level's light alone**: no director's key, fill or rim, on any game. On
foot too is the owner's answer (2026-12-06): a scene's end leaves nobody in its last key's light. Scenes on the 3D screen keep
the director's lighting while they are shown (they are seen through his camera), and end in the level's light like the others.
It is the existing rule (`[Cinematics] worldLighting = 0`, the owner's reports of 11-29 and 12-02) made to work, so it lands on.

1. **Measure first (30 min, 1 stretch).** `Watch` on every game and in moments too, not only conversations: find why ME3 and ME1
   log no `light:` line (ME3: `SequelConversationWorld.cpp:4342` is reached only for a placed conversation; ME1:
   `ConversationWorld.cpp:9771`). One stretch a game on scenes that start (ME2 Lazarus and Freedom's Progress, ME1 three of the
   audit set, ME3 the Citadel fixture's), with the same person's light logged on foot before the scene: the neutral reference.
   Expected neutral, from Miranda and Jacob untouched: key (1, 1, 1), fill (1, 1, 1), rim 0, unlocked.
2. **The neutral light (45 min).** `scene_lighting::Hold` writes the neutral light, not `InitialLightingData`: the person's light
   environment's own defaults (the component's archetype, read by reflection; the literal values above only if the archetype
   reads the same in the measurement), `bLockEnvironment` off, `RimLightControl` the key's, ME3's `CinematicLightRig` none, then
   `bHasDirtyInterpProperties`; for everyone `Watch` is given, each tick while it differs; each write journaled. What each
   person had is kept and written back only when the scene goes to the 3D screen while it plays (the director's light for his
   camera); at the scene's end `Release` leaves the neutral light and writes nothing back. Moments call `Hold` and `Release`
   as conversations do.
3. **The judge sees it (30 min).** The stance record lists each person's light (`light`: key, fill, rim, from, locked); rule
   `relit` in `tools/scene_audit.py` (severity 2: a person in sight not in the neutral light; a test in `SceneAuditTests.py`);
   the scoreboard counts it by distinct scene like the composition classes.
4. **A/B (45 min, 2 stretches).** The same scenes with `[Cinematics] worldLighting = 1` (the director's light kept) and 0: the
   `relit` count by distinct scene, and a snapshot pair of one person's face before and in the scene on each game
   (`tools/snapshot.ps1`): the mean colour of the face region within a tolerance set from two snapshots of the same pose on foot.
5. **On foot too (the owner, 2026-12-06; 30 min inside this phase's stretches).** Today the squad walks on after a scene in
   its last key's light (locked). The neutral light is written at every scene's end, the 3D screen's scenes included (a
   screen scene never called `Hold`, so its end writes the neutral light for everyone its lighting tracks touched), and once
   after a load for people a save left in a scene's light. `Watch` keeps logging for 10 s on foot after each scene, so step
   1 counts the leftover before the fix and step 4 after it; `relit` judges those on-foot records as it judges the scene's.
   Passed when no person in sight is `relit` 10 s after a scene's end on any game.

Rules for every phase: a problem is opened in the ledger before work and before any game run; the game plays the run worktree's
build with `-Follow`; every sweep is sampled dry before the lock is taken; a bug fix of an existing rule lands on, a new
behaviour lands behind a key that only the runs turn on; nothing is installed.

How results are counted (the oversight's review, 2026-12-05):
- **Triage before any count.** A class is sorted into real, artifact and already fixed, with one eye sheet of the class, before a
  scene is called made playable or made clean.
- **Judge corrections in their own column.** A scene that turns clean because the judge or the runner was corrected is reported as
  a correction, never inside the improvement. Every tick and the report have three columns a class: fixed in the mod, judge or
  runner corrected, open.
- **Per game at every tick.** ME1, ME2 and ME3 apart. The baseline's faults are the sequels' (5 of the 6 unplayable scenes; of the
  composition hits ME1 has 3, ME2 17, ME3 8), so ME1 gains alone are not the block's result: a rule proven on ME1 counts when the
  sequels' scenes of its class move too, or it is reported as ME1 only.

## 5. Not in this block

No new runner mechanism: the spawn's streaming, the path-following walk (`FindPathToward` on the player's controller) and a
plot-state setter stay proposals. Existing tools are run as they are. Runner files are capped at 10% of the booked minutes.
What the big gap needs (the presence table's 265 scenes, ME3's cutscenes) is scenes reached in their place in the game: saves
along the story or the plot state set before a start. That is a project of its own, sized after this block.

## 6. Hours 16 to 24, if the block is 24

speaker-behind and squad-behind (1.5 h); the walk-in's largest failing class by rule (1 h); one resume of each parked class (1 h); a wider sample with the existing tools only (ME3's
19 presence conversations, the hubs' press-A scenes with the path spawn: 1.5 h of game time) and a new baseline (0.5 h); every
fix together on the sequel sample (1 h); the report (0.5 h); reserve (1 h).

## 7. The owner's answers this needs

1. Quality first on all three games, as above, or the sequels' reach first.
2. The landing rule: bug fixes of existing rules on, new behaviours behind keys.
3. 12 or 24 hours.
4. ~~Lighting on foot~~ answered 2026-12-06: **on foot too**. Nobody keeps a scene's light after it ends (4a, step 5).

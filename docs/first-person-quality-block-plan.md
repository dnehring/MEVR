<!-- SPDX-License-Identifier: MIT -->
# The second first-person block: quality on the scenes a player meets (proposed 2026-12-05)

**Status: proposed, waiting for the owner's yes.** The same goal as the night of 2026-12-04/05 ([research/119](../research/119-night-2026-12-04.md)):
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

So this block goes to **depth on the scenes that can be reached**: the hard faults, then composition by class, then the walk-in.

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

## 4. The plan (16 hours; section 6 extends it to 24)

Measured per game by distinct scene, from the stance records: **playable** (the owner's metric) and **clean** (playable, and a
play with no face-off-you, in-a-line, too-close or speaker-behind). Baseline: playable 66 of 72, clean 60 of 72.
Target: the 6 unplayable scenes each fixed or explained by a rule; each composition class at most half its scenes (11, 9, 8, 4 to
5, 4, 4, 2); no ME1 regression.

| Phase | Hours | Game time | What | Stop rule |
|---|---|---|---|---|
| 0. Baseline and the audit's repairs | 1.0 | none | In this order: (1) `tools/scene-scoreboard.py` and the baseline numbers (playable, clean and class counts by distinct scene, per game; the ledger's tick prints them); (2) the ledger books minutes by the files a problem's commits touch (runner, mod, judge) and calls a stop at the runner's 10% and at a class's 2 h; (3) `scene-sweep.ps1` refuses to take the lock when this session's ledger has no open problem (in the sweep's own script, keyed on `scratch\session-ledger\current.txt`: not in `tools/hooks/rules.json`, which every session's runs go through); (4) ctest `mevr-ps1-parse`. | 1 h hard: what of (2) to (4) is not done then is dropped, not resumed. |
| 1. The decision pack | 1.0 | 1 stretch | Eye sheets for the four waiting decisions (the provisional base on and off in a first scene, Tali's return at the moment's end, the vantage marker and its walk, a presence scene overheard), each with its numbers and options; sent to the owner, not waited for. | One stretch. |
| 2. Hard faults | 2.5 | 2 stretches | The five rules that make 6 scenes unplayable, a class at a time: sorted from the records and one eye sheet into real, artifact, already fixed; a real one fixed by a rule with a unit test; its scenes replayed. | 45 min a class; an unreachable scene is parked after one try. |
| 3. Composition | 6.0 | 6 stretches | face-off-you, in-a-line, too-close (speaker-behind if time), 2 h each: (1) 30 min offline: for each scene of the class, who, by how much, when, and whether the mod or the scene put them there; (2) the gate: a fix only if at least half the scenes share a cause of ours; else R1; (3) the rule in `core/vr` with a test fed the recorded places; (4) A/B on ME1 (the class's scenes and 10 others, 3 plays), then on the sequels' scenes; (5) by distinct scene, an eye sheet for each fixed scene. | 2 h a class, one resume. |
| 4. The walk-in | 2.5 | 2 stretches | First a count from the logs of every reached scene: walk-in openings that ended in the world, were cut, or walked on the spot. Then the largest failing class by rule. The vantage's option C (reach relaxed) measured in runs only, for the owner's decision. | Two still ticks. |
| 5. The gate and the report | 1.5 | 2 stretches | ME1's audit set and the sequels' baselines (`scene-check.ps1`), the three build trees and the tests; `research/120`; headset-checklist lines; the decisions with their sheets. | Fixed. |
| Reserve | 1.5 | | Refused locks, a crash, a failed build. | |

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

speaker-behind and squad-behind (2 h); one resume of each parked class (1.5 h); a wider sample with the existing tools only (ME3's
19 presence conversations, the hubs' press-A scenes with the path spawn: 1.5 h of game time) and a new baseline (0.5 h); every
fix together on the sequel sample (1 h); the report (0.5 h); reserve (1 h).

## 7. The owner's answers this needs

1. Quality first on all three games, as above, or the sequels' reach first.
2. The landing rule: bug fixes of existing rules on, new behaviours behind keys.
3. 12 or 24 hours.

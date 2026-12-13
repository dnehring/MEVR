<!-- SPDX-License-Identifier: MIT -->
# First-person conversations across the trilogy

Agreed 2026-12-12. Codex owns dialogue tuning. This is the execution plan for
[T49](trilogy-plan.md) alongside the [issue register](knowledge/first-person-dialogue/open-issues.md)
and [confidence plan](scene-confidence-plan.md). The ME3 opening is the first end-to-end milestone.

## Current priority

On 2026-12-12 the owner asked to “make the offline director simulator our
primary workstream”. Repeated launches, approach walks and dialogue waits
limit iteration. Start with Miranda's introduction and briefing. Keep
scene names in test data only. Run package timelines and replay captured
inputs through shared C++ decisions before booking new game time.
See the [simulator guide and measured limits](director-simulator.md).
The ME3 opening remains the broader acceptance milestone.

## Outcome and constraints

The player can look and move naturally as Shepard while understanding who is speaking, what they
care about and what happened. Preserve the headset pose, tracked hands, physical scale, choice
timing, scripted outcomes, authored NPC gestures and formations. No forced gaze. Leave cinema as
the default. Obtain the owner's choice before introducing a new interaction or changing a default.
The approved plot setter is a fixture aid only. Identifiers belong in test routes, never in policy.

## Decision process

At entry, line change, movement, visibility change, scripted event and exit, collect a dated sample
of the current facts. Keep the current action between changes. Record the previous decision, reasons,
missing inputs, requested action and actual result. Do not interpret missing observations as passes.

1. Determine whether Shepard has a physical role here. Preserve established remote-shot, load,
   moment and seat handling. Separate a camera cut from a change of room, cast or time.
2. Identify who owns each action. An authored target, tracking path, fixed pose, formation or
   required prop constrains fallback behaviour. Separate look, turn, translation and visibility.
   A person who cannot walk can still glance. A different speaker need not trigger a restage.
3. Determine the intended addressee and point of interest from listener, gaze, stage, animation,
   camera and event timing. In ambiguous cases retain the authored action and record uncertainty.
4. Evaluate candidate locations and routes against floor support, clearance, occlusion, the
   player's likely path, travel time, animation travel and what both eyes can see. Reject impossible
   candidates before ranking. Prefer continuity and small corrections among equivalent outcomes.
5. Execute through existing game adapters. Observe progress and end conditions. Cancel stale intent
   on a new line, motion takeover or actor replacement. Release temporary state on every exit.

Use pure decisions in `core/vr` and thin observations in `ConversationWorld` and
`SequelConversationWorld`. Keep `SceneIntent`, `StageOnce`, `SceneContinuity`, `WalkGuard` and the
circle as cooperating rules. Introduce a new branch only with an observed failure, a contrasting
case that must stay unchanged, and an offline test. Reuse existing evidence before adding probes.

## Execution order

| Stage | Work and evidence | Exit check |
|---|---|---|
| 1. Attention | Build matching host and mod. Sample a free speaker, fixed actor, third-party exchange and bystander. Record target, bearing, turn, line and dwell while moving. Use ME1 staged dialogue, ME2 Lazarus or Normandy and ME3 stunt actors. | A free speaker can follow after dwell. No player-driven pivot of a held body, stolen authored target or synchronized bystander turn. Verify both sides of glance thresholds and recovery. |
| 2. Placement | Use the [on-foot Normandy procedure](../research/normandy-debrief-height.md). Capture opening to 40 s, then exit. Separate pin, camera, actual pawn XYZ, final mesh transform, feet, supporting surface and trace miss. Correlate placement and root correction with stereo frames. | Identify the first loss of support or wrong view. Reproduce the mechanism in another case or synthetic counterexample. Compare matched runs with the correction off and on, including a legal height change. |
| 3. Movement | Classify real travel, camera cheats, obstructed routes, walk-ins and departures. Reuse collision and AI movement, coordinate root motion, foot travel and visibility. Check Ashley's entrance, Wilson, a blocked doorway and squad traffic. | No new in-view jumps, slipping, crossing the player, visible disappearance or stuck exits. Track failed paths and timeouts separately. Preserve natural NPC walks. |
| 4. Coverage | Maintain a matrix by game, scene class and build. Distinguish predicted, reachable, started, first person, completed, measured, repeated and headset reviewed. Include regression counts and failure class. | Each claimed capability has a positive and negative control. Unreachable and missing records remain visible. Report per-scene counts separately from plays and frame samples. |
| 4B. [Automated cinematic evaluation](scene-judge.md) | Compare time-based local rules with blinded model reviews of anonymized scene evidence. | Validate against controls and held-out human labels. Preserve disagreement and missing evidence. |
| 5. Director intent | Align shots with lines, changes of gaze, reactions, entrances, reveals, prop actions and location changes. Run inferred decisions offline before applying them. | A deliberate look away survives. The player can see the cause and outcome of a reveal without a forced head turn. Ambiguous shots retain the existing fallback. |
| 6. Social and environmental continuity | Inspect changes at cuts in both eyes, including light, shadows, doors, props, background people and effects. Check return to idle, attention handoffs and personal space. Coordinate with lighting and body owners. | Matched images and target timelines distinguish deliberate change from popping. No extra attention while idle or permanent state after exit. |
| 7. Embodiment | Compare standing and seated calibration, head lean, body, arms, walk boundaries and transitions. Keep authored Shepard logic independent of player motion. Present interaction options before implementing a new control. | Test standing, seated, skip, interruption and resume. No detached hands, forced body animation, unintended movement or lost progression. |
| 8. Learning | Label failures from witnessed outcomes. Compare the explicit rules against a simple baseline on held-out conversations. Only then try a random forest offline to discover interactions. | Split by scene family and map, never by frame. Report misses, false alarms, coverage and sample counts per class. Promote only explainable rules confirmed on unseen cases and in a controlled replay. |

## Integration and regression

For the ME3 elevator, walk to trial and hearing, follow the same player from arrival through return
of control. Verify visible stunt actors, body under the eyes, movement on the route, the intended
addressee and no view of a second Shepard. Check each component separately before claiming the sequence.
Retain ME1 formation and ME2 seated controls. Track comfort and frame cost separately from visual success.

For each change run the matching unit tests and predictor, compare ledger inputs and outputs, then
use `scene-check.ps1 -Plan` and the required game sets. Preserve failures across retries. Do not
rewrite baselines on a passing retry. Refresh the durable ledgers after captures, reconcile misses
and update the issue register. Use the repository run lock and backup/restore scripts for every
stretch. Stop after two failed attempts at a step and diagnose offline. Log the commit, fixture,
settings, entry conditions, observed outcome and restoration result. Keep raw assets and saves private.
Build, offline checks, live evidence, headset comfort and release acceptance are separate milestones.

## First execution

The [selective review and director track update](scene-judge.md#selective-routing)
adds offline camera, animation and dialogue graph analysis. It records
uncertainty and advisory judgments separately from the player's game.

2026-12-12, stages 1, 2, 4 and 5. Built the matching ME2 development pair and ran the
[on-foot setup](../research/normandy-debrief-height.md#first-protected-trial-2026-12-12).
Setup succeeded up to the trigger. The scene never produced dialogue. Live attention, support
under the feet and headset feel remain unverified. The run ledger called for a phase change,
so the next work used offline controls. Player settings and runtime policy stayed unchanged.

The scoreboard window from November 28 to the pre-run check on December 12 had 696 plays of
72 judged scenes across builds, variants and deliberate canaries. Of 65 clean at least once,
28 were repeatedly clean, 16 had one clean play only and 21 mixed clean and other outcomes.
16 scenes had both playable and blocking outcomes. These overlapping measures cannot estimate
the failure rate of the installed build. Use a matched build and route for acceptance.

Run `python -I tools/scene-addressee.py <ledger-directory> ...` on the scene-ledger outputs.
Use `--rows <new-private-file>` for individual decisions. The audit joins dialogue roles to the
opening forecast by actor, including the owner's speaker-list alias. A self-reference, unresolved
actor or missing forecast gives insufficient evidence. A target disagreement requests review.
Changing the listener never authorizes body rotation. The scanner uses -1 for missing properties
as well as the owner, so those rows stay separate. All branches count, including silent entries.

| Game | Scenes | Entries | Scenes with one speaker addressing both targets explicitly | Forecast expects player despite other listener | Forecast omits player despite player listener |
|---|---:|---:|---:|---:|---:|
| ME1 | 251 | 9,989 | 8 | 31 | 45 |
| ME2 | 426 | 12,762 | 5 | 19 | 0 |
| ME3 | 599 | 21,622 | 0 | 0 | 0 |

The last two columns exclude possible defaults. The original ME3 scan had no comparable explicit rows with
an opening look. None of the 599 ME3 inputs supplied additional actors or owner aliases.
ME1 supplied them in 54 and 39 scenes respectively, ME2 in 109 and 26. See the
[cast correction](#cast-correction) below for the rerun. An opening
forecast does not establish the actor's gaze on a later line. No reachability or order is implied.

For paired checks use ME1 `sta20_family_argue` actor 1 entries 0 and 5, and actor 0 entries 1
and 2 for the reverse disagreement. Use ME2 `citprs_udina_d` actor 1 entries 1 and 5 as a second
case. Confirm the actual branch, authored gaze and timing before labeling any error. Keep
`norjk_starter_h` out of tuning for an independent check. Movement, environment, embodiment,
the ME3 sequence and model evaluation remain open.

## Cast correction

2026-12-12, compared with `e0cbc80f`. The scanner used the struct array for all three games.
ME3 uses a name array. All four readers now use the same slot-preserving decoder. The ledger
retains the actor class when resolving a tag and removes the owner from the generic squad
formation. It warns when a graph references missing speaker slots.

The fresh ME3 plain scan covered 21 files. Comparing record multisets after dropping only
the conversation speaker lists found no other changes. Of 3,562 conversation records, 1,970
carried 8,294 speaker slots. In the nonambient ledger, 448 conversations with missing slots
fell to zero. The shared scanner, ME3 plain scans and ledger were refreshed after verified
backup under the scene-data home's `history/before-cast-20261212`. Rebuild old pose, hands
and wheel inputs separately when using them. No route or playback baseline was replaced.

For each game run `tools/scene-ledger.py run` with its scans, doors, predictor, a private
`--out` and `--squad-range`. Then run `tools/scene-addressee.py` on the new ledger.
The optional `squad-range.jsonl` lists finding classes by formation size, starting at zero.
The party can vary between branches. The range tests the count of generic slots only.
It does not identify the actual roster, and the same class can refer to different people.

| Game | Scenes with generic slots | Finding classes change with count | Predicted findings changed from prior checkpoint |
|---|---:|---:|---:|
| ME1 | 131 | 25 | 1 scene, among six with a duplicate owner removed |
| ME2 | 170 | 50 | 0 scenes |
| ME3 | 172 | 74 | 116 scenes |

The extra range pass left standard prediction files byte-identical in all games. On ME3
the ledger placed 161 additional actors across 111 scenes. All were fixed stunt actors.
Ten scenes resolved an owner alias. Of 6,316 explicit entry pairs, 516 now support a
comparison and agree on the player target. The other 5,800 lack sufficient evidence.
No ME3 speaker switching between both explicit targets was established in this subset.

### Elevator control

The same 13 ME3 scenes with 131 recorded plays caught two of five observed alignment
issues after the correction, up from zero, with no false alarms for that class.
One new `speaker-behind` alert disagreed with the audit. Both findings at
`proear_elevator_v` survived all three squad counts. All three plays recorded alignment
issues. The December 6 stance records for actor 2 show 148 degrees at 10.8 s and
150 degrees at 11.8 s. Only the latter had a player look target. The judge needs two
consecutive qualifying samples. The forecast uses a static bearing toward the owner
and cannot observe that timing. Retain the disagreement. Compare timed target and
bearing together on another scene before changing any rule. The newly predicted risks
are offline leads. No new runtime or comfort acceptance follows from this comparison.

### Spatial replay across the trilogy, 2026-12-12

The [offline spatial comparison](scene-judge.md#offline-spatial-alternatives)
now covers 282 historical plays and 2,426 measurable beats. Miranda, Wilson,
tower contact and elevator use November 28 onward. Tali, Normandy captain,
Citadel first visit and Avina use November 12 onward. Includes repeated
builds, possible canaries and six Tali plays without measurable beats.
CitHub pose scans lacked nine named animations in LE2 and one in LE3.

| Outcome on recorded beats | Count |
|---|---:|
| Protected | 1,084 |
| Insufficient evidence | 878 |
| Unresolved | 229 |
| No detected defect | 228 |
| Verify a route in game | 7 |

All retained the recorded action. Overlapping warnings included 197 planar
occlusion risks, 29 sustained speakers behind the player, six close contacts
and six face offsets. Six additional Avina offsets fell outside the held
glance range and owed no look. The timed bearing comparison and the existing
audit agreed by play on 13 positives and 269 negatives. They share inputs
and rules. Neither flagged the elevator. The static disagreement remains.

Of 471 synthetic displacements, 218 selected an eye correction and 253
retained the scene. The sweep proposed 22 consultations and made zero calls.
The prior 1,276 static predictions remained byte-identical. The native and
Python attention checks agreed across 43,432 probes.

Next inspect the seven historical Tali sidestep proposals against newer
kept formations and actual stereo sightlines. Verify a blocked case and
a protected counterpart before enabling any translation. Seek independent
labels for misses among skipped beats and for the six remaining face flags.
Keep the ME3 elevator through hearing runtime milestone open.

### Adversarial review follow-up, 2026-12-12

Replayed the same 282 plays after scoping cues by actor and observed entry
timing. Of 1,983 entry matches, 1,698 had an onset bracket. In 401 beats
at least one cue was on a different actor, 61 had a later cue and 308
retained unresolved ownership. Counts overlap. The 69/71 degree controls
now separate time inside and outside a held glance. A recorded return to
contact removed one Citadel face warning. Five face warnings remain.

All seven Tali proposals shared one start, player position and destination
across two entries. All now retain the speaker's performance. The original
occlusion risk remains unresolved. Across 2,426 beats, 1,085 were protected,
878 lacked evidence, 235 remained unresolved and 228 had no detected defect.
No recorded beat authorized a change. Two different synthetic blocker
layouts still produce provisional sites. Of 471 displacement controls,
218 selected eyes and 253 preserved the action, unchanged from the prior run.

The 22 target switches in 17 plays are calibration-only. Replayed those
plays with a positive budget and an evaluator stub that fails on invocation.
Zero calls. The local result stays unknown even with a vote.

| Conversation | Planar risks | Distinct starting pairs | Blocked at both offsets throughout |
|---|---:|---:|---:|
| Miranda introduction | 96 | 62 | 92 |
| Tali introduction | 89 | 9 | 89 |
| ME3 elevator | 12 | 10 | 12 |

The four remaining Miranda beats had at least one asymmetric sample.
All were entry 11 with protected focus and uncertain target, starting
35.6 to 36.8 seconds into the play. Capture 34 to 40 seconds around this
entry with no forced gaze. Compare against the Tali performance and
elevator controls.
The available snapshots did not overlap the recorded stances. No approved
move remains for an on/off replay. Verify both eyes on synchronized live
captures and test a second independent, eligible scene family before
changing staging. Keep the ME3 sequence and Normandy checks open.

### 2D and world-space follow-up, 2026-12-12

Use the [reference view](scene-judge.md#2d-and-world-space-evaluation) for
offline development. The owner proposed evaluating distance and framing in
2D. Stereo capture is no longer a prerequisite for comparing candidates.
Keep live route and headset checks for changes reaching gameplay.

The same 282 plays from eight conversations across the trilogy contained
6,650 recorded samples in 3,168 stages. The 90-degree reference and recorded
sight flag agreed on 5,485 samples. There were 309 projection-only positives,
133 record-only positives and 723 unrated samples. Of the first 309, 121
fell outside the current horizontal sight limit and eight beyond 12 m.
The remaining 180 need more evidence. All 52 elevator projection-only
positives fell outside one of these limits under the level-view assumption.

In the December 6 10:14 Miranda play, 34 observations yielded 18 stages.
At 28.6 seconds Jacob spoke from 54 degrees left at 0.90 m. In the
reference view he was off frame. At 33.6 seconds Miranda was framed and
looking toward Jacob. Across 33 comparable samples a 40 cm left offset
raised subject coverage from 25 to 33 and pair coverage from 1/18 to
18/18. Nearest actor distance fell from 0.92 to 0.63 m. The four earlier
entry 11 edge warnings had Miranda framed with positive recorded sight
at both sampled times. The centerline warnings alone do not justify moving her.

Across 105 Miranda plays the left offset improved the subject count in
32, reduced it in 22 and tied in 51. It also reduced coverage across the
Tali plays from 1,378 to 1,329 of 1,572 comparable samples. No general
offset is justified. Next compare alternatives that preserve personal
space and continuity across the whole handoff. Include the ME1 captain
and ME3 elevator as controls and distinguish a deliberate look at a
third party from a missed player cue.

### Whole-conversation optimizer, 2026-12-12

Ran the [placement search](scene-judge.md#whole-conversation-placement-search)
on the eight original conversations and twelve additional conversations
across the trilogy. The additional set starts November 1 and includes the
ME3 walk to trial and hearing. Plays include repeat runs and historical
builds. These are observations of a finite grid, not independent labels.

| Set | Plays | Samples | Plays without enough geometry | Offsets tested | Rejected previews |
|---|---:|---:|---:|---:|---:|
| Original | 282 | 6,650 | 75 | 4,968 | 68 |
| Additional | 147 | 3,458 | 61 | 2,064 | 6 |

All 7,032 trials translated the observer. No recorded actor was eligible
for a whole-play shift. Synthetic controls exercised eligible actor and
observer tracks, protected counterparts, a path crossing, cut boundaries
and a field-dependent gain. The 74 geometrically promising previews
included 57 that also passed clearance. No tested placement passed every
constraint. A preserve decision includes blocked or unmeasurable cases.

In the latest Miranda recording the best rejected comparison moved the
observer 40 cm back and 20 cm left. Subject coverage rose from 25/33 to
33/33 and paired coverage from 1/18 to 18/18. The closest actor was
1.08 m away, compared with 0.92 m recorded and 0.63 m in the previous
left-only probe. Gains persisted in five stages across the 80, 90 and
100 degree checks. The player placement at entry 8 and reply constraints
prevent adopting the comparison.

Next distinguish an initial stage registration from an active scripted
placement using recorded transforms and timing. Check protected and free
counterparts across different scene families before narrowing a veto.
Keep the player and held actors fixed. Runtime placement remains open.

### Character baseline and player marks, 2026-12-12

The [character census](scene-judge.md#character-corpus) scanned 490 LE1,
1,136 LE2 and 2,037 LE3 conversation graphs. No conversation packages failed.
Three referenced animations in LE1 and eight in LE3 were missing. Miranda
filters returned 270 leads including name-only matches. Of those, 224 LE2
and 25 LE3 graphs explicitly assign a possible speaking role. A squad slot
can be conditional. ME3 has no identified Miranda recordings here.

| Recorded ME2 conversation | Plays | Miranda speaker samples | Listener samples |
|---|---:|---:|---:|
| Introduction | 105 | 1,720 | 717 |
| Tali introduction | 102 | 129 | 0 |
| Veetor door | 19 | 25 | 0 |
| Shuttle | 17 | Ambiguous | Ambiguous |

In 462 shuttle samples two different bodies shared one Miranda ID. The
hidden copy spoke in 191. Preserve this as an identity issue. Two more
graphs had 17 recorded plays with no matching Miranda actor at all.
Prioritize the briefing for a new speaking case, the epilogue and huddle
timed player keys as contrasts, and the ME3 resolution for paired actions.

The whole archive supplied 1,100 non-moment plays in 75 conversations
(16,261 samples). Six hundred plays supported 14,400 offset trials.
The other 500 supplied no placement trial. The previous 429 plays had
no qualifying candidate. With the repeated setup check, 37 introductions
matched the signature and 29 had an observer offset to investigate.
Four different offsets won across six recording dates. Only 14 of 29
selected the latest play's 40 cm back and 20 cm left. The remaining 19
original conversations still had no eligible shift.

Of 671 additional plays across 55 other conversations, one LE1
`sta90_captain_dlg` play gained four paired samples with a 20 cm right
offset. It had no repeated setup. No second family independently verified
the setup relaxation. In the character census only the introduction had
a matching zero-time player key on an explicit Miranda entry and reply.
Seek another witnessed repeat and retain the timed and paired controls
before using any relaxation in gameplay. No runtime placement was changed.

### Recorded coverage on 2026-12-12

Four protected fake-headset sessions tried nine distinct conversations
in thirteen attempts. All four restores reported zero differences. Retain
only two new plays for the geometry comparison. Both are the second ME3
Citadel meeting. They used a verified normal load, map travel, level
streaming and a scripted start after a blocked walk. They exercise the
first-person scene and wheel, with scripted player movement. Neither proves
that a player can walk up to the meeting or that the opening was captured
in full. The two reply policies reached the same 15 owner speaking indices.

| Measurement | Coverage picks | First picks |
| --- | ---: | ---: |
| Samples | 59 | 58 |
| Framed at 90 degrees | 57 | 56 |
| Comparable samples framed | 55 of 55 | 55 of 55 |
| Nearest comparable distance | 1.592 m | 1.623 m |
| Facing change of 40 degrees | 88.5 s | 89.4 s |
| First hidden sample at the exit | 100.6 s | 101.5 s |

Both turns coincide with entry 27's authored facing, performance and
clip travel. Preserve the turn pending visual review. The owner becomes
hidden during the reply and remains hidden on entry 28. Two samples per
play have unknown projection. Check the authored exit against a continuous
view through that handoff before calling it a visual defect. Both searches
preserved placement with no eligible offsets. No model calls were needed.

The owner matched by object, start position and entry, without a character
tag. Count 15 owner-only entries once. Confirmed alias coverage stays at
10 speaking entries across three ME2 scenes and zero in ME3. All 1,100
previous comparison records were unchanged. The private replay set now has
1,102 plays and 16,378 samples across 76 conversations.

#### Capture gaps

* ME2 briefing and loyalty contact reached the start but did not begin.
  Reconstruct the briefing prerequisites in the tutorial gate notes and
  verify the participating cast before repeating the contact. Niket started
  on the cinema screen after a blocked approach. Check player presence
  from a mission save before attempting a placement change.
* ME3 first meeting and casino did not start. Apartment travel ended
  7.74 m short on its verified retry. The investigation still needs a
  verified load. Use a progressed save with the expected actor present.
* The first ME3 sweep continued after a settings hash refusal and a
  subsequent docking-wheel timeout. The latter reached the wrong dialogue,
  dropped through the level and stopped drawing the world. Exclude the
  whole sweep. The runner now stops each failed route and excludes wheel
  saves from generic on-foot arrivals. The new route for the third meeting
  was checked in plan mode only.
* Each of three ME3 sessions saw an INI hash change on its second load
  with the save unchanged. The patched runner refused both later instances
  before approach. Each refusal coincided with saving a newly measured
  standing eye height for the load's outfit. Keep the hash check. A later successful
  load does not validate an earlier refusal.

Rebuild from the pre-sweep baseline plus the two verified play windows
in the private receipts. Match game, exact conversation, time and world
mode. Use the curated directory with both tools in [scene-judge.md](scene-judge.md).
The raw stance directory also includes the rejected first attempt.

### Continuity review across the trilogy

Replaying those 1,102 plays found 53 jump or disappearance observations. Of those, 36
had enough timing and identity information to compare across recordings.
Five groups repeated. All earlier role counts and placement results stayed
the same.

* ME3 repeated the turn on the transition from entry 29 to 27 and the
  explicit hidden flag during entry 27 in both Citadel plays. Only the turn
  shared authored facing, performance and clip travel cues.
* ME2 repeated two bystander identity gaps during the transition from
  entry 52 to 0 in Tali's introduction, each across three plays. In the
  two inspected plays with both actors, Jacob and Miranda moved from the
  participant list to the bystander list at identical recorded positions.
  Their object IDs disappeared. Verify visibility before changing staging.
* ME1 produced nine observations with no repeat meeting these criteria.
  Preserve the original audit warnings in all games.
* ME2 also repeated a pose jump for Wilson as a bystander in the
  introduction's entry 2 across 19 plays. The head displacement was
  9–14 cm. Eighteen events fell at 9.4–9.5 seconds and one at 10.5.
  All were bracketed by samples, so none acquired a speaker cue.

The archived audit still fails on Wilson's jump in both ME2 baseline
plays and a 73 cm hand discrepancy in one of two ME3 refugee leader
plays. Replaying the same windows with the previous judge reproduced
both failures. Keep these open for runtime investigation.

The [scene preflight](scene-reach-preflight.md) now separates interactions
and their fallback branches. One further protected briefing attempt verified
the corrected interaction but produced no new recording.

### Controlled briefing and motion checks, 2026-12-12

Two [temporary story states](scene-reach-preflight.md) then opened the
briefing through A. The first contributed 36 samples and the second 10.
Miranda was framed in 42, remote in three and off frame in one. Across
13 beats the local judge passed six and requested more evidence for seven.
Both placements were preserved. No model calls were made.

The 270-conversation search now has Miranda speaking evidence for 17
distinct entries across four ME2 conversations, up from ten across three.
Seven of the briefing's 24 target entries are covered. The wider comparison
contains 1,104 plays across 77 conversations and 16,424 samples. All 1,102
previous comparison records reproduced unchanged. The three separate
[motion probes](../research/dialogue-motion-evidence.md) stay outside
that comparison. No ME3 speaking coverage is inferred from ME2.

### Branch selection, 2026-12-12

The [offline planner](scene-reach-preflight.md) found candidate paths
in 20 ME2 and three ME3 conversations using the local sequel scans.
The first live prediction used the same post-call fixture with normal
interaction and fallback disabled. The runner selected reply 14 from
entry 13 and recorded entry 16. Rebuilding the corpus retired that target
and selected reply 15 for entry 17, verified below.

The new play added 30 samples. All 1,104 earlier comparisons reproduced
unchanged. Miranda now has 18 distinct speaking entries across four ME2
conversations, eight in the briefing. The judge passed three beats locally
and requested evidence for five. The run raised opening and slow gaze
warnings plus a [body and hand offset during a move](knowledge/first-person-dialogue/open-issues.md).
Keep this play as coverage with open defects.

### Branch verification and placement controls, 2026-12-12

Reply 15 led to entry 17 as predicted. A repeat of entry 16 and the
[Investigate probe](scene-reach-preflight.md) added two more plays.
Coverage now spans 1,108 plays and 16,534 samples, with all 1,105 prior
comparisons unchanged. The briefing has 13 of 24 speaking entries and
the wider ME2 set has 23 Miranda entries across four conversations.
The local judge passed 17 beats and requested evidence for nine. It
preserved all three placements. Both main-wheel runs still raised gaze
warnings despite having no cuts. The menu probe had no audit findings.

See [transition evidence](../research/dialogue-motion-evidence.md) for
the alternate placement and tracking tests. Keep experimental runs separate
from the ordinary recording set.

### Independent staging calibration, 2026-12-12

The [passive observer](director-simulator.md) recorded five protected LE2
plays. Each group used matching save hashes, natural A starts, full lines,
no stick input during dialogue and a fresh process per take. All five load
receipts passed with unchanged saves and zero restore differences. The
first introduction setup attempt referenced a cleared temporary slot and
never loaded. Rebuilding the arrival with the state converter and checking
the previous hash fixed setup. No player defaults changed.

* Briefing, cinema and world through exit, 287 and 286 samples. Same
  wheel replies 14, 16 and 11 and observed entries 13, 16, 18 and 19.
  Miranda's pawn matched at all paired samples. Her per-entry median
  head gap was 3.6 to 4.6 cm. Shepard's median pawn gap was 18 cm,
  consistent with the logged return to the approach position. Different
  wheel delays remain in the onset differences.
* Introduction, matched windows of 164 and 160 samples, entries 0, 1,
  2, 7 and 8. Entry onsets were within 32 ms. The longest sampling gap
  in either pair was 141 ms. At entry 2 Jacob's median gap was 304 cm,
  Shepard's 145 cm, Wilson's 12 cm and Miranda's zero. The world run
  first put Jacob back about 179 cm toward his approach position. He
  then walked about 136 cm net and stopped 82 cm short of the formation
  target. These are vectors. Cinema kept him on the opening mark until
  entry 7. The earlier walk residual measures only the second step.
* A separate 167-sample cinema window checked the first three entries
  against a timeline calibrated from the first cinema window. At 30 Hz,
  with authored marks including Shepard and MEVR attention disabled,
  peak XY error was zero at rounded centimetre precision over 404 matched
  actor samples. Maximum absolute onset drift was 16 ms. Pelvis height
  mean absolute errors were 0.09 cm for the owner over seven samples
  and 1.43 cm for Wilson over 32. This tests repeatability at sampled
  times, with the opening and silent-edge timing supplied. It does not
  validate continuous animation, shots or unobserved graph nodes.

Next predict squad restoration, formation targets and stopping distance
from pre-conversation state, then score independently against world
captures. Keep observed goals out of prediction. Check why graph entry 6
has no sampled onset before extending the calibrated route through entry 8.
LE1 needs a recorder adapter. LE3 needs live validation. The ordinary
scene suites, headset review and broader baseline coverage remain open.

### Opening formation forecast, 2026-12-12

[Formation replay](director-simulator.md) now uses pre-dialogue positions
and the original staging reference. Three new protected LE2 world plays
had matching fixture hashes within each scene, passed load receipts and
zero restore differences. No runtime staging rules changed.

* First attempt with only pawn coordinates predicted a destination about
  91 cm off. StepCircle measures from the eyes while PutBackSquad checks
  distances from the pawn. The observer now records both before staging.
* A fresh introduction window gave the original 2.18 m requested walk
  within 1 cm of the logged goal. Jacob was restored and Wilson stayed
  at the director's mark. At entry 2 the restoration-only median XY error
  for Jacob was 138.54 cm. The motion estimate reduced it to 5.83 cm.
  Entry 1 still peaked at 47.89 cm straight or 34.28 cm with the optional
  player detour. The latter was explored after inspecting this walk.
* The briefing control through exit had no squadmates in the runtime
  log, no predicted squad walk and no logged walk. Shepard and Miranda
  matched at rounded XY precision in all four scored entries.

The two-second placement, 45 cm/s speed, 85 cm stopping distance and
68 cm combined clearance are hypotheses informed by prior movement,
not estimates of universal engine constants. The forecast assumes
known input staging and estimates only the held segment. Next hold
these parameters fixed across different approaches, include a second
moving group, and measure whether the detour helps on unseen paths.
Keep the failed pawn-origin forecast for comparison.

## Frozen formation validation, 2026-12-12

Seven additional protected LE2 plays with the development recorder and
fake headset passed the save checks. Used the c3d7edc8 predictor with
the four inputs above unchanged. No in-dialogue stick movement. Three
natural Miranda approaches shared the earlier cinema reference and save.
The two roughly symmetric approaches changed position and facing together.
The third was selected to exercise a walk after both controls produced none.
These are targeted failure probes, unsuitable for estimating prevalence.

| Case | Opening and first goals | Visible held XY error from 2 s onward |
| --- | --- | --- |
| Miranda, about +40° from original facing | Stay, no squad walk | All four actors matched at logged precision across 148 samples |
| Miranda, about −40° | Walk in, no squad walk | Three non-player actors matched. Shepard stayed 254 cm from prediction throughout 144 samples |
| Miranda, about +21° | Stay, Jacob's requested point matched | Jacob moved 68 cm against 195 cm predicted. Both routes ended 127 cm off. Other actors matched |
| Veetor's door, natural paired plays | Stay, both initial points matched as a group | Jacob peaked at 750 cm and finished 541 cm off. Miranda peaked and finished 675 cm off. Shepard shifted 1,258 cm |
| Tali introduction, scripted walk-up pair | First cinema entry changed by 1.25 s | Unscored. Squad restoration moved Miranda 790 cm and Jacob 570 cm |

Separate the walk-in boundary mark from the held player's actual position.
The predictor used the mark for both. On the oblique approach the AI cleared
Jacob's goal, retried and stalled 212 cm from the request. The modeled stop
already leaves 85 cm. At the door both initial requests came before 1 s,
both walks stalled, Miranda got a separate step-aside and the group later
changed position under a fade. The curved route reduced Miranda's peak by
less than 1 cm and left Jacob's peak unchanged on both moving takes.

Next model the opening, early requests, retry or stall and subsequent
staging as separate events. Preserve uncertain outcomes where the offline
inputs cannot predict AI progress. Test changes against fresh moving
examples before drawing conclusions about the other games or changing
player behavior. Private reports live under `scratch/director-transfer-01`
with `Approaches.html` and `Approaches.json` as the batch summary.

## Event simulation and independent holdout, 2026-12-12

`scene_events.py` reuses native formation, later placement and StageOnce
decisions. See [the simulator guide](director-simulator.md) for assumptions.
No movement constants or game behavior changed. Rechecked seven prior
takes and kept both clear and blocked scenarios, including their failures.

* The stationary walk-in pin eliminated the 254 cm player error on the
  negative approach. All three approach player paths matched. The briefing
  stayed exact. On the earlier straight-on introduction, Jacob's straight
  path peaked at 48 cm and finished 6 cm off. The prior detour peaked at
  34 cm. The new event model uses straight segments.
* On the oblique approach, even the recorded retry and stall left Jacob
  127 cm off. With constant speed he has already reached the modeled
  stopping point by the stall. A stall report can lag the loss of progress.
* Veetor's door mixed three decisions. The walk guard made Shepard's
  otherwise visible destination a cut after a second at rest. A wall
  separated Jacob from his later mark. Miranda's move was dropped.
  The blocked scenario matched Shepard throughout and Jacob at the end
  while missing Miranda by up to 12.10 m. The clear scenario missed
  Shepard by 12.58 m. Neither is a complete reconstruction.
* In diagnostic replay, the logged command and staging sequence reduced
  peak errors from 750 to 178 cm for Jacob and 675 to 222 cm for Miranda
  relative to the clear forecast. This is conditional on observed events.
* Tali's last opening sample at 1,219 ms let us score 81 held samples.
  The forecast incorrectly issued two walks (peak errors of 348 and
  309 cm). Replaying the absence of commands matched both restored
  squadmates. Keep the frozen two-second result unscored.

Held-out Samara check after implementation (scripted Normandy start,
same save, two protected plays, unchanged hashes, zero restore differences).
Samara's root matched across 216 scored samples. The forecast assumed
the opening was visible and called a walk-in. Shepard was 15.41 m off
throughout. Runtime logged a mesh 4.62 m along the sightline and a cut.
The clear and blocked columns both use the same opening. They vary only
later marks. A separate native opening sensitivity check with sight
disabled removed that error but also turned the correct Miranda walk-in
and Tali walk-in into cuts. Do not select the best branch after scoring.

Private reports under `scratch/director-transfer-01` include `Events.html`
(eight takes), `OpeningSensitivity.json` and the paired `Samara.html`.
Next verify offline sight and guarded-edge facts independently of outcomes,
then test command eligibility and progress on an unseen moving group.
Pose, gaze, natural approaches to Samara and trilogy-wide parity remain open.

## Static geometry check, 2026-12-12

Replayed eight prior LE2 takes with the same cinema and world digests,
actor sets and score times. This is a regression set. Samara and Veetor
motivated the model. No new live plays, fitted constants, scene-name
branches or player changes. See [the geometry workflow](director-simulator.md#use-offline-geometry).

| Held XY peak error | Earlier clear forecast | Static geometry |
| --- | ---: | ---: |
| Samara, player | 1,541 cm | 0 cm |
| Veetor's door, player | 1,258 cm | 0 cm |
| Veetor's door, Jacob | 750 cm | 114 cm |
| Veetor's door, Miranda | 675 cm | 168 cm |

Shepard matched to recorded precision across 1,331 scored samples. Other
actor peaks outside these two takes were unchanged. The oblique approach
still misses Jacob by 127 cm. Tali still has two spurious walks. One
direct ray alone falsely predicted a cut there. The higher sightlines
in the runtime's existing rule were both clear.

Samara's opening cut follows from three obstructed rays. The predicted
first hit at 55 cm disagrees with the game's 462 cm and the collection
identifier differs. The static scan includes multiple hits. Retain the
first result. Check level visibility and collision filtering before
treating the mesh identity as verified.

At Veetor's door, the simulator drops Miranda's stage move, finds floor
and sight but a scripted trigger crossing for Shepard, then finds the
wall for Jacob. Both the trigger and wall identifiers match the log.
Without the body sweep Jacob passes through the wall before the later
request and the model drops his move. With the sweep he finishes on the
correct side and reaches the later mark. Miranda's later step-aside
and the original AI timing remain unresolved.

LE1 NOR10 and LE3 Cat002 package checks extracted 640 and 3,514
mesh instances respectively. Short normal rays through sampled triangle
centres intersected in 10/10 and 11/11 checks. These check the data path
only. Next validate against fresh moving groups, actual loaded level
sets and paired evidence in the other games, and test which proposed
walks should be issued before tuning speed. The private comparison is
`scratch/director-transfer-01/Geometry.html`.

## Bystanders and first-walk alternatives, 2026-12-12

The same eight recordings now have an optional start-package estimate
of nearby people ([workflow](director-simulator.md#check-movement-eligibility-and-clearance)).
Tali's runtime named an audience of three. The observer captured the
leader but left out two nearby actors sharing a tag. Zero or one extra
person yielded two predicted squad walks. Both together let the existing
native rule recognize the audience and suppress both walks. This removed
the 348 and 309 cm peak errors across 81 samples each. All other scored
XY series stayed identical to the prior geometry forecast. This is a
retrospective check. Verify against an unseen group before relying on
package membership as a proxy for live presence.

First-walk diagnostics in `scratch/director-transfer-01/Movement.html`
use the previous speed, stopping distance and clearance. On the oblique
approach Jacob's stop-at-contact alternative gave 31 cm peak and 7 cm
final error. Going around was clear of static collision but ended 127 cm
off. In the original introduction he started inside the clearance and
passed successfully, with the tangent route finishing 6 cm off. At
Veetor's door the wall came first for Jacob and blocked Miranda's proposed
detour. The three recorded stalls came 1.94, 1.95 and 2.28 seconds after
the last measured progress. Treat stop versus pass as unresolved.

The separate Liara lane planned a scripted upstream event, then LE2
failed at startup before the first game tick or save load. Restoration
verified zero differences. The crash at LE2 +0x98C7EA remains unexplained.
No Liara comparison resulted. Retain the launch evidence for triage.

The lane's offline review found Miranda's opening gaze flagged in eight
briefing recordings, including two stationary controls. Check head and
face axes, aimed target and authored animation at the same entry and
time before proposing any turn. Wilson's head jump near 9.5 s recurred
in seven introductions. Samara had no judged looks in this check.
Preserve the held-pose rule. No player-facing changes.

## 2026-12-12 · Briefing gaze and direct movement

Private reviews in `scratch/director-transfer-01` are `Miranda.html`
and `Navigation.html`. Six LE2 briefing takes opening at entry 13 had
only 2–4° of horizontal error at 1.9 s. Perfect yaw would still leave
24–26° of vertical error. At 3.9 s the head missed the eyes by about
36°, with 30–32° between face and aim and 6–9° between aim and eyes.
Two entry 0 openings had only about 2° of head error at 3.9 s with a
similar aim offset. This argues against a general change to target
height, rank or turning.

Six archived cinema/world pairs supplied 2,327 visible held actor
matches and zero paired face axes. After startup triage, record matched
entry 13 and entry 0 controls with the new observer. Check the head
pitch in both modes at 1.9 and 3.9 s. If they agree, preserve the
authored pose. If they diverge, isolate the look command and animation
timing before changing behavior. Preserve looks at other actors.

Eight archived geometry runs reproduced every prior forecast score
and XY error series. Three first walks switched to a direct step.
Given the switch time, all three predicted stalls. Signed timing error
is predicted minus recorded. The medians and peaks cover only the
visible part of that attempt.

| Walk | Median / peak XY error | Timing error |
| --- | --- | --- |
| Oblique introduction, Jacob | 0.92 / 7.24 cm | −0.19 s |
| Door, Miranda | 1.43 / 18.63 cm | −0.74 s |
| Door, Jacob | 1.26 / 50.70 cm | +2.22 s |

The successful introduction never switched and gets no retry score.
These are retrospective checks. Investigate missing collision or a
different stop condition at the door before fitting clearance. Predicting
early goal release from navigation data remains open.

## 2026-12-12 · Matched head directions and goal support

The protected LE2 runs at 18:47 and 18:53 entered the briefing via A
and followed entries 13 and 14. Both restored with zero differences.
See the [display startup check](knowledge/gotchas/startup-without-adapter-output.md)
before repeating. Private comparison in `scratch/director-transfer-01/MirandaMatched.html`.

| Entry 13 time | Cinema pitch | World pitch | Cinema projected error | World error |
| --- | --- | --- | --- | --- |
| 1.859 s | −32.4° | −21.1° | 45.4° | 26.2° |
| 3.937 s | −32.3° | −25.1° | 58.3° | 35.4° |

The body yaw matched at both points. World alignment improved by a
median 21.94° across 87 pairs in entry 13 and 19.72° across 32 in
entry 14. The head was already pitched down in cinema. This comparison
does not identify the intended object of attention. Keep the pose and
the existing rank. Entry 0 still needs a matched control.

The role log reports a refusal at 6.9 s (asked 100, held 99999).
The target ID disappeared for nine samples at 7.000–7.875 s, with aim
still available in seven, and returned at 7.984 s. The next entry also
begins without a target. Check these windows against authored beats
before treating a temporary release as a defect. Do not suppress
the gaze audit based on a paired comparison.

The [navigation check](scene-goal.md) tests directed connectivity and
endpoint occupancy separately. The endpoint hypothesis needs a new
opening in another location before it can guide movement policy.

## 2026-12-12 · Briefing workstation

The owner suggested checking whether Miranda was looking at her computer.
The pose census shows sustained standing typing on the Owner track in
entries 13 and 14. Entry 0 starts with the same pose and cues its exit at
0.095 s. Both recordings identify Miranda as Owner. The static mesh in
front of her is Computer02. See the private `Workstation.html` alongside
the [matched gaze reports](director-simulator.md#check-attention-to-props-before-scoring-eye-contact).

| Computer contact over 119 matched samples | Center | Center or 2° ring | Center or 3° ring | Center or 5° ring |
| --- | ---: | ---: | ---: | ---: |
| Cinema | 29 | 118 | 119 | 119 |
| World | 26 | 76 | 102 | 106 |

Treat the downward pose as likely task attention. The prior reduction
in player alignment error is not a quality verdict. No explicit eye
target was established. Test preserving a sustained prop action when
the role code would supply a player look. Release that protection when
the action ends. Verify the exit timing and another prop interaction
before changing a runtime default.

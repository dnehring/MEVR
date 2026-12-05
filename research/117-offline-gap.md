<!-- SPDX-License-Identifier: MIT -->
# 117. Why the offline scene ledger misses what the game shows

2026-12-04. Question (the owner): with all the stance records captured so far, show why the offline system (the scene ledger,
`tools/scene-ledger.py`, and its predictor `mevr-scene-predict`) is not enough to run first-person scene QA offline, and what would
make it enough. The answer is measured, not argued: every calibrated miss is replayed through the predictor with the inputs
rewritten from what the game recorded, and the misses the rewritten inputs fix are input errors; the rest are the model's.

## How to reproduce

1. Run the ledger for each game (the skill `first-person-scene-audit`, "Offline"), e.g.
   `python -I tools/scene-ledger.py run --game LE2 --scans <scan folder> --out scratch/scene-ledger/2026-12-04/le2` (no `--doors` on
   2026-12-04: no door dump existed, so `doorway` never fires).
2. `python -I tools/offline-gap.py --ledger scratch/scene-ledger/2026-12-04 --out scratch/offline-gap --json scratch/offline-gap/gap.json`
   (about 2 minutes: it reads every stance record in `%LOCALAPPDATA%\MEVR\stances`, 15,875 files on 2026-12-04, leaving out the broken
   runs' windows like the ledger). It prints the tables below; `gap.json` lists every miss with its cause. Both are game data: scratch.
3. Variants the tool builds per play (each run through `mevr-scene-predict`, the scene "has" a rule when half its plays or more
   say so, as in the ledger's calibration):
   - `0` the ledger's input as is (reproduces the ledger's calibration from the records alone);
   - `a` the player's observed place before the opening (`start.from` of the first record with a `start`) as the engage place;
   - `b` the observed owner and named people at the first record (`start`/`at`, `yaw`; matched as the ledger matches them);
   - `c` both;
   - `d` the settled record as the input: the eyes the place, everyone where they stood, `walks: false`, no squad formation, no
     graph (speakers by the records' roles). A miss `d` fixes and `a`-`c` don't is the predictor moving people the game left
     (the movement model); one `d` doesn't fix is the rule's own definition (or the finding came at another time).

## 1. The calibrated rules' misses, by cause (per scene)

| game | misses | player place (a) | people places (b) | movement model (d) | rule definition | walk-out: no input |
|---|---|---|---|---|---|---|
| LE1 | 9 (34 scenes, 551 plays) | 0 | 1 | 6 | 2 | 0 |
| LE2 | 22 (17 scenes, 212 plays) | 9 | 0 | 3 | 4 | 6 |
| LE3 | 27 (11 scenes, 96 plays) | 8 | 0 | 7 | 7 | 5 |

- **Player place**: all 6 of LE2's `unreachable` misses, 3 of its 6 `cut`; LE3's 4 `unreachable` and 4 `cut`. Given where the player
  really stood, the predictor's own opening rule (cw::DecideOpening) agrees with the game.
- **Movement model**: `in-a-line` 11 (LE1 5, LE2 2, LE3 4), `too-close` 3, `speaker-hidden` 2. On the settled
  geometry with nobody moved, the predictor's rules agree with the records; its own circle (cw::PlanFormation / JoinCircle moving
  every `walks` person) is where it goes wrong: the game leaves people where stage-once judged them `same` or `dropped`, keeps ME3's
  stunt actors, seated people and authored ranks.
- **Rule definition**: the predictor's rule and the judge's rule disagree on the same geometry: `in-a-line` (cw::FormationLineDeg
  against `scene_audit.line_deg(n)`), `unreachable`/`cut` (the predictor's leash, 400 units and `stayUnits`, against the records'
  `markM > 4 m`, or `> 1.5 m` without sight).
- **Walk-out**: the prediction is the census's (a line's walk past the circle, `hold: far` + `shepWalked`), the observation is
  records' `start.walkM > 4 m` in any play. They measure different things: walkM past 4 m comes with a cut opening far from the mark
  (LE2: 10 of 23 plays; LE3: 16 of 21), the same far start as `unreachable`, not a line's walk.
- **People places** are good input: within 1.5 m for 68% (LE1), 80% (LE2), 96% (LE3) of the named people; one miss in 58.

## 2. Where the player engages (median error 3.1 m on LE2, 24 m on LE3)

| game | engage rule | plays | ledger's error | observed start.from to the mark | facing > 60 deg off the owner |
|---|---|---|---|---|---|
| LE2 | before the stage (2.5 m ahead of the mark along the stage's yaw) | 132 | 4.21 m (scene-reach runs 4.28, others 2.74) | 1.94 m | 32/87 |
| LE2 | past the event (3 m past the originator toward the focus) | 54 | 1.10 m | 2.98 m | 1/54 |
| LE3 | before the stage | 71 | 41.95 m (scene-reach runs 7.60, others 41.95) | 40.28 m | 13/66 |
| LE3 | past the event | 4 | 19.51 m | 21.76 m | 0/4 |

1. On LE2 the "before the stage" rule puts the player on the wrong side: the mark itself is a better guess (1.94 m against 4.21 m).
   "Past the event" works (1.10 m). The input that would fix it is the side he comes from: the approach (the trigger or the door
   he passes, the level's navigation toward the mark), not the stage's yaw.
2. On LE3 the plays outside scene-reach's runs began a median 42 m from the mark: the runner started them by console from wherever
   the save stood, and the game cut Shepard to his mark. That is not where a player engages; ME3 starts most scenes from a trigger
   volume the player walks into. So the truth itself is biased: records' `start.from` is the runner's place, and every
   `unreachable`/`cut`/`walk-out` the calibration "observes" from such a play is the harness's. The missing input is the trigger: the
   conversation's Kismet start (`SeqAct_StartConversation`) back to the `SeqEvent_Touch`/trigger volume that fires it, read by
   `tools/conversation-scan` like the stage nodes.
3. A player faced more than 60 degrees away from the owner at the start in 33 of 142 LE2 plays and 13 of 70 LE3 plays: the save's
   facing, again the runner's. A player who walks up faces whom he talks to.

## 3. The observed-only rules

Frequency over every played scene with records (plays; scenes where half the plays or more have it):

| rule | LE1 | LE2 | LE3 | what offline could predict it |
|---|---|---|---|---|
| face-off-you | 43 (8%), 3 | 39 (18%), 4 | 23 (24%), 1 | the scene-intent model: owed look x can't turn x body off |
| speaker-behind | 23 (4%), 2 | 19 (9%), 1 | 29 (30%), 2 | squad lines + the squad's place (LE2); a judge fix (LE3) |
| squad-behind | 9 (2%), 1 | 72 (34%), 3 | 0 | the squad's opening place (following behind) |
| eyes-off-body | 33 (6%), 0 | 3 (1%), 1 | 7 (7%), 3 | none: the body at run time |
| hands-off-controllers | 21 (4%), 0 | 2 (1%), 1 | 2 (2%), 0 | none |
| authored-motion | 4, 0 | 69 (33%), 2 | 0 | the pose census (Shepard's gesture tracks per line) |
| pose-jump | 2, 0 | 20 (9%), 1 | 0 | the pose census (`--pose-census`, research/103) |
| look-at-body | 4, 0 | 0 | 2, 0 | rare |
| person-not-drawn | 6, 0 | 3, 0 | 2, 1 | none (streaming, LOD) |
| eye-height | 0 | 0 | 0 | none needed (`riseM >= 0.3 m` false-alarms 77% on LE3) |

Predicates tested against the records (per play):

- **squad-behind**: from the true places at the opening record with the player's own facing, 100% caught, 0 false alarms (LE2, 72
  plays); facing the owner instead, 71% and 1%. All 117 firings came at the opening record, before the settle: the squad still stands
  where it followed him. Predictable offline once the predictor places the squad where it arrives (behind along the approach) and
  says when the gather ends, not only the gathered cw::SquadFormation.
- **speaker-behind**: LE2, 17 of 19 firings are a squadmate speaking from behind (profre_tali_intro_d's Miranda); with the true places
  and the player facing the owner, 95% caught at 7% false alarms. Offline needs who in the squad speaks (the lines' tracks:
  `scene-ledger.py --pose-census`, ME3's squad speaks through tracks alone) and the squad's place. LE3: all 29 firings are the
  owner itself (Avina's and Aria's stunt actors) 0.4-1.4 m from the eyes, where a bearing means nothing: a judge rule to fix (no
  speaker-behind inside 1.5 m), not an offline gap.
- **face-off-you**: no static predicate works. Body yaw at the opening more than 95 degrees (35 + a 60 degree neck) off the eyes:
  LE2 50% caught at 28% false alarms, LE3 4% at 46%; seated, stunt actor or ME1-staged and more than 35 degrees: LE3 52% at 61%.
  With the ledger's engage place in place of the eyes LE3 drops to 0%. The face depends on whether the game re-faces the person
  (stage-once, ME1's holds), whom the scene addresses (cw::AddressesAnother) and whether the look is owed (cw::LookOwedToPlayer):
  the same decisions the mod makes, which the predictor does not have.
- **eyes-off-body, hands-off-controllers**: seated or scene hands at the settle catches 0-33%; never in half a scene's plays on LE1:
  the body at run time, kept for the game.

## 4. Fixes ranked by misses moved to correct

| # | fix | where | moves (of 58 calibrated misses) | also |
|---|---|---|---|---|
| 1 | engage place: the approach side (LE2), the trigger volume (LE3); calibration ignores runner-chosen starts (mark them `start.known = false` in the runners, or tag console starts) | scene-ledger.py + conversation-scan (input), the runners | 17 (LE2 9, LE3 8) | the 11 walk-out misses share the far start; face-off and speaker-behind need it too |
| 2 | who moves: one decision per person (moves into the circle, keeps place, keeps facing) shared by the mod and the predictor | shared C++ in core/vr (`cw::` scene-intent: stage-once `same`/`dropped`, seated, stunt, authored keep) | 16 (LE1 6, LE2 3, LE3 7) | in-a-line, too-close, speaker-hidden |
| 3 | one rule definition: the judge's thresholds and rules (line_deg(n), markM > 4 m / 1.5 m without sight) and the predictor's in one header, the predictor judging with the judge's functions | core/vr constants + scene_audit.py | 13 (LE1 2, LE2 4, LE3 7) | |
| 4 | walk-out: observe it as the predictor can predict it (a line's walk past the circle in the records, half the plays), or predict the opening walk from the predictor's place | scene-ledger.py | up to 11 (LE2 6, LE3 5) | |
| 5 | the squad at the opening (where it followed, when it gathers) and the squad's speaking lines | core/vr (cw::SquadFormation's opening spot) + `--pose-census` input | squad-behind 72 + 9 plays, speaker-behind 17 plays (observed-only, now predictable) | |
| 6 | owed looks in the predictor: can turn, addressee, owed (cw::AddressesAnother, cw::LookOwedToPlayer, the re-face holds) | core/vr scene-intent, called by the predictor | face-off-you 105 plays: not measurable until it exists | |
| 7 | judge: speaker-behind skips a speaker within 1.5 m of the eyes | scene_audit.py + the live audits | LE3's 29 plays | |

Rows 2, 3, 5 and 6 are one piece of work: a scene-intent model in core/vr (per person: moves or stays, can turn, the addressee, the
look owed; the player's slot; the squad's opening place) that game/SequelConversationWorld, game/ConversationWorld and
tools/scene-predict all call. Rows 1, 4 and 7 are inputs and the judge. With 1-4 the 58 calibrated misses would fall to about 1
(the people-place miss), on 62 scenes; with 5-7 the sequels' largest observed-only rules move offline. The body and pose rules stay
with the game (eyes-off-body, hands-off-controllers, person-not-drawn) or the pose census (authored-motion, pose-jump).

## Limits

- 62 played scenes with records out of 1,276 predicted (LE1 34/251, LE2 17/426, LE3 11/599): the misses are counts of scenes, small.
- Variant `d` puts the player at his settled eyes; for rules judged across a whole scene (people walking during lines) it can agree
  with the records by luck. `b` matches people by the ledger's name rule; unmatched ones keep the level's place.
- Most plays come from the runners, whose starts and facings are not a player's (section 2): until runner starts are marked, the
  observed `unreachable`, `cut` and `walk-out` are partly the harness.

## 5. Built the same day: the scene-intent model (rows 6, 7, part of 2)

`src/core/vr/SceneIntent.hpp/.cpp` (tests `tests/SceneIntentTests.cpp`), called by `tools/scene-predict` and by both adapters' audits:

- **Mobility** (`cw::MobilityOf`): standing, seated (head under 62 units above its place; offline the census's `walks` false), lying
  (head under -30), fixed (the scene keeps its facing: an ME3 stunt actor, `fixed` in the predictor's input, marked by
  `scene-ledger.py`'s `mark_fixed`). `cw::TurnsBody` and `cw::JoinsCircle` (who moves, row 2: the predictor's circle walks only the
  standing) both read it.
- **Owed looks**: `cw::LookOwedToPlayer` and `cw::AddressesAnother` (core/vr/StageOnce), and now no look owed past 30 m from the eyes
  (`reachUnits`: the Illusive Man's pawn 283 m away in his own set while the player sees his hologram, profre_illusive_d; the
  judge's `FACE_REACH_UNITS`).
- **The expected face** (`cw::ExpectedFaceOffDeg`): the body after the attention rule (it re-faces past 60 degrees and stops 25 off,
  only when it can turn, the look is owed and the player is off Shepard's mark), then the neck. The neck's reach is fitted to
  5,879 recorded looks at the player (stance records 2026-11-15 to 12-04, the scratchpad's `reach.py`): a face rests about 10 degrees
  off its target and follows the body's bearing about 85 degrees past it (body 105-120 degrees off: face 35; 120-135: 39; 135-150:
  49, standing). So a body that can't turn and stands past about 120 degrees off the player is face-off-you.
- **speaker-behind** (`cw::SpeakerBehind`, row 7): not within 1.5 m of the eyes, one rule for the predictor, ME1's and the sequels'
  live audits and `scene_audit.py` (`BEHIND_NEAR_UNITS`).
- **The predictor** forecasts `face-off-you` and `speaker-behind` per speaker (its `looks` list: mobility, owed, turns, faceOffDeg); the
  ledger calibrates both. A person the opening put on a stage node faces Shepard's mark (the scan has the nodes' places, not their
  facings): the first forecast's three ME3 false alarms were owners on their nodes with their level yaw ~178 degrees off.

**What it moved** (the ledger on the same records, before this section and after; TP/FP/FN):

| rule | LE1 | LE2 | LE3 |
|---|---|---|---|
| speaker-behind (new) | 0/0/2 | 0/0/1 | 0/0/0 (was 2 misses: the 1.5 m rule) |
| face-off-you (new) | 0/4/2 | 0/1/3 (was 4 misses: the 30 m rule) | 0/0/1 |
| the six earlier rules | unchanged | unchanged | unchanged |

The face forecast catches nothing yet, and the records say why: its misses are the player's place (Avina: the player 1.2 m from her
with her back 141 degrees to him, where the forecast stood him on her mark), the person's own performance (Benezia, Wilson
kneeling, the seated twrhub listener: bodies 18-67 degrees off and faces 50-96 off, looking elsewhere by their animation), and a
seat the scan doesn't know without the composition census (Thane at his desk, his back 166 degrees to the player). Its false
alarms are the stage composing the owner away from Shepard's mark while the plays show the face on the player: the player did not
stand where the forecast stood him. `scene-ledger.py run ... --intent <compositions.jsonl>` feeds the composition census's
dominant composition (each person's stage facing, Shepard's place and facing, who sits by its anchor evidence) and makes it worse
(LE2 false alarms 1 -> 3, LE3 0 -> 3), for the same reason: facings composed toward a Shepard place the player is not at. **Row 1,
the player's place, is the input everything else waits for**; `--intent` stays opt-in until it exists.

## 6. The player's place by how the scene starts (row 1, the same day)

Fitting a better engage rule to the records failed before it began: of the 191 LE2 plays with a recorded `start.from`, **4 began the
way a player begins a scene** (tools/scene-reach.ps1's `by` = `A`; 3 more came from reach runs that recorded no `by`); the rest began
where the runner stood (136 console starts from wherever the save stood, 48 with the runner firing the scene's event or start where
its walk stopped: `the event fired`, `the start fired`). LE3: 0 of 75. A rule fitted to those learns the harness. Every candidate
place tried (the mark, the owner, the event's originator, the nearest trigger, a step behind the mark or away from the owner, the old
rule) was scored by how the play began; on the 7 plays outside the runner's own starts the mark itself was nearest (median 1.06 m).
`tools/offline-gap.py` section 2 now prints the engage error per rule split by how the play began (`player`, `runner`, `console`),
the count of plays begun as a player begins a scene, and how the predicted scenes start (the table below). After the evening's
partial rerun (research/114 section 11: two more scenes begun by A) LE2 has 6 such plays of 198, and the new rule's place is a
median 1.16 m from where they began (`by A` 0.99 m over 3, `past the event` 1.60 m over 3): small, but every one within 1.6 m.

So the rule comes from how the game starts each scene, which the scan already has (`via.eventClass`, the Kismet event before the
`StartConversation`), over the ledger's 1,025 sequel scenes:

| start | LE2 (426) | LE3 (599) | where a player stands |
|---|---|---|---|
| A on a person or an object (`OnPlayerActivate`, `Used`) | 174 (41%) | 172 (29%) | within reach of what he used: on the owner (originator within 0.4-0.9 m of it) |
| a remote event, a level's load, a console, a death | 200 (47%) | 401 (67%) | nowhere he chose: another sequence or the load starts it |
| walking into a trigger (`Touch`) | 33 (8%) | 24 (4%) | at the volume (7-13 m from the owner) |
| a door (`SFXDoorInteraction`) | 13 (3%) | 2 | at the door |
| no event found by the scanner | 27 | 10 | unknown |

`tools/scene-ledger.py` `scene_input` now (sequels only; ME1 keeps the census's rule):

- **`by A`**: the event on the owner (no originator, or one within 3 m of it): the player at Shepard's mark when the owner, where
  the level stands it, is within 3 m of the mark (`USE_REACH_UNITS`), else 1.5 m from the owner toward the mark. In every played A
  scene the owner stood 1.0-3.8 m from the mark and the game moved it at most 0.6 m (the records' opening owner against the level's
  place). An owner past 30 m from its own mark (`OWNER_REACH_UNITS`: a scan's owner place that is a rotator, `[180, 0, 0]` in
  cerjcb_jacob_convo2_d; a set far away) is no place to talk to it from: the mark.
- **`not the player's`** (`NOT_THE_PLAYERS`: RemoteEvent, LevelLoaded, LevelIsLive, PersistentLevelStarted, LoadingScreenClosed,
  Console, Death, Conversation, GalaxyMap): the engage place is the mark (the census's rule when there is no mark), and
  `engageKnown: false`.
- **Trigger, door, an A on another object**: `past the event` as before; no event found by the scanner (`none`, 27 + 10 scenes):
  the census's rule as before, since an unknown start is not a start no player makes.

And the calibration of the place rules (`unreachable`, `cut`) asks only what a player could see: it skips scenes with
`engageKnown` false and counts only plays begun where a player engages (`player_engaged`: a reach run started by `A` or the trigger,
or a recorded `start.from` within 1.5 m of the predicted engage place); the report says how many it left out. The places' errors
add a line over the plays begun by the player's own act.

**What it moved** (the same records, `scratch/scene-ledger/2026-12-04-intent5` against `-engage`; TP/FP/FN/TN):

| rule | LE2 before | LE2 after | LE3 before | LE3 after |
|---|---|---|---|---|
| unreachable | 2/0/6/9 | 1/0/0/8 | 1/0/6/0 | 0/0/0/1 |
| cut | 0/0/6/10 | 0/0/0/9 | 0/0/6/1 | 0/0/0/1 |
| left out | - | 150 plays at the runner's place, 4 scenes not the player's | - | 80 plays, 5 scenes |

(The ledger runs: `python -I tools/scene-ledger.py run --game LE2 --scans scratch/composition115/scan/le2 --out
scratch/scene-ledger/2026-12-04-engage/le2`, the same for LE3; no `--doors`, as for `-intent5`.)

The 12 + 12 place-rule misses were the runner's starts: on what is left the rules agree, but what is left is small (LE2 9 scenes,
LE3 1; LE2's after counts include the evening rerun's records, research/114 section 11). Predictions: every scene's findings unchanged except 5 LE2 and 14 LE3 A scenes whose owner the level stands 4-25 m from its
mark (krohub_overcaptain_d, quatll_admiraldove1_d, kro001_wrex_investigate_d...), now `unreachable` (13 + 5) and one `cut`: the
player talks to the owner where it stands and the stage puts Shepard's mark far away. One play of each answers it; the play-next
list carries them. Openings move from `walk in` to `stay` (the player on the mark), which no calibrated rule depended on.

**What is left for row 1**: truth. The runner should begin scenes as a player does: walk to the ledger's engage place (its `start`),
face the owner and press A (or walk into the trigger), and fire the event only when that fails, with its `by` saying which. Every
such play then answers both the engage rule (the `engage-own` line) and the place rules. Then `--intent` (the composition census's
facings, made against Shepard's mark) can be judged again: for A scenes the player now stands on that mark.

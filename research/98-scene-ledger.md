<!-- SPDX-License-Identifier: MIT -->
# The scene ledger: an error rate for the first-person scenes without playing them (lane SCN1, 2026-11-28)

**Why.** The owner, 2026-11-28: how is the data analysis run on these changes, how could an error rate be defined so the
troublesome scenes show up without playing them through, and how are all the scenes tracked. They approved this plan the same
day. This note is the answer: one command per game prints every first-person scene's predicted findings, the predicted error
rate per kind and rule, how far each rule's prediction can be trusted (measured against every scene that was played), and what
to play next. Identifiers, counts and rates only: no game text. Everything the commands write is game data (`scratch\`).

**Read first:** research/69 "Auditing scenes by rule" (the rules), research/96 and research/97 sections 1 (the sequels' census),
the skill `first-person-scene-audit`, the skill `game-data-census` (the scanner).

## 0. What exists now, in one place

| What | Where | What it answers |
|---|---|---|
| The scanner's people and marks | `tools/conversation-scan` (Scan.cs): `pawn` records (every placed pawn or stunt actor: tag, place, yaw), each start's `stageNodes` (a stage type's mesh bones in the world) and `stageYaw` | where the level stands a conversation's people, where the stage puts them |
| The predictor | `tools/scene-predict/Main.cpp`, target `mevr-scene-predict` (built in every tree) | what the mod's own rules (core `cw::`) make of a scene described offline |
| The ledger | `tools/scene-ledger.py run --game LE1\|LE2\|LE3`, `diff`, `inventory` | every scene's row, the rates, the calibration, the play-next list, before/after a change |
| The sequels' per-scene judgement in normal play | `game/SequelConversationWorld` `AuditStep`, `conversation world: summary {...}` | ME1's live audit on ME2 and ME3; `tools/conversation-session.py --game LE2\|LE3` reads it |
| Tests | `tests/ScenePredictTests.py` (ctest `mevr-scene-predict`) | the predictor on synthetic scenes; the ledger's input rule, rows, tallies and diff |

## 1. Inventory: what had been played and judged (2026-11-28)

`python -I tools/scene-ledger.py inventory` (the stance records in `%LOCALAPPDATA%\MEVR\stances`, judged by
`tools/scene_audit.py`; the mod's logs in the game folders and every stretch or session folder, judged by
`tools/conversation-session.py`):

| Game | Stance records: plays | conversations / moments | Logs: plays of conversations | distinct conversations played | judged | played twice or more |
|---|---|---|---|---|---|---|
| ME1 | 574 | 27 / 9 | 2 of 1 | 27 | 27 | 23 |
| ME2 | 80 | 4 / 6 | 37 of 4 | 4 | 4 | 4 |
| ME3 | 67 | 8 / 14 | 10 of 3 | 8 | 8 | 6 |

(A "play" is one scene's records, a pause of two minutes splitting two plays: `scene_audit.group`.) ME1's older session logs
(the audits of 2026-11-12 to 11-24) are gone with their session folders; their records remain. No sequel log had an audit
summary before this lane (section 6). Of the scenes shown in the world (section 4), **27 of 296 (ME1), 4 of 407 (ME2) and 8 of
479 (ME3)** have ever been played and judged.

## 2. The commands

```powershell
# 1. the scanner, privately (skill game-data-census), and the plain scan: base game and every DLC, one file each (~5 min in all)
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o <private-build> -p:LexDir=<lex> -p:BaseIntermediateOutputPath=<private-obj>\
<private-build>\conversation-scan.exe "<ME2>\BioGame\CookedPCConsole" scratch\scn1\le2\base.jsonl --game LE2 --threads 6
<private-build>\conversation-scan.exe "<ME2>\BioGame\DLC\<DLC>\CookedPCConsole" scratch\scn1\le2\dlc-<DLC>.jsonl --game LE2 --threads 6
#    (ME3 the same with --game LE3; ME1 without --game; a DLC with no conversations exits 1 with 0 records: not a failure)
# 2. the doors (ME2, ME3: SFXDoor; ME1: BioDoor)
<private-build>\conversation-scan.exe "<ME2>\BioGame\CookedPCConsole" scratch\scn1\le2-doors.txt --game LE2 --class-dump SFXDoor
# 3. the predictor (once per tree; the ledger finds build-trilogy's, build-mono's or build's)
powershell -NoProfile -File tools\build.ps1 -Tree build-trilogy -Target mevr-scene-predict
# (since 2026-12-11 steps 1-4 are `python -I tools/scene_data.py rebuild`, into %LOCALAPPDATA%\MEVR\scene-data\<game>)
# 4. the ledger: prints the report, writes scratch\scene-ledger\le2\{ledger.csv, ledger.jsonl, report.txt, scenes.jsonl, predictions.jsonl}
python -I tools/scene-ledger.py run --game LE2 --scans scratch\scn1\le2 --doors scratch\scn1\le2-doors.txt
# 5. before and after a change to the mod's rules (core/vr/ConversationWorld): rebuild mevr-scene-predict, run into another folder
python -I tools/scene-ledger.py run --game LE2 --scans scratch\scn1\le2 --doors scratch\scn1\le2-doors.txt --out scratch\scene-ledger\le2-after
python -I tools/scene-ledger.py diff scratch\scene-ledger\le2\ledger.jsonl scratch\scene-ledger\le2-after\ledger.jsonl
# 6. a played session (the owner's or a run's), per scene
python -I tools/conversation-session.py --game LE2 [--log <LE2MEVR.log>]
```

`run` takes 10-15 s a game (most of it reading the 7,800 stance records). `diff` exits 1 when any scene's predicted findings rose.
`ledger.csv` opens in a spreadsheet: one row per scene with its kind, ME1's verdict, the sequels' verdict, the census's holds and
start flags, whether it has the geometry, the predicted opening and mark distance, the circle's shape, the predicted findings and
risk, the plays, the judged plays, the observed rules and openings.

## 3. How the prediction is made

1. **The census** (unchanged sorters): ME2 and ME3 by `tools/sequel-scene-census.py`'s `classify` (ME1's kinds, the sequels'
   verdict: `world`, `noplace`, `actedon`; the holds; the start flags), ME1 by `tools/conversation-scan.py` (`kind`, `verdict`;
   a `screen` verdict is a set piece on the 3D screen). One row per conversation key (DLC copies of a key are one scene).
   "Shown in the world" is the sequels' `world` verdict, ME1's verdict other than `screen`.
2. **The scene's places** (`scene_input` in tools/scene-ledger.py), from the conversation's start with the most to go on:
   - **Shepard's mark:** the stage's `Node1` (its mesh bone in the world). Measured against the records' `start.mark`: **30 of
     30 on ME2 to the unit** (median 0.00 m). ME3's stages have no node mesh in the level's package: the mark is the stage's own
     place, or 1 m before it along its facing when its owner stands on the stage (ME3's talk-to stages): **3 of 3 to the unit**.
   - **The others:** the owner from the start's owner link (else its tag's pawn); every other speaker of the conversation's
     speaker list by its tag's pawn in the start's package (else the map's), the `hench_` tags counted as squadmates (at most 2,
     placed beside the player by `cw::SquadFormation`). On a stage with nodes, which node is whose is the game's and is not in the
     scan; the rule was chosen by measuring each against the records' places at the opening (`MEVR_LEDGER_NODE_RULE`):

     | Rule | ME2 (69 people measured) within 1.5 m | ME1 (1,034) within 1.5 m |
     |---|---|---|
     | `order`: the owner Node2, the speakers on the next nodes in the list's order | **83%** (median 0.00 m) | 65% |
     | `nearest`: the free node nearest where it stands | 28% | 64% |
     | `level`: where the level stands it | 0% | **69%** (median 0.09 m) |

     So ME2 and ME3 use `order`, ME1 `level` (`NODE_RULES`). ME3 (no nodes): 21 measured, **95% within 1.5 m** (median 0.18 m).
     ME1's 90th percentile is 22 m: a tag found on another package of the map (a wrong copy of the person).
   - **Where the player engages:** the start's event's originator when it stands more than 3 m from the owner (a door, a
     console: 3 m past it toward the scene); else 2.5 m before the mark along the stage's facing; else 1.5 m before the owner.
     Measured against the records' `start.from`: ME2 27% within 1.5 m (median 1.97 m, 90th percentile 13 m), ME3 1 of 3. **This
     is the weak place**: the runs' own starts are placed by scripts (`mevr setloc`, fixtures at 1.6 m and 3 m), and a player's
     approach is a choice. The opening's prediction inherits it.
   - **Doors:** the placed doors of the map within 20 m; a door within 1 m of the line from where he engages to the mark is "no
     clear way" (`sightToMark` false; the census's `doorBetween`).
   - **The graph:** the conversation's entries (speaker, listener, replies) and replies, from its first start entry.
3. **The predictor** (`mevr-scene-predict scenes.jsonl predictions.jsonl`, the mod's own code, no copy):
   `cw::DecideOpening` (markUnits, riseUnits, sightToMark, the sequels' facts) gives stay, walk in or cut; the player's place is
   where he engages for a stay, the mark for a walk-in (the sequels' `worldStartPlace = scene`) or a cut. `cw::LinesAhead` (depth
   40) counts each speaker's lines; `cw::AuthoredFormation` keeps an audience or a rank as composed; else `cw::PlanFormation` with
   the default `CircleSettings` (both modules' `[Cinematics] worldCircle*` defaults), `cw::JoinCircle` for the owner (who stays),
   `cw::JoinCirclePlace`/`JoinCircle` for everyone who can walk. Then over the group within 6 m of the player's place:
   - `too-close`: a place within 0.5 m (scene_audit's TOO_CLOSE_M);
   - `speaker-hidden`: someone within 0.4 m of the line from the player to a speaker (`cw::LineOfSightBlocked`, clearUnits 40);
   - `in-a-line`: `cw::SeeEachOther` false with `cw::FormationLineDeg`;
   - `doorway`: someone the circle walks to within 1 m of a placed door;
   - `unreachable`: the mark more than 1.5 m away and either past the 4 m walking area or with no clear way.
4. **From the census alone:** `walk-out` (a line walks Shepard past the 4 m circle with his walking gesture in the same line: the
   census's `far` and `shepWalked`; a move without the gesture is a place for a shot, research/97 section 3 item 3), and `cut`
   (the predicted opening a cut: a dip).
5. **The risk:** the sum of the predicted findings' weights (2 each; `walk-out` and `cut` 1). **The predicted error rate** of a
   kind and rule: the share of that kind's scenes shown in the world with the finding.

## 4. The predicted error rates (2026-11-28, the scans of this lane, by conversation key)

Share of the scenes shown in the world with each predicted finding. `any` excludes `cut`.

| Game | Kind (n) | too-close | speaker-hidden | in-a-line | doorway | unreachable | walk-out | cut | any |
|---|---|---|---|---|---|---|---|---|---|
| ME1 | framed (7) | 29% | 0 | 14% | 0 | 0 | 0 | 0 | 43% |
| ME1 | free (77) | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ME1 | remote (19) | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ME1 | stage (172) | 3% | 1% | 16% | 0 | 4% | 0 | 1% | 20% |
| ME1 | walks (21) | 0 | 0 | 10% | 0 | 5% | 0 | 5% | 14% |
| **ME1** | **all (296)** | 3% | 0 | 10% | 0 | 3% | 0 | 1% | **14%** |
| ME2 | framed (210) | 0 | 1% | 15% | 0 | 3% | 2% | 0 | 20% |
| ME2 | free (45) | 0 | 0 | 2% | 0 | 0 | 0 | 0 | 2% |
| ME2 | stage (130) | 0 | 0 | 7% | 0 | 2% | 0 | 1% | 8% |
| ME2 | walks (22) | 0 | 0 | 23% | 0 | 5% | 5% | 0 | 27% |
| **ME2** | **all (407)** | 0 | 1% | 11% | 0 | 2% | 1% | 0 | **15%** |
| ME3 | framed (389) | 0 | 0 | 0 | 0 | 2% | 20% | 1% | 21% |
| ME3 | free (4), remote (4), stage (71), walks (11) | 0 | 0 | 0 | 0 | 0-1% | 0-25% | 0-1% | 0-25% |
| **ME3** | **all (479)** | 0 | 0 | 0 | 0 | 1% | 16% | 1% | **17%** |

The geometry to predict from (a stage or an owner placed in the level): ME1 239 of 296, ME2 330 of 407, ME3 457 of 479.
Predicted openings: ME1 stay 38, walk in 198, cut 3; ME2 stay 18, walk in 311, cut 1; ME3 stay 22, walk in 432, cut 3.
**ME3's composition rules predict nothing** (0% too-close, hidden, in a line): its hub people are untagged stunt actors (the
speaker list's tags find no pawn), so the predicted group is the player and the owner. That is a gap of the input, not a
clean bill: section 5.

## 5. Calibration: how far each rule can be trusted

`run` prints it (`calibration:`): over the scenes with both a prediction and an observed play, per rule, TP/FP/FN/TN where a
scene "has" the rule when it shows in half its plays or more (one play in ten is the run's AI arrivals or the test stick:
research/96 2.1 judges a change near the circle by two runs); hit rate = TP/(TP+FN), false alarms = FP/(FP+TN).

| Rule | ME1 (27 scenes) | ME2 (4) | ME3 (8) | Trust without plays? |
|---|---|---|---|---|
| Shepard's mark (place) | (records have no `start`) | 30/30 to the unit | 3/3 to the unit | **yes** (ME2, ME3) |
| people at the opening (place) | 69% within 1.5 m | 83% | 95% | **mostly** (the squad excluded: they walk) |
| where the player engages (place) | - | 27% within 1.5 m | 1 of 3 | **no**: the approach is the player's (or the runner's) |
| `too-close` | TP 0 FP 1 FN 0 TN 26 | 0/0/0/4 | 0/0/1/7 | no (too few hits; the observed ones come from walking into a hologram or an AI arrival) |
| `speaker-hidden` | 0/1/0/26 | 0/0/0/4 | 0/0/3/5 | no |
| `in-a-line` | 0/2/5/20 (hit 0%, false alarms 9%) | 1/0/1/2 (hit 50%) | 0/0/3/5 | no: the circle's AI arrivals decide it (research/96 2.2 item 1) |
| `unreachable` | - | 1/0/1/1 (hit 50%) | 0/0/2/0 | **only as "the mark is far"**: the runs' starts were scripted |
| `walk-out` | - | 0/0/2/1 | 0/0/1/1 | no (2 observed walks past 4 m on ME2 had no walking gesture) |
| `cut` (opening) | - (starts not recorded) | 0/0/1/2 | 0/0/2/0 | no: the observed cuts were plays begun from a save or a teleport |

**Rules only the game can show** (the geometry can't): their observed frequency over the scenes played, the share of those
scenes' plays in which each showed:

| Rule | ME1 scenes, share of their plays | ME2 | ME3 |
|---|---|---|---|
| face-off-you | 8, 30% | 3, 28% | 2, 25% |
| eyes-off-body | 8, 12% | - | 4, 60% |
| speaker-behind | 3, 26% | 2, 10% | 1, 8% |
| hands-off-controllers | 4, 11% | - | 1, 33% |
| authored-motion | 2, 8% | 2, 24% | - |
| squad-behind | 2, 25% | 1, 42% | - |
| look-at-body | 3, 4% | - | - |
| body-not-drawn, vanished-in-view, near-plane, person-not-drawn, owner-walked | 1-2 each | person-not-drawn 1, owner-walked 1 | person-not-drawn 1 |

Nearly every one of these showed **in some plays of a scene and not in others** (ME1: 6 of 8 face-off-you scenes, 8 of 8
eyes-off-body scenes, played twice or more, were not found every time): a single play neither clears nor condemns a scene.

**What the numbers say.** The offline prediction is trustworthy for **where things are at the opening** (Shepard's mark exactly on
the sequels, the people within 1.5 m for 83-95%), and so for the opening's distance and the census's flags. It is **not** yet
trustworthy for the composition findings: they come from what happens after the opening (where the AI walkers stop, the squad's
walk, the player's own walk, scripts that move people) and from where the player engages, which the files don't hold. The rules
that would move to "trusted" first: `unreachable` and `cut` with real starts (a headset session's log now carries `markM` and
the opening in its summary, section 6), and the composition rules on ME2 once 10 or more scenes have two plays each. The sample
is small on the sequels (4 and 8 scenes): **these rates are a first reading, not a verdict.**

## 6. The sequels' per-scene judgement in normal play

`game/SequelConversationWorld` now runs ME1's live audit (`StepAudit`'s rules and thresholds) in every held conversation, records
on or off: each tenth of a second once the scene settled (1.5 s after the opening or a dip), Shepard's drawn head from the drawn
eyes (`eyes-off-body` after 1 s at 0.3 m), the nearest person (`too-close` under 0.5 m), someone in sight not drawn
(`person-not-drawn` after 1 s), the near plane (`near-plane` over 15 units for 0.5 s), the speaker behind the player's facing
(`speaker-behind`, 120 degrees for 1 s), a look at Shepard's body away from the eyes (`look-at-body`, 0.3 s), and the faces of looks
meant for the player (the summary's `faceOver35` / `faceSamples`; `conversation-session.py` names `audit:face-off-you` past a
quarter). A rule logs once as it trips: `conversation world: audit: <rule>: <detail> (at <s> s)`; the end writes
`conversation world: summary {"name", "why", "seconds", "world", "opening", "markM", "cuts", "playerWalkedM", "audit": {...}}`,
ME1's field names (the sequels measure no hands, body drawing or eye height yet: those fields are absent). A log line only: no
behaviour or default changed. `tools/conversation-session.py --game LE2|LE3` reads the sequels' begin, end and summary lines
(ME1's unchanged). **[verify]** in the game: the build is checked by compile and the parser by the same tool on an older
stretch's log (begin, end, opening); the summary line itself has not been seen in a run yet (the game was lane CIRC1's).

## 7. Play next (the riskiest scenes shown in the world, the unplayed first; identifiers only)

The score: twice the predicted risk, 3 if never played, 2 if its kind has fewer than two observed scenes, 2 less without the
geometry. The top five each (the full list: `report.txt`):

| Game | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|
| ME1 | jug70_trigger | nor20_caleston_report | nor20_feros_report | nor20_noveria_report | nor20_virmire_report |
| ME2 | bchlml_villagefirst_d | quatll_trial_closing_d | quatll_trial_opening_d | rprgta_joker1_d | omggra_attack_c |
| ME3 | end1_beam_m | gth001_umbtalk2_a | citprs_batmil_sadbat_d | citprs_wounded_batarian_d | proear_anderson_debris_m |

Played in a sampled run (the skill `sequel-run`, one game run at a time; stop once a scene has answered), each moves a rule's
calibration; the predicted rule is the question it answers.

## 8. Using it before and after a change

1. Before: `run` for each game into `scratch\scene-ledger\<game>` (the predictor built from main).
2. Change the rule in `core/vr/ConversationWorld` (and its unit tests); rebuild `mevr-scene-predict`.
3. After: `run` into `scratch\scene-ledger\<game>-after`; `diff` the two `ledger.jsonl`. A scene that rose is one to play (or a
   bug in the change); a rule whose count fell is the change's claim, to be checked on the scenes the diff names.
4. Play the risen scenes and two of the fallen ones with the regression runners (`tools/conversation-audit.ps1`,
   `tools/sequel-conversation-audit.ps1 -Game LE2|LE3`) or by hand; `run` again: the new records enter the calibration.

## 9. Not verified; next

- The summary line in a running sequel (section 6); the audit's numbers against the records' on the same play.
- The node rule on more ME2 stages (69 people measured in 4 scenes); ME3's mark rule on more than 3 scenes.
- ME3's people: stunt actors are untagged (`pawn` records with no tag), so ME3's composition rules see no one but the owner. A
  person's place from the conversation's own matinee binding (the hands census's `bound`) would fill it.
- Walls and the navigation graph (`--nav-graph`, research/81 section 9) for `sightToMark` and "another walking region": not used.
- ME1's records have no `start` (the opening's facts): ME1's `unreachable` and `cut` can't be calibrated until ME1 records it.
- No game run was taken for repeats: the game was held by lane CIRC1 (one game run at a time), and the plays above were enough to
  show which rules can't be trusted yet.

## 10. Rules for the walk guard, and a canary for every rule (lane RULES1, 2026-11-28/29; docs/scene-confidence-plan.md step 2)

**Why.** A passing audit meant only "nothing new on the rules there are": no rule caught the walk guard failing (research/97
section 4 brought ME1's guard to the sequels, and nothing proved it holds), and several rules had never been shown to fire. The
owner approved this step on 2026-11-28 ("Yes, start both lanes and be sure to document the approach and commit that").

### 10.1 The walk's own audit (the facts)

`game/SequelWalk.inc` `AuditWalkStep` / `JudgeWalkStretch` (the sequels' module; ME1's code untouched): the path the player's stick
walked, judged **after the fact and apart from the guard's verdict**, so a guard that fails or has a check switched off shows. Each
stretch of 25 units walked (and the rest of one where the walk stops for 0.2 s) is traced from its start to its end:

| Rule (`tools/scene_audit.py`, severity 3, in `ABSOLUTE`) | The trace | Record fields (`player.walk.audit`) |
|---|---|---|
| `walk-through-wall` | `BlockerBetween` (`Actor.Trace` with actors: a closed door, level geometry, a static mesh; people passed) from the stretch's start to its end | `throughWall`, `wallBy`, `wallAtS` |
| `walk-off-ledge` | `WalkFloorZ` (1 m above to 3 m below) at both ends: more than 60 units up or down, or a floor at the start and none at the end | `offLedge`, `ledgeM`, `ledgeAtS` |
| `walk-across-trigger` | in a conversation (the walk moves his pawn; a moment's view walks alone and touches nothing): `Actor.PointCheckComponent` at both ends against every trigger whose touch the level's script listens to (worldMoveTriggers 2's list, gathered for the audit whatever the key says) | `acrossTrigger`, `triggerBy`, `triggerAtS` |

Also `stretches`, `auditedM`, and `player.walk.guardChecks` (`floor`, `walls`, `doors`, `triggers`: which checks a test switch left
on). The counts are the scene's so far; a record with any above 0 is the rule's finding (the first such record). The same facts reach
the scene's `walk:` end line (`audited N m in N stretches: through a wall or door N (who), off a ledge N, across the script's trigger
N (which)`), the live audit (`conversation world: audit: walk-through-wall: the walk passed SFXDoor_5 0.09 m along a stretch ... (the
guard on, its walls off) (at 3.3 s)`; a moment's `moment N: audit: ...`) and the summary's audit (`walkThroughWall`, `walkOffLedge`,
`walkAcrossTrigger`, `walkAuditedM`). A measure only: no walk changes. Offline: `tests/SceneAuditTests.py` (synthetic records); the
three rules fire on none of the 8,257 stance records on the machine (all three games, `conversation-stance.py --findings --since
2026-11-01`).

### 10.2 Canaries: the table and the command

`tools/scene-audit-canaries.json`: for every rule and game, the broken run of that game's set that must find it, or why none can.
`tools/scene_canaries.py check` (ctest `mevr-scene-canaries`) holds it to the rules (a new rule without its row fails), the sets (the
canary exists and lists the rule in `mustFind`) and the baselines (a canary on a scene whose baseline already holds a rule that a
baseline can excuse proves nothing). One command per game:

```powershell
tools\scene-audit-canaries.ps1 -Check                                   # offline
tools\le2-halcyon-run\run-lock.ps1 -Take -Wait -Holder <you>            # in the background
tools\scene-audit-canaries.ps1 -Game LE2 -Holder <you> [-NoPrep] [-Rule walk-off-ledge,...]   # ME2 or ME3: prints rule -> canary -> fired
tools\scene-audit-canaries.ps1 -Game LE1 [-Rule ...]                    # ME1: conversation-audit.ps1 -Canaries (a game each)
```

It exits 1 when a rule with a canary stays quiet; the results are `%LOCALAPPDATA%\MEVR\canaries\<game>-<stamp>.jsonl`. A sequel
canary may take `entry` (which entry of a key: Tali's reintroduction and walk-up share one) and `set` (the entry's fields for the
run: `hands`, `walkCheck`, `walk`, `replies`). The broken runs' switches are put back after each run, the walk check's too.

**New test switches** (the sequels only, this session, off by default): `mevr convo walkguard floor|walls on|off`, `mevr convo walk
toward <yaw> [s]` / `walk to <x> <y> [s]` (the test stick turned each tick so the walk goes that world way), `mevr convo nearplane
on|off` (ME1's), `mevr convo circle inway face` (a walk's first leg 0.35 m in front of the eyes on the line to the owner).

### 10.3 The runs (fake headset; stretches `20261129-004252-318-LE2-rules1` and `-LE3-rules1-le3`, restored with 0 differences)

| Game | Canary (scene) | Switches | Fired | Also found |
|---|---|---|---|---|
| ME2 | walk-across-trigger (Tali's walk-up) | `walktriggers off`, `walk toward -90 20` | **walk-across-trigger**: BioTriggerVolume_11 at 5.0 s, 1 of 30 stretches, 8.05 m audited | no wall, no ledge (both guarded) |
| ME2 | walk-through-door (Tali's walk-up) | `walktriggers off`, `walkguard walls off`, `walkguard floor off`, `startplace player`, `walk toward 90 20` | **walk-through-wall**: SFXDoor_5 (the closed door, 3 of 16 stretches); **walk-off-ledge**: the floor rose 1.90 m (2) | walk-across-trigger: BioTriggerStream_10 (5) |
| ME2 | walker-in-your-face (Miranda) | `circle clear off`, `circle inway face` | **too-close**: Jacob 0.48 m | in-a-line, speaker-hidden, eyes-off-body 0.47 m |
| ME2 | walk-past-owner (Miranda) | the entry's push 4 s (was 0.8) | **speaker-behind**: Miranda 131 deg | in-a-line, speaker-hidden, face-off-you |
| ME2 | walker-in-the-way (Miranda; lane CIRC1's) | `circle clear off`, `circle inway on` | **speaker-hidden**, **in-a-line** | face-off-you |
| ME2 | owner-walks (Tali's reintroduction; FPC5's) | `circle ownerwalks on` | **owner-walked** 1.7 m | the baseline's |
| ME2 | person-vanished (Samara; FPC4's) | `hide person on` | **person-not-drawn** 3.9 s | |
| ME2 | body-vanished (Samara) | `hide body on`, hands in view | **body-not-drawn** 3.9 s | |
| ME2 | near-plane-from-the-eyes (Samara) | `nearplane off` | **near-plane** 45 units | body-not-drawn 2.9 s (the plane cut the body) |
| ME3 | walk-across-trigger (Sommers) | `walktriggers off` | **walk-across-trigger**: BioTriggerVolume_11 at 50.8 s | |
| ME3 | walk-off-the-platform (Avina) | `walkguard floor off`, `walkguard walls off`, `walk toward -90 40` | **walk-off-ledge** 1.15 m; **eyes-off-body** 3.53 m | no wall (the walk drops, nothing blocks) |
| ME3 | body-vanished (Avina) | `hide body on`, hands in view | **body-not-drawn** 3.9 s | |

**Tried and quiet** (each now a `none` cell with its reason): ME2 `squad behind on` in Miranda's (the formation placed nobody: her
squad walks by the circle; the one scene whose formation places the squad, Tali's walk-up, holds squad-behind in its baseline);
ME2 and ME3 `headdrive off` in a conversation (Samara, Avina: clean; the head drive does nothing there) and in Tali's reintroduction
(no eyes-off-body); ME3 `nearplane off` (Avina and Sommers draw 10 units in every record: no director's plane to keep); ME3 `headdrive
arms carry` in Purgatory's drink (a scene action now: the player's hands, not the head-driven scene hands the rule judges).
Two intermediate walk runs showed the audit agreeing with a guard that held: with only `walkguard doors off` the floor rule stopped
the walk at the doorway after 3.29 m (no wall passed, the audit clean); with the floor off too, the world-only walls' line stopped it
at the same place (clean again).

**Found: `person-not-drawn` is blind on ME3 to a hidden stunt actor.** `hide person on` hid Sommers' owner (SFXStuntActor_2) and the
records read it `hidden` (the actor's `bHidden`) with `inSight` true and not drawn for the whole scene; the rule skips hidden people (a
person the scene hid on purpose), so the canary stayed quiet. On ME2 the same switch on Samara (a pawn) left `hidden` false and was
caught. Either the test hide should touch the mesh alone on a stunt actor or the rule should judge a person hidden while in sight; not
changed here (a rule change beyond this step: for the owner or the next lane).

**The regression sets with the new rules** (guard on, the defaults): ME2's four entries, 0 regressions against its baseline, no
`walk-*` finding, every scene's walk audited clean (up to 4.21 m walked); ME3's sampled four (Sommers, Avina, the refugee leader,
Oraka; the drink and the prologue not replayed), no `walk-*` finding, the walks audited clean (Avina 4.25 m in 18 stretches, the
refugee leader 1.94 m), and against the baseline the one known note, Sommers' "no look meant for the player any more" (research/97
section 9: the lines played, not a rule; the refugee leader has no baseline entry). The canary runs with the guard on walked 8.05 m
(ME2) without a false wall or ledge.

### 10.4 Rules without a canary, and why (the table's `none` cells, in short)

| Rule | ME1 | ME2 | ME3 |
|---|---|---|---|
| look-at-body | no ME1 switch tried (body-left-at-the-mark + `eyes off` to add in ME1's batch) | the one moment holds it in its baseline; `headdrive off` inert | `headdrive off` inert; the drink is a scene action |
| eyes-off-body | body-left-at-the-mark | no switch leaves the body away on ME2 | walk-off-the-platform |
| face-off-you | no switch turns a face away | Miranda's holds it in its baseline; no switch | Sommers' and Avina's hold it in their baselines |
| speaker-behind | no entry walks past the owner; Kirrahe's holds it | walk-past-owner | Avina's holds it; no other entry faces the speaker |
| too-close, in-a-line, speaker-hidden | ME1's circle has no in-the-way switch (step 5) | canaries | no walk of the circle in ME3's set |
| squad-behind | no ME1 switch | the formation's one scene holds it | no squad in ME3's set |
| walk-pauses, walk-left-behind | no stop-start follower; the pause has no off switch | can't fire (no walk along on the sequels) | can't fire |
| hands-off-controllers | body-left-at-the-mark | no switch leaves the body away | as look-at-body |
| person-not-drawn | person-vanished | person-vanished | **blind** (above) |
| near-plane | near-plane-from-the-eyes | near-plane-from-the-eyes | the set draws 10 units |
| vanished-in-view | popped-out | no exit in view in the set | no exit in view in the set |
| prop-off-mouth | n/a (no scene hands) | no prop at the face in the set | the drink is a scene action |
| owner-walked | n/a (no walk kind) | owner-walks | no circle walk in the set |
| authored-motion | not judged with `headdrive off` | Miranda's holds it | not tried |
| walk-through-wall, walk-off-ledge, walk-across-trigger | ME1's records have no walk audit (step 5) | walk-through-door, walk-across-trigger | wall: nothing blocks off Avina's platform; ledge, trigger: canaries |

Counts: ME1 6 of 21 rules have a canary (its existing broken runs, caught on 2026-11-13 and 11-19 and not rerun: ME1's compiled code
is unchanged, the LE1 object of the only changed source compared with main's by its non-debug sections: identical, the whole module
being `#if`'d to the sequels), ME2 11, ME3 4.

### 10.5 Next

- ME1's batch (step 5): the walk audit in `game/ConversationWorld` and ME1 twins of the sequels' canaries (in-the-way, face).
- `person-not-drawn` on ME3 (10.3's finding).
- Scenes for the quiet rules: a sequel scene with an exit in view (vanished-in-view), a prop at the face (ME2), a wall within a
  circle (ME3), an ME3 conversation with a director's near plane.

## 11. Repeated sampled runs: observed rates and the recalibration (lane RUNS1, 2026-11-29; docs/scene-confidence-plan.md step 3)

**Why.** The owner, 2026-11-29: "Start them now please": real failure rates per kind of scene on ME2 and ME3, with their plays
counted, and the predictor recalibrated against them. Built on main e01d1216 (build-trilogy); fake headset; one stretch per game,
restored with 0 differences each; the owner's installed 0.5.0+dc13cb779c unchanged on all three games. Counts and IDs only.

### 11.1 The canaries first (section 10's command, once per game)

| Game | Result | Detail |
|---|---|---|
| ME2 | **every rule with a canary fired** (11 rules, 9 broken runs, 22 min) | `%LOCALAPPDATA%\MEVR\canaries\LE2-20261129-072223.jsonl` |
| ME3 | **two rules quiet**: `eyes-off-body` (walk-off-the-platform), `walk-across-trigger` (Sommers) | `LE3-20261129-094928.jsonl`; walk-off-ledge and body-not-drawn fired |

Diagnosed on ME3 (two more plays of each, `-Rule`): `walk-across-trigger` fired on the second play (`LE3-20261129-100331`: the walk
went 6.51 m and crossed BioTriggerVolume_11; on the first only 3.39 m and crossed nothing): **a flaky canary**, the rule sound.
`eyes-off-body` stayed quiet in all three: with the trigger guard on (the canary as RULES1 wrote it) the walk was held at the edge of
BioTriggerVolume_10 after 1.39 m, short of the drop; with `walktriggers off` added to the canary (this lane's change to
`tools/conversation-audit-set-le3.json`, `LE3-20261129-101309`) the walk went 4.01 m off the platform and dropped 2.00 m, and
**Shepard's body went down with the player** (the live audit's `gapMaxM` 0.18): the broken state the canary needs (the body left on
the platform, 3.53 m in RULES1's run) no longer arises from that push, so the canary is quiet with the rule's measure intact. By
the brief ("stop and report if one stays quiet") **the ME3 runs were not played**; the ME3 stretch was closed after the canaries.

Tool fix (with a test, `tests/SceneCanariesTests.py`): `scene-audit-canaries.ps1 -Rule` judged the canaries it had not run as
`NOT RUN` and so quiet (every `-Rule` run exited 1); the report now takes `--only <canaries run>`.

### 11.2 ME2: what was played (stretch `20261129-072052-263-LE2-runs1-le2`, 07:20-09:34)

- **The regression set**, 3 passes (`tools/sequel-conversation-audit.ps1 -NoPrep`): 0 regressions each pass against the baseline
  (per conversation key, the latest play: see 11.6 item 3).
- **Scene-reach**, every scene research/99 started on ME2 plus four untried candidates from `scene-reach.py sample` (the kinds had
  under 3 scenes): 29 runs of 11 scenes. Started and held in the world first person with records: `procer_wilson_intro_d`,
  `procer_vixen_intro_d`, `procer_vixen_shuttle_d`, `profre_veetor_door_d`, `normw_starter_h`, `norgt_starter_h`, and new
  `noras_starter_h` (stage) and `profre_illusive_d` (framed, black), 3 runs each. Started but **on the 3D screen** by the module's
  rules (no first-person play): `procer_illusive_intro_d` (3 runs; the presence rule: its owner 284 m away, 0.35 s after the begin
  line) and new `profre_shuttle_d` (1 run; the load rule). Not started: new `procer_techpwrs_tutor_a` (approach-blocked).
- **How they started**: A (the player's own use) only `profre_veetor_door_d` (3 of 3); every other reach start was the level's
  script fired (the event's first action or the start: 21 plays); the set's 15 plays start as the set says.

### 11.3 ME2: observed rates per kind (records judged by `tools/scene_audit.py`; a finding excused when the scene's baseline holds
the rule and the rule is not absolute; scenes without a baseline excuse nothing)

| Kind | Scenes (census shown in the world) | Plays | Plays with an un-excused finding | By A / fallback / set |
|---|---|---|---|---|
| framed | 4 (of 210) | 12 | **9 (75%)** | 3 / 9 / 0 |
| stage | 5 conversations, 6 entries (of 130) | 24 | **9 (38%)** | 0 / 12 / 12 |
| moment (Tali's reintroduction) | 1 | 3 | 0 | set 3 |
| free | 0 (of 45) | 0 | unplayed | |
| walks | 0 (of 22) | 0 | unplayed | |
| **all** | **10 conversations + 1 moment** | **39** | **18 (46%)** | A 3 (3 with a finding), fallback 21 (12), set 15 (3) |

Per rule, the per-scene frequency (un-excused plays of the scene's plays; severity from `scene_audit.RULES`):

| Rule (severity) | Scenes and frequency | Excused by a baseline |
|---|---|---|
| face-off-you (2) | `noras_starter_h` 3 of 3; `procer_wilson_intro_d` 3 of 3; `profre_illusive_d` 3 of 3; `profre_tali_intro_d` after the reintroduction 3 of 3 | `procer_vixen_intro_d` 6 of 6 |
| in-a-line (2) | `procer_wilson_intro_d` 3 of 3; `procer_vixen_intro_d` 3 of 6 (the 3 reach plays; the 3 set plays clean) | `profre_tali_intro_d` both entries 3 of 3 |
| speaker-hidden (2) | `profre_tali_intro_d` after the reintroduction 3 of 3; `procer_vixen_intro_d` 2 of 6 (reach plays) | |
| squad-behind (1) | `profre_veetor_door_d` 3 of 3; `procer_vixen_intro_d` 3 of 6 (reach plays) | `profre_tali_intro_d` walk-up 3 of 3 |
| person-not-drawn (3) | `noras_starter_h` 2 of 3 | the moment 3 of 3 |
| look-at-body (2) | | the moment 3 of 3 |
| every other rule, the three walk rules included | none in 39 plays | |

Clean in every play: `normw_starter_h` 6 of 6, `norgt_starter_h` 3 of 3, `procer_vixen_shuttle_d` 3 of 3 (seated, black).
**Repeatable, not flaky:** 10 of the 11 open (scene, rule) pairs showed in every play of their start; the start decides
(`procer_vixen_intro_d` from the set's A at its point of interest is clean past its baseline, from the reach route's fired event
after the walk up from the door marker it is in a line, with the squad behind, every time).

### 11.4 The recalibration (section 5's method; the records only, every canary run's records left out)

`tools/scene-ledger.py run --stances <the records without the 43 canary windows of %LOCALAPPDATA%\MEVR\canaries> --logs <none>`
(the stretches' logs hold the canary runs' live audits too, so the log plays were left out; the records cover every play above).

| Rule | ME2 before (section 5: 4 scenes) | **ME2 now (10 scenes, 113 plays)** | ME3 now (11 scenes, 38 plays: earlier lanes' only, none new) |
|---|---|---|---|
| Shepard's mark (place) | 30/30 to the unit | 88 measured: median 0.00 m, **97% within 1.5 m** | 17: median 0.00, 76% |
| people at the opening | 83% within 1.5 m | 125 measured: median 1.19 m, **76%** | 34: 97% |
| where the player engages | 27% | 88: median 3.11 m, **17%** | 17: 6% |
| too-close (TP/FP/FN/TN) | 0/0/0/4 | 0/0/0/10 | 0/0/1/10 |
| speaker-hidden | 0/0/0/4 | 0/0/0/10 | 0/0/3/8 |
| in-a-line | 1/0/1/2 (hit 50%) | **1/1/2/6: hit 33%, false alarms 14%** | 0/0/4/7 |
| unreachable | 1/0/1/1 | **1/1/5/3: hit 17%, false alarms 25%** | 1/0/6/0 |
| walk-out | 0/0/2/1 | 0/0/5/5: hit 0% | 1/1/3/2 |
| cut (the opening) | 0/0/1/2 | 0/1/5/4: hit 0%, false alarms 20% | 0/0/6/1 |

Read: the places stay trustworthy (the mark exact on 97%); **no composition rule reaches the plan's trust bar** (10 scenes with hits
and false alarms measured): in-a-line's 10 scenes give a hit rate of 1 in 3, and the observed `in-a-line` of `procer_wilson_intro_d`
and `procer_vixen_intro_d` (the AI's arrivals and the runner's start) are misses. `unreachable` and `cut` are still decided by how
the runner starts a scene (fired starts and fixtures cut; the engage place is 17% right), not by the files. The rules only the game
shows (section 5's second table) now read on ME2 (canary-free records): face-off-you 6 scenes, 58% of their plays; squad-behind 3,
44%; authored-motion 2, 31%; person-not-drawn 2, 21%; vanished-in-view 1, 20%; speaker-behind 2, 11%; owner-walked 1, 5%.

### 11.5 Ranked findings for the next lanes (frequency, then severity; nothing fixed in the mod)

Run IDs: `reach-HHMMSS` is `conversation-walk-reach-HHMMSS`, `set-HHMMSS` is `convo-<key>-HHMMSS`, both in the ME2 stretch's folder.

| # | Scene | Rule (sev) | Plays | Runs |
|---|---|---|---|---|
| 1 | `noras_starter_h` | person-not-drawn (3) | 2 of 3 | reach-084500, reach-090934 |
| 2 | `procer_wilson_intro_d` | in-a-line (2) | 3 of 3 | reach-082327, reach-084837, reach-091314 |
| 3 | `procer_wilson_intro_d` | face-off-you (2) | 3 of 3 | the same |
| 4 | `profre_tali_intro_d` after the reintroduction | speaker-hidden (2) | 3 of 3 | set-075101, set-080002, set-080909 |
| 5 | `profre_tali_intro_d` after the reintroduction | face-off-you (2) | 3 of 3 | the same |
| 6 | `noras_starter_h` | face-off-you (2) | 3 of 3 | reach-081510, reach-084500, reach-090934 |
| 7 | `profre_illusive_d` | face-off-you (2) | 3 of 3 | reach-081717, reach-084707, reach-091142 |
| 8 | `procer_vixen_intro_d` (reach start) | in-a-line (2) | 3 of 3 reach plays | reach-082847, reach-085356, reach-091833 |
| 9 | `procer_vixen_intro_d` (reach start) | speaker-hidden (2) | 2 of 3 reach plays | reach-085356, reach-091833 |
| 10 | `profre_veetor_door_d` | squad-behind (1) | 3 of 3 (the A start) | reach-083555, reach-090057, reach-092542 |
| 11 | `procer_vixen_intro_d` (reach start) | squad-behind (1) | 3 of 3 reach plays | reach-082847, reach-085356, reach-091833 |

Tools and runner (not the mod):
1. **ME3's walk-off-the-platform canary no longer produces eyes-off-body** (11.1): it needs a push that leaves the body behind, or
   another broken run for the rule; until then ME3's step-3 runs wait on the brief's gate.
2. ME3's walk-across-trigger canary is flaky (1 of 2 plays crossed the trigger): the walk check's push length varies.
3. **The sequels' set compares one play per conversation key**: ME2's two Tali entries share `LE2:profre_tali_intro_d_dlg`, the
   later (the walk-up) wins, so rows 4 and 5 (the entry after the reintroduction, every pass) never reach the comparison and each
   pass reported 0 regressions.
4. `conversation-walk.ps1`'s `reach.json` (and so `scene-reach.ps1`'s results and research/99's count) records "shown in the world"
   from the begin line for a scene the module sends to the 3D screen a moment later (`procer_illusive_intro_d`: no records, the walk
   held 0.0 s): read the `conversation N: ... on the 3D screen` line after the begin.
5. The ledger's log plays include canary runs (the stretches' logs): a calibration should leave out the canary windows (as here) or
   the canaries should mark their plays.

### 11.6 What was not reached, and why

- **ME3: no runs** (11.1's gate). Its 8 started scenes and its set (7 entries, the prologue's walk-and-talk among them) are the
  next stretch: the arrivals are learned again (`scratch\scene-reach\le3\arrivals-seen.json`, the four rides) and the routes built.
- **ME2's walks and free kinds**: no scene of either starts from the machine's saves (research/99 section 4: `procer_leading_intro_d`
  needs a Lazarus fixture at state 60, which `lazarus-fixture.py` lacks; `norgr_starter_h` a drawn deck; the free ones a hub's `open`
  whose late plot leaves the starts dead). `procer_techpwrs_tutor_a` (framed) was approach-blocked (its trigger's way not walked).
- **Rides** and a continuous walk-and-talk: none reachable on ME2 (research/99 section 8).
- **ME1**: not in this step's brief.

Game time: ME2 2 h 14 min (canaries 22 min, set 27 min, reach 81 min), ME3 43 min (prep, the rides learned, canaries 28 min).

## 12. The tools fixed, and ME3's repeated runs (lane RUNS2, 2026-11-29; docs/scene-confidence-plan.md step 3)

**Why.** The owner, 2026-11-29: "Start on both lanes". Section 11.5's five tool faults first (each with a test), then ME3's runs that
RUNS1 could not play, then ME2's set once more with fix (c). Nothing in the mod's behaviour changed: one test switch, off by default.
Counts and IDs only; the records, logs and results stay in `scratch\`.

### 12.1 The tool fixes (commit `37680457` and its follow-ups; tests in brackets)

| # | Fault (11.5) | Fix | Test |
|---|---|---|---|
| a | ME3's walk-off-the-platform no longer leaves the body behind (it drops with the player), so `eyes-off-body` had no canary | two test switches in `game/SequelWalk.inc`, off by default: `mevr convo walkpin hold\|follow` (held, the stick walks the view alone in a conversation, `WalkViewApart` added to the held place, and Shepard's pawn stays on the pin) and `mevr convo bodyaway on\|off` (ME1's broken run of the name: off, the body follower draws no body under the view; one line in `BodyAway`). New canary `body-left-behind` on Avina's scene (ME3) and Samara's starter (ME2): both switches and `mevr convo headdrive off` (the head drive's fallback hides a body left away, and a hidden body's gap is not judged, `scene_audit.judges_gap`). With the pin held alone the canary stayed quiet twice: the follower drew his body under the eyes 1.24 m from the pawn (gap 0.1 m), which is the rule working, not a fault. walk-off-the-platform keeps `walk-off-ledge` only | the canary plays (12.2): 3 of 3 |
| b | ME3's walk-across-trigger canary flaky (the walk check's own pushes went 3.39 m and crossed nothing once) | aimed: `mevr convo walk to -9350 17800 30` straight across BioTriggerVolume_11's edge (RUNS1's crossing play passed it near (-9233, 17863)), the entry played without the walk check's pushes (`set`: `walkCheck` false), sent once the scene is under way (new `conversation-world.ps1 -During`, a set entry's `during`): sent before the start, the stick was still out through Sommers' opening cut and the walk rule held it all scene (0.00 m, the first play) | the canary plays (12.2): 3 of 3 |
| c | ME2's two Tali entries shared one baseline key; the later play (the walk-up) won, so the reintroduction's findings never reached the comparison | a set entry's `id` (`reintroduction`, `walk-up`); `tools/sequel-conversation-audit.ps1` appends each entry's window (game, key, id, canary, since, until) to `%LOCALAPPDATA%\MEVR\audit-entries.jsonl`, and `scene_audit.baseline_key` keys that entry's conversation `<scene key>#<id>` (a moment keeps its matinee's key). **A set entry the baseline lacks now regresses on each of its findings** (before, a scene missing from the baseline was never compared at all); outside a set entry it is a note naming them. `scene_canaries.py check` requires an id on each entry of a key the set plays twice, and reads a canary's baseline by its entry. ME2's baseline migrated, not re-recorded: its `profre_tali_intro_d_dlg` was the walk-up's play (6 records, a walk-in, in-a-line and squad-behind) and is now `#walk-up`; **`#reintroduction` has no baseline**, so its findings (RUNS1: speaker-hidden, face-off-you, in-a-line, 3 of 3) fail the set until FIX2's fix removes them or the owner accepts them (then `-WriteBaseline`) | SceneAuditTests (windows, keys, compare), SceneCanariesTests (ids, the entry's baseline) |
| d | `conversation-walk.ps1` recorded "shown in the world" from the begin line, before the presence rules at the opening ran (`procer_illusive_intro_d`: the 3D screen 0.35 s later) | the run's final mode: `walk.txt` keeps the `conversation N: ...: on the 3D screen` line, `tools/scene-reach.py mode` reads it, `reach.json` gets `mode`, `world` and `modeAtBegin`; `scene-reach.py modes --game <g> [--write] [--sessions <stretch>]` judges old runs again from their stretch's log; `tally` counts first person apart. Judged again: ME2's `procer_illusive_intro_d` (REACH1's run and RUNS1's three), ME3's `citprs_samara_d` and `citprs_batmil_sadbat_d` (REACH1's) were on the 3D screen: research/99 sections 4, 5, 8 corrected (ME2 6 of 7 started held first person, ME3 6 of 8) | SceneReachTests (8) |
| e | the scene ledger's log plays included the canary runs | the broken runs' windows: the entries file's `canary` rows, every `%LOCALAPPDATA%\MEVR\canaries\*.jsonl` line (now with `until`; before, until the next line's `since`, at most 5 min), and ME1's canary games (`conversation-audit.ps1 -Canaries` writes its window too); `scene-ledger.py run`/`inventory` leave the records and log plays inside them out (`--keep-canaries` keeps them), the baselines never take a broken run's scene | ScenePredictTests (`test_canary_windows`) |

Also new: `python -I tools/scene-ledger.py plays --game <g> --since <t> [--until <t>]`, this section's tables from the records (per kind
the plays and the share with a finding no baseline excuses, by A / fallback / set from the reach results and the entry windows; per
rule the per-scene frequency; a line per play with its run).

### 12.2 ME3's canaries (stretch `...-LE3-runs2-le3`, 11:10-14:15, `-RendererPreview`, restored with 0 differences)

| Canary | Rule | First gate (11:16-11:33) | After the fix | Plays caught |
|---|---|---|---|---|
| walk-across-trigger (Sommers) | walk-across-trigger | QUIET: the stick held all scene (0.00 m walked: still out through the opening's cut) | `during`: walk to (-9350, 17800) once the scene is under way | **3 of 3** (BioTriggerVolume_11 at 9.0-9.1 s, 1 of 11-12 stretches) |
| body-left-behind (Avina) | eyes-off-body, hands-off-controllers | QUIET twice more with the pin held alone (the follower drew the body under the eyes, gap 0.1 m) | `bodyaway off` added | **3 of 3** (eyes-off-body 11 records, at most 1.80/1.81/1.84 m; hands-off-controllers 1.31-1.32 m) |
| walk-off-the-platform (Avina) | walk-off-ledge | fired | | 1 of 1 |
| body-vanished (Avina) | body-not-drawn | fired | | 1 of 1 |

**The gate passed**: every ME3 rule with a canary fired (5 of 21 now: hands-off-controllers added, from `none`). `person-not-drawn` stays
blind on ME3 (section 10.3). Results: `%LOCALAPPDATA%\MEVR\canaries\LE3-20261129-11*.jsonl`, `-12*.jsonl`. ME2's body-left-behind
(Samara's starter) is in the table but **not played** (12.6).

### 12.3 ME3: what was played (PARTIAL: stopped at 14:12 for the owner's beta test)

- **Scene-reach**, research/99's eight started scenes: `citprs_samara_d` and `citprs_batmil_sadbat_d` once each (both **on the 3D
  screen** after their begin lines, as 12.1 d found: no first-person play), the other six 3 runs each (18 runs, every one started and
  held first person). All started by a fallback (the level's script: the event's first action or the start); **A started none** (the
  straight walk where the Citadel has no navigation leaves the player short, research/99 section 8).
- **The regression set**: one pass begun (Sommers played and judged; Oraka's play abandoned at the stop); the other passes, the
  refugee leader, the drink, the prologue and the docking call not played.

### 12.4 ME3: observed rates per kind (`scene-ledger.py plays --game LE3 --since 2026-11-29T11:15`; canary windows left out)

| Kind | Scenes | Plays | Plays with an un-excused finding | By A / fallback / set |
|---|---|---|---|---|
| framed | 4 (Avina, Oraka, kidnapped, wounded batarian) | 12 | **7 (58%)** | 0 / 12 (7) / 0 |
| stage | 2 (Sommers, Aria's seat) | 7 | **3 (43%)** | 0 / 6 (3) / 1 (0) |
| **all** | **6** | **19** | **10 (53%)** | A 0, fallback 18 (10), set 1 (0) |

Per rule, the per-scene frequency (un-excused plays of the scene's plays):

| Rule (severity) | Scenes and frequency | Excused by a baseline |
|---|---|---|
| too-close (2) | `citwrd_aria2_oraka_d` 3 of 3 | |
| speaker-behind (2) | `citwrd_aria2_oraka_d` 3 of 3 | `cithub_avina_camps_d` 1 of 3 |
| in-a-line (2) | `citprs_wounded_batarian_d` 3 of 3; `citwrd_rp1_aria_d` 3 of 3 | |
| face-off-you (2) | `citprs_wounded_batarian_d` 3 of 3; `citwrd_aria2_oraka_d` 1 of 3 | `citdoc_vengeance_sommers_d` 1 of 4; Avina 1 of 3 |
| look-at-body (3) | `cithub_avina_camps_d` 1 of 3 | |
| every other rule, the three walk rules included | none in 19 plays | |

Clean in every play: `citdoc_vengeance_sommers_d` 4 of 4 (one excused face-off-you), `citprs_kidnapped_d` 3 of 3 (black, seated,
the scene's walk). **Repeatable, not flaky:** 5 of the 7 open (scene, rule) pairs showed in every play.

### 12.5 The recalibration (ME3; `scene-ledger.py run --game LE3`, records and logs, 69 broken runs' windows left out)

| Rule | ME3 before (11.4: 11 scenes, 38 plays) | **ME3 now (13 scenes, 104 plays, 57 by records)** |
|---|---|---|
| Shepard's mark (place) | 17: median 0.00, 76% within 1.5 m | 36: median 1.00 m, **64%** |
| people at the opening | 34: 97% | 50: median 0.18 m, **98%** |
| where the player engages | 17: 6% | 36: median 16.7 m, **3%** |
| too-close (TP/FP/FN/TN) | 0/0/1/10 | 0/0/3/8: hit 0% |
| speaker-hidden | 0/0/3/8 | 0/0/3/8 |
| in-a-line | 0/0/4/7 | 0/0/5/6: hit 0% |
| unreachable | 1/0/6/0 | 1/0/6/0 |
| walk-out | 1/1/3/2 | 1/1/3/2 |
| cut | 0/0/6/1 | 0/0/6/1 |

Read: on ME3 the predictor finds **none** of the composition faults the game shows (too-close, in-a-line: 0 hits in 13 scenes; it
predicts them for no ME3 scene at all, 0% in every kind), so its ME3 rates say nothing about them; the people's places stay
trustworthy (98%), Shepard's mark less so than RUNS1 read (64%), the engage place not at all (fired starts teleport). Observed only:
face-off-you 6 scenes, 33% of their plays; eyes-off-body 6 scenes, 36% (older plays, the logs' live audit: none in this stretch's
records outside the canaries); speaker-behind 2, 50%; person-not-drawn 2, 29%; hands-off-controllers 1; look-at-body 1, 7%.

### 12.6 Ranked findings (frequency, then severity; nothing fixed in the mod), and what was not reached

Run IDs are `conversation-walk-reach-HHMMSS` in the ME3 stretch's folder.

| # | Scene | Rule (sev) | Plays | Runs |
|---|---|---|---|---|
| 1 | `citwrd_aria2_oraka_d` | too-close (2) | 3 of 3 | reach-123544, reach-130813, reach-134045 |
| 2 | `citwrd_aria2_oraka_d` | speaker-behind (2) | 3 of 3 | the same |
| 3 | `citprs_wounded_batarian_d` | in-a-line (2) | 3 of 3 | reach-125722, reach-132952, reach-140228 |
| 4 | `citprs_wounded_batarian_d` | face-off-you (2) | 3 of 3 | the same |
| 5 | `citwrd_rp1_aria_d` | in-a-line (2) | 3 of 3 | reach-124636, reach-131905, reach-135139 |
| 6 | `cithub_avina_camps_d` | look-at-body (3) | 1 of 3 | reach-130247 |
| 7 | `citwrd_aria2_oraka_d` | face-off-you (2) | 1 of 3 | reach-134045 |

**Not reached** (the stop for the owner's beta test): ME3's set passes 2-3 and its refugee leader, drink, prologue and docking call;
**ME2's set rerun with fix (c)** (so ME2's honest result, `#reintroduction` against no baseline, is still unplayed: RUNS1's records
predict speaker-hidden, face-off-you and in-a-line there, 3 of 3) and ME2's body-left-behind canary; A-started ME3 plays (none).

**Per-play time** (the owner's question): a reach run took 5.3 min on ME3. Measured on Oraka's 13:05 run: the save's load to the
docking officer's ride wheel 3.0 min (`load.ps1`'s engine load and its identity checks, then `game-watch -UntilWorld`), the ride 0.3
min (its own load), the approach and the starts 1.1 min (the straight 6 m walk, A, 10 s per start tried), the scene 0.9 min (45 s,
the lines at full length: the runner never skips a line, it answers each wheel with its first reply), the judging after. Several
scenes could share a load (the arrivals group them: ride 0 Oraka and Sommers, ride 1 Avina, the wounded batarian and batmil, ride 2
Samara and the kidnapping, ride 3 Aria's seat: 8 scenes on 4 arrivals) at the cost of each scene's independence (an earlier scene's
plot and level state carries into the next); a repeat of one scene needs the load again. Not built here.

Game time: ME3 3 h 05 min (prep and launch 6 min, the canaries 19 + 27 + 13 min, the reach runs 1 h 48 min, the set 7 min, the
restore); ME2 none.

## Log

- 2026-11-29 (lane RUNS2, section 12): the five tool fixes and their tests; the walkpin and bodyaway test switches; ME3's canaries
  3 of 3; ME3's partial runs (19 plays of 6 scenes, 2 more on the 3D screen); stopped at 14:12 for the owner's beta test, restored
  with 0 differences; ME2's set rerun not played.
- 2026-11-29 (lane RUNS1, section 11): the canaries on both sequels (ME3: two quiet, diagnosed); ME2's set 3 passes and 29 reach
  runs; the recalibration from canary-free records; the canary report's `--only`; the ME3 platform canary's trigger guard off.
- 2026-11-28 (lane SCN1): the scanner's `pawn` records and stage nodes; `mevr-scene-predict`; `tools/scene-ledger.py`; the
  sequels' live audit and summary; `conversation-session.py --game`; the first rates and calibration (sections 4-5).
- 2026-11-28/29 (lane RULES1, section 10): the walk's own audit and its three rules; the canary table, checker and command; ME2's
  stretch `20261129-004252-318-LE2-rules1` (the walk canaries, three tries to aim them; the other canaries; the set), ME3's
  `...-LE3-rules1-le3` (its canaries, the sampled set); both restored with 0 differences.

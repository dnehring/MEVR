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

## Log

- 2026-11-28 (lane SCN1): the scanner's `pawn` records and stage nodes; `mevr-scene-predict`; `tools/scene-ledger.py`; the
  sequels' live audit and summary; `conversation-session.py --game`; the first rates and calibration (sections 4-5).

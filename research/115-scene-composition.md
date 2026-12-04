<!-- SPDX-License-Identifier: MIT -->
# Where each scene ends up: the composition timeline of every first-person scene (2026-12-03)

**Why.** The owner, 2026-12-03, on first-person scenes: the goal is to get the people into the scene's ideal composition, the one
the scene was authored around; "it's really where the scene ends up being placed", and a mid-scene change of behaviour (because
of the environment, or of something said in the scene) doesn't help. Step 1 (this note) measures offline, for every first-person
scene of ME1, ME2 and ME3, where the game's own data puts each person line by line, which arrangement the scene spends most of its
time in (the **dominant composition**), how each change happens, and how far the mod's staging is from that composition (the
**composition distance**). Step 2 (section 7, proposed, not built) aims the people at the dominant composition from the start.
Identifiers, counts and metres only: no game text. Everything the commands write is game data (`scratch\`).

**Read first:** research/98 (the scene ledger: its scene input and predictor), research/103 (the pose census: the lines' facing
keys and gestures), research/69 section 4 (how a stage places people: `ABioStage::PlaceActors`, `SetPositionRotator`), the skill
`game-data-census`.

## 0. What exists now

| What | Where | What it answers |
|---|---|---|
| The composition timeline | `tools/scene-composition.py` `run` (every scene of a game), `scene <key>` (one, printed) | each scene's compositions, dominant, opening, final, changes and causes, anchoring, distance |
| The ledger's columns | `tools/scene-ledger.py run ... --pose-census <it> --composition` | the same as columns of `ledger.csv` / `ledger.jsonl` and a section of `report.txt`; `compositions.jsonl` |
| ME3's stage nodes | `tools/conversation-scan` (Scan.cs `StageNodes`: the stage's own `m_pMeshComp` skeletal mesh when the stage has no type) | ME3's `Node1` (Shepard's mark) and the speakers' nodes, which the facing keys name |
| Tests | `tests/SceneCompositionTests.py` (ctest `mevr-scene-composition`) | a synthetic scene: a re-stage, a walk, a scene change, a matinee move in three frames, a join, the opening's own keys, the anchors, the distance with and without the turn, the squad rule, the ledger's columns |

## 1. The commands

Every output is game data: write it under `scratch\`, never commit it. Paths below are the ones this note's numbers came from.

```powershell
# 1. The scanner, privately (skill game-data-census), and the plain scan of each game: base and every DLC, one file each.
#    ME3 must be scanned with a scanner from this note or later (its stage nodes); ME1 and ME2 scans from research/98 still do.
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o <private-build> -p:LexDir=<lex> -p:BaseIntermediateOutputPath=<private-obj>\
<private-build>\conversation-scan.exe "<ME3>\BioGame\CookedPCConsole" scratch\composition115\scan\le3\base.jsonl --game LE3 --threads 6
<private-build>\conversation-scan.exe "<ME3>\BioGame\DLC\<DLC>\CookedPCConsole" scratch\composition115\scan\le3\dlc-<DLC>.jsonl --game LE3 --threads 6
#    (ME2 the same with --game LE2; ME1 without --game; a DLC with no conversations writes 0 records: not a failure)
# 2. The pose census and the rig census (research/103), the doors (research/98)
<private-build>\conversation-scan.exe "<ME3>\BioGame" scratch\census2\le3-pose.jsonl --pose-census --game LE3 --threads 6
<private-build>\conversation-scan.exe "<ME3>\BioGame" scratch\census2\le3-rigs.jsonl --rig-census --game LE3 --threads 6
<private-build>\conversation-scan.exe "<ME3>\BioGame\CookedPCConsole" scratch\scn1\le3-doors.txt --game LE3 --class-dump SFXDoor
# 3. The ledger with the compositions (about 4 minutes a sequel; the predictor from build-mono, build-trilogy or build)
python -I tools/scene-ledger.py run --game LE3 --scans scratch\composition115\scan\le3 --doors scratch\scn1\le3-doors.txt `
    --pose-census scratch\census2\le3-pose.jsonl --rigs scratch\census2\le3-rigs.jsonl --composition --out scratch\composition115\ledger-le3
# 4. The compositions alone over a ledger folder (about a minute a game: no predictor run), e.g. after a change to the tool
python -I tools/scene-composition.py run --game LE3 --census scratch\census2\le3-pose.jsonl --scans scratch\composition115\scan\le3 `
    --doors scratch\scn1\le3-doors.txt --ledger scratch\composition115\ledger-le3 --out scratch\composition115\comp-le3 [--top 15]
# 5. One scene's timeline, its changes and causes, its anchoring and distance, printed
python -I tools/scene-composition.py scene profre_tali_intro_d --game LE2 --census scratch\census2\le2-pose.jsonl `
    --scans scratch\composition115\scan\le2 --doors scratch\scn1\le2-doors.txt --ledger scratch\composition115\ledger-le2
```

ME1's pose census is `scratch\pose-census\le1.jsonl` (research/103). `run` prints the report and writes `compositions.jsonl` (one
row per scene: every field below) and `composition.txt`. The ledger's `--composition` writes the same into the ledger folder,
adds the columns `compositions`, `dominantShare`, `openingIsDominant`, `finalIsDominant`, `compChanges`, `shepardMoves`,
`anchor`, `compDistM`, `compDistMedianM`, `compBearingDeg`, `compClass`, `compPlayerM`, `compWorldM` to `ledger.csv` and
`ledger.jsonl`, and appends the report to `report.txt`.

## 2. The model, step by step (and where each step is in the tool)

1. **Who is who** (`Cast`, `party_tags`). A line's track actors and matinee groups become person keys: `player` (Shepard),
   `owner`, a speaker's tag, `squad:<tag>`. The squadmates are found by rule: a `hench_` tag that speaks or has a track in
   `PARTY_MAPS` = 15 maps or more (every game's squadmates are in 19 or more; every other `hench_` tag in 12 or fewer: ME1's
   pilot 12, ME2's Joker 9, EDI 8, Wilson 1, ME3's Aria 6), and the slot tags `hench1`, `hench_2`, `henchman` and the like.
2. **The stage** (`load_stages`, `stage_for`). A conversation with several starts has several stages; the one nearest the
   ledger's mark (else its owner) is the scene's. Its `stageNodes` are the places the facing keys name.
3. **The opening** (`opening_state`). The ledger's scene input (research/98 section 3): Shepard on his mark (Node1), the owner
   and the speakers where the ledger stands them, with their node's heading. A start line's own keys at its first 0.1 s
   (`START_S`) are the opening too: they place people silently (no change, no join), so a wrong guess in the ledger's input is
   corrected by the data before any time is counted.
4. **Each line, in time** (`line_events`, `run_line`). Two sources move a person:
   - a `BioEvtSysTrackSetFacing` key that names a stage node puts its person on that node (`SetPositionRotator`; with
     `bApplyOrientation` turned to the node's heading plus `fOrientation`). A key naming a node the stage lacks, or none, is
     **unresolved** (counted once per node, never a change);
   - a matinee move track on the person's group (the plain scan's `moves`, sequels only) puts them where it ends: the world
     frame as is, the relative frame from where they stood; the anchor-object frame is unresolved, as is a world-frame move of a
     multi-stage conversation 10 m or more from every node of the chosen stage (it belongs to another start).
   Events within `TOGETHER_S` = 0.15 s are one change. A person's first place is a **join**, not a change; a turn on the spot is
   no change; a move under `KEEP_M` = 0.5 m is no change (the re-stage's keep, tools/stage-once-plan.py).
5. **Compositions** (`Registry`). The places of everyone placed but Shepard. Two arrangements are one composition when every
   person in both stands within `KEEP_M`. Line time is split at each change; a composition is registered only when it holds
   time (a change at or past a line's end holds none there). Shepard is the reference: the game's moves of him (keys and
   matinee) are counted as **Shepard's moves**, his place in a composition is where he stands at the ends of its lines.
6. **Dominant, opening, final.** The dominant composition holds the most line time over every line of the scene, each line
   once (all branches). The opening and final are the first and last composition on the **main path**: `tools/scene-flow.py`'s
   cover run from the first start (`main_path`), which also counts the changes a straight play-through sees.
7. **Each change's cause** (`change_cause`), the first that applies:
   `scene`: someone moves `SCENE_M` = 10 m or more (the pose census's "elsewhere"), or two or more movers near a cut shift
   together (mean shift `SHIFT_M` = 2 m or more, each within `SHIFT_SPREAD_M` = 1 m of it: the same group taken somewhere else);
   `walk`: a mover's gesture walks its root `WALK_M` = 1 m or more in this line or the one before (`body_walk`: the gesture
   root's travel in the drawn pose, sampled every `BODY_TICK_S`; in, out, or there and back);
   `restage`: a facing key onto another node; `moved`: a matinee move; else `unexplained`.
   A body that starts a line 1 m or more from where it left the last one with no walk in either is a **body jump** (the
   continuity layer's case, research/103), counted apart.
8. **Anchored or free** (`anchoring`, the dominant composition only): `seat` (a pose whose name is a seat: the scanner's
   `IsSeatPose`), `low pose` (a human pose whose pelvis stands under `SEATED_PELVIS_CM` = 70 cm: sitting, kneeling, lying;
   Veetor at his desk is 59 cm, a standing pelvis about 95), `world interaction` (a `WI_` set: a desk, a railing, a console),
   `door` (within `DOOR_ANCHOR_M` = 1 m of a placed door, same floor), `formation` (`authored_formation`: a port of
   `cw::AuthoredFormation` with the mod's numbers, over the composition's people and the level's other pawns within 12 m of the
   owner, at most 24, as `JudgeSequelAuthored` does). The squad never anchors.
9. **The composition distance** (`distance`, `fit`). The ledger's predicted spots (`predictions.jsonl`: the owner id 0, the
   speakers id i+1, the squad ids 900+, matched one-to-one to the composition's squadmates at the least total distance) against
   the dominant composition. Both are taken about the player: the predicted spots about the predicted player place, the
   composition about Shepard's place in it. A free composition may turn about him (the 2D Procrustes rotation: the angle of
   the summed cross over the summed dot products, `compTurnDeg`); an anchored one may not. Per person the metres off and the
   bearing off; per scene the worst (`compDistM`), the median, the worst bearing. Classes: **near** at most `DIST_NEAR_M` = 1 m
   (a step: the keep and the walk-in's arrival tolerance are both under it), **far** past `DIST_FAR_M` = 2 m (the circle's
   radius is 1.5-2 m: another side of it), else **off**; a bearing past `BEARING_OFF_DEG` = 30 degrees (a third of the headset's
   ~100 degree view) puts a person in another part of the view. Two more numbers separate "the player elsewhere" from "the people
   elsewhere": `compPlayerM` (the predicted player place from Shepard's place in the composition) and `compWorldM` (the
   people's predicted places from their authored ones in the world, no fit). Far with `compWorldM` under 1 m is "far by the
   player alone".

## 3. Numbers per game

Scenes shown in the world (the ledger's verdict), each scene once (DLC copies of a key are one scene). Run 2026-12-03 over
the 2.0.0.48602 games; ME1 by its census `scratch\pose-census\le1.jsonl`, the sequels by `scratch\census2`.

**The timeline.**

| | ME1 | ME2 | ME3 |
|---|---|---|---|
| scenes with places / shown in the world | 230 / 219 | 406 / 309 | 579 / 439 |
| hold one composition | 219 (100%: by construction, section 6 item 7) | 164 (53%) | 233 (53%) |
| opening is the dominant / final is the dominant | 100% / 100% | 72% / 80% | 76% / 73% |
| the dominant's share where there are several (quartiles) | none | 0.55 / 0.72 / 0.87 | 0.51 / 0.67 / 0.84 |
| changes a straight play-through sees per scene: 0 / 1 / 2-3 / 4+ | 219 / 0 / 0 / 0 | 204 / 30 / 41 / 34 | 276 / 62 / 48 / 53 |
| scenes where the game moves Shepard (keys or matinee) | 0 | 136 (44%) | 273 (62%) |
| joins (a person's first place given mid-scene) | 0 | 490 | 1,573 |
| unresolved (scenes) | 5 (4) | 110 (24) | 243 (47) |
| body jumps (scenes) | 22 (5) | 38 (28) | 160 (46) |
| gesture walks of 1 m or more seen | 221 | 1,339 | 1,296 |

By kind (one composition / opening is dominant / final is dominant / with changes): **ME2** framed (168) 39% / 60% / 71% /
61%, stage (116) 72% / 90% / 91% / 25%, walks (21) 52% / 67% / 86% / 52%, free (4) all one; **ME3** framed (364) 48% / 74% /
70% / 49%, stage (60) 80% / 91% / 96% / 22%, walks (10) 40% / 38% / 50% / 50%, free (2) and remote (3) all one.

**Changes by cause** (every line once; on the main path in brackets):

| | scene | walk | restage | moved | unexplained |
|---|---|---|---|---|---|
| ME1 | 0 | 0 | 0 | 0 | 0 |
| ME2 | 98 (31) | 307 (129) | 286 (140) | 26 (17) | 0 |
| ME3 | 159 (92) | 207 (117) | 210 (92) | 553 (244) | 0 |

Who moves (person-moves by cause): **ME2** the owner restage 174, walk 170, scene 27, moved 15; other speakers walk 177, scene
101, restage 76, moved 2; the squad walk 60, restage 59, scene 11, moved 11. **ME3** the squad moved 643, scene 137, walk 115,
restage 41; the owner walk 136, restage 119, moved 109, scene 59; other speakers restage 63, scene 20, walk 20. `unexplained`
is 0 by construction (every change of a place has its source in the data); what the data can't say is counted apart: the
**unresolved** (keys onto a node the chosen stage lacks: ME2 85 `nodeN` and 4 `pupN_N` keys, ME3 78 and 3; matinee moves in an
anchor's frame or of another start's stage, ME3's mostly Shepard's and `Hench_2`'s) and the **body jumps**.

**Anchored or free** (the dominant composition; a scene can have several reasons):

| | anchored | seat | low pose | world interaction | door | formation | free |
|---|---|---|---|---|---|---|---|
| ME1 | 87 (40%) | 9 | 29 | 17 | 3 | 38 | 132 |
| ME2 | 169 (55%) | 40 | 47 | 69 | 1 | 27 | 140 |
| ME3 | 156 (36%) | 41 | 26 | 67 | 0 | 34 | 283 |

Per kind anchored: ME2 framed 58%, stage 52%, walks 52%; ME3 framed 34%, stage 45%, walks 60%; ME1 stage 43%, walks 63%,
free 8%, remote 20%.

**The composition distance** (measured scenes: a prediction and at least one person both predicted and placed):

| | kind | measured | worst (median) | near | off | far | bearing off | player off | far by the player alone |
|---|---|---|---|---|---|---|---|---|---|
| ME1 | all | 219 | 0.00 m | 92% | 2% | 6% | 4% | 0% | 0% |
| ME1 | stage | 153 | 0.00 m | 90% | 2% | 8% | 4% | 0% | 0% |
| ME2 | all | 249 | 0.61 m | 57% | 13% | 30% | 30% | 14% | 2% |
| ME2 | framed | 139 | 1.17 m | 47% | 13% | 40% | 37% | 21% | 2% |
| ME2 | stage | 92 | 0.00 m | 70% | 14% | 16% | 20% | 4% | 2% |
| ME2 | walks | 14 | 0.82 m | 64% | 14% | 21% | 29% | 7% | 0% |
| ME3 | all | 260 | 0.00 m | 83% | 10% | 7% | 8% | 15% | 4% |
| ME3 | framed | 209 | 0.00 m | 84% | 7% | 9% | 8% | 16% | 5% |
| ME3 | stage | 43 | 0.00 m | 81% | 19% | 0% | 9% | 14% | 0% |

**Who the distance measures** (this decides how to read the table): **ME2** 249 scenes, the owner alone in 136, with the
squad in 68, with other speakers in 58; the owner is where the scene has them (median 0.00 m, 9% far), **the others are not:
173 people, median 1.85 m off, 29% near, 47% far**. **ME3** measures the owner alone in all 260: the ledger predicts no squad
for ME3 (its speaker lists hold no squadmate, research/98's input takes the squad from them) and its other speakers have no
placed pawn, so ME3's 83% near is the owner's, and the squad, who move most (643 matinee person-moves), is not measured yet.
**Measured since 2026-12-03 (finding 6's tracks):** with the squad taken from the lines' tracks too, ME3 measures 303 scenes
(260 before): near 63% (84%), off 14%, **far 23% (7%)**, bearing off 26%; framed 250 scenes, near 60%, far 27%. The squad is most
of the far: 11 of the top 15 farthest are a squadmate. Two are off by a kilometre (`gth002_turret_thrown_m` 1,435 m,
`cit003_end_rescued_c` 1,010 m): the matinee parks the squadmate off the stage, which the circle would not follow (a person
parked out of the scene is a case for the composition to leave out, not for the staging). ME2 with the same rule: 264 measured
(252), near 51% (54%), far 34% (33%).
**ME1** 219 scenes, the owner alone in 168, other speakers in 51: 84 people, median 0.00 m, 75% near, 20% far.

**The farthest scenes** (worst person, metres; the five per sequel; `composition.txt` lists 15):

| Game | Scene | Kind, anchor | Worst | What differs |
|---|---|---|---|---|
| ME2 | `zyavtl_vido_escapes_d` | framed, seat | 57.44 m (`zyavtl_vido`) | the scene keeps him 57 m away; the circle brings him in |
| ME2 | `twrli1_liara_endmission_d` | framed, low pose | 43.43 m (owner) | the player: Shepard's place in the dominant composition is 45.9 m from the mark |
| ME2 | `zyavtl_vido_revenge_d` | framed, seat | 28.29 m (`zyavtl_vido`) | the people: 28.3 m in the world; 9 compositions, dominant 44% |
| ME2 | `twrmwa_grounded_c` | framed, formation | 26.67 m (`twrmwa_merchant`) | the player: 26.3 m |
| ME2 | `omggra_attack_c` | walks, free | 18.84 m (`squad:hench1`) | the squad: authored 18-25 m away, the formation beside the player |
| ME3 | `kron7b_turianmeetup_m` | framed, world interaction | 53.12 m (owner) | the player alone (53.1 m; the people 0 m) |
| ME3 | `gthleg_admiral_update_v` | framed, world interaction | 15.75 m (owner) | the player alone (15.8 m) |
| ME3 | `norkro_post_mission2_m` | framed, free | 10.39 m (owner) | the owner: 10.7 m in the world; 6 compositions, dominant 32% |
| ME3 | `cat002_confrontation_m` | framed, formation | 7.85 m (owner) | the player alone (7.9 m) |
| ME3 | `norpro_tour_m` | framed, world interaction | 6.58 m (owner) | the player (6.7 m) |

ME1's farthest are its speakers in stage scenes the circle draws in (`sta60_garrus_doctor` 7.42 m, `ice20_trig08_maeko_dbl_homocide`
5.28 m, `pro20_cole` 4.68 m, `ice60_trig12_olar_execution` 4.46 m, `sta20_xeltan` 4.42 m: the level's places, no keys).

## 4. Worked examples

**`profre_tali_intro_d` (ME2, stage; 67 lines, 317.65 s; main path 29 lines).** One composition, 100% of the line time, no
change on any line: the scene's place is where it starts. The owner (`hench_tali`, not yet a squadmate here) on Node2, 1.77 m
from Shepard's mark at -2 degrees; `profre_quar_leader` 3.24 m at 9 degrees, behind her. Six gesture walks of 1.3-2.5 m (lines
E43, E46, E47: steps out and back, no place change). Anchored: **formation**, a rank of the leader and two of the level's
quarian pawns (`BioPawn_2`, `BioPawn_3`) within 12 m. The distance: worst 1.87 m (the leader, bearing 32 degrees off), median
0.94 m, **off**; no turn (anchored). The predictor's circle takes the leader out of the rank to stand beside the owner; the
scene wants him in the rank behind her. Step 2's rule: a formation member keeps the formation's place.

**`procer_vixen_intro_d` (ME2, stage; 50 lines, 228.78 s; starts E0, E4, E36, E37; main path 42 lines).** Five compositions;
the dominant **C4 holds 61%** of the line time (42 lines: the wheel loop), the opening is C0, the final C4. What the timeline
reads, by line (the cause in brackets):
1. E0 opens with Shepard keyed onto Node2 and back to his mark at 1.51 s (a Shepard move, 1.94 m), `hench_wilson` on Node3 at
   2.4 m to his right; at 1.51 s Wilson walks 1.27 m onto node6 (**walk**: an `FC_UrgentEnter` gesture), at 4.04 s node5 (the
   same place within 0.5 m).
2. E1 and E2 (2.9 s, 4.5 s): the owner re-staged onto Node4 (**restage**, 1.19 m); Wilson's gestures are death poses at
   node5/6. This is the mid-scene change the owner named: the shot is in the data as a pose on a node he already walked to, not
   as a move.
3. E5 (the other branch, 23 s): the owner walks out and back through `Pup1_2` (**walk**, 3.16 m, then 4.35 m back to Node4).
4. E7: the squad's leader (`hench_leading`) steps onto Node3, Wilson's opening place (**walk**, 1.49 m). E8 puts the owner back
   on Node2. From here the wheel loop: **C4**, the owner on Node2 (1.94 m, -10 degrees), Wilson dead on node5/6 (2.84 m, 6
   degrees, `DeadPose01`, pelvis 10 cm), the leader on Node3 (2.4 m, 35 degrees).
5. E4 and E37 (the other starts) repeat Wilson's move onto node5 at 9.66 s (**restage**, 1.39 m from Node3).
Changes over every line: walk 4, restage 3; on the main path walk 2, restage 2; no scene change. Anchored: **low pose** (dead
Wilson). The distance: worst 0.74 m (the leader, 12 degrees), the owner 0.00 m: **near**. Wilson is not measured: the ledger's
input counts every `hench_` tag as a squadmate (`hench_wilson` is in 1 map: by this note's rule he is not one), so the predictor
stands him in the squad's formation beside the player while the scene has him walk 1.3 m and die on node5. For step 2: the
dominant composition already holds the scene's result (Wilson dead where he fell, the leader on Node3), so aiming at C4 from the
start would put the leader on Node3 before Wilson has left it; the changes before C4 are the game's (a death) and stay planned
walks in their order, not a jump to the end.

## 5. Findings and surprises

1. **Half the sequels' scenes hold one composition; where they don't, the opening is often not where the scene ends up.** 53%
   on ME2 and ME3 never change. The opening is the dominant composition in 72% (ME2) and 76% (ME3) of scenes: in a quarter of
   them, staging the opening (what the circle does) stages the wrong composition for most of the scene. Where a scene has
   several, the dominant holds a median 72% (ME2) and 67% (ME3) of the line time: there is a clear "where it ends up".
2. **The distance on ME2 is the non-owner people's.** The owner stands where the scene has them (median 0 m); the other people
   measured stand a median 1.85 m from their place in the dominant composition, 47% of them more than 2 m. ME2's framed scenes
   are the worst kind (40% far, 37% with someone in another part of the view); its stage scenes are much closer (70% near).
3. **ME2 re-stages and walks; ME3 moves its squad by matinee.** ME2's 717 changes are walks (307) and re-stages (286) with a few
   scene changes (98); ME3's 1,129 are mostly matinee moves (553), and 643 of ME3's person-moves are the squad's. A straight
   play-through sees no change in two thirds of the scenes on both games (ME2 204 of 309, ME3 276 of 439).
4. **The game moves Shepard in 44% (ME2) and 62% (ME3) of scenes** (keys onto other nodes, matinee moves per shot). The player
   never follows them (the composition is taken about Shepard's place at the lines' ends), but they are why `compPlayerM`
   exists: in 14-15% of measured scenes the mod's place for the player is more than 1 m from Shepard's in the dominant
   composition, and the largest ME3 distances are the player's place alone.
5. **ME3's stages have nodes after all.** The stage's own mesh component carries the same skeleton the sequels' stage types
   do (918 of 918 staged starts read). A talk-to stage on its owner's place has its Node2 there and Node1 1 m before it (48 of
   49), which confirms research/98's "1 m before" mark rule by the data.
6. **The ledger's squad rule is too wide and too narrow.** Its input counts every `hench_` tag as a squadmate, so ME2's
   Wilson (`hench_wilson`, 1 map), Joker (9 maps) and EDI (8) are stood in the squad's formation; and it takes the squad from
   the speaker list, which on ME3 holds none, so ME3's predictions have no squad and ME3's distance measures the owner only.
   This note's rule (a `hench_` tag in 15 maps or more, or a slot tag) is the fix for the ledger's input (a follow-up: it
   changes the predictor's input, so its numbers move).
   **Done for the speakers (2026-12-03):** `scene-ledger.py party_from_speakers` and `scene_input(..., party, slots)`: a
   `hench_` speaker in `PARTY_MAPS` maps or more, or a slot tag, is the squad; any other is a person of the scene (ctest
   `mevr-scene-predict`'s Wilson case). ME2's ledger rerun: 7 scenes' predictions changed (`norcvc_conflict_h` gains
   `speaker-hidden`, `norpra_debrief_d` and `procer_techpwrs_tutor_a` lose `in-a-line`, `norgt_starter_h` gains `too-close`), the
   composition distance moved in 20, far 74 -> 83 scenes, the median 0.61 -> 0.74 m (Joker and EDI measured as people). ME3's
   squad is still missing: it speaks through tracks, which the predictor's input doesn't read yet (the pose census's lines would
   give it, as `party_tags` does).
   **Done for the tracks (2026-12-03, late):** with `--pose-census` the ledger takes the composition's own party
   (`scene-composition.py party_tags`: speakers and tracks) and each scene's squad from its lines' gestures and facings
   (`scene-ledger.py squad_from_tracks`, a tag counted once; ctest `mevr-scene-predict`'s track case), so the predictor stands
   the squad the composition measures. ME3: 303 scenes measured (260), near 63% (84%), far 23% (7%); ME2: 264 (252), near 51%
   (54%), far 34% (33%) (section 3, "Who the distance measures"; runs `scratch/composition115/ledger-le{2,3}-squadtracks`).
7. **Remote people inside framed scenes.** Some framed scenes keep a person far away (Vido 57 m and 28 m in `zyavtl_vido_*`,
   the Illusive Man's room 237 m from Shepard's mark in `norcr1_begin_d`): the circle draws them in. They are remote by their
   place, not by their kind.
8. **Anchors are common**: 55% of ME2's dominant compositions, 36% of ME3's, 40% of ME1's have someone seated, low, at a
   desk or console, at a door, or in an authored formation. ME2's low poses (47) include the dead and the kneeling, not only
   seats.
9. **ME1 is a floor, not a finding**: without node keys or move positions every ME1 scene holds one composition (its people
   where the level stands them); its body walks (221) are seen but change no place. ME1's own data (the level's move tracks)
   would need its own reader.

## 6. What can't be known offline

1. **The squad's run-time members and places.** The data names slots (`hench1`, `hench_leading`) or the squadmates the line
   was written for; who is in the party and where the game stands them at the start are the run time's. The squad's
   compositions are the authored keys and moves only.
2. **Which branch plays.** Conditions and plot checks pick the lines; the dominant composition counts every line once, the main
   path is one cover run. A scene whose branches stage differently (the composition a renegade interrupt leads to) has one
   dominant over all of them.
3. **Movers the conversation doesn't hold.** Kismet sequences, AI, scripted pawns, streaming levels and the scene's own
   `Interp` actions outside its lines move people the data here can't see (the composition reads only the lines' facing keys,
   their matinee groups' moves and the gestures' walks). Script-driven changes are the game's.
4. **Run-time starts.** A conversation started from script with an owner the level doesn't say (no start record, or several
   stages) gets the nearest stage to the ledger's mark: a guess (the `_several` guard turns other starts' moves unresolved).
5. **Facing at run time** (where a person looks while on a node) and the gestures' direction in the world: the walks are
   measured as root travel in the pose (how far, in or out), not as a world path.
6. **Anchor-frame moves** (`IMF_AnchorObject`): their place depends on the anchor's run-time place; unresolved.
7. **ME1** has neither node keys onto stage nodes (its conversations use the level's own places) nor matinee move positions in
   the plain scan: its compositions come from the opening and the walks only, so most of its scenes hold one composition by
   construction. Its numbers are a floor.
8. **Seats by pose.** A seated pose is known by name or pelvis height; the chair itself (a static mesh) is not matched.

## 7. Step 2, proposed

The owner's yes comes first (a new player-facing default; first-person dialogue tuning is owned by the session "First person
dialogue fine-tuning" since 2026-12-01, so step 2 is routed there). Behind a setting, off until judged.

1. **A generated table, identifiers and numbers only** (like `ConversationPresence.inc`): `scene-composition.py table --write`
   writes `src/core/vr/SceneCompositionTable.inc`, one row per scene key: the dominant composition's people as stage node names
   where they stand on one (else the offset and bearing from Shepard's mark, in his facing's frame), anchored or free with the
   reason, and the main path's planned changes (line export id, person, from node, to node, cause). The run time reads the
   conversation's lines' facing keys only if the table proves too coarse (reflection work, research/34).
2. **Aim at the dominant composition from the start**, not at the opening's: the circle (`cw::MakeCircle` / `JoinCircle`) takes
   each tabled person's dominant place as their spot. Free compositions are turned about the player's place (as the metric's
   fit does: the player never moves to Shepard's mark); anchored ones keep their world places (seats, desks, a rank), and the
   player is the one invited toward Shepard's mark. A person who sits, kneels or lies in the dominant composition is never moved.
   A dominant place someone else still holds (Vixen's Node3: Wilson's until he walks off it) is taken only when it is free.
3. **Changes as planned walks.** A re-stage or walk toward the dominant composition on the main path starts early, as a walk
   (the owner's rule: start walking well before the line): extend `cw::UpcomingPeople` to `cw::UpcomingMoves(graph, entry,
   depth)` (who moves to which tabled place within N lines), fed from the table. An excursion away from the dominant that comes
   back and holds little time (a composition under about 10% of the line time, someone not acting on the move) is skipped: the
   person stays in the dominant composition.
4. **Scene changes stay the game's** (`scene`: 10 m or more, or the group taken elsewhere at a cut): the cut or dip, only when
   the composition is completely different (memory: no dip within one space). Script-driven moves (a death, an attack, Kismet)
   stay the game's: the composition already contains their authored result (Wilson on node5), so nobody is walked against them.
5. **Measure** with this note's metric before and after: `mevr-scene-predict` learns the table (the predictor is the mod's own
   code), the ledger runs with `--composition`, and the target is ME2's framed scenes near the dominant composition (47% near and
   40% far today) at least as often as its stage scenes (70% near). ME2 first (largest distance), ME3 second (mostly near, its
   changes are matinee moves of the squad), ME1 last (no keys: its compositions are the level's places, 92% near already).

## 8. Verification

- `python -I tests/SceneCompositionTests.py` (ctest `mevr-scene-composition`): the synthetic scene's four compositions, its
  three changes and causes, the dominant's share, opening and final, the join, the walk, the opening's own keys correcting a
  wrong opening guess, the matinee moves in the world, relative and anchor frames, every anchor kind and its refusals (nothing
  at 15 m, the squad never), the distance with the turn (0 m) and without (an anchored 90 degree case: 8.49 m, far), the
  player's own offset, the party rule, the ledger's columns and the report.
- `python -I tests/ScenePredictTests.py <mevr-scene-predict.exe>` (ctest `mevr-scene-predict`): the ledger still passes.
- The three ledgers ran end to end with `--composition` (exit 0) and `compositions.jsonl` was read back for this note's numbers.
- `procer_vixen_intro_d`'s timeline was checked line by line against its lines' lengths, facing keys and gestures in the pose
  census (section 4). Found that way and fixed before these numbers: a key naming no node (`None`) counted as unresolved, a
  change at a line's very end registering a composition with no time, and the main path's final composition missing from the
  list when only the main path reaches it.

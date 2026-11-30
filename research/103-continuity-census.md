<!-- SPDX-License-Identifier: MIT -->
# The continuity census: where first-person conversations' people jump, from the game files (lane CENSUS1, 2026-11-29)

**Why.** The owner asked for "the continuity census": predict, from the installed game files alone, where the people of the
first-person conversations jump (a line's start pose metres off the pawn, a facing set at once at a cut, a re-stage onto another
mark), for every scene of ME2 and ME3, calibrated against what lane POSE1 measured in the game, so any number of motion lanes can
tune and rank their work without holding the game (one run at a time is the shared bottleneck). Nothing here needed the game or
the headset. Identifiers, counts and sizes only: no game text. Everything the commands write is game data (`scratch\pose-census`).

**Read first:** research/le2-conversations-in-world.md section 21 (lane POSE1: the continuity layer, its measure `pose-jump`, the
numbers this note calibrates against), docs/systems/conversations-world.md "Continuity", research/98 (the scene ledger).

## 0. Running it

```powershell
# the scanner, built privately (skill game-data-census); a new output file each time
conversation-scan <ME2>\BioGame scratch\pose-census\le2.jsonl --game LE2 --pose-census --threads 6      # 6 s
conversation-scan <ME3>\BioGame scratch\pose-census\le3.jsonl --game LE3 --pose-census --threads 6      # 17 s
conversation-scan <ME1>\BioGame scratch\pose-census\le1.jsonl --game LE1 --pose-census --threads 6      # ME1 too (section 4.3)
# every scene: the distribution, the play-next list (with the plain scans, research/98 section 2: shown in the world or not, and
# the stage nodes' yaws since this lane; without them every scene counts and a re-stage onto another node has no turn)
python -I tools/pose-census.py run --game LE2 --census scratch\pose-census\le2.jsonl --scans <scan folder> --doors <doors dump> [--top 30] [--tick S]
# one scene, line by line
python -I tools/pose-census.py scene --census scratch\pose-census\le2.jsonl procer_vixen_intro_d [--scans <scan folder>]
# the calibration: the census over the lines each play showed against what it measured (logs with the layer off) or absorbed (the ring)
python -I tools/pose-census.py calibrate --census scratch\pose-census\le2.jsonl --logs <LE2MEVR.log ...> [--trails <ring folder>] [--scans ...]
# the ledger with the census's rule (section 7)
python -I tools/scene-ledger.py run --game LE2 --scans <scan folder> --doors <doors dump> --pose-census scratch\pose-census\le2.jsonl
```

`run` writes `census.jsonl` (a row per scene with its pops), `census.csv`, `pops.csv` (one row per pop) and `report.txt` into
`scratch\pose-census\<game>`. Tests: `tests/PoseCensusTests.py` (ctest `mevr-pose-census`), `tests/SceneTrailRingTests.cpp`.

## 1. What the data holds

All three games play a conversation's lines as matinees in its `Node_Data_Sequence` (ME2 and ME3: the conversation's
`MatineeSequence`; ME1: `m_pEvtSystemSeq`): a `BioSeqEvt_ConvNode` (`m_nNodeID` = an entry's or reply's `nExportID`) fires a
`SeqAct_Interp` whose `InterpData` holds the line's tracks. The ones that move people:

| Track | Fields (the census reads them all) | What it does |
|---|---|---|
| `BioEvtSysTrackGesture` | the track's `nmStartingPoseSet`, `nmStartingPoseAnim`, `m_fStartPoseOffset`; per key (`m_aTrackKeys[i].fTime`) `m_aGestures[i]`: `nmPoseSet`/`nmPoseAnim`, `nmGestureSet`/`nmGestureAnim`, `nmTransitionSet`/`nmTransitionAnim`, `fPlayRate`, `fStartOffset`, `fEndOffset`, `fStartBlendDuration`, `fEndBlendDuration`, `fWeight`, `fTransBlendTime`, `bOneShotAnim`, `bChainToPrevious`, `bPlayUntilNext`, `bSnapToPose` | the body: a pose layer (looping) and gestures over it |
| `BioEvtSysTrackSetFacing` | per key `m_aFacingKeys[i]`: `nmStageNode`, `fOrientation` (degrees), `bApplyOrientation` | puts the person on a stage node, facing the node's heading plus `fOrientation` (the facing at once POSE1 measured) |
| `BioEvtSysTrackSwitchCamera`, `InterpTrackDirector` | `m_aCameras[i].nmStageSpecificCam` with key times; `CutTrack[i].Time` | the cuts (the flat game hides each pop behind one; the player's place sees them all) |

Whom a track acts on: `m_nmFindActor` (the sequels: `Owner`, `Player`, a speaker's tag such as `hench_leading`, a stage node), ME1's
`sActorTag`. A line acting on "every squadmate" has one track per `hench_*`: the census counts their identical pops once.

**Where the animations are.** A gesture names its set and sequence (names, not objects). The game cooks a conversation's gestures
into the conversation's own `_LOC_INT` package as `BioDynamicAnimSet` objects (`KIS_DYN_<set>`, `m_nmOrigSetName`, `Sequences` named
`<owner>.<set>_<sequence>`); `GesturesConfig.pcc`'s `BioGestureRuntimeData` maps each set to its owner package (`BIOG_HMM_DL_A`
...), and no package carries these sets as plain `AnimSet`s. ME2's English package sometimes imports a sequence its other languages
export (`DL_Idle`): the census reads it from the first package that exports it. Coverage: ME2 1,401 animations named, every one
found; ME3 3,226, 8 not found; no set is rotation-only (`bAnimRotationOnly`).

**The pelvis.** engine/ScenePose and cw::JudgeMotion sample the pelvis in the body mesh's component space. The census composes
the animation's own `God` -> `Root` -> `Pelvis` tracks (the human rig: God at (0, 0, 88), Root under it, the Pelvis on the Root; the
offsets of a walk-in are in the Root's translation, God stays put). Every rig the census met carries those names: human male and
female (`HMM`, `HMF`: Jacob, Miranda, Wilson), krogan (`KRO`, `PTY`), turian, salarian, quarian, geth, yahg, the volus, elcor and
hanar (`NCA_*`), the mech (`LMCH`); robots and props have God -> Root or a root of their own (`RBT`, ME3's `World_Root`, a shuttle
door): 7 animations on ME2, 80 on ME3, their "pelvis" the root.

## 2. The model (tools/pose-census.py)

1. **A body** at a line's time t is its gesture track's pose layer (the starting pose from its offset, looping; a key's new pose
   after its transition animation, blended from the one before over max(`fStartBlendDuration`, `fTransBlendTime`), at once with
   `bSnapToPose`) with the latest gesture over it (from its start offset at its rate until its end offset, or until the next key with
   `bPlayUntilNext`; blended in and out; full body: Jacob's and Miranda's gesture keys moved their pelvis in the game).
2. **A gesture still playing when its line ends goes on** into the next line until it ends or the next line's first key (Jacob's
   7.8 s walk-in crossed a line with no key and no pop in the game; his cover twitch did not outlast the next line's pose change).
3. **A line's start pop**: the body at the new line's first tick (its animations one tick in) against the body at the end of the
   line before (the person's last line with a track on the way there). A line can follow several: the census keeps every way in (a
   fixpoint over the graph, the replies and the entries without a matinee passed through), a pop has a worst and a best way.
   `calibrate` follows the lines a play showed instead.
4. **Inside a line**: two ticks' bodies farther apart than the measure allows (cw::MotionLimits: max(8 cm, 3 m/s x the tick));
   consecutive such ticks are one event (an authored blend of 0.1 s across a gap is three ticks of one pop).
5. **A facing pop**: a `BioEvtSysTrackSetFacing` key that applies its orientation turns the person to the node's heading (the stage
   mesh's bone, now in the plain scan's `stageNodes[].yaw`) plus `fOrientation`; on the same node that is the change of
   `fOrientation`. A person's first key turns them by its `fOrientation` (the stage had put them on the node at its heading). A key
   without `bApplyOrientation` moves, never turns. A key onto another node is also a **re-stage** (the place POSE1 withholds; its
   distance from the stage's nodes).
6. **Mirrored gestures** [verify]: a gesture whose first frame is its pose's with the lateral axis flipped (a desk's `_B` idle and
   the set's own twitch, 1.6 m apart as they stand) is taken as played mirrored onto the pose (the flat game shows no 1.6 m flip).

Each pop is sorted by what POSE1's layer does with it at its defaults: under the measure (8 cm or 3 m/s) nothing; **blend** up to
30 cm (`worldPoseBlendS` 0.4 s, stretched to `worldPoseGlideMS` 2.5 m/s); **root lock** 0.3 to 3 m (`worldPoseRootLockM`: the
body held where it stood, a walk-in played in place); **as is** over 3 m (ik::inertial's `maxGapUnits`: drawn as the game draws
it, a visible teleport); a facing under `worldTurnKeepDeg` (10) **kept**, under the measure's 15 degrees **eased**, else **jump**
(eased at 60 deg/s or carried out of the player's sight).

## 3. Calibration against lane POSE1's measured scenes

`calibrate` over POSE1's four fake-headset sessions (2026-11-29, `...-pose1`, `-pose1b`, `-pose1c`, `-pose1d`: 11 plays, 4 with
the layer off), each play's lines in the order shown, the census at the runs' own tick (about 33 ms):

| Scene, line | Who | Measured (layer off) | Census |
|---|---|---|---|
| `procer_vixen_intro_d` E7 start | Jacob (`hench_leading`) | pelvis 241 cm | 241 cm |
| `procer_vixen_intro_d` E7 start | Wilson (`hench_wilson`) | pelvis 134 cm | 134 cm (this path; 148 the other way in) |
| `procer_vixen_intro_d` E8 start | Miranda (owner) | pelvis 83 cm | 82 cm |
| `procer_vixen_intro_d` E7 +0.05..0.20 s | Jacob | 10 cm a tick, six ticks (the walk back at 3 m/s) | 10 cm a tick over the same ticks |
| `procer_leading_intro_d` E40 start (2 runs) | Jacob (owner) | pelvis 28 cm | 27 cm |
| `procer_leading_intro_d` E38 +1.58, E40 start, E41 +4.16 (2 runs each) | Jacob | yaw 50, 40, 23 deg | 50, 40, 23 |
| `procer_vixen_intro_d` E1 start (2 runs), +1.97; E8 +6.19 | Miranda | yaw 25, 31, 45 deg | 25, 31, 45 |
| `procer_leading_intro_d` E38, E39, E41 starts | the sabotaged mech | pelvis 19, 12, 19 cm | none |
| `procer_vixen_intro_d` E7 start | Jacob | yaw 29 deg | 3.5 (see below) |

**Pose: 11 of the 14 measured jumps past the first line within 10 cm (median error 0.5 cm, the largest 1.2 cm); all three of 30 cm
or more within it. Facing: 10 of 11 within 5 degrees (every one exact).** The misses:
- **The mech** (`SFXPawn_ProCer_SabotagedMech_0`, the track's `cin_SecurityMech3`) plays the human `HMM_CB_Pistol` set on a mech
  skeleton: the census evaluates the human curve, the mech's skeleton draws something else (POSE1 saw its parts jump up to 65 m: a
  broken machine). Not a human rig's pop; not explained by the data.
- **Jacob's 29 degrees** at E7: the census's 3.5 degrees is the scene's own turn from his E0 key (Pup1_1, 15) to E7's (Node3, 70);
  in the run the mod's squad formation had walked and turned him (`squad: Jacob arrived ... turns to 150 deg`), and 150 to Node3's
  111 + 70 is 31 degrees: the mod's own turn, not the scene's (the census can't know where our circle put someone).
- The opening's (each scene's first line: Wilson's 25 and 37 degrees at E0) is never compared: the measure begins once the scene is
  placed, and those turns were our circle's walk against the stage's facings.
- One predicted facing (Miranda E1 +1.94, 31 degrees in the `pose1c` run) was not logged: that run's measure counted jumps out of
  the player's sight apart (not logged), and the replayed head looked away in that scene (POSE1 21.6: "1 + 20"). Not a census miss.

The tolerance is the measure's own grain: a pop's size depends on the tick (one tick of a 3 m/s walk-in is 10 cm at 30 fps, 3.5 cm
at 90), so `--tick` matters for in-line sizes and little for start pops.

## 4. The distribution (every scene shown in the world, the layer's defaults, a 33 ms tick)

### 4.1 ME2 (962 of 1,136 conversations shown in the world; 18,984 lines with a matinee)

| | Pops | Lines | Scenes |
|---|---|---|---|
| pose pops, all | 5,532 (1,912 at a line start, 3,620 inside lines; 3,046 at a camera cut) | | 346 scenes with any |
| blend (8-30 cm) | 2,548 | 1,682 | 296 |
| root lock (0.3-3 m) | 2,778 | 1,808 | 294 |
| as is (over 3 m) | 196 | 140 | 73 |
| blends longer than 1 s (a gap past 1.44 m glided at 2.5 m/s) | 547 | | |
| facings kept (under 10 deg) / eased (10-15) / jump (over 15) | 75 / 104 / 839 | | 32 / 49 / 163 |
| re-stages onto another node | 1,040 | | |

Sizes (cm): 8-15: 755, 15-30: 1,187, 30-60: 1,334, 60-100: 967, 100-150: 569, 150-200: 185, 200-300: 308, 300-600: 151, over 600: 76.

### 4.2 ME3 (1,759 of 2,037 shown in the world; 35,684 lines with a matinee)

| | Pops | Lines | Scenes |
|---|---|---|---|
| pose pops, all | 6,738 (2,734 at a line start, 4,004 inside; 3,632 at a cut) | | |
| blend | 3,092 | 2,165 | 326 |
| root lock | 3,284 | 2,141 | 291 |
| as is | 351 | 296 | 105 |
| blends longer than 1 s | 707 | | |
| facings kept / eased / jump | 71 / 171 / 547 | | 29 / 42 / 115 |
| re-stages onto another node | 544 | | |

Sizes (cm): 8-15: 1,020, 15-30: 1,427, 30-60: 1,423, 60-100: 1,148, 100-150: 704, 150-200: 225, 200-300: 300, 300-600: 354, over
600: 137.

**What it says for the layer.** About two thirds of the scenes shown in the world have no pop at all (ME2: 616 of 962). Where
they pop, root locks (walk-ins played in place) are as common as blends: the root lock is the layer's main tool, and POSE1's open
question (does a 2.4 m walk-in played in place read as a shuffle) is asked of 1,808 ME2 lines and 2,141 ME3 lines. The pops over
3 m (196 and 351) are drawn as the game draws them: the residual visible teleports with every default on, in 73 and 105 scenes.
And 547 / 707 blends run past 1 s (the glide limit): POSE1's second question (do bodies that blend that long look slow).

### 4.3 ME1

ME1's conversations have the same structure (its `m_pEvtSystemSeq` is the sequels' `MatineeSequence`; the same `BioSeqEvt_ConvNode`,
`BioEvtSysTrackGesture` with `sActorTag`, `BioEvtSysTrackSetFacing` and `BioDynamicAnimSet`s in its `_LOC_INT` packages): the
census reads it whole: 490 conversations, 16,553 lines, 535 animations (3 named and not found), 75 s. ME1's own adapter
(`game/ConversationWorld`) has no pose blend and no root lock yet (POSE1 21.7): every pop listed is drawn as is there today; the
classes say what the shared layer would do once ME1 takes it. No ME1 facing key puts anyone on another stage node (0 re-stages:
ME1 moves people with the stage's marks through `SetPositionRotator`, section 1 of research/le2-conversations-in-world.md).

| ME1 (477 of 490 shown in the world; 15,882 lines with a matinee) | Pops | Lines | Scenes |
|---|---|---|---|
| pose pops, all | 975 (337 at a line start, 638 inside; 467 at a cut) | | |
| would blend (8-30 cm) | 427 | 302 | 88 |
| would root-lock (0.3-3 m) | 547 | 348 | 88 |
| over 3 m | 0 | | |
| facings kept / eased / jump | 16 / 39 / 270 | | 7 / 14 / 67 |

ME1's play next: `ice20_anoleis`, `sta60_harkin`, `nor20_caleston_done`, `end20_avina`, `nor10_captain`, `nor20_noveria_done`,
`nor10_oculon_approach`, `nor20_virmire_done`, `nor20_feros_done`, `pro10_headscientist`, `sta20_human_ambassador_enter`,
`sp120_standoff`, `ice60_matriarch`, `prc1_batarian_leader`, `los30_security_system_done`, `jug20_wrex`, `sta60_septimus`
(`scratch\pose-census\le1\report.txt` has 30). ME1's batch (docs/scene-confidence-plan.md step 5) can start from them.

## 5. Play next (the scenes with the most predicted pops, weighted: as is 5, root lock 3, blend 1, facing jump 2, eased 1)

ME2: `twrhub_main_contact_d`, `cithub_info_giver_d`, `krohub_clanleader_d`, `krohub_wrex_d`, `twrmwa_detective01_d`,
`shdli5_relationship_01_h`, `omggra_garrus_intro_d`, `bchlml_villagefirst_d`, `twrli1_hqexplode_a`, `bchlml_fatherfinal_d`,
`norcv_starter_h`, `citgrl_forger_thug_d`, `twrasa_pinnacle_d`, `omgmwl_daughter01_d`, `zyavtl_vido_escapes_d`,
`quatll_admiralhawk1_d`, `omgpra_mordin_d`, `arvend_hackett_d` (20 drawn as is), `citprs_new_council`, `ptymtl_carride_d`,
`quatll_admiraldove1_d`, `quatll_admiraldove2_d`, `quatll_boarding_d`, `citprs_old_council`, `quatll_admiralhawk2_d`,
`endgm3_epilogue_c`, `zyavtl_zaeed_acq_d`, `norcvc_conflict_h`, `twrasa_firstworker_d`, `uncpk1_m1_scientist_d`. The two measured
scenes rank 95th (`procer_vixen_intro_d`) and 202nd (`procer_leading_intro_d`) of the 962.

ME3: `cat003_showd_showdown_m`, `norkro_summit_m`, `nor_joker_bridge_d`, `citapt_pullups_m`, `cit004_epilogue_m` (38 as is),
`cit003_meet_clone_m`, `cit002_redcarpet_m` (35 as is), `cit003_end_rescued_c`, `cit004_shuttle_m`, `expak1_m4_reach_cortez_c`,
`cit003_final_trap_m`, `gth001_core1_m`, `end001_final_run_m`, `norkro_medbay_m`, `dlcpro_ext_reveal_m`, `norhen_proth_postcat1_m`,
`omgcit_aria_m`, `gth001_gethintro1_b`, `kro002_clans_argue_m`, `kron7b_turianmeetup_m`, `citwrd_rp1_aria_m`, `cermir_miranda_m`,
`citpar_b1_a`, `expak1_m1a_assistant_m`, `citwrd_rp1_aria_d`, `gthn7a_meet_civilian_m`, `norkro_post_mission1_m`,
`gth002_post_tali_m`, `norgth_campaign_intro_m`, `citprs_confront_wrexwreav_m`.

Reach any of them with `tools/scene-reach.ps1` (research/99); the ledger's play-next list (research/98) ranks by the place rules.

## 6. The trail ring: free calibration from the owner's own play

The trail (game/SequelContinuity.inc) shows the pose after the layer's blend, so it hides the raw pops. Since this lane it also
holds the scene held last's **absorbed events**, whole: each root lock's start (`cm`: the pelvis's horizontal jump it held back),
each blend's start (`kind` "pose blend": the pop's bone and size, `cm` the pelvis's raw jump, the widest gap, the blend time), each
pop too wide to blend ("refused"), and each facing the scene set at once ("facing kept/held/eased/cheat dropped/deferred": `deg`
the raw turn), with who, the actor's `tag`, the line (`entry`, `intoLine`), the shot (`shot`, `intoShot`) and the time; and the
scene's `lines` in the order shown (version 2 of the file). engine/ScenePose hands the stage's events over by `TakeAbsorbed()`.

On a development machine (`[Report] mode = local`, the owner's, or the developer request files: `[Debug] requests = 1`, a
development build's default) each ended scene's trail is also kept in `%LOCALAPPDATA%\MEVR\scene-trails\<yyyymmdd>-<hhmmss>-<mmm>-<scene>.json`,
the newest 50 (core/vr/SceneTrailRing). Players' machines collect none. `tools/pose-census.py calibrate` reads the ring by default:
each absorbed event at a line's start against the census's start pop for that line and person (by tag), each facing against the
key's turn. Not yet exercised on a real ring (no game this lane): the reader is tested on a synthetic one.

## 7. In the scene ledger

`tools/scene-ledger.py run ... --pose-census <census>` adds the predicted rule **`pose-jump`**: a line after the first whose poses or
facings make a pop the layer must act on (a root lock or wider, a facing past 15 degrees at once). Its calibration row compares, per
play over the lines the play showed, the census with the play's raw jumps (logs with the layer off) or its absorbed events (the
ring); the live audit's own `pose-jump` (what the layer let through) stays in "observed only". On ME2 with every session log on
the machine: the two scenes played raw (POSE1's) both predicted and observed (TP 2, no false alarm); predicted for 67% of the 407
scenes the ledger shows in the world (it has a pop the layer must act on somewhere in its graph).

## 8. What is not verified, what is left

- **The engine's line start, read from the data only.** The model (a carried gesture, the first tick's frame, a key's pose blend)
  fits every human measurement; Ghidra was not needed and not read. A gesture's body parts (full body or upper body: the mirrored
  desk twitch suggests the engine mirrors gestures onto mirrored poses) and ME3's stunt actors were not checked in the game.
- **Rigs other than human**: krogan, turian, salarian, quarian and the rest carry the same chain names but no pop of theirs was
  measured; the mech (a human set on a mech skeleton) is wrong by 12-22 cm.
- **Re-stage turns** need the stage nodes' yaws from the plain scan (`--scans`); 1,040 ME2 and 544 ME3 re-stages are counted, their
  turns only where the scan has the stage (the node's X axis as its heading: right on Jacob's 31, not checked elsewhere).
- **Facings at the opening** and the circle's and squad's own turns are the mod's, not the data's.
- **The trail ring** was not run in the game (no game this lane): its JSON and the reader are unit-tested; the first owner session
  with `[Report] mode = local` fills it.
- **ME1**: the census reads it (section 4.3); nothing of ME1's was measured to calibrate against (ME1 has no `pose-jump` measure:
  the live audit's rule is the sequels').

## 9. What it saves

A motion lane's typical loop (POSE1's): reach a scene (scene-reach, 3-6 min with its save and approach), play it with the layer off
and on (2-4 min each), read the logs; POSE1 spent four launches (about 75 minutes of game) on two scenes. With the census, choosing
which scenes to play, how big each pop is and which lines carry it, and checking a threshold change (`--tick`, the class limits in
the tool's head) across every scene take seconds offline; the game is needed only for the final look at one or two scenes from the
play-next list. Estimate: 40-60 minutes of game time saved per motion lane (two to three of its four launches), and none spent
discovering which scenes pop.

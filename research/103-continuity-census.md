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
# each placed person's mesh and its chain to the pelvis (section 10; lane CENSUS2): ME2 7 s once indexed, ME3 13 s, ME1 9 s
conversation-scan <ME2>\BioGame scratch\pose-census\le2-rigs.jsonl --game LE2 --rig-census --threads 6
# every scene: the distribution, after the layer (section 9), by rig (10), the jumps past 3 m (11), the play-next list (with the plain
# scans, research/98 section 2: shown in the world or not, the stage nodes' yaws and the owners' tags; without them every scene
# counts, a re-stage onto another node has no turn and 'owner' no mesh). --tick 0.0111 for the headset's 90 Hz.
python -I tools/pose-census.py run --game LE2 --census scratch\pose-census\le2.jsonl --scans <scan folder> --doors <doors dump> --rigs scratch\pose-census\le2-rigs.jsonl [--top 30] [--tick S]
# one scene, line by line (with what the layer does to each pop)
python -I tools/pose-census.py scene --census scratch\pose-census\le2.jsonl procer_vixen_intro_d [--scans <scan folder>] [--rigs ...]
# the calibration: the census over the lines each play showed against what it measured (logs with the layer off; the ring's jump
# events with it off, its absorbed events with it on)
python -I tools/pose-census.py calibrate --census scratch\pose-census\le2.jsonl --logs <LE2MEVR.log ...> [--trails <ring folder>] [--scans ...] [--rigs ...]
# the ledger with the census's rules (section 7)
python -I tools/scene-ledger.py run --game LE2 --scans <scan folder> --doors <doors dump> --pose-census scratch\pose-census\le2.jsonl [--rigs ...]
```

`run` writes `census.jsonl` (a row per scene with its pops, `after` and `afterLater` counts, `rigs`), `census.csv`, `pops.csv` (one
row per pop), `walkins.csv` (every root lock, section 9), `far.csv` and `far-scenes.csv` (section 11) and `report.txt` into
`scratch\pose-census\<game>`. Tests: `tests/PoseCensusTests.py` (ctest `mevr-pose-census`; its shared vector
`tests/continuity-vector.json`, section 9), `tests/SceneTrailRingTests.cpp`.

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
7. **A pose's transition goes on into the next line** (lane CENSUS2, refit from the out-of-sample check, section 3.1): a key's
   transition animation still playing as its line ends carries on into the next line when that line starts in the pose the
   transition leads to (Jacob's crouch in `procer_wilson_intro_d`: E13's `WI_ExamineLowEnter` at 1.25 s of a 1.86 s line, R16 starting
   in `WI_ExamineLowIdle`; the trail's pelvis went on down smoothly for 0.46 s into R16, where the census had predicted a 59 cm pop).
8. **A still dialogue gesture leaves the pelvis to the pose** [verify] (lane CENSUS2, refit, section 3.1): a gesture from an
   `HMM_DL_*` or `HMF_DL_*` set whose own pelvis stays within 10 cm through its play (head gestures, the standing default's nods,
   shakes and looks) takes the gesture slot (it ends the gesture before it) and moves nothing below the spine; a dialogue gesture whose
   pelvis travels (`DL_RifleMove`'s and `DL_PistolMove`'s walk-ins, 5-6 m) still moves the body. Veetor at his desk played six still
   ones over a seated pose with no pelvis jump in the game (the full-body reading had stood him up 39-95 cm a tick); every pelvis pop
   POSE1 measured came from a `DP`, `FC` or `WI` set, and over a standing pose a still dialogue gesture's pelvis is the pose's anyway
   (so the calibration could not tell). Not read: the gesture node's bone mask (in the characters' AnimTrees).

Each pop is sorted by its size into the layer's tools: under the measure (8 cm or 3 m/s) nothing; **blend** up to 30 cm
(`worldPoseBlendS` 0.4 s, stretched to `worldPoseGlideMS` 2.5 m/s); **root lock** 0.3 to 3 m (`worldPoseRootLockM`: the body held
where it stood, a walk-in played in place); **as is** over 3 m (ik::inertial's `maxGapUnits`); a facing under `worldTurnKeepDeg`
(10) **kept**, under the measure's 15 degrees **eased**, else **jump** (eased at 60 deg/s or carried out of the player's sight).
**These are size classes, not what the player sees** (lane CENSUS2, section 9): engine/ScenePose runs the root lock before the
blend, and the lock takes a horizontal pelvis jump of any size past 30 cm, so an "as is" pop is held where the person stood, not
drawn as a teleport; only a gap the lock leaves (vertical, or a mesh without a bone named Pelvis) reaches the 3 m refusal.
Section 9 runs the layer itself over every line.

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

### 3.1 Out of sample (lane CENSUS2, 2026-11-30)

Five ME2 scenes the census was not fitted to, reached by `tools/scene-reach.ps1` on the fake headset (about 90 fps; the census at
`--tick 0.0111`), the layer off (`mevr convo poseblend off`, `facing off`, `cheats keep`, `restage off`, `rootlock off`) and once on:

| Session (`%LOCALAPPDATA%\MEVR\sessions\`) | Scene | Who | Lines shown | Layer |
|---|---|---|---|---|
| `20261130-053434-490-LE2-census2` | `normw_starter_h` | Samara (asari, `HMF` rig) | E1, E2, (R24), E31 | off |
| (the same) | `profre_veetor_door_d` | Veetor and Tali (quarians, `QRN`), Miranda, Jacob | 11 (E0 ... E8 twice) | off |
| `20261130-054706-494-LE2-census2b` | `profre_veetor_door_d` | as above | E0, E1, E6, E7, E8, E3 | off |
| (the same) | `procer_wilson_intro_d` | Wilson, Jacob | E13, (R16), E14, E15, E17, E18, E0 | off |
| (the same) | `procer_vixen_shuttle_d` | Miranda, Jacob | E0, E1, E2, (R2), E3 | off |
| (the same) | `profre_veetor_door_d` | as above | E0, (R0), E1, (R1), E2, E3 | **on** |

`norcv_starter_h` (Jack, the play-next list's 11th) was not reached (its henchmen level is not streamed after `open BioP_Nor`:
twice) and `profre_illusive_d` began but was never placed in the world (no measure); the rest of section 5's list has no route from
this machine's saves. **What was measured**: since this lane the trail ring (section 6) is read for the measure's own jump events
(`pose-jump` in the player's sight, `jump out of sight`; a log names only the first) and each line's played length; with the layer
off those events cover the trail's last 30 s (a scene ended by the runner after about 25 s is covered whole), with it on the
absorbed events cover the whole scene. A line is **right** when every measured pelvis jump past 8 cm and facing past 15 degrees is
predicted within 10 cm / 5 degrees, and every pop the census predicts past the measure (in the part of the line that played) is
measured; a reply's matinee counts as its own line (the measure names the entry before it: the runner picks as soon as the wheel
shows, so a reply's start pop is logged late in that entry).

**The census as committed (b5f6640d, no fitting): 18 of 22 lines right, 3 wrong, 1 not measurable.** The one big pop measured,
Miranda's start at R0 (root-locked, 376 cm), predicted 379 cm. The wrong ones, each explained before any change:
- `procer_wilson_intro_d` R16: Jacob, predicted 59 cm (vertical), measured nothing. The trail shows his crouch (E13's
  `WI_ExamineLowEnter` key at 1.25 s of a 1.86 s line) going on smoothly 0.46 s into R16, which starts in the crouched idle: the
  engine carries the transition across the line, the census restarted the idle. Rule 7 (section 2).
- `profre_veetor_door_d` E1 (Veetor 53 cm) and E2 (10.6 cm): Veetor sits at a desk (`WI_DeskComp_Idle`, the pelvis 59 cm up) and
  plays `HMM_DL_HeadGesture` and `HMM_DL_StandingDefault` gestures; the census blended his pelvis toward their standing one (39-95 cm
  a tick in E0, the opening, too); the layer on recorded no pelvis pop of his in E0-E2 (one finger's at E3). Rule 8 (section 2).
- Not measurable: Miranda's facing at R0 (predicted 30 degrees, her first key): the layer turned it out of the player's sight
  (`facing out of sight: turned to -104 deg`), a log line that names the new yaw only; her next one, at E1 (-104 to -74: 30 degrees),
  was predicted 30 (read by hand from the log; counted right). (The ring keeps no "out of sight" facing among its absorbed
  events: section 6.)

The 22 lines are the plays' lines after each opening that the measure covered: none of the first session's 105 s Veetor play (its
trail window held only quiet repeats, and its 4 jumps out of sight were before it, unattributed), all of the others'. The judge is
`calibrate_play` (matching, replies, played lengths) per line.

**Refit (rules 7 and 8, nothing else): 21 of 22 right, the same one not measurable.** POSE1's calibration (section 3) is unchanged by
both (11 of 14 pose within 10 cm, 10 of 11 facings, the same one false alarm). Most lines judged were quiet (no pop predicted, none
measured): the check holds the census's negatives on four new scenes and two non-human rigs (an asari, two quarians), and its
positives on one more 3.8 m pop; it is not a second calibration of the pop sizes. **The refits are checked only on the plays that
prompted them.** The decisive next play for rule 8: `noras_starter_h` (Thane seated, Save 36; `tools/scene-reach.ps1 -Scene
noras_starter_h`) with the layer on, about 50 s: the committed census predicts his pelvis 70-98 cm a tick in E20, E52 and R26 and a
34 cm start at E38, the refit nothing but a 10 cm start at E58 (a third stretch was queued for it and given up: the game was held by
other lanes for 45 minutes).

### 3.2 ME1 (lane TOOLS1, 2026-11-30)

`calibrate` reads ME1's log since lane TOOLS1 (lane ME1CONT had compared by hand: research/69 item 49), the census at 33 ms:

```powershell
python -I tools/pose-census.py calibrate --census scratch\pose-census\le1.jsonl --trails "" --logs <session>\LE1MEVR.log ...
```

What it reads from `LE1MEVR.log`: the `convo:` lines where the sequels write `conversation world:` (pose jumps, the continuity
line), ME1's begin line (`convo: conversation <n> began: BioConversation <name> (owner <pawn>, ...); shown in the world`), each
line's `; tag <Tag>[ (the owner)]`, the absorbed events (`convo: absorbed: ...`: the ring's events on the sequels; a pelvis under 8
cm is another bone's blend, not a pelvis measurement), the facings as the scene's words against each other (`convo: facing: ...`,
logged with the layer on: the census predicts the change of the scene's key, so a dropped cheat's 115 after 58 measures 57; the
first against the yaw drawn; ME1's re-face and way home are its own rules, left out), the line's speaker (`convo: at <t> s <pawn>
speaks to`: ME1's census names a track without a find-actor `speaker`), each line's start (`convo: at <t> s the line:`, Shepard's
replies left out) and the entries the runner's `mevr convo` status names. A facing logged at a line's first tick under the line
before (builds before ME1CONT's last) is the next line's. Listed, not counted: a seated person's pose pops (`<pawn>'s body keeps
the scene's facing for the player: seated`), a play that sampled nobody or put no body through the blend (its pawns not drawn),
and the facings of a play with the facing off (ME1's own: no scene's words logged, no jump measured). A start pop is one tick: a
measured jump the tick after one is "the tick after the line's start" (the sequels' calibration is unchanged by these rules but for
one such row: Miranda's 2 cm the tick after E8's start, matched to the 82 cm start before).

Over ME1CONT's two sessions (`2026-11-30_06-01-45-me1cont`, `..._07-14-17-me1cont2`: 8 plays, each scene off and on):

| Scene, line | Who (census actor) | Measured | Census |
|---|---|---|---|
| `ice60_matriarch` E59 start | Benezia (owner) | pelvis 48 cm (off), 47 cm (on: the root lock and its blend) | 45 cm |
| `ice60_matriarch` E59 +3.03 s | Benezia (owner) | pelvis 301 cm (off), 303 cm (on) | 298 cm |
| `ice60_matriarch` E59 +0.03 s | Benezia (owner) | pelvis 12 cm (off) | - (the tick after the start) |
| `ice60_matriarch` E54 +2.5, E59 start, E59 +3.1 | Benezia (speaker) | 40, 57, 83 deg (on) | 40, 57, 97 |
| `sta60_wrex_at_fists` E5 start | Wrex (speaker) | 50 deg (on) | 45 |
| `ice20_anoleis` E150 +4.57 s | Anoleis (owner), seated | nothing, off or on | 95 cm: listed as seated, not counted |
| `sta60_wrex_at_fists` E5 | Wrex (owner) | not measurable (nobody sampled off, no body through the blend on) | 34, 33 cm: listed |

**Pose: 5 of 6 measured past the first line within 10 cm (every pop of 30 cm or more); facing: 3 of 4 within 5 degrees** (83
against 97 the one miss); no counted false alarm (10 listed apart: Anoleis seated twice, Wrex's not measurable, Benezia's facings
with the facing off). ME1CONT's hand comparison listed four pops for Anoleis (65, 22, 64 and 30 cm); the committed census over the
path the plays showed (E132, E138, R162, E143, E144, R170, E150; the same without the replies) predicts one, 95 cm at E150 +4.57 s
(where the four came from was not re-derived): either way a seated person's, listed and not counted. Avina: nothing predicted,
nothing measured.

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
3 m (196 and 351, in 73 and 105 scenes) were read here as drawn as the game draws them; **lane CENSUS2 corrected that** (section 9:
the root lock runs first and has no upper size, so they are held where the person stood) and sorted them (section 11). And 547 /
707 blends run past 1 s by size (the glide limit): after the lock most of those are held, not glided (section 9).
(Sections 4 and 5 are CENSUS1's numbers, before the refits of section 3.1; section 9 has the refit model's.)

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
key's turn. **First used in the game by lane CENSUS2** (2026-11-30, six scenes, section 3.1): the absorbed events of a play with the
layer on came whole and matched (Miranda's 376 cm root lock at R0, predicted 379); since then the reader also takes the trail's own
jump events (`pose-jump` in the player's sight and `jump out of sight`, 30 s of them, with the line) as a layer-off play's measured
jumps, and each line's played length (a pop later than the line ran is not a false alarm). Missing from the ring (game/
SequelContinuity.inc, STAGE1's file): a facing carried out **out of the player's sight** is not among the absorbed events and its log
line names only the new yaw (`facing out of sight: turned to -104 deg`), so its raw turn can't be compared; and the jump events keep
only the last 30 s.

## 7. In the scene ledger

`tools/scene-ledger.py run ... --pose-census <census> [--rigs <rig census>]` adds two predicted rules (since lane CENSUS2):
- **`pose-jump`, after the layer** (section 9): a line after the first where the player still sees the layer's limits at its
  defaults: a pop drawn as is, a blend over 1 s, or a facing eased in view past 15 degrees. Calibrated per play with the layer on
  (the ring's absorbed `refused` events and blend times, the logs' and ring's eased facings).
- **`pose-raw`** (CENSUS1's `pose-jump`, renamed): a line after the first whose poses or facings make a pop the layer must act on (a
  root lock or wider, a facing past 15 degrees at once). Calibrated per play over the lines the play showed against the play's raw
  jumps (logs with the layer off, the ring's jump events) or its absorbed events.
The live audit's own `pose-jump` (drawn jumps in the player's sight) stays in "observed only". CENSUS1's figures for `pose-raw`: on
ME2 with every session log on the machine the two scenes played raw (POSE1's) both predicted and observed (TP 2, no false alarm);
predicted for 67% of the 407 scenes the ledger shows in the world.

## 8. What is not verified, what is left

- **The engine's line start, read from the data only.** The model (a carried gesture, a carried pose transition, the first tick's
  frame, a key's pose blend) fits every human measurement and the out-of-sample lines (section 3.1); Ghidra was not needed and not
  read. Which bones a gesture moves is now a rule by set and motion (rule 8: a still dialogue gesture above the pelvis only) [verify]: the gesture
  node's bone mask was not read, and only one seated scene showed it. The mirrored desk twitch (rule 6) may be the same thing (a
  `WI` twitch over a `WI` idle, seated) rather than a mirror: not separated. ME3's stunt actors were not checked in the game.
- **Rigs other than human** (section 10): the organic ones share the human chain and Pelvis, so the census composes them as it does
  a human; an asari's and two quarians' quiet lines were confirmed (section 3.1), but no non-human's pop was measured. The mech is
  "rig unknown" (listed, not counted). ME3's people mostly have no mesh the rig census can resolve (stunt actors: section 10).
- **After the layer** (section 9) is a port of the C++ over the pelvis alone, one line at a time from a layer at rest; the shared
  vector (`tests/continuity-vector.json`) holds the port and the C++ to each other (section 9). Cheats, holds and out-of-sight
  facings are the player's view's: given as the in-view worst case.
- **The jumps past 3 m** (section 11) are sorted by a rule over the pelvis's path, the cuts and the stage; no scene of the three
  kinds was looked at in the game.
- **Re-stage turns** need the stage nodes' yaws from the plain scan (`--scans`); 1,040 ME2 and 544 ME3 re-stages are counted, their
  turns only where the scan has the stage (the node's X axis as its heading: right on Jacob's 31, not checked elsewhere).
- **Facings at the opening** and the circle's and squad's own turns are the mod's, not the data's.
- **The trail ring**: used in the game since lane CENSUS2 (section 6); an owner session with `[Report] mode = local` fills it too.
- **ME1**: the census reads it (section 4.3); measured against the game on four scenes (section 3.2), two of them with pops.
- **ME3** was not compared with the game (no take was spent on it: section 3.1).
- **Tag-less sequel tracks** (`actor unknown`, section 10): ME3 has 2,489 such pose pops; who they drive was not read.
- **Rule 8's reach**: on ME2 it removes 1,565 of 5,490 pose pops at 33 ms (the still dialogue gestures over seated, crouched or
  leaning poses), on ME3 1,828 of 9,345 (the tag-less tracks included); measured on one seated scene only
  (`--full-body-gestures` turns it off for an A/B).

## 9. After the layer: what the player still sees (lane CENSUS2)

`run` and `scene` now also run POSE1's layer at its defaults over each line's pelvis (`tools/pose-census.py` "After the layer"), a
port of the C++ it follows:
- `ik::inertial::StepRootLock` (src/core/ik/Inertial.cpp), first, as engine/ScenePose runs it: a horizontal pelvis jump past
  `worldPoseRootLockM` (0.3 m) in one pose locks the body where it stood, the whole pose shifted back, until the animation's pelvis
  is back within 5 cm of that anchor; a gap over 0.12 s starts over. Only on a bone named `Pelvis` (section 10).
- `ik::inertial::Advance` (the same file), on what the lock leaves: the pop test (past max(3 cm, 4 m/s x dt)), the gap refusal
  (over `maxGapUnits` 3 m: drawn as the game draws it), the blend time (1.74 x gap / 2.5 m/s within 0.4-2 s), the offset from the
  drawn pose with the drawn velocity (at most 1.5 m/s) decaying critically damped (`Decay`, `OmegaFor`), its end. The pelvis's
  offset is kept in component space (the C++ keeps one per bone in its parent's: the same while the parents don't turn mid-blend).
- `cw::JudgeMotion`'s bone limit (src/core/vr/SceneContinuity.cpp) on the drawn pelvis: what still jumps.
- `cw::StepSceneFacing` (the same file) and `cw::TurnStepDeg` (src/core/vr/ConversationWorld.cpp) on each facing set at once: within
  the game's own gradual turn (max(2, 360 deg/s x dt)) followed, within `worldTurnKeepDeg` (10) kept, else eased at up to 60 deg/s
  (2 x what is left, at least 12) in view. The census can't know the player's view (out of sight: at once), the director's camera
  (the cheat test) nor who attends to him (the hold): an eased turn is the in-view worst case, before any wait for the view.
- Each line runs from a layer at rest at the body the line before ended with (a lock still held as a line ends is counted apart:
  the next line's pose usually lands back on the anchor and releases it).

`tests/continuity-vector.json` is the shared vector: three one-bone cases (a 2.4 m walk-in held, a 1.5 m rise blended, a 4 m rise
drawn as is) tick by tick through the port; `tests/PoseCensusTests.py` holds the port to it, and since lane TOOLS1 (2026-11-30)
`tests/InertialTests.cpp`'s `TestSharedVector` holds the C++ to it: the same inputs through `StepRootLock`, the shift added, then
`Advance` (one bone, parents [-1], blended [1], the first call dt 0, the defaults), as engine/ScenePose calls them. They agree: the
worst difference 0.0003 units (the walk-in), 0.0005 (the rise), 0 (the 4 m rise), every event the same (`lock` at tick 3, `blend`,
`refused`); the port is the C++'s to 0.01 units, neither changed.

**The layer's order changes the "as is" class.** The root lock has no upper size: a horizontal jump of 4 or 40 m is held like one of
0.4. So none of the census's "over 3 m" pops is drawn as a teleport on a human rig: each is held where the person stood, and if
the animation never comes back (a scene change, section 11), the body stays held until the line's next pose lands on the anchor.

At the headset's tick (90 Hz, `--tick 0.0111`), the refit model (section 3.1), the scenes shown in the world, the lines after each
scene's first (the opening's are the circle's), rig-unknown people left out:

| After the layer | ME2 | ME3 | ME1 (once it takes the layer) |
|---|---|---|---|
| scenes | 962 | 1,759 | 477 |
| drawn as is (a gap over 3 m the lock leaves) | 0 | 3 in 2 scenes | 0 |
| blends over 1 s | 330 in 29 scenes | 211 in 36 | 11 in 3 |
| root locks (at a line start) | 1,471 in 250 scenes (776 in 200) | 1,792 in 245 (1,274 in 208) | 254 in 71 (134 in 40) |
| ... with a walk-in on the spot (at a line start) | 598 in 176 (259 in 115) | 571 in 151 (424 in 126) | 63 in 33 (28 in 18) |
| steps on the spot: total; median, 90th percentile, longest (all lines) | 1,244 s; 1.80, 3.85, 8.1 s | 1,206 s; 1.72, 3.97, 16.5 s | 104 s; 1.60, 2.83, 3.3 s |
| locks still held as a line ends | 980 in 218 | 1,342 in 230 | 183 in 64 |
| facings eased in view past 15 deg (their seconds of turning) | 764 in 155 (1,798 s) | 586 in 127 (1,264 s) | 219 in 53 (561 s) |
| facings followed at once / kept | 19 / 98 | 13 / 176 | 2 / 43 |
| the drawn pelvis past the measure in a tick (authored moves) | 0 | 0 | 0 |
| **scenes with something still visible** (the ledger's `pose-jump`) | **163** | **152** | **54** |

What it says, per game:
- **Nobody is drawn as a teleport on ME2 or ME1**; ME3's 3 are vertical gaps the lock leaves. CENSUS1's "as is" class (196 / 351
  pops) is held by the lock.
- **The root lock is the layer's main tool**, and **the walk-in on the spot is what the player sees most**: 598 ME2 locks (259 at a
  line start) and 571 ME3 ones walk back to the pawn while the body is held, a median 1.7-1.8 s of legs stepping in place, 10% over
  3.9-4.0 s; 566 ME2 and 503 ME3 roots reach the pawn within the release (5 cm). The longest: `quatll_admiraldove2_d` (8.1 s) and
  `cat004_core_confront_m` (16.5 s). This is STAGE1's "skip the walk-in" population (below).
- **Locks held as a line ends** (980 / 1,342): the walk-in stops short of the pawn (or none comes); the body stays where it stood
  until a later pose lands within 5 cm of the anchor. Invisible as a jump; the person is drawn off the director's place meanwhile.
- **Blends over 1 s** at 90 Hz (330 / 211) are fast authored moves (past 4 m/s, a run, a fall, a sit) that the pop test catches tick
  after tick, the gap growing to more than 1.44 m: the body glides behind its animation. At 33 ms the same ME2 moves are 1.
- **Facings eased in view** are the in-view worst case (POSE1's runs carried most re-stage turns out of the player's sight).
- **Followed at once**: at 90 Hz the game's own gradual turn takes only 4 degrees; at 30 fps it takes 12 (a 33 ms tick's 10-12
  degree facings are "followed", none "kept").

The ledger (section 7) over ME2's 407 scenes shown in the world (the ledger's own population) predicts `pose-jump` after the layer
for 38% of them and `pose-raw` for 64%; calibrated: `pose-raw` TP 2, FP 2, FN 0, TN 2 (POSE1's plays and this lane's); `pose-jump`
TP 0, FP 3 over the three scenes played with the layer on (its eased facings were carried out of the player's sight or waited for
it in those plays: the census's worst case is not what a replayed head that looks one way sees).

**The walk-ins on the spot** (the coordinator's question for STAGE1's "skip the walk-in"): a root lock whose animation's root then
walks back to where the body is held (net at least half the jump, at 20 cm/s or more on average) is a walk-in played on the spot;
its steps last from the lock until the root is back within the release (5 cm) or at its nearest. `walkins.csv` (in
`scratch\pose-census\<game>`) has every root lock: `id`, `line`, `actor`, `of` (start or key), `t`, `heldCm`, `walkIn`, `stepsS`,
`arriveS` (line time where the root reaches the pawn), `arriveCm`, `reached` (within 5 cm), and the animation that walks with the
frame where its root arrives: `set`, `seq`, `animS`, `frame` (the frame to start the line's animation from), `released`, `cut`,
`world`, `rig`. In `census.jsonl` the same is each `after` pop's `walk` and each start pop's `walkIn`.

## 10. Rigs (lane CENSUS2)

**What the engine composes.** `Default__BioAnimSetData.bAnimRotationOnly` is **true** on all three games (Engine.pcc, read by the
rig census's `rigdefaults`): a set that doesn't serialize the flag (the sets of 1,363 of ME2's 1,401 conversation animations, which
CENSUS1 read as "false"; 38 set it false) takes only rotations from the animation, the translations from the mesh's reference pose,
but for the set's root track (`God`) and its `UseTranslationBoneNames` (`Root`, the props, the IK helpers: all but 35 animations'
sets list `Root`). So the pelvis is the animation's `God` and `Root` and the **mesh's** Pelvis translation. The census now composes it so (`RigAnims`, from each animation's per-sample links,
`linksAt`, since this lane's scanner), per person, from the rig census (`--rigs`): each placed person's pawn (tag, class), its body
mesh (the instance's `Mesh` component, its archetype's, or the class default's) and the mesh's chain to `Pelvis` with its reference
pose. engine/ScenePose finds the pelvis by name (`pelvis`): a mesh without one gets no root lock and no pelvis measure.

| Placed people (rig census) | ME1 | ME2 | ME3 |
|---|---|---|---|
| people (pawns and stunt actors in the levels) | 2,769 | 1,696 | 4,481 |
| their body mesh found (instance, archetype, class default) | 2,769 | 1,696 | 217 |
| meshes read | 77 | 117 | 53 |
| on the human chain `God -> Root -> Pelvis`, Pelvis at Root's origin | 2,256 | 1,540 | 202 |
| on that chain, Pelvis off Root's origin (the census recomposes) | 159 | 23 | 9 |
| another chain or no Pelvis (rig unknown) | 354 | 133 | 6 |

The human chain with Pelvis at Root's origin covers every organic family read: `HMM`, `HMF`, asari (`ASA`), krogan (`KRO`),
turians (`TUR`), salarians (`SAL`), quarians (`QRN`), drell (`DRL`), the geth (`GTH`), the yahg, the collectors, the zombies; the
mechs (`MCH`) too. Other chains (rig unknown): some creatures and machines (`CBT`: a varren-like `Root -> Chest1 -> Chest -> LowerBack
-> Pelvis`, a `Spine-00` one, meshes with only `God` or `Root`; `RBT` robots, `NCA_EDI`, ME3's `RPR` reapers). ME3's people are
mostly `SFXStuntActor`s whose mesh this scan does not resolve (4,264 of 4,481): their predictions stay human-assumed ("mesh
unknown").

The conversations' people (each actor of each scene shown in the world, by their tag's placed pawn; 'owner' by the start's owner
tag), the census at 33 ms:

| People of the scenes | ME1 | ME2 | ME3 |
|---|---|---|---|
| known (composed on their own mesh) | 262 | 570 | 245 |
| ... of them not human (families) | 90 (turian 29, krogan 28, salarian 17, quarian 15, ...) | 271 (quarian 76, krogan 54, turian 33, asari 29, salarian 26, geth 19, drell 16, ...) | 101 (turian 30, quarian 28, prothean 18, asari 12, ...) |
| mesh unknown (taken as human) | 147 | 295 | 576 |
| rig unknown (listed, not counted) | 0 | 12 (the mechs 6, elcor/hanar 3, creatures 3) | 3 (reapers and the like) |
| actor unknown (a sequel track with no tag; listed, not counted) | - | 3 | 227 |
| their pose pops, not counted | 0 | 41 in 11 scenes | 2,499 in 223 scenes |

Since every organic rig read has the human chain with Pelvis at Root's origin, composing on the mesh changes almost nothing today
(only where a set does not take Root's translation, 35 of ME2's animations, and the mesh's Root stands elsewhere); what the rig
census adds is the exclusion (the mech, chains the census can't compose) and the list of people whose mesh is not known (mostly
ME3's stunt actors: their predictions are human-assumed). The non-human rigs' composition is the engine's rule applied to their own
meshes, not a measurement: only an asari's and two quarians' quiet lines were seen in the game (section 3.1).

**Who a tag-less track drives.** Since CENSUS1's ME1 commit (59a6c847) the scanner names a gesture track with no `m_nmFindActor` the
line's `speaker` (ME1's default, `sActorTag` empty). CENSUS1's ME2 and ME3 numbers (section 4) were scanned before it and left those
tracks out; this lane's rescans have them: 2 pose pops on ME2, 2,489 on ME3 (272 of them over 3 m, in 221 scenes). Whom such a
track drives on the sequels (the speaker, the interp group's bound actor, nobody) is not known, so they are **`actor unknown`**:
listed, not counted (with them ME3 would read 7,517 pops and 622 over 3 m against CENSUS1's 6,738 and 351).

**The verdicts.** `known`: the person's mesh has `God -> Root -> Pelvis` (the census composes it on that mesh; every organic family
does, with Pelvis at Root's origin, so their numbers equal a human's); `rig unknown`: another chain, no Pelvis, or a mech (`MCH`)
playing a human set (the catwalk's sabotaged mech has a human's chain, but its parts are physics-driven: 12-22 cm off in POSE1's
runs) - predicted and listed, never counted in the totals or the calibration; `mesh unknown`: no placed pawn for the tag or 'owner'
(taken as human, as before). Facings are the pawn's and always count.

## 11. The jumps past 3 m (lane CENSUS2)

Every pose pop past 3 m (before the layer) is sorted from the data around it (`classify_far`, `far.csv`, `far-scenes.csv` in
`scratch\pose-census\<game>`; the rule in the tool's head):
- **scene change**: a jump past 10 m (no conversation's space), a re-stage onto a node 10 m away, or, at a camera cut, another
  person jumping at least 30 cm with it (a cut to elsewhere);
- **move** (a real one: an exit or a walk somewhere): the body walks back at least 1 m from the far place toward where it stood
  within 4 s (a walk-in from elsewhere), or walked at least 1 m away before the jump (an exit the next pose resets), or stood 2.5 m
  off its pawn and lands home;
- **shuffle**: the rest, one person put elsewhere within the conversation's space, standing.

The refit model at the census's 33 ms tick, the scenes shown in the world, rig-unknown people left out:

| Jumps past 3 m | ME2 jumps | ME2 scenes (only that kind) | ME3 jumps | ME3 scenes (only that kind) |
|---|---|---|---|---|
| all | 226 | 76 | 501 | 115 |
| scene change | 40 | 24 (8) | 122 | 40 (7) |
| move | 147 | 64 (42) | 281 | 99 (53) |
| shuffle | 39 | 16 (3) | 98 | 37 (6) |
| scenes with more than one kind | | 23 | | 49 |

(A jump here is a pop whose size or largest tick passes 3 m; CENSUS1 counted 196 ME2 and 351 ME3 pops "as is" by their largest
tick, in 73 and 105 scenes; by that measure the refit model has 191 and 350, in 72 and 104.) Of the moves, 64 ME2 / 122 ME3 are a
body that stood 2.5 m or more off its pawn landing home (the end of a walk away: an exit's reset) and 83 / 159 a walk-in from
elsewhere; the scene changes are mostly a cut where two or more people jump together (34 / 116), five ME2 ones a re-stage onto a
node 10 m away, 1 / 6 past 10 m. The shuffles include recurring sizes (6.41 m 22 times on ME2, 4.79 m
19 times on ME3) with the body as far off its pawn before as after (`arvend_hackett_d`, `quatll_admiralhawk1_d`): the same pairs
of animations, possibly the mirroring question of rule 6 again [verify]. Per scene: `scratch\pose-census\<game>\far-scenes.csv` (`id`, `far`, `kind`: one kind or
`mixed: ...`, and the count of each); per jump: `far.csv`. What the layer does with each (section 9): all of them are held by the
root lock on a human rig; a scene change or a shuffle is then held at the old place until the next line's pose lands on it (the
person drawn where they were, not where the cut puts them), a walk-in from elsewhere plays on the spot, an exit's reset is held
until the next pose comes home.

## 12. What it saves

A motion lane's typical loop (POSE1's): reach a scene (scene-reach, 3-6 min with its save and approach), play it with the layer off
and on (2-4 min each), read the logs; POSE1 spent four launches (about 75 minutes of game) on two scenes. With the census, choosing
which scenes to play, how big each pop is and which lines carry it, and checking a threshold change (`--tick`, the class limits in
the tool's head) across every scene take seconds offline; the game is needed only for the final look at one or two scenes from the
play-next list. Estimate: 40-60 minutes of game time saved per motion lane (two to three of its four launches), and none spent
discovering which scenes pop.

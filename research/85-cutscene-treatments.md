<!-- SPDX-License-Identifier: MIT -->
# 85: ME1's level cutscenes in first person: a census, the treatments per kind, the footage at half rate (2026-11-22)

Lane CUT1. Continues research/69 (item 46: the clouds, the parked Shepard, remote shots) and research/52 (the 3D cinema screen).
Written as an implementation guide: every name, file and command is the real one.

## The owner's questions (2026-11-22)

1. "Remote shots should indeed switch to the 3d screen." Done on main before this lane (d90d0d1e, `[Cinematics]
   worldRemoteShots = screen`).
2. "I'm curious if it's possible that the opening scenes where we're watching the carnage on Eden prime to be viewed in game or
   if it's a pure cinematic." Answered in "The transmission is filmed in the comm room" below.
3. "Other scenes where I'm curious if they should just be cut, like when we meet Ashley. If we rather came upon her as a quasi
   random encounter where we see her fighting the geth. Other scenes later in the game where we see the geth which can crawl on
   the walls don't provide any narrative value." The census and the treatments below.
4. "Is there anything we can do with the video footage to have the game play it back at half the frames as the game? I think it
   would be better for immersion." Built: "The footage at half rate".

## 1. The census

### How to run it

```powershell
# the scanner (C#, Legendary Explorer's library; tools/conversation-scan/README.md), into a private folder
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o scratch/cutscene/scan-bin "-p:BaseIntermediateOutputPath=<absolute>/scratch/cutscene/scan-obj/"
scratch/cutscene/scan-bin/conversation-scan.exe "<ME1>\BioGame" scratch/cutscene/le1-hands.jsonl --hands-census --game LE1 --threads 6   # 18 s
python tools/cutscene-census.py summarize scratch/cutscene/le1-hands.jsonl --out scratch/cutscene --top 10
python tools/cutscene-census.py show scratch/cutscene/cutscenes.jsonl PRO_10_F_Ashley     # one cutscene, shot by shot
python tools/cutscene-census.py --self-test
```

The outputs (`cutscenes.jsonl`, `cutscenes.csv`, `summary.json`) hold game data: `scratch/` only (gitignored).

### What the scanner records for it (tools/conversation-scan/HandsCensus.cs, this lane)

The hands census (research/74) already wrote one `scene` record per `SeqAct_Interp`. For level matinees (outside a conversation's
`Node_Data_Sequence`) it now also writes:

| Field | Where | What |
|---|---|---|
| `cutList` | the director track (`InterpTrackDirector.CutTrack`) | each cut: `t`, `group` (the camera group that takes the view) |
| `moveAt`, `moveTo`, `moveFrame` | every `InterpTrackMove` | the first and last key's place (world units unless `IMF_RelativeToInitial`) |
| `rootAt`, `rootTo` | every animation key of a level matinee | the animation's root bone at its first and last frame (`AnimSequence` decompressed with `ObjectBinary.From<AnimSequence>` + `DecompressAnimationData`, track 0) |
| `at` | every bound actor | its placed `Location` in the level |
| `originatorAt` | the events before it (`upstream`) | a trigger's or use's originator place |
| `faceKeys`, `faceSounds` | `InterpTrackFaceFX` | its keys, and those with audio (`FaceFXSoundCueKeys`: a spoken line) |
| `after` | the matinee's outputs | 10 actions deep and out of its sequence (`SeqAct_FinishSequence` continues at the enclosing sequence's output of its `OutputLabel`, two sequences out): plot (`PMExecuteTransition`, `PMCheck*`), streaming, conversations, the party, saves, teleports, spawns, AI, other matinees, remote events |

**Why the root positions.** An imported cutscene (`ANIMCUTSCENE_*`, "Auto-generated from cutscene import") keeps every move track at
the level's origin (0, 0, 0) and carries each actor's place in its animations' root bone, in world units: the camera booms
(`Cam0Boom`, `Cam1Boom`; the director cuts to `Cam0Camera`, `Cam1Camera`, cameras on those booms) and the people alike. That is
why the game parks Shepard's pawn at the level's origin in these cutscenes (research/69 item 46): his pawn stands there while his
mesh is drawn where the animation puts it.

### The rules (tools/cutscene-census.py)

- A **cutscene** is a level matinee with a director track that cuts at least once; the QA packages (`*_QAP`: metrics cameras) are
  left out. 228 in ME1 (162 imported `ANIMCUTSCENE_*`).
- **Camera places**: each shot's camera group at the shot's middle: an imported cutscene's boom root, else its move track's place,
  else the camera actor's placed location.
- **The place in play**: the trigger's or use's originator, the player group's place (never the origin), the people the scene binds
  as placed in the level (never the origin). A shot is **far** when its camera is more than 30 m (`FAR_M`, ME1's
  `worldRemoteShotM`) from all of them.
- **Kinds**, first match: **transition** (a ride, a drop, a door, an arrival, a flyby by name, or a streaming change, a teleport or
  a vehicle after it with no lines), **remote footage** (far shots fill 60% of the cut time), **story** (lines: subtitle keys,
  FaceFX keys with audio, a `*_vo` sound track, a `FaceOnlyVO`; or a plot transition, a conversation, the party, an autosave, a
  codex entry after it), **flavour** (none of those: an enemy's entrance, `enemyEntrance`, an effect, a look at the place).
- **Shows**: `footage elsewhere` (remote footage), `Shepard, animated` (the player's group has animation keys: Shepard's authored
  animation plays on his body, the owner's rule of research/76), `the place in play`.

### Results (ME1, 2026-11-22)

| Kind | Cutscenes | Seconds | Imported | Shepard animated | Carry story | Enemy entrance |
|---|---|---|---|---|---|---|
| story | 102 | 2190 | 73 | 69 | 102 | 40 |
| transition | 73 | 642 | 68 | 4 | 3 | 5 |
| flavour | 40 | 572 | 9 | 9 | 7 | 7 |
| remote footage | 13 | 492 | 12 | 5 | 11 | 4 |
| all | 228 | 3896 | 162 | 87 | 123 | 56 |

How they start (an event within 10 actions): a remote event 147 (the level's script), a trigger 26, the level's load 18, a use 11,
the player's input 5, a conversation 3, none found 26, a console hook only (a test) 7.

Examples by name (the longest of each kind):

- **Remote footage** (13): the ending's bridge shots (`ANIMCUTSCENE_END_80_C_Uplink`, `END_70_C_Attack_Evil_[5-7]`,
  `END_70_C_Good_[9-10]`, `END_90_SovereignGood_Joker`), the Normandy's escape from the Citadel (`ANIMCUTSCENE_sta_30_escape`),
  Ilos's attack on the Citadel (`LOS_40_J_Attack_SEQ_06`), the opening's flyby (`GLO_00_A_OpeningSEQ01`, `openingSEQ04`), Noveria's
  flyby (`ICE_20_A_FlyBy`), Feros's timber (`WAR_50_G_Timber`). 11 of 13 carry story.
- **Transition** (73): the planets' flybys and departures (`WAR_20_Y_FlyBy2`, `LOS_10_A_FlyBy_SEQ01`, `ICE_20_I_FlyBy2`,
  `WAR_20_Z_Departure`, `STA_30_F_Docking`, `STA_30_Departure`), Eden Prime's tram (`train.SeqAct_Interp_1`), Therum's dropship
  (`HopperIntro.CD_Troop_Drop_Cutscene`: named for the drop, and an enemy entrance).
- **Story** (102): the comm room's transmission (`ANIMCUTSCENE_GLO_00_B_Sovereign`), the beacon (`PRO_20_C_Artifact_male`), Ashley's
  introduction (`PRO_10_F_Ashley`), the ambush (`PRO_10_D_Ambush`), the rachni queen (`Ice_60_D_Queen`), Therum's collapse
  (`LAV_70_H_Collapse`), the endings.
- **Flavour** (40), the enemy entrances among them: Feros's geth (`GethIntro`, `BIOA_WAR20_02a_DSG`, 9.4 s, a trigger), its
  varren (`Varren_Intro`, `BIOA_WAR20_11a_DSG`, 6.9 s), the tower's geth (`Setup_Tower_Geth`), Virmire's geth ship (`Geth_Ship`,
  `BIOA_JUG80_09_DSG`, 39.9 s), the beacon on Virmire (`REF_ANIMCUTSCENE_JUG70_Beacon`); the rest are the galaxy map's camera
  switches, the UI world's and Eden Prime's tram's first part.

**The heuristics' limits.** The place in play is unknown for cutscenes in their own streamed `*_CIN` levels with no trigger and
nobody placed outside the cutscene (the drop's flybys `PRO_10_A_Flyby1-3` have no camera place the scan can read: no remote share);
the in-game measure (`StepFootage` below) is the authority. Lines are a lower bound for cutscenes whose voice is in a sound track
without the `_vo` title.

### The sequels, a first pass with ME1's rules (not yet tuned)

The same scanner and classifier over ME2 (`--game LE2`, 44 s) and ME3 (`--game LE3`, 72 s), outputs in `scratch/cutscene/le2`,
`le3`:

| Game | Cutscenes | Imported | story | transition | flavour | remote footage | Shepard animated | with lines | console only |
|---|---|---|---|---|---|---|---|---|---|
| ME2 | 514 | 249 | 201 | 88 | 194 | 31 | 207 | 135 | 52 |
| ME3 | 988 | 128 | 316 | 211 | 445 | 16 | 39 | 118 | 220 |

Not to plan on yet: the sequels bind Shepard and speak lines differently (`m_nmFindActor`, `SFXSeqEvt_*` events, Wwise events
for VO), so "Shepard animated" (39 on ME3) and "lines" are undercounted, and ME3's 220 console-only matinees are test hooks or
starts the 10-action search misses. The rules need a per-game adapter (the player group's `m_nmFindActor` = `Player`, the sequels'
VO track classes) before these counts mean what ME1's do.

### Matched against the 21 moments

`tools/conversation-sweep.py moments` lists the 21 level matinees that walk Shepard outside imported cutscenes (research/69 "The
scripted walks, named"), all outside the imported cutscenes and all with a director group. The moments are first-person material
by design (the view held at the player's place, research/69 "A moment in the world"); this census adds the imported cutscenes and
the matinees that take the camera without walking Shepard.

## 2. The transmission is filmed in the comm room (the owner's question 2)

The root positions settle it: `ANIMCUTSCENE_GLO_00_B_Sovereign` (96.7 s, `Meet_Captain_in_Comm_Room`, `BIOA_NOR10_04_DS1`) films
the **comm room** itself. Its cameras' booms stand at (-5186, 17117, -36124) and nearby, 4-7 m from Anderson's placed place
(-5294, 17526, -36197); Anderson's, Nihlus's and Shepard's animations put them in the room too. The carnage on Eden Prime is
**pre-rendered video**: four `BioSeqAct_Movie` actions (`FirstMovie` ... `FourthMovie`, `FireStatic`, `FireReverse`, fired by the
matinee's event track) play Bink movies on the comm room's view-screen meshes (`InterpActor_2` ... `_11`, mesh `ViewScreen`, moved
in and out by the matinee). So the transmission can be watched in first person, in the room, with Anderson and Nihlus beside the
player: what it shows is a screen in the room.

**What FPC9's "403 m" was.** The remote rule measured the game's camera against Shepard's pawn and the player's drawn eyes;
in run3 both stood at the level's origin (the view had followed the parked Shepard into the sky), and the comm room is 403 m from
the origin (|(-5186, 17117, -36124)| = 40,300 units). Ashley's "1433 m" is the same: her cutscene's cameras stand 11-60 m from
where the player triggers it, 1,422 m from the origin. With the parking fix (ef2bddda) the view stays in the room, and the camera
rule no longer calls the transmission remote.

**Run A (fake headset, 2026-11-22 14:58-15:12, session `%LOCALAPPDATA%\MEVR\sessions\2026-11-22_14-58-28-cut1-a`; FPC9's route:
`conversation-launch.ps1 nor10_comm_room -World on -NoFire`, then `conversation-from-save.ps1 -NoLoad -Action
Meet_Captain_in_Comm_Room.BioSeqAct_StartConversation_1 -Class BioSeqAct_StartConversation -Pace full -Stances -PlayOut`):**

- The transmission held in first person in the comm room (`moment: the script parked Shepard at the level's origin (403 m from
  the player): a parking place, the view stays where the player stands`); no remote shot in its 97 s.
- **Bug: the walk-along rule paused it for 120 s** (`moment: walk along: the walk pauses (the player is 114.7 m behind Shepard,
  2 beside him)` ... `the walk goes on (120 s paused: worldWalkAlongMaxS)`): Anderson and Nihlus, parked at the origin with him,
  counted as walking beside him. Fixed: `StepWalkAlongTick` stands down while Shepard is parked (`gMoment.parked`).
- **Shepard's authored body stood in the room** 3-4 m in front of the player, played by the cutscene, its head the first-person
  hidden head's wireframe (snapshot `2026-11-22_15-06-17-443-left.png`): research/76's rule broken. The body follower may slide
  the body at most `bodyMoveMaxM` (0.75 m) and the cutscene's root motion puts it metres away. Fixed: `StepAwayBody` hides his pawn
  while his drawn head (`HeadOf`) stands more than 1 m (flat) from the player's drawn eyes for 0.2 s; the moment's end (or his body
  back within 0.6 m for 0.5 s) shows it again. The cost: the player's own arms are that same mesh, so they are gone while it is
  hidden (for the transmission's 97 s). (Run B: the snapshot after.)
- Ashley's introduction: its first shot (Cam0Boom at (-28131, 140587), Ashley running far down the path) is 57 m from the player,
  so the remote rule sent the whole cutscene to the 3D screen at 0.3 s (`moment: the game's camera films a place -1.0 m from
  Shepard and 56.7 m from the player ... a remote shot`); the footage measure then ran it at half rate for its far shots only
  (24.2 s, then 1.7 s at 32 m) and at full rate for its near ones.

## 3. The treatments per kind (options for the owner; none is a default)

### A. The 3D screen (today's default for remote shots and for every cutscene with first-person scenes off)

What it costs: nothing new. What it loses: presence. Fits remote footage (13) and transitions (73: flybys, departures, the
dropship), where nothing of the player's place is in the picture.

### B. A window in the room

Real-time footage rendered by two scene captures (a stereo pair, `game/SceneCaptureRig`, the galaxy map's window: research/51
section 8.1) from the director's camera onto a screen panel standing in the first-person room, the player's own view rendered as
usual around it. Only for remote footage: for a cutscene filmed where the player stands (the transmission, Ashley's) there is
nothing to put in a window, the player can watch it in place (C or first person).

- **Cost, from the measures we have** (not measured on a cutscene): a capture of the same scene at 1024 px adds ~0.5 ms of render
  thread at a light spot (research/39 section 12, the scope); the Mako cockpit's two 512x288 captures were net free there because the
  cabin hid the world (research/47); the galaxy map's pair renders the map's small scene. A remote cutscene's set is a whole level
  chunk: two extra scene renders at ~1/4 of an eye's pixels each, guessed +2-4 ms render thread and +1-2 ms GPU while it plays,
  on top of the room.
- **Not prototyped**: the comm room's transmission is not remote footage (section 2), so the one cheap case the brief named has
  nothing to window; the real remote footage (the endings, the escape, the flybys) streams its own `*_CIN` level whose lighting and
  visibility the room's level would share. The design: `game/SceneCaptureRig` pointed each tick at the game's POV during a remote
  shot (`StepFootage`'s camera), the screen placed like the cinema screen (`PlacePanel`) but in the held first-person view
  (`ConversationWorld`'s moment view kept instead of `DeclineRemote`), the captures' targets drawn by `plugin/GalaxyHologram`'s window
  code (its disc or a rectangle).

### C. Skipped with its effects kept

How the game's own skip works (SFXGame, read with `conversation-scan --script grep:Skip --only SFXGame`):

- `BioSeqAct_BioToggleCinematicMode.Activated` (the cinematic mode on) writes `BioWorldInfo.m_bCinematicSkip = false`,
  `m_bDisableCinematicSkip = bDisableCinematicSkip` (the action's own property), `m_sCinematicSkipEvent = sSkipEvent`,
  `m_fCinematicStartTime`.
- `SFXGameModeCinematic.SkipCinematic` (exec, the player's skip button) refuses while `m_bDisableCinematicSkip` or before
  `CinematicSkipDelay`; else sets `m_bCinematicSkip` and calls the native `BioWorldInfo.TriggerCinematicSkippedEvent`.
- Some cutscenes forbid it: Therum's dropship (`HopperIntro.CD_Troop_Drop_Cutscene.BioSeqAct_BioToggleCinematicMode_0`:
  `bDisableCinematicSkip=True`).

What must still happen after a skipped cutscene (Ashley's, read from `BIOA_PRO10_05_DSG:StartCombat`): the sequence's `Completed`
output (the pike's art placeable shown, the music's plot transition 4893, the cinematic mode off, `SetActionState`,
`BioSeqAct_ChangeStrategy` "Ashley should fight", `re_Combat_Resume` for the geth of the previous chunk, a 9.5 s delay and Ashley's
walk to Shepard unless used); Therum's: the matinee's `Completed` (cinematic mode off, `ModifyPropertyPawn_1`: the dropped geth
made active, the black screen's end), then the music (4647), the autosave (`Autosave_GethArmatureDropScene`), the hopper codex
check (6164) and the teleports of the player and the squad to their places.

**The game's own skip does nothing to ME1's level cutscenes.** Run A called it on Ashley's introduction 13 s in (`mevr instances
SFXGame.SFXGameModeCinematic`, `mevr call 0 SkipCinematic`: "called"); the cutscene ran to its natural end (its cinematic mode
off at 15:11:42, 35.4 s after it began). The native (`ABioWorldInfo::execTriggerCinematicSkippedEvent` 0x140b8d7e0, a virtual
call, slot 0x8a8/8) fires the level's `BioSeqEvt_CinematicSkipped` events, and **no ME1 package has one** (the hands census's
class counts: 0, against 727 `BioSeqAct_BioToggleCinematicMode`). So a skip with its effects kept is ours to build: run the
matinee to its end so its own outputs fire (below, run B).

(Run B below: our skip in the game.)

### D. A live encounter (Ashley's introduction)

What `ANIMCUTSCENE_PRO_10_F_Ashley` (35.4 s, the remote event `AshleyCombat` from `BioTriggerVolume_3` of `AshleyIntro`) does to
its actors: Ashley (`BioPawn_2`, `pro10_ash`), two geth (`BioPawn_4`, `_5`, `npch_ashleygeth_3`, `_1`) and Kaidan are the level's
own pawns, animated by the cutscene and left at their animations' last places; two drones (`BioPawn_1`, `_3`,
`ashcutscene_drone1`, `_2`) and the farmer on the pike (`BioPawn_6`, `pro20_m_farmer01`; `SkeletalMeshActor_6`, `cut_gethpike`)
are the cutscene's own, the drones shot down in it (`droneDeath`: a crust effect) and Ashley's squadmate killed. After it the level
runs the fight with the game's AI ("Ashley should fight", the geth resumed). So the live encounter is mostly the skip (C) plus a
staging of its start: Ashley and the two geth placed at their animations' end places (their `rootTo`), the drones and the dead
farmer as the cutscene leaves them (the pike's art placeable shown by `Completed`), the player arriving on foot. What is lost: the
drones' chase and her squadmate's death on screen. (Prototype: see "What is not built".)

## 4. The footage at half rate (built)

**What.** A remote shot on the 3D cinema screen shows each game frame twice, like a transmission: the picture on the screen changes
at half the game's rate while the headset's rate, the screen's place in the room and the backdrop keep theirs; conversations and
the rest of a cutscene as before. `[Cinematics] remoteRate = half | full` (half by default, the owner's request), in the shared
settings file.

**How.**

1. The mod measures every tick in the cinematic mode, whatever `[Cinematics] conversations` says (ME1 `game/ConversationWorld`
   `StepFootage`, the sequels `game/SequelConversationWorld` `StepFootage`): the game's camera (`Camera.CameraCache.POV`) against
   Shepard's pawn (not while parked at the level's origin) and the player's last place on foot; past `worldRemoteShotM` (30 m) from
   both for 0.3 s it is a remote shot, back near either it ends at once (per shot). Logs `footage: the game's camera films a place N m
   ...`, `footage: the remote shot ends after S s`.
2. It tells the host in a spare byte of the state it already publishes on foot (`vr::conversation_world::State::holdPad[2]`,
   "footage", with `active` 0; size unchanged: an older mod sends 0, an older host ignores it). The host reads it with
   `vr::conversation_world::Footage()`.
3. Each renderer calls the common seam `MevrSeams::FootageSources(context, &left, &right, frameSerial, screenUp)` just before it
   copies the stereo pair into the eye images (LE1 `xr_session.cpp CopyStereoPassCaptureToEyes`, with the pair's count; ME2 and ME3
   `me2_xr.cpp` with `capSeq`). `plugin/FootageHold` keeps held copies of the two sources (same shape as the sources, made on
   demand) and, while the screen shows a remote shot with `remoteRate = half`, refreshes them from the first present and then every
   second new frame (`vr::cine_screen::FootageHold`, unit-tested in `tests/Main.cpp TestCineScreen`) and hands them to the copy in
   place of the live sources. Logs `footage: a remote shot on the 3D screen: shown at half the game's rate`, and at its end the
   presents, frames shown and frames held over; snapshot `"cineScreen"."footage"`.
4. Test without a remote shot: `mevr convo footage on` (every frame of the cinematic mode counts as one), `off`, `auto`.

Why a hold and not Halcyon's `cineFpsCap`: the cap halves the game's own frame rate (the whole frame paced to two display periods),
which the owner measured as CPU frame time and judder in 2026-11-06 (`[Cinematics] fullRate` exists because of it); the hold keeps
the game and the headset at their rate and halves only what the screen shows.

**Measured on the fake headset (run A).** Every remote shot of the run went to the half rate, each span logged: the game's opening
over the Normandy (`NOR10_13_LAY SeqAct_Interp_1`, 407 m: 2712 presents, 1356 frames shown, 1356 held over, 0 presents without a
new frame), the relay flyby (`GLO_00_A_OpeningSEQ*`, 1078 m), the drop's flyby over Eden Prime (1160 m, 7.7 s: 927 presents, 464
shown, 463 held), Ashley's far shots (57 m: 3378, 1689, 1689). Snapshots of the held picture: `2026-11-22_15-01-55-577-quad0.png`
(Jupiter and the relay), `2026-11-22_15-09-51-389-left.png` (the Normandy over Eden Prime on the screen); the snapshot's
`"cineScreen"."footage"` block counts them. `tools/perf-probe.ps1 -Seconds 6 -Tag footage` during the first span
(`perf\2026-11-22_15-01-37-footage-probe.json`): 834 headset frames in 6 s (the fake headset's 138 fps, as without it), Halcyon's
hold before `xrBeginFrame` 0.00 ms (no pacing: the headset's rate is untouched), "Halcyon copies and layers" 0.26 ms median, 0.57
p90; the game thread sets the pace (3.39 ms). The two `CopyResource` of a refresh are inside that copies row.

## 5. Questions for the owner

1. **The comm room's transmission**: it is filmed in the comm room, so it can be watched in place in first person (the footage on
   the room's screens, Shepard's body hidden while the cutscene plays it elsewhere, which also hides the player's arms for those
   97 s). Keep that (recommended: it is what "viewed in game" asks for), or send it to the 3D screen like a remote shot?
2. **Remote footage (13 in ME1)**: the 3D screen at half rate (today, recommended), or the window in the room (two scene captures,
   guessed +2-4 ms render thread while one plays; not prototyped)?
3. **Flavour (40, the enemy entrances among them)**: play them (today), or skip them with their effects kept (our fast-forward: the
   game's own skip does nothing in ME1)? Recommended: skip the enemy entrances with no lines and no story after them, behind
   `[Cinematics] skipFlavour`, after the owner sees one skipped.
4. **Ashley's introduction**: the 3D screen (today), first person, or the live encounter (her fight already runs under the game's
   AI after the cutscene; skipping it loses the drones' chase and her squadmate's death)? Recommended: try the skip as the
   prototype of the live encounter on one save before deciding.
5. **The half rate's scope**: remote shots only (built), or also the transitions (flybys are remote anyway) and nothing else?

## Log

- 2026-11-22: the scanner's new fields, `tools/cutscene-census.py`, the census; the half rate built (ME1, ME2, ME3 hosts and mods).

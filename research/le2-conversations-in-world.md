<!-- SPDX-License-Identifier: MIT -->
# ME2 conversations in the world, first person: ME1's rules on the sequels' module (2026-11-19)

**Why.** The owner, 2026-11-19: "We need to bring the first person dialogue option into me2 and me3 ... One of the big
changes from me1 is that there are a lot of dynamic scenes where we have walking movement in the dialogue. Like meeting
tali in me2 for the first time. Or the miranda scene where we meet her to discuss her plans. I think the rules we have in
me1 are possibly sufficient about these. We just need to make sure we stay on the same theme of a unified system, applied
to all 3 games." Then: "I know they were deferred and I'm changing priorities to make them a part of release." This
reverses docs/trilogy-plan.md rule 9's deferral (T49, ledger G36). The default stays ME1's: the 3D cinema screen;
first person is the experimental option `[Cinematics] conversations = world` (Comfort > Conversations > First person).

**What this note is.** The implementation guide for ME2 on the one module the sequels share,
`src/game/SequelConversationWorld.{hpp,cpp}` (another session's ME3 core slice, bff358d3 and its follow-ups, which the
owner called "not complete ... enough to view some scenes in VR"), and the record of what ME2's own data and code say. ME1's
`game/ConversationWorld.cpp` (8,000 lines) is not ported a second time: a rule the sequels need is called from the shared
core `core/vr/ConversationWorld` (cw::...), and a rule that exists only in ME1's file is moved there with a unit test when a
sequel needs it. Read [research/59](59-conversations-in-world.md) and [research/69](69-conversations-everywhere.md) first.

## 1. How ME2 moves people in a conversation (read from the packages)

Tools: `tools/conversation-scan` (C#) with `--game LE2`, which since this lane also records ME2's own start action, each
line matinee group's walking gestures and each move track's first/last key and path; outputs are game data and stay in
`scratch/` (gitignored).

```powershell
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o <private-build> -p:LexDir=<LegendaryExplorer> -p:BaseIntermediateOutputPath=<private-obj>
<private-build>/conversation-scan.exe "<ME2>\BioGame\CookedPCConsole" scratch\fpc\le2-scan.jsonl --game LE2
```

1857 packages, 62,966 records, 913 conversations (1,038 with the DLC copies), 1,041 starts. Findings:

1. **ME2 starts most staged conversations with its own action, `SFXSeqAct_StartConversation`** (560 of 1,041 starts;
   `BioSeqAct_StartConversation` 481). It has ME1's links (Conv, Owner, Stage) plus Node1..NodeN actor variables. The scan
   missed every one of them until this lane (Tali's meeting had "no start").
2. **People walk inside a line by gesture animations with root motion**, not by stage marks: `BioEvtSysTrackGesture`
   entries such as `WalktoNode_Forward`, `WalktoNode_90DegreeTurnRight`, `Wander_LongWalkEnter`, `Wander_LongWalkForward`,
   `DL_EnterWalk5p_Turn90R`, `DL_ExitTurn_90L_Walk5p`, `DL_WanderSouth/North/East/West`, `Wander_Pacing` (the scan's
   `walkGestures` per group: the actor's `m_nmFindActor` and the animations). 355 conversations have someone else walk by a
   gesture, **283 have the player (Shepard) walk by one**. ME1 has no such tracks (its conversations move people with the
   stage's marks, `SetPositionRotator`). Whether a given "Wander" gesture moves the pawn or only shifts weight is [verify]
   per animation (root motion is in the animation, not in the package's track data).
3. **Move tracks on actors exist too** (7,753 `InterpTrackMove` in 24,334 line matinees, most of them the cameras' booms:
   groups `Cam1`, `cam01`, `Camera` ...): actor groups (`joker_sit`, `edi`, `player`, `owner`, `wrex_sitting` ...) in about 3%
   of lines. `BioEvtSysTrackSwitchCamera` (the stage's cameras, ME1's way) is on 13,836 lines; a director track
   (`InterpGroupDirector`) on 4,885.
4. **The walking scenes the owner names start with a level matinee, not a line**: Tali's meeting at Freedom's Progress is
   `BioD_ProFre_201Tali` sequence `Tali_Conversation`: Shepard opens `SFXDoor_5` → a plot check ("Find Tali?") →
   `BioSeqAct_BioToggleCinematicMode` → **`ANIMCUTSCENE_ProFre_200_TaliReIntro`** (13.2 s; a director, two camera booms, and
   imported animation with a move track on every actor: `Tali_`, `PC_`/`HMF_PC_` (Shepard, male and female), `Miranda_`,
   `Jacob_`, `Leader_` (Prazza), two quarians) → cinematic mode off → two plot transitions → three `SeqAct_Teleport`s
   ("Teleport hench1", "hench2", "Teleport player to side", to `BioPathPoint_0..2`) → `SFXSeqAct_StartConversation_0`
   (`profre_tali_intro_d_dlg`, with a Stage and five nodes: the player, the owner, `hench_vixen`, `hench_leading` ...).
   The conversation itself (53 entries, 56 replies, 67 line matinees) has gesture walks on 8 lines (Prazza and Tali) and no
   actor move track. 214 level matinees in ME2 move Shepard this way (ME1: 21); 42 are EndGm1, 35 EndGm2, 18 the Normandy's
   cabins, 9 ProNor, 5 ProFre.
5. **The Miranda scene** "where we meet her to discuss her plans" is, by the data, one of two (the owner to confirm,
   question 1 of the lane's report): `procer_vixen_intro_d` (Lazarus station's shuttle bay, the first time Shepard meets
   Miranda in person: gesture walks on 8 of 50 lines, Shepard on 4, Miranda on 4, Wilson, Jacob; a black screen on one) or
   `norvx_starter_h` (Miranda's first conversation in her Normandy office, her role and the mission: Shepard walks by
   gesture on 6 of 55 lines, `WalktoNode_Forward`, `Wander_LongWalkEnter`; a stage). The owner's VR career (`VR_31`) is at
   Freedom's Progress, after Lazarus: neither is reachable from its saves without a new game or a later save; the older
   career (`John_12`) is on the Normandy (`Biop_Nor`), [verify] whether `norvx_starter_h` is still unplayed there.

**What maps to which of ME1's rules** (research/69):

| ME2 movement | ME1's rule | On the sequels' module |
|---|---|---|
| a level matinee that walks Shepard before the conversation (Tali's re-intro) | a moment (`worldMoments = view`: the script's Shepard walks hidden, the view stays the player's and joins him at rest) | **not yet**: plays on the 3D screen (cinematic mode 6 is a cutscene); question 2 |
| the teleports before the start ("Teleport player to side") | the game's fade to black always moves the player (`worldBlackMoves`); a teleport within the same space walked or carried | the opening rule (`cw::DecideOpening`): a mark within a walk is where the player stood, Shepard pinned there |
| a stage's placements at the start and per line | withheld at the source (`SetPositionRotator` pre-hook) and undone after the fact (`worldStay`) | undone after the fact (0.3-6 m in one camera update); the source hook's ME2 address is known (section 2), not hooked yet |
| Shepard's gesture walks in a line (283 conversations) | "the player is never moved by the game" | Shepard pinned on the player's place every camera update (`worldShepardStays`) |
| NPC gesture walks (Prazza, Tali, Miranda) | "the game's own authored animation must be kept" | kept: continuous moves under 30 units an update are the person's own |
| `SFXInterpTrackSetPlayerNearClipPlane` (127 lines), the director's per-shot near plane | `worldNearPlane` | **ported in this lane**: the on-foot plane written back after each camera update |
| the conversation camera's letterbox | `[NOLETTERBOX]` | cleared after each camera update (the ME3 slice) |
| depth of field | off while held, never around a load | `depth_of_field::Hold` (the ME3 slice's 3 s rule) |

## 2. ME2's natives for ME1's three hooks (Ghidra, LE2 project)

`tools/ghidra/decompile.ps1 -Game LE2 <rva>`; vtables from the spliced exe's `.rdata` (a local script over
`%LOCALAPPDATA%\MEVR\ghidra\bin\LE2-60AEEFA5\MassEffect2.exe`: a class's vtable starts where `ProcessEvent` (ME2 `0xD8D50`)
sits at +0x240). Numbers only; no code here.

| ME1 (LE1 RVA) | ME2 | How found | State |
|---|---|---|---|
| `UBioConversation::SetPositionRotator` `0xC862D0`, vtable slot 0x2C0 | the virtual at slot **0x2B8** of `UBioConversation` (`execSetPositionRotator` `0xB4A320` calls `*this + 0x2B8`) | the exec thunk from the natives dump (`natives-LE2-60AEEFA5.csv`) | slot known; the class vtable's address not pinned (the shape search over 1,610 vtables found candidates, none matching LE1's layout one slot earlier: [verify] by reading the class default object's vtable in the game, `mevr` console) |
| `ABioWorldInfo::InterruptConversation` `0xB60460`, slot 0x9F0 | the virtual at slot **0x8D0** of `ABioWorldInfo` (`execInterruptConversation` `0xB44BC0`) | the exec thunk | slot known; address [verify] the same way |
| `AActor::MoveWithInterpMoveTrack` `0x4B75F0`, Actor vtable +0x558 | **`0x6B9C50`**, Actor vtable +0x590 (LE1's first 32 bytes match once; already named `_guess` in the LE2 project) | byte pattern + 20 vtable slots | ready for a hook; the move track's `GetLocationAtTime` is slot **0x388** there (LE1 0x390), read from the same function |

`engine/ConversationHooks` installs nothing on ME2 yet (its LE2 RVAs are 0): the source hook is the next step of section 4
item 3, after the after-the-fact undo has been seen in the game.

## 3. What was built (lane FPC)

- `game/SequelConversationWorld` on ME2 (`MEVR_GAME_LE2`): its reader of the live conversation is ME1's
  (`SFXGame.BioWorldInfo.m_oCurrentConversation`, a `BioConversation`, in the conversation mode 5), the people are ME1's
  (`m_SpeakerList[].aSpeaker`, the owner, the speaker and listener now), the player `m_pConversationPlayer`; everything after
  the reader is ME3's code path. New on both sequels: ME1's near-plane rule. ReflectCheck rows in `CheckThespian`.
- Host: LE2 serves HostServices v33 `setConversationWorld` (ModLoader); `plugin/WorldUi`'s conversation hold is the
  sequels' already; the sticks are ME1's (the owner's answer: the left stick walks only with the wheel down, `cw::StickWalks`; the right stick turns about the drawn eyes, `[Comfort] turn`; the ME3 slice's right-stick wheel in `plugin/PadMerge` removed; it had been the owner's ME3
  request kept on ME2).
- ME2's renderer (`src/halcyon/le2`, `[MEVR]`): `me2_xr.cpp`'s cinematic decision treats a held conversation like the
  galaxy map's held cinematic (no flat panel, no 3D screen, no VR cine; `mevrConvoWorld`), and publishes it as a world view
  (arm IK, the body); `calcview_hook.cpp` holds the main view at the player's place in modes 5 and 6 while the mod holds a
  conversation (`MevrSeams::WorldViewHoldBegin`); `engine_probe.cpp` keeps first person's hides then (`WorldViewHeld` 1).
- Our menu: Comfort > Conversations offers First person on ME2 and ME3 (it wrote nothing there before); `world` is the
  key's value, as ME1's.

### 3.1 In the game (fake headset, 2026-11-19 23:36)

Stretch `20261119-233023-121-LE2-fpc` (`prep.ps1 -Holder FPC`, `launch.ps1`, `load.ps1 -Save
John_12_Soldier_190924_4ee650d\Save_0036.pcsav`: the older career on the Normandy's crew deck), then
`conversation-world.ps1 -Start fire:SFXGame.SFXSeqAct_StartConversation:Dialog_Samara.SFXSeqAct_StartConversation_0
-Walk 0.8` (the folder `convo-samara-*`: steer.txt, console.txt, lines.txt; snapshots `2026-11-19_23-36-*`, `23-37-*`):

1. Samara's starter (`normw_starter_h`) entered mode 5 and was held in the world: `[VRSTATE] gm 5 live alive -> 3D screen
   (MEVR)` for 0.43 s, then `-> VR` (the opening's settle; nothing publishes "a conversation is coming": FPD3's seam
   `ConversationWorldOrComing` is the cure), `[MEVR-HELDVIEW] ... first person's hides kept`, the letterbox cleared, depth of
   field off, the wheel's panel fixed in the room.
2. The director's near plane was 45 and 233 units in two shots; the on-foot plane (10) was written back about 900 times.
3. The left stick walked the player 0.98 m (`walked 98 units`); no speaker was moved by the stage (`0 undone`).
4. Switching the mode off mid-scene (`mevr convo world auto` with the file's 3D screen) put the scene on the 3D screen at once
   (`-> 3D screen (MEVR)`) and the held view ended: the option-off path is today's.
5. **Wrong:** the start was fired from the corridor, 10.4 m from Samara's mark behind a wall. The slice's opening sets
   `sightToMark = true` always, so it decided a walk-in and held the eyes where the player stood, facing a wall (the snapshot
   `2026-11-19_23-37-02-741-left.png`). ME1 asks the line of sight (`InSight`, three lines): this would have been a cut.
   Next: the opening's facts from `Engine.Actor.FastTrace`, as ME1's.
6. Not seen: the body (the eyes faced a wall), the wheel's picture, Tali's meeting (the VR career's autosave is after it; Save
   4 at the spaceport is before it, a mission's walk and fight away), the Miranda scene.

### 3.2 Tali's reintroduction (fake headset, 2026-11-20 00:02-00:09)

The owner's walking-scene check ("I meant tali on freedoms progress"). Stretch `20261120-000003-113-LE2-fpc-tali`, how it was
reached (script only, no save written): `load.ps1 -Save VR_31_Soldier_141126_336072f\Save_0004.pcsav` (the spaceport, same
mission), `god`, `mevr instances SFXGame.SFXPawn_PlayerSoldier` and `mevr setloc 0 -9600 16600 -12060` (8.5 m north of
`SFXDoor_5`: the level streamed `BioD_ProFre_201Tali` in and Shepard landed on its floor), then
`conversation-world.ps1 -Start fire:SFXGame.BioSeqAct_CancelHint:Tali_Conversation` (the first action after the door's
"Opened" event: the level's own chain runs from there, the cutscene, the plot transitions, the three teleports, the start).

1. First run (`convo-tali-*`): the cutscene played in mode 6 on the 3D screen, then the conversation began (mode 5) and the
   module **left it on the 3D screen as if a load had opened it** (the slice's rule: "not 3 s on foot just before"; the cutscene
   lasted 13 s). Held by hand (`mevr convo world on`), the snapshot `2026-11-20_00-05-27-140-left.png` shows the scene in first
   person in stereo: Tali an arm's length in front, Prazza with his rifle, two quarians behind, the room around (the near plane
   kept: 852 writes).
2. Fixed (`gOnlyScenesSinceFoot`: only the cinematic and conversation modes since the last stretch on foot is no load) and run
   again (`convo-tali2-000752`): `[VRSTATE] gm 6 -> 3D screen (MEVR)` for the cutscene, then `gm 5 -> VR` at once (no 3D-screen
   frame at the conversation's start: the early hold), the opening a cut to Shepard's mark ("where he stood isn't known" after
   the cutscene), the letterbox cleared, the director's 100-unit near plane replaced.
3. Not yet: the cutscene itself in first person (the owner's answer 2: ME1's moment rule for ME2's 214 level cutscenes that walk
   Shepard: not built), the body and the wheel's picture in a snapshot (the eyes looked level at Tali), the circle, the looks.

## 4. What is left, in order (each item for ME2 and ME3 alike; say what a game lacks)

**The owner's answers (2026-11-19, research/le3-conversations-in-world.md section 9: all (a), every game) set the order's
defaults:** ME1's sticks (the left stick walks only with the wheel down and steers it when up; the right stick turns: undo the
slice's swap in `plugin/PadMerge` and gate the module's walk on the wheel, ME1's `cw::StickWalks`); ME1's moment rule for
Shepard walked by a line or a level matinee (`worldMoments = view`, walk-along, `worldBlackMoves`), his walk withheld at the
source (ME3: FPD3's hooks; ME2: `0x6B9C50` and the `SetPositionRotator` slot) instead of the pin, never a guided walk; scenes
with no place for the player on the 3D screen from a generated presence table.

1. **ME2 in the game** (fake headset; `tools/le2-halcyon-run`): an ordinary standing conversation, then Tali's meeting from
   the VR career's autosave, with the option on and once off. Judge by snapshots of the eyes (`tools/snapshot.ps1`), not log
   lines: the body drawn, the eyes at the player's height, the wheel on the room panel, a clean return to gameplay.
2. **Looks at the player's eyes** (ME1's `worldLookEyes`, `StepEyes`): ME2's look-at chain is ME1's (`BioPawn.m_oLookAtData`,
   `SetLookAtTarget`, all in ME2's SDK); ME3 lacks `BioLookAt` (its own `SFXLookAt`?: [verify] FPD3's note). A shared rule
   `cw::LookTargetFor(...)` would take ME1's choice out of `game/ConversationWorld.cpp`.
3. **People kept at the source**: hook ME2's `SetPositionRotator` (slot 0x2B8; pin the address first) with
   `engine/ConversationHooks`'s existing pre-hook and its `KeepProvider`; the after-the-fact undo then counts zero, as on ME1.
4. **Walking to marks with the game's AI**: ME2 lacks ME1's `BioAiController.PushMoveToPoint`,
   `DoesGameModeAllowMovement` and `BioSeqData_MoveToPoint` (`tools/le2-name-audit.py`); ME2's own AI move is the next read
   (Ghidra: what `SFXSeqAct_MoveToPoint`-like Kismet actions call). Until then a mark is not walked to (people stay put).
   **The shared walk helper** (asked 2026-11-19 by the coordinator for this lane and lane EXIT; not started on this branch):
   ME1's walk lives in `game/ConversationWorld.cpp` (`StartAiWalk`, `WalkToMark`, `EndWalk`/`ReleaseAi`, `CanWalk`,
   `HasPosture`, the answer handler `OnAllowMovement`), bound to its `Stay` records and globals (`gStay`, `gC`, `gTearingDown`).
   The interface to extract it to, `game/AiWalk.{hpp,cpp}` with a per-game adapter:
   - `std::optional<Walk> Start(ue3::Object* pawn, ue3::Vector to, std::string& why)`: ME1's checks (a live Pawn, a
     BioAiController, not hidden, `HasPosture`), then the four holds raised for this walker only (the AI enable counters to 1,
     the mode's movement ban answered true for its controller, `SetDesiredSpeed(1)`, `m_bInGestures` cleared) and
     `PushMoveToPoint(vLoc, 10, walking, precision)`; `why` names the refusal (then the caller keeps the person put).
   - `Step(Walk&, double dt) -> Walking | Arrived | Stalled`: arrival within the move's tolerance + 15 units, a stall when it
     moved under 8 units in 2 s (ME1's `kAiArriveUnits`, `kAiStallS`).
   - `End(Walk&, char const* why)`: the move terminated (`BioSeqData_MoveToPoint.Terminate`), every hold given back by as much
     as it was raised, the gesture mode back unless the conversation is being torn down; idempotent.
   - Adapters: ME1 the names above; ME2 lacks the four ME1 names (above); ME3 per research/le3-conversations-in-world.md 2.6.
   ME1 must keep its behaviour: `game/ConversationWorld.cpp` then calls the helper, and its regression set
   (`tools/conversation-audit.ps1 -Canaries`, one launch under the run lock) runs once after the move.
5. **The circle and the squad's formation** (`cw::MakeCircle`, `cw::SquadFormation`): shared rules already; the facts
   (who speaks within 4 lines: `m_EntryList`/`m_ReplyList` exist on ME2) from the reader.
6. **Subtitle and wheel placement** (ME1's subtitle under the speaker, the wheel at the hand): the sequels fix the
   conversation's whole movie on one room panel today (the owner's ME3 request: "not static ... follows my head").
7. **Moments**: Tali's re-intro (section 1 item 4) is ME1's moment (`worldMoments = view`); `AuthoredMoment`'s move-track
   hook on ME2 is `0x6B9C50`. Needs the owner's answer to question 2 before it becomes a default for 214 matinees.
8. **The rest of ME1's walking scenes**: walk-along (`worldWalkAlong`), the game's black moving the player
   (`worldBlackMoves`), rides (`RideBase`, `Actor.Base`), seats (`StepSeat`), eye height over his floor.

## 6. Lane FPC2 (2026-11-20): at the source, moments, the presence table, the floor marker

The brief's items 1, 2, 3 and 5, built on both sequels on the one module; checked in the game on ME2 (fake headset), not yet on
ME3 (section 6.7). Numbers only from the decompiler; no code quoted.

### 6.1 The placements at the source (item 1)

**ME2's natives, found** (the live objects' vtables read in the game: `mevr convo vtables`, a probe in the sequels' console that
prints a live object's vtable slot as an exe offset, whether .pdata calls it a function start, and its first bytes):

| What | ME2 RVA | How | Pattern (offset 0) |
|---|---|---|---|
| `UBioConversation::SetPositionRotator` (LE1 0xC862D0) | **0xA2D180** | the live conversation's vtable 0x1252488, slot 0x2B8 (the class's own vtable 0x1252840, stored by its InternalConstructor 0xA29410, holds `_purecall` there: an offline search through the class registration finds the wrong vtable); decompiled: (conversation, actor, FVector*, FRotator*), a pawn stopped, moved only for a place that is not zero, dropped to the floor, turned: LE1's shape | `48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 48 8D 6C 24 A9 48 81 EC 90 00 00 00` |
| `ABioWorldInfo::InterruptConversation` (LE1 0xB60460) | **0xB06390** | the live BioWorldInfo's vtable 0x1292CA8, slot 0x8D0 | `48 89 5C 24 08 57 48 83 EC 20 48 8B D9 48 8B FA 48 8B 89 4C` (LE1's first 16 bytes) |
| `AActor::MoveWithInterpMoveTrack` (LE1 0x4B75F0) | **0x6B9C50** | LE1's first 16 bytes, unique; the track's `GetLocationAtTime` at vtable +0x388 | `48 8B C4 55 53 56 57 41 56 41 57 48 8D A8 58 FE` |

ME3's (research/le3-conversations-in-world.md section 3) are pinned the same way: the controller's `SetPositionRotator` 0xA29DF0
(five arguments, a null controller from two interp tracks' per-key placements) and `MoveWithInterpMoveTrack` 0x6BAFF0 (+0x398).
ME3's interruption is the manager's four-argument `InterruptAmbientConversations`: not hooked (nothing flows on ME3 yet).

`engine/ConversationHooks` (one file, per-game typedefs): the placement hook no longer needs the interruption's address; the move
track's place slot is per game (`kTrackPlaceSlot`); `MoveTrackEnd` (new) asks a track where its walk ends (its position curve's
last key, `Engine.InterpTrackMove.PosTrack.Points[].InVal`, then `MoveTrackPlace` at that time).

`game/SequelConversationWorld` answers both questions (`KeepAtSource`, `OnMoveTrack`): after the opening the stage never places
Shepard nor the people kept (the facing still applied: the game's own zero-place path), a track never moves Shepard (ME1's
`trackHeld`), and every actor a track moves is noted so the after-the-fact undo leaves its authored walk alone (ME1's
`trackWalks`); `cw::Insists` from the core replaced the slice's copy. The pin and the undo stay as the fallback, counted apart in
the conversation's end line (`at the source: Shepard's placements N, people's N, Shepard's track moves N; ... put back N times
after the fact`). What only the fallback covers: ME2's gesture walks' root motion [verify which conversations still count there].

**Mod.cpp:** on ME2 the sequels' module owns the hooks and their providers; ME1's `ConversationWorld`, `ConversationFlow` and
`AuthoredMoment` no longer tick on ME2 (their handles are ME1's, `ue3` without `kEveryGame`; ME1's module published its armed
state after the sequels' every tick, and would have set the move track's provider to ME1's). ME1's `InWorld`, `BodyAway` and
`MomentViewOn` answer with the sequels' module on ME2 and ME3, so arm IK runs in a held conversation's frame and the body follows
the player (ArmIk.cpp's gate asked ME1's `InWorld`, false on the sequels until now).

### 6.2 Moments: the level cutscenes that walk Shepard (item 2)

ME1's rule (`worldMoments = view`), in the sequels' module (`TickMoment`): in the cinematic mode, once a matinee's move track walks
Shepard's pawn (the move-track hook notes it; `cw::StepProvisional`: wait for a track while the game's camera is still the
player's, a quarter of a second once a camera of the scene's own has the view, at most 6 s), the script's Shepard walks as
authored (nothing withheld: the level counts on where it puts him) and the view stays the player's where the player stood:
head-tracked, both eyes, ME1's sticks (the left walks inside 4 m of Shepard's place, the right turns about the eyes), his pawn
hidden while the view stands more than 0.6 m from it, the body the player's (`BodyAway`). At the end the view joins him (a dip from
black, `cw::State::cut`, when farther than 1.5 m: ME1's opening limit), and its place is the place on foot for the conversation
that follows (its opening judges from there). Left to the 3D screen by rule: no track of Shepard's (`mevr convo world`'s "without
a track of Shepard's"), his pawn hidden by the script (no place for the player), a cutscene not begun from the player's own view
(around a load, a movie, a screen). The host: the armed bit covers the cinematic mode (`MevrSeams::ConversationWorldOrComing`;
ME2's `me2_xr.cpp` mode 6 through it, `[MEVR]`), and the sequels' `TransitionFadeLayer` dips on the state's `cut` as LE1's does.

**Tali's reintroduction, in the game** (fake headset, 2026-11-20 01:16-01:28, stretch `20261120-011558-816-LE2-fpc2-tali`;
`load.ps1 -Save VR_31_Soldier_141126_336072f\Save_0004.pcsav`, `god`, `mevr setloc` 8.5 m north of `SFXDoor_5` to stream
`BioD_ProFre_201Tali` in, then a second `mevr setloc 0 -9600 15250 -12060` just inside the room, `conversation-world.ps1 -Start
fire:SFXGame.BioSeqAct_CancelHint:Tali_Conversation`):

1. `[VRSTATE] gm 6 live alive -> VR` from the cutscene's first frame (no 3D-screen frame), `moment N: a matinee's move track walks
   Shepard 0.0 s into the cutscene: held in first person`; snapshots `2026-11-20_01-27-09` to `01-27-17` show the scene in stereo
   from the player's place in the room: Miranda walking past, Tali, Prazza and the quarians, Jacob with his gun.
2. **ME2's ANIMCUTSCENE parks Shepard's pawn at the world origin** for the cutscene (`mevr state` mid-cutscene: the pawn at (0, 0,
   0)); his part is played by the matinee's own `PC_`/`HMF_PC_` actor. So the moment's "apart" is the whole level: his pawn is
   hidden by the rule, nothing is drawn at the origin, and the script's three teleports put him at the conversation's place.
3. The moment ended `a conversation began after 13.2 s: the view joins Shepard 8.76 m away under a dip`; `transition fade: the world
   -> the world: from black over 0.35 s`; the conversation opened `stay` from the moment's place (`gm 5 -> VR`).
4. Not yet: a test that opens `SFXDoor_5` the way play does (the chain fired from its `CancelHint` leaves the door shut: from
   outside the view faced the closed door for 13 s, the first two runs); whether the stand-in `PC_` actor is drawn where the player
   stands (the snapshots show nobody at the player's place) [verify with a stance record].

**Counts (offline, the scans):** ME2 has 214 level matinees that move Shepard (lane FPC's scan) and ME3 100 that move him more than
1.5 m of the 910 that bind him (lane FPD3's): all of them are held by rule unless the run-time rules above say otherwise; nothing is
listed by hand. In the game this session: ME2, 3 moments held (Tali's re-intro three times), 0 to the screen. The per-cutscene
counts by reason come from `mevr convo world` (`moments N held, N without a track of Shepard's, N with his pawn hidden, N not from
the player's view`) in a sweep; no sweep ran.

### 6.3 Scenes with no place for the player: the presence table (item 3)

`tools/conversation-scan` records each line group's actors (`actors`: every track's `m_nmFindActor`), and reads ME3's
conversations with ME2's inspection (the plain scan, `--game LE3`, since this lane). `tools/conversation-presence.py --game LE2|LE3
<scans> --write` classifies every conversation and writes `src/core/vr/ConversationPresence.inc`: a conversation the game plays in
its conversation mode (a starting entry that is not ambient) none of whose lines acts on the player (no actor `Player`, no group
named for him) has no place for him. `cw::NoPlaceForPlayer(name, game)` (unit-tested) sends it to the 3D screen at its start
(`mevr convo world`'s count; log `none of its lines acts on the player (the presence table)`).

| | conversations | ambient only | played in the conversation mode | of which no place for the player |
|---|---|---|---|---|
| ME2 (CookedPCConsole and DLC) | 1,225 | 600 | 625 | **109** (the Illusive Man's calls, the squad's comm remarks, dossier videos, tutorials) |
| ME3 (CookedPCConsole and DLC) | 2,240 | 1,397 | 842 | **156** (the docking officer's `tempsf_citadel_docking_v`, Anderson's logs, the endings' radio) |

**Proposal for ME1 (not built):** the same criterion over ME1's scan would replace the curated `cw::IsSetPiece` table; ME1's
current table was chosen after its own criterion (camera share) and the owner's scene reviews, so the change needs their yes.

### 6.4 The floor marker (item 5)

`cw::StepMarker` (core, unit-tested, `TestFloorMarker`): in a first-person scene only, a need in the owner's order (the scene waits
for the player somewhere, a place the game's black screen would take him, where Shepard's scripted walk ends), fading in over
0.4 s, out over 0.5 s once the player stands within 0.3 m (back when he walks 0.6 m off) or the need passes. `cw::State` carries
it (`marker`, `markerNeed`, `markerAt` in tracking space, `markerAlpha`, `markerRadiusM`: host and mod deploy together), and
`plugin/SquadPlaceDraw` draws it in squad placement's own layer when the squad's arc is not up (all three hosts, no swapchain of its
own): a thin pale ring and a fainter inner one, a hair above the floor; snapshot `"squadPlace"."floorMarker"`. Sources built: the
walk's end in a moment, on the sequels (`TickMoment`) and on ME1 (`StepMomentMarker`; its own commit, landed 2026-11-20 after
lane FPC3 ran ME1's regression set with it: 16 scenes, no regression of its own, all 11 canaries caught, the marker logged in the
council walk at 8.4 m and the Spectre walk, the ring in snapshot `2026-11-20_02-18-06-160`). Log `convo: marker:`.
**Not built:** the "waits" source (which trigger or volume the script waits on) and the "black move" source (the teleport's place
before the black), on any game. **In the game:** on ME2's Tali the track's last key came back as (0, 0, 0) (the ANIMCUTSCENE's
pawn parked at the origin, item 6.2.2), refused by the marker's sanity check (`no walk's end, no marker`): no marker drawn. ME1's
walk with Anderson to the council is the check left (not run: ME1's regression set and the marker need one ME1 stretch).

### 6.5 What else changed

- The sequels' state's `cut` is a module-wide counter (`gCutSerial`): a Cut opening and a moment's join past 1.5 m dip.
- A held conversation's end leaves its place as the place on foot (gFoot, gFootPov), for a moment or an opening right after it.

### 6.6 What a snapshot of the conversation shows (open)

Tali's conversation in first person (snapshot `2026-11-20_01-27-20-617-left.png`): two dark shapes fill the bottom corners: the
inside of Shepard's own shoulders (the slice's eyes 8 units ahead and 4 above his head bone, `PlaceFromHead`). ME1's rule is
`StepEyeHeight` (item 44) and the first-person eye offset: port it next (the eyes at the player's height over his floor, ahead of
the collar).

### 6.7 Not done in this lane

ME3's checks (an ordinary Citadel conversation, a walking one, Joker seated, the docking officer to the screen) and an ME3 stretch;
looks at the player's eyes (ME2 `BioPawn.SetLookAtTarget`, ME3 `SFXModule_LookAt`); the circle and the squad's formation with
`game/AiWalk`; subtitle and wheel placement and `ConversationHandover`; walk-along (the matinee paused when the player falls
behind), the game's black moving the player, rides and seats on the sequels; the stance records and `scene_audit` rules on the
sequels; a canary per new rule.

## 7. Lane FPC3 (2026-11-20): the eyes, rides, the handover, ME3's fixtures

The brief's items 0 to 6 on both sequels; what was built, how to check it, what the game showed. Numbers only from the code and
the logs.

### 7.0 ME1's regression set with the floor marker (item 0)

FPC2's ME1 commit (1553434b, on this branch c453e66e: the floor marker where a scripted walk of Shepard ends) with ME1's set
(`tools/conversation-audit.ps1`, session `2026-11-20_02-08-40-audit`, the players' build `0.3.2+c453e66eb4`, before lane EXIT
landed): 16 scenes played from their saves (Kirrahe's from `squad-saves\John02_70` not played: the save is missing), every scene's
body measured where a wrist was in view, 2 findings (`face-off-you`: Benezia 89 degrees at line 53, Udina 77 at the ceremony's
opening: both known, research/69 item 38), 1 regression against the baseline (`lav70_asariscientist_dlg`: faces off the eyes, median
13 to 23 degrees; lane EXIT's long run showed the same Liara verdict from a baseline written from short runs, with the exits off
too: not the marker's). **The marker in the game:** `convo: marker: moment: Shepard's walk ends there ..., 8.40 m from the player`
in the walk with Anderson to the council (`SarenCouncil.SeqAct_Interp_0`), and 24.04 m in the Spectre ceremony's walk
(`PlayerBecomesSpectre.SeqAct_Interp_2`), one marker each; the snapshot `2026-11-20_02-18-06-160-left.png` shows the thin pale ring
on the walkway ahead of the player, Anderson beyond it; at 02-18-15 (the player at the walkway's end beside Anderson) no ring.
The host drew it in squad placement's layer (`squad place: last 10 s: 191 frames drawn`). The snapshots' JSON carries no
`squadPlace` block (no host feeds `squad_place_draw::StatusJson` to the test loop: section 6.4's "snapshot
"squadPlace"."floorMarker"" isn't wired). **The canaries** (`conversation-audit.ps1 -Canaries`, after lane EXIT landed: main
9e93a920 merged, the players' build `0.3.2+bd33ccc2a1`, sessions `2026-11-20_02-31-02-canary-*` to `02-56-19-canary-popped-out`):
all 11 broken runs caught, each by its own rule (body left at the mark; the empty chamber by `expect`; no hands; the five of
Opold's game; the view scaled about the pivot by `eye-height`/`opening-off-mark`; the matinee's fade by `dark-view`/`eye-flat`;
EXIT's popped-out by `vanished-in-view`); exit 0.

### 7.1 The eyes (item 1)

**The cause of 6.6.** The slice held the view at `PlaceFromHead`: Shepard's head bone (the pawn's mesh, bone `Head`) plus 8 units
along his facing and 4 up. The arm IK's own measure on foot (`arm IK: first person camera vs Shepard's head bone`, every 5 s in
first person, the headset at the recenter point) on ME2 is about **24 forward, 13 up** (LE2 runs of 2026-11-14, lanes B to F, the
fake headset with no floor lock: `forward 23.7..25.5, up 12.8..13.5`; with the floor lock driven by a replay, 2026-11-20, `forward
28.8, up 25.3`): the conversation's eyes sat about 16 units back and 9 low against first person on foot, inside the collar.
ME1's constant is the same measure on ME1 (`eyeFromHead` 8.9, 1.7, 29.3).

**The rule now (ME1's, `game/SequelConversationWorld`):**

1. **The opening's eyes** (ME1's `FinishOpening` / the view on foot): a Stay or WalkIn with a fresh view on foot (the place
   on foot known within 10 s, `gFootPov` valid) holds the eyes where the player had them on foot: `eyeOffset = foot POV -
   foot pawn`, the facing the foot view's yaw (never turned at the opening; the slice turned the player to the stage's facing).
   A Cut, or no fresh view on foot: his head bone at the mark plus the first-person eyes from it in the facing's yaw.
2. **The eyes from the head bone, learned** (`cw::NoteEyeFromHead`, core, unit-tested): on foot in mode 0, with the world mode
   wanted and the first-person camera the pawn's (`player::FloorLockSample().cameraOwned`), each tick the game's own camera
   (`CameraCache.POV`: the renderer adds the head's lean after it) against his animated head bone, in the POV's yaw frame, is a
   sample when the host's view offset (the lean from the recenter point) is under 5 units (the body follower slides the body
   with a lean) and inside the sanity box (forward and right within 60/30 units, up -45..60); the first sample is taken whole,
   later ones at a gain of 0.05. Fallback without a sample: ME2 (24, 0, 13); ME3 the slice's (8, 0, 4) until a measure (7.3).
   Log `conversation world: on foot the first-person eyes are F forward, R right, U up from Shepard's head bone (N samples ...)`
   at the first sample and every 60 s.
3. **The eyes' height** (`cw::EyeHeightStep`, core, unit-tested; ME1's `StepEyeHeight`, research/69 item 44): each tick after
   the opening, the host's drawn eye centre (`host_view.centreZ`: the held place plus the head's lean; the floor lock stands
   down in a held conversation, so it is the raw centre) is brought to Shepard's cylinder floor (`pin.z -
   CylinderComponent.CollisionHeight`) plus the player's live standing eye (`stageEyeM`, the floor lock's STAGE eye): 1 m/s in the
   opening's first 1.5 s, 0.3 m/s after, nothing within 1 cm, nothing without a standing eye (0.5..2.6 m). The step goes into
   `eyeOffset.z`. Log `conversation world: conversation N: the drawn eyes are X m over the floor under Shepard, the player's Y m:
   the view goes up|down by Z m`; the end line says where the eyes came from and how far their height was brought. The fake
   headset's STAGE eye is 1.7526 m (the null driver's), so it acts there too (since the replay drives the floor sample,
   2026-11-19).
4. ME1 keeps its own inline `StepEyeHeight` (the same numbers but its eye fallback `gFloorNow`); moving ME1 onto
   `cw::EyeHeightStep` is a no-op refactor left for an ME1 batch (its compiled code is untouched here).

**Check:** a snapshot of a held conversation's eyes (Tali's on ME2, an ME3 one): no dark shapes in the bottom corners; the
opening line's `the eyes from the view on foot (x, y, z from his pawn)` or `his head bone (...)`.

**In the game (fake headset, 2026-11-20 03:15-03:34; ME2 stretch `20261120-031526-824-LE2-fpc3`, ME3 `...-LE3-fpc3-le3`):**

1. **The "shoulders" of 6.6 were Shepard's own hands.** The runner's replays (`tools/steer-common.ps1`'s `Steer-Play`, every
   `conversation-world.ps1` run) hold the tracked hands up in view (`make-walk-recording.py --hands view`: 0.25 m ahead of the eyes,
   0.08 m under them, 0.09 m to each side), so arm IK draws Shepard's armoured fists in the bottom corners. Tali's conversation with
   the same replay (snapshot `2026-11-20_03-17-23-352-left.png`) shows them as FPC2's did; the same conversation with the hands at the
   chest (`--hands chest`, `2026-11-20_03-18-45-612-left.png`) has clear corners: Tali, Prazza, the quarians and the room; looking
   down 55 degrees (`2026-11-20_03-19-09-957-left.png`) shows the carbon-weave forearms and gloves that filled the corners. A check
   of the eyes needs `--hands chest` (or no replay).
2. **ME2, Tali's reintroduction** (the moment, then the conversation): `opening stay ... the eyes from the view on foot (0, -35, 85
   from his pawn)`, held at (-9619, 14809, -11972) against the slice's (-9621, 14835, -11979): 26 units further forward, 7 up; the
   eye height brought 0.02 m. The learned eyes on foot: `29.4 forward, -2.2 right, 23.1 up` (1 sample at Freedom's Progress), then
   `16.7 forward, -0.6 right, 14.5 up` (145 samples on the Normandy).
3. **ME2, Samara's starter** (`normw_starter_h`, fired from the Normandy's corridor: a Cut 15.4 m away): `the eyes from his head
   bone (the eyes as learned on foot) (-4, -8, 78 from his pawn)`, `the drawn eyes are 1.66 m over the floor under Shepard, the
   player's 1.75 m: the view goes up by 0.09 m`. The view faced the observation window (his pawn's facing): ME1 faces the owner,
   now on the sequels too (commit "a Cut opening faces the conversation's owner"); with it the view turned to -13.9 degrees, toward
   Samara 2.9 m away, but **Samara was not drawn** (snapshot `2026-11-20_03-21-30-434-left.png`: the window and stars, nobody) [verify
   culling or hiding: the sequels have no `person-not-drawn` rule yet; ME1 reads `PrimitiveComponent.LastRenderTime`].
4. **ME3, the docking officer** (Save_0090 loads into it): `citprs_citadel_docking_v_D.citprs_citadel_docking_v_dlg` stayed on the
   3D screen **by the load rule, not the presence table**: the table has `tempsf_citadel_docking_v` but not this one, because every
   line's `Conversation` group names `Player` (his VO element and gesture tracks: Shepard speaks, off screen) though the scene is a
   comm call staged in a void (held by hand with `mevr convo world on`: `2026-11-20_03-29-24-446-left.png`, the officer seated in
   black space, the wheel below). The criterion "a line acts on the player" counts the player's own voice: ME3's video calls (`_v_`)
   need another rule (question 3 of the lane's report). Held by hand: `opening cut ... the eyes from his head bone (the game's
   measure) (10, 3, 79 from his pawn)`, height +0.09 m. ME3 never stood on foot in the run (the save loads into the call and our
   menu's first-run guide kept the input): no ME3 measure of the eyes from the head bone yet (the fallback stays the slice's 8, 0, 4
   until one).

### 7.2 Rides (item 4, part)

ME1's `RideBase` (research/69 item 42) on both sequels: each camera update before the pin, each conversation tick and each moment
tick, the pawn's `Engine.Actor.Base` and its place; while the same base moves 0.01..500 units since the last read (under 250 ms
apart), the delta moves the pin, the boundary's centre, where the scene wanted Shepard, the kept places of those whose base is
the same, and a moment's view (`gM.feet`, taken by `TickMoment`). The pin is the reason it matters on the sequels: it puts
Shepard back where the player stands each camera update, and on a lift that was where the ride began (the ME3 audit's row 23:
36 full ME3 conversations move a shuttle, car or lift). Logs `conversation world: what Shepard stands on moves (<base>, X m this
tick): the player rides with it`; the end line `the player rode X m with what Shepard stood on`. LE3 ReflectCheck row
`Engine.Actor.Base` added (ME2 and ME1 had one). Not seen in a ride yet.

### 7.3 The game's fade to black moves the player (item 4, part)

ME1's `worldBlackMoves` (research/69 items 40 and 41) in a held conversation on both sequels (`StepBlackMove`): the source hook
records every placement and track move of Shepard it withholds (`gC.sceneWants`, `sceneAsks`); a new one more than 1.5 m
(`cw::OpeningLimits{}.stayUnits`) from the pin, while the camera's fade is half black or more (`Engine.Camera.bEnableFading` and
`FadeAmount`, read after each camera update) or was within 1.5 s, moves the pin there (the camera update's pin then puts his pawn
there) under the host's dip (`++gCutSerial`). Curated walks keep the old rule (`cw::IsCuratedWalk` with `[Cinematics]
worldCuratedWalks`; none built in for the sequels). `[Cinematics] worldBlackMoves = 0` turns it off (ME1's key and default 1). A
step within 1.5 m stays where the player is (ME1 walks it by the simulated stick; the sequels have no steer). Log `conversation
world: conversation N: under the game's fade to black the scene wants Shepard X m away: the player goes with him under a dip`;
the end line counts the moves. **Not read yet:** the script's GUI black screen (ME2's `BioSeqAct_BlackScreen`, ME3's
`BioSFHandler_BlackScreen`, research/le3-conversations-in-world.md 5.4): a black that is only GUI moves nobody. Not seen in the
game (no fixture yet: a conversation whose stage moves Shepard under a fade).

### 7.4 The handover into a GUI screen (item 3, part)

ME1's research/69 item 38 rule on the sequels: `MevrSeams::WorldUiOwnsGui(mode)` (plugin/MenusLe2; ME2's `d3d_capture.cpp` and
ME3's `UpdatePresentationState` ask it for their GUI mode) answers true for the game's GUI mode while
`MevrSeams::ConversationHandover()` holds (the mod's "handing over" byte, 150 ms fresh; the mod publishes it for 300 ms after a
conversation shown in the world ends). Host only; not seen in the game (a conversation that ends into a shop or a GUI screen).

### 7.5 ME3's console for fixtures

`mevr instances <Package.Class> [text]`, `mevr activate <n> [input]` and `mevr setloc <n> X Y Z` (ME2's lines) on ME3 too, so
`tools/le2-halcyon-run/conversation-world.ps1 -Game LE3 -Start fire:SFXGame.SFXSeqAct_StartConversation:<text>` works there.

### 7.6 What the code says about the rest (items 3 to 5), for the next lane

1. **Looks at the player's eyes** (ME1's `StepEyes`, `worldLookEyes`): ME1 moves a look at Shepard to a `BioLookAtTarget` at
   the drawn eyes only while his body stands away from them (his head bone more than 0.5 m from the drawn eyes, flat: a walk-in
   by the view, a moment). On the sequels Shepard is kept on the pin, under the player's eyes, in every conversation (no walk-in
   by the view exists there): the stand-in would never switch on in a conversation. It matters only in moments, and ME2's
   ANIMCUTSCENEs park his pawn at the world origin and play a stand-in actor whose faces are the matinee's (ME1 found the same in
   its six moments: "nobody had a look-at target"). Port it with moments' walk-along, not before; ME2's names are ME1's
   (`BioPawn.m_oLookAtData`, `SetLookAtTarget`), ME3's `SFXModule_LookAt.ChangeTarget` (research/le3-conversations-in-world.md 2.4).
2. **Seats** (ME1's `StepSeat`): the pin is the obstacle. A Stay opening puts Shepard back where the player stood, so a stage
   placement onto a chair is withheld and the sit plays on the spot. The rule that fits ME1's: "the scene seats Shepard" makes the
   opening a Cut (his place is his seat), from a generated table (research/le3-conversations-in-world.md 5.3: the scan must record
   the gesture pose names per group; ME3 37 conversations seat Shepard); then `StepSeat` (the view follows his head down and up,
   no walking) on his skeleton's thresholds, which must be measured on ME2 and ME3 first (ME1's: standing head 0.70-0.82 m over his
   pawn's place, seated under 0.62).
3. **The game's black moving the player**: built for the camera's fade (7.3). Missing: the script's GUI black screen on the
   sequels (ME2's `BioSeqAct_BlackScreen`, ME1's route in game/AuthoredMoment; ME3's three routes ending in
   `BioSFHandler_BlackScreen`, research/le3-conversations-in-world.md 5.4), and in moments. Then the floor marker's "black move"
   source is where the black would take the player in a curated walk (the only place the player isn't moved).
4. **Walk-along** (ME1's `StepWalkAlong`): applies when the player follows the script's Shepard with companions; under the owner's
   current answer (a) for ME2's stand-in cutscenes the view stays where the player stood, so there is nothing to walk along with on
   ME2; ME3's moments that walk Shepard's real pawn are where it applies (research/le3-conversations-in-world.md 5.5's open
   point: pausing a conversation line's matinee may desync the line).
5. **The circle and the squad's formation** with `game/AiWalk` (ME2 `PrecisionMoveTo`, ME3 `MoveToSlot`): not started here.
6. **The floor marker's "waits" source**: the scene waits for the player at a trigger or volume; needs the level's script read (the
   scan's `waits` for each start) on all three games. Not started.

## 8. People leaving a scene on ME2 (lane EXIT2, 2026-11-20)

ME1's rule (research/conversation-exits.md: hold the script's removal of one of the scene's people while the player sees them,
walk them away with the game's AI, apply once out of sight) on the sequels, from the same module `game/ConversationExit`; the
whole guide, per game, is that note's section 9. What this module gave it: one accessor, `ScenePeople` (the reader's people of
the live conversation), and the cut counter's `DipFromBlack`/`CutCount`; the armed word on foot now carries `cut` (the host's
`FootCut`, a dip over a removal on foot). ME2's first fixture is Tali's reintroduction (section 3.2's route): at
`profre_tali_intro_d_dlg`'s end the level's `BioSeqAct_ModifyPropertyPawn_0` deactivates Tali, Prazza and two guards in the
clear; `tools/le2-halcyon-run/conversation-exit.ps1` reaches it by script (`mevr convo exit end` ends the conversation by the
world's own call so the script's end runs).

### 8.1 Lane EXIT3 (2026-11-20): ME2's walk is the Kismet's own; ME3 in the game

The guide is research/conversation-exits.md sections 11 (ME3) and 12 (ME2's walk). What this module's lanes should know:

- **ME2's AI walk** (`game/AiWalk`'s ME2 adapter, also what a circle or a mark walk on ME2 can use): `SFXAI_Core.MoveToGoal` to
  the level's navigation point nearest the point (the `MovingToGoal` state: a path, the AI's own pace, about 1.7-2 m/s in Tali's
  room), arrival when the state pops; `PrecisionMoveTo` (0.3 m/s) only without a goal. A navigation point "with a path" is
  asked with UE3's constraints first (`Goal_AtActor.AtActor`, `Path_TowardGoal.TowardGoal`, then `FindPathToward(goal, false,
  2000)`): without them every search fails.
- **ME3's people in a hub** are `SFXStuntActor`s (only the player is a pawn there): no AI walks them; the sequels' reader
  (`m_aSpeakerData`) lists only who has spoken, so the exit module also reads the controller's `m_pOwner`, `m_pSpeaker`,
  `m_pListener`, `m_aAllFoundActors` and `m_aExtraParticipants`.
- Seen once on ME3 (before lane FPC3 landed; not checked after): at a held conversation's end the view turned from the held yaw
  (0) to the pawn's own facing on foot, so people in view at the end were out of view a tick later (section 11, run 2).
- Test aids on ME3: `mevr convo exit skip` (SkipNode), `reply <n>` (QueueReply), `people` (bearing and sight of each person);
  the runner's `-StartInput`, `-HeadYaw` and its ME3 advance loop.

## 9. Lane FPC4 (2026-11-20): records from above, looks at the eyes, ME3 in the game, seats, walk-along, the marker's black move

What was built on both sequels, how to check it, what the game showed. Numbers only from the code and the logs.

### 9.1 The records from above and the drawn rules (items 2 and 7)

`game/SequelConversationWorld` writes ME1's stance records (research/69 "Stances from above"), the same JSON, so
`tools/scene_audit.py`'s rules and `tools/conversation-stance.py` (`--findings`, `--heads`, `--audit`, the sheets) judge the
sequels' scenes unchanged:

1. **Switches:** `mevr convo stances on|off|auto` (over `[Cinematics] worldStances`, 0 by default, ME1's key), `mevr convo stance
   [tag]` for one record now. With them on: `opening` 1.5 s after the place is taken, `after-dip` 0.5 s after a cut, `line` at each
   new entry, `moved` when someone of the scene moved a metre or turned 40 degrees (or the drawn eyes 0.75 m), `tick` every 2 s,
   `end`; a moment's `moment-begin`, `moment` every 1.5 s, `moment-end`. Files `%LOCALAPPDATA%\MEVR\stances\<stamp>-<number>-
   <scene>-<tag>.json`, log `conversation world: stance: <file> (<tag>)`.
2. **What a record holds** (ME1's fields, read on each game): `game` (LE2, LE3), the player's held place, the drawn eyes (the held
   frame's head), `bodyFromEyesM` (Shepard's drawn head bone from the eyes, flat), `hands` (arm IK's MeasureHands), `bodyDrawnAgoS`
   and each person's `drawnAgoS` (`PrimitiveComponent.LastRenderTime` against `WorldInfo.TimeSeconds`), `inSight` (head inside the
   head's view, 35 degrees each way, a clear `FastTrace` from the eyes, within 12 m), `nearPlane` (after the write-back), `face`
   (the head bone's X axis; `axesToAimDeg` gives all three axes' angles to where the look-at chain aims, the measure that names the
   face's axis on a skeleton: the one ME3 record with a chain had it hidden and aimed at the world's origin, no measure; [verify]
   the X axis on ME2's and ME3's skeletons before trusting `toYouDeg`), `gameLook` (each game's chain, 9.2), `others` (everyone shown within 20 m). No wall scan and no
   circle yet.
3. **The rules, unchanged and not forked:** `tools/scene_audit.py` groups records by game (a sequel's scene key is `LE2:<name>`,
   ME1's unchanged) and its tests (`tests/SceneAuditTests.py`) judge sequel-shaped records: a person in sight never drawn is
   `person-not-drawn`, the body in view undrawn `body-not-drawn`.
4. **The canary:** `mevr convo hide body|person on|off` (the sequels' broken runs, ME1's words) hides the player's body or the
   owner's mesh while a scene is held; `tools/le2-halcyon-run/conversation-world.ps1 -Stances -Hide person` must end with a
   `person-not-drawn` finding in its `findings.txt` (the runner also writes `--heads` and the sheets there). `-Hands view|chest`
   picks where the replayed hands are held (chest for the eyes' snapshots, view for the body's drawn check).

### 9.2 Looks at the player's drawn eyes (item 3)

ME1's `worldLookEyes` on both sequels (`EyesStep`; the core's `cw::EyesStandIn`, ME1's 50 units on and 35 off, unit-tested):
while Shepard's head as the scene animates it (`ShepardSceneHead`: arm IK's animated head when fresh, else the bone) stands that
far (flat) from where the player's eyes are drawn, a `SFXGame.BioLookAtTarget` (made once by `Actor.Spawn` on the controller, the
class default's `bStatic`/`bNoDelete` cleared for the call, kept as a `ue3::Kept`) stands at the drawn eyes and every look the
game aims at Shepard's pawn is moved to it at its own rank, given back when his head is with the eyes again or the scene ends.
Each game's chain is `game/SequelLook.inc`: ME2's is ME1's (`BioPawn.m_oLookAtData`: `m_oTarget`, `m_nRank`, `m_Controllers`;
`BioPawn.SetLookAtTarget`), ME3's a module (`Engine.Actor.Modules` holds an `SFXModule_LookAt`: `m_pTarget`, `m_nRank`,
`m_Controllers`; `ChangeTarget(Target, a_eTransition, nRank)`). `mevr convo eyes on|off|auto` (A/B), log `conversation world:
... eyes:`, the records' `eyesTarget` and each person's `gameLook.target` ("you" for the stand-in).
**Seen on ME3** (the embassies, 2026-11-20 04:36): with Shepard's head 0.51 m from the drawn eyes the stand-in came on and
`SFXStuntActor_4's look at Shepard (rank 99999) moved to the player's eyes` (the module's own target read back as the stand-in).
Pinned under the player (every opening on the sequels) his head stays within 0.1-0.2 m of the eyes and the stand-in rests, as
section 7.6 said: it acts when the player's own steps or lean take the eyes away from his body, and in moments.

### 9.3 ME3 in the game (item 1)

Stretch `20261120-041838-817-LE3-fpc4-le3` (fake headset, `prep.ps1 -Game LE3 -RendererPreview`, `load.ps1 -Save
John_12_Vanguard_021024_46e6e39\Save_0090.pcsav`; restored with 0 differences):

1. **The save loads into a conversation** (the rapid transit terminal: "Presidium Commons ... Embassies ... Hospital"), so
   `load.ps1` waits for gameplay and times out; the game is in mode 7. `mevr convo pick 2` took the cab to the embassies.
2. **Why `mevr thespian pick` was refused** (FPC3's question): not our menu's first-run guide (it never opened in either run: it
   opens on foot after the calibration's prompt) but the host's spoken-input lease, held only while the XR session has input
   focus; the fake headset's session never has it (the snapshot's `sessionFocused false`). The refusal now names it on the
   sequels (`thespian: another menu owns input (the host's spoken-input lease is not held: ...)`). The runner's inis mark the
   guide as shown anyway (`[Menu] controlsShown = 1`), and the conversations' test pick is `mevr convo pick <position>` (the
   wheel's own `SelectConversationEntry` on the location holding that reply, ME1's console word).
3. **ME3's hub characters are SFXStuntActors, not pawns**, and not on the world's pawn list (`mevr convo people` at the
   embassies: one pawn, Shepard, and 26 stunt actors). The module's people take them now (`IsPerson`, `PersonMesh` = their
   `BodyMesh`; a scan once a second as game/Hair's), and the ME3 reader no longer returned before the owner, speaker and listener
   when the speaker data was empty. Since the merge with lane EXIT3 the reader also takes the start's found actors
   (`m_aAllFoundActors`) and extra participants (`m_aExtraParticipants`), and is the one reading of ME3's scene people:
   `game/ConversationExit` takes it through `ScenePeople` (its own copy removed). **Consequence for item 4:** a stunt actor has no AI controller, so `game/AiWalk` can't walk
   ME3's hub people into a circle (their composition stays the authored one, research/le3-conversations-in-world.md 5.2).
4. **The eyes on foot are drawn 32 units above ME3's game camera** (the floor lock's correction, in the view anchor's frame:
   `conversation world: on foot the eyes are drawn 32 units from the game's camera (+0, +0, +32)`). A Stay opening held from the
   camera drew the eyes 0.32 m low (`the drawn eyes are 1.43 m over the floor under Shepard, the player's 1.75 m: the view goes up
   by 0.32 m`); the eyes on foot are now taken from the drawn view (the anchor's origin, at the recenter point): `the eyes from
   the view on foot (-35, 1, 87 from his pawn)`, no rise. **ME3's learned eye offset** (item 1's last check): first 10.8 forward,
   -27.2 up (976 samples) against the drawn head bone, which the body follower and body scale move (the fake headset's 1.75 m eye
   scales ME3's Shepard up); against the animated head now **31.2-33.3 forward, -0.2..-3.4 right, 9.5-10.3 up** (354 samples),
   with arm IK's own measure 33.1-34.3 forward, 4.9-9.5 up. ME3's fallback is 34, 0, 5.
5. **`citprs_khalisah2_d_dlg`** (`Khalisah.SFXSeqAct_StartConversation_2`; `_1` started nothing in this plot): opening `stay`,
   records `opening` .. `line` .. `end`, `0 findings`, Shepard's drawn head 0.09-0.19 m from the eyes (session folder
   `convo-khal3-043435`, its `findings.txt` and sheet). **Nobody to see:** its owner and speaker is `SFXStuntActor_4`, 1.8 m in
   front of the player, `bHidden` and never drawn (`drawnAgoS` 600); on the 3D screen the director shows Shepard alone, framed
   against a door, in every shot (snapshots `2026-11-20_04-35-50-391-left.png`, `..._04-35-58-478-left.png`): Khalisah speaks
   from off screen. In first person the player faces the embassies' sign (`2026-11-20_04-34-53-992-left.png`). It is a scene
   with no place for the player that neither the presence table (Shepard has lines) nor a rule of ME1's names (ME1's run-time
   presence rules look at Shepard's pawn and the owner's distance): question 2 of the lane's report.
6. **Not reached on ME3:** a walking conversation (`citprs_miranda_talk1_m_dlg`, `citapt_liara_m_dlg`: not loaded in this
   save's embassies; the hub's other wards are a cab ride and a plot away), Joker seated (`cat004_hangar_shuttle_m_dlg`, the
   Cronos route), a level cutscene that walks Shepard, the handover, rides and the black move (no fixture in reach). The
   `Samara.SFXSeqAct_StartConversation_0` start in `BioD_CitHub_EmbassyP3` started Khalisah's conversation again (conversation 2:
   its chain shares the start), [verify] with the conversation name before using it as a fixture.

### 9.4 Seats and walk-along (item 5)

- **Seats:** ME1's inline `StepSeat` is the core's `cw::StepSeat` now (ME1's numbers, unit-tested; ME1's own code untouched).
  On the sequels each tick of a held conversation: his animated head against his pawn's place; standing (0.70 m or more,
  not crouched) it learns his standing height, 15 cm under it he sits, the held view follows his head (1 m/s, 4 cm deadband), the
  stick doesn't walk, StepEyeHeight waits while the view follows, the legs keep the seat (`BodyAway`); 8 cm from standing he gets
  up and the view comes up. ME3's Shepard stands with his head 0.75 m above his place (the embassy records): ME1's thresholds fit.
  The pin still keeps a Stay opening's Shepard where the player stood, so a stage placement onto a chair is withheld and the sit
  plays on the spot (section 7.6's obstacle; the owner's question "seats opening as a Cut at his seat" stands). Not seen in a seat.
- **Walk-along:** ME1's `StepWalkAlongTick` in the sequels' moments (`StepWalkAlong`; the core's `cw::StepWalkAlong`, ME1's keys
  `worldWalkAlong`, `worldWalkAlongPauseM` 3, `ResumeM` 1.5, `MaxS` 120): the matinee is the move track instance's outer
  `SeqAct_Interp` (a `ue3::Kept`, `bPaused` written through the FieldRef's journal), a companion is anyone its groups move within
  5 m of Shepard's pawn, a line is someone's FaceFX on ME2 (ME3's `IsPlayingFaceFXAnim` takes a name and its sound tracks are
  Wwise: no line read, the pause comes at once). ME2's cutscenes park the pawn at the origin and walk a stand-in, so nobody walks
  within 5 m of it: no pause there. Not seen in the game (no ME3 moment reached).

### 9.5 The floor marker's black-move source (item 6, part)

In a held conversation (`StepBlackMove`), when the game's fade to black wanted Shepard somewhere and the player was **not** moved
(a curated walk, `worldBlackMoves = 0`, or a step within "where he stands", which ME1 walks by the stick and the sequels leave to
the player) the marker shows there (`MarkerNeed::BlackMove`, `cw::StepMarker`, drawn by the host's squad-place layer as the walk's
end is) until the player stands in it; log `convo: marker: conversation N: under the game's fade to black ...`, the end line's
`N floor markers`. ME1's own black-move source (the council walk, curated) is not built: an ME1 change for its batch. The "waits"
source (a trigger or volume the script waits on) is not built on any game: it needs the level's script read per start (the scan).
Not seen in the game (no fixture whose fade wanted Shepard within 1.5 m).

### 9.6 ME2 in the game (item 2's Samara, Tali's moment and conversation, the end of a held conversation)

Stretch `20261120-045217-563-LE2-fpc4-le2` (fake headset, `prep.ps1`, restored with 0 differences):

1. **Why Samara wasn't drawn** (FPC3's `2026-11-20_03-21-30-434`; `load.ps1 -Save John_12_Soldier_190924_4ee650d\Save_0036.pcsav`,
   `conversation-world.ps1 -Start fire:SFXGame.SFXSeqAct_StartConversation:Dialog_Samara.SFXSeqAct_StartConversation_0 -Stances
   -Hands chest`): the records named it at once (`person-not-drawn: SFXPawn_Samara_01_0 ... in sight, not drawn`), and `mevr convo
   people` showed nothing hiding her (actor and mesh flags clear). Holding the game's camera at the player's place
   (`mevr convo camera on`, ME1's `worldCamera`, off by default) changed nothing. **She kneels in meditation** (her head bone 0.7 m
   over the floor, facing the window) **29 degrees under a level gaze**, and ME2's eye image is 16:9 (4352x2448): she was below the
   picture. Looking down 30 degrees (`make-walk-recording.py --pitch -30`) she is there and drawn at once (snapshot
   `2026-11-20_04-58-54-251-left.png`: Samara kneeling a metre ahead, her line's subtitle and the wheel above her). Not a bug of the
   scene; a false "in sight" of the records' cone (ME1's 35 degrees each way), which now follows each sequel's eye image up and
   down (ME2 0.70 x 9/16, ME3 0.70 x 2216/3072). With it the level run is clean (8 records) and **the canary** (`mevr convo hide
   person on`, the head pitched to her) is caught: `person-not-drawn: SFXPawn_Samara_01_0 ... not drawn for 2.5 s`. Her face is 150
   degrees off the player all scene: she speaks with her back turned (the authored pose).
2. **Tali's reintroduction** (`load.ps1 -Save VR_31_Soldier_141126_336072f\Save_0004.pcsav`, `god`, `mevr setloc` 8.5 m north of
   `SFXDoor_5`, 12 s, `mevr setloc 0 -9600 15250 -12060`, `conversation-world.ps1 -Start fire:Engine.SequenceAction:Tali_Conversation.
   BioSeqAct_CancelHint_0`: `SFXGame.BioSeqAct_CancelHint` isn't found as a class in this load, `Engine.SequenceAction` finds the
   action): the moment held from the first frame, records `moment-begin` .. `moment-end`, the join under a dip 4.06 m away, the
   conversation opening `stay` with **the eyes from the view on foot (1, -35, 87 from his pawn)**, 15 records **clean**: Tali 7-15
   degrees off the player's eyes and looking at them, Prazza (`BioPawn_1`) 13 degrees, Jacob and Miranda looking at Tali. The
   moment's records: `hands-off-controllers` 2.98 m (the cutscene parks Shepard's pawn at the world's origin and plays a stand-in:
   the body is nowhere near the player during it, owner question 1 of FPC3's), and at `moment-end` (the cut to the conversation)
   a `look-at-body` (Tali) and a `person-not-drawn` (Jacob, 6.6 s), both at the transition. **Walk-along** read six companions
   within 5 m of the parked pawn, 180 m from the player ("a line is playing: the walk pauses at its end": it never paused because
   the line went on); it now never acts past 30 m from the view, and the second run logged no walk-along line.
3. **The end of a held conversation** (lane EXIT3's ME3 finding: the view turned in one tick from the held yaw to the pawn's
   facing): `conversation 1 ends: the held facing -15.5 deg, the controller's -1.4, the pawn's -1.4` (Samara), `-88.1 / -88.1 /
   -106.8` (Tali): the controller and the pawn are now turned to the held facing as the hold lets go (`FaceOnFoot`; `mevr convo
   endfacing on|off`), so the first frame on foot looks where the last held one did. Not rechecked on ME3's Prothean fixture
   (`citprs_proth_char_moment_m_dlg`, research/conversation-exits.md section 11).
4. **ME2's eyes:** on foot the eyes are drawn 2-17 units from the game's camera (ME3's 32); learned against the animated head
   23.5 forward, -6.0 right, 11.0 up (arm IK's 24, 13).
5. **Moments this stretch:** 2 held (Tali's reintroduction, twice across a reload), 0 to the 3D screen. ME3: 0 (none reached).

## 10. Lane FPC5 (2026-11-20): the circle and the squad, the subtitle and the wheel, the marker's waits, ME1's end facing

The brief's items 1 to 5 on both sequels and ME1's part. Numbers only from the code and the logs.

### 10.1 The conversational circle and the squad's formation (item 1)

ME1's rules (research/69 item 28 and its second design) on the sequels, in `game/SequelCircle.inc` (included by
`game/SequelConversationWorld.cpp`), every rule from the core:

1. **When the circle forms:** after the opening, once the player speaks or is spoken to now or within `worldCircleLookahead` (4)
   lines on any branch (`cw::PlayerSoon` over the dialogue's graph; people talking among themselves move nobody). It forms round
   the player's drawn eyes toward the conversation's owner (`cw::MakeCircle`), as many places as the conversation's shown people
   plus the player.
2. **The graph:** `SFXGame.BioConversation`'s `m_EntryList` (`nSpeakerIndex`, `nListenerIndex`, `ReplyListNew[].nIndex`) and
   `m_ReplyList[].EntryList`, ME1's names on both sequels (ME2's conversation object is its data; ME3's data is the controller's
   `m_pConvData`). A speaker index is -2 the player, -1 the owner, else ME2's `m_SpeakerList[i].aSpeaker`, ME3's tag
   `m_aSpeakerList[i]` matched against the controller's `m_aSpeakerData` then `m_aAllFoundActors` (`nmSpeakerTag`).
3. **Who walks:** whoever speaks or is spoken to now, or takes part within the lines read ahead, joins (`cw::JoinCircle`): the
   owner stays where it stands (`worldCircleOwnerStays`), anyone within `worldCircleInRangeM` (3.5 m) of the player joins where it
   stands, farther than `worldCircleMaxWalkM` (12 m) it stays out, else it walks to the nearest free place with `game/AiWalk`
   (ME2: `SFXAI_Core.MoveToGoal` to the navigation point nearest the place, `PrecisionMoveTo` without one; ME3:
   `BioAiController.MoveToSlot`), the walkers `worldCircleStaggerS` (0.6 s) apart, facing the circle's middle on arrival
   (`BioPawn.BioSetDesiredRotation`, the game's own turn). Non-walkers never walk (`CanCircleWalk`): no pawn (ME3's hub
   `SFXStuntActor`s: the authored composition stays), not `PHYS_Walking`, seated (the head under 0.62 m above the place), or a
   matinee's track moves it. A place without floor under it (a trace down past the feet) is not walked to.
4. **The squad** (`worldSquadGather`, 1.7 m out and 0.5 m back): once, after the opening, a squadmate the conversation's start
   moved more than a metre off where it stood with the player (on foot within 5 s before, within 10 m of Shepard, 2 m of his
   height, on a floor) is put back (ME1's `PutBackSquad`; not after a Cut, the player is at the mark then); then each walks to its
   own side of the formation (`cw::SquadFormation`, `cw::AssignSpots`), facing the owner, put there at once under a Cut's dip.
   **No HOLD write on the sequels:** ME1 keeps its walkers there with the squad's own HOLD formation written into
   `BioBaseSquad.Members` (`vHoldPosition`, `eFormation`); ME2's member data (`FMemberData`) has `vHoldPosition` but no formation
   field, and its hold is an AI order the henchman answers aloud (`HenchmanOrderHoldPosition`, research/54 "ME2 placement");
   after the walk the AI's enable counters are back as the conversation had them, so the squadmate stands where it arrived
   ([verify] per scene: a squadmate whose follow logic runs in a conversation would drift back).
5. **The keep-in-place** (`OnUpdateCamera`) leaves our walkers' steps alone (`CircleWalking`), and a place we set by
   `SetLocation` (the put back, a Cut's placement) is the kept place (`NoteMovedByUs`).
6. **Switches:** `[Cinematics] worldCircle`, `worldCircleGapM`, `worldCircleNearM`, `worldCircleMaxWalkM`, `worldCircleStaggerS`,
   `worldCircleInRangeM`, `worldCircleOwnerStays`, `worldCircleLookahead`, `worldSquadGather`, `worldSquadGatherSideM`,
   `worldSquadGatherBackM` (ME1's keys and defaults); `mevr convo circle on|off|auto`, `mevr convo squad on|off|auto`.
7. **Records and rules:** the stance records carry each person's `walk` (`phase`, `to`, `kind`: circle or squad), `walks` (whether
   the AI could walk it) and the `circle` (centre, radius, places, members), so `tools/conversation-stance.py` draws them.
   `tools/scene_audit.py`'s new rule **`owner-walked`** (severity 2): the conversation's owner 1.5 m or more from its first place
   by a walk of ours (a walk's `kind`; ME1's records carry no kind, so ME1's set is never judged by it). **Broken runs:** `mevr
   convo circle ownerwalks on` (the owner walks 2 m to its side) must end with `owner-walked`; `mevr convo squad behind on` (the
   formation's places straight behind the player) with the existing `squad-behind`. Logs `conversation world: circle:` and
   `conversation world: squad:` (each join, walk, arrival, stall, refusal), the end line `conversation world: circle: conversation
   N (...): N joined, N walked ...`.

### 10.2 The subtitle under the speaker and the wheel in front (item 2)

ME1's placement (research/59): the mod publishes ME1's state fields in a held conversation (`game/SequelConversationUi.inc`,
`FillConversationUi`): `wheel` (the wheel's handler's `m_bDisplayingWheel`), `wheelHand` (`[Cinematics] wheelHand`, front by
default), `wheelWidthM` 0.40, `wheelDistanceM` 0.12, `subtitleHeightDeg` 4, and `subtitle` with `subtitleAt` (the speaker's head
bone, Shepard's own lines under the one he talks to, `subtitleBelowM` 0.22 under it and `subtitleTowardM` 0.15 toward the eyes:
`cw::SubtitlePoint`), the crops from `subtitleCrop`/`wheelCrop`. The host's new **`plugin/ConversationUi`** (game-independent;
the sequels' overlays call it before the HUD panel is drawn) blits each band of this frame's UI onto its own quad and cuts it out
of the panel: the subtitle at `subtitleAt`, facing the eyes, the same angular height at any distance (`vr::interact::Place`, the
interaction label's way), on a swapchain of its own (`convosub` in snapshots); the wheel placed where it opens
(`wheel_panel::Place`: in front of the head, 0.45 m out and 0.35 m down, or above a hand), on `plugin/WheelPanel`'s swapchain
(LE1's sharing: no wheel of the game's is up in a conversation), at most 2048 px wide. The rest of the conversation movie stays on
the panel fixed in the room (the owner's ME3 request of 2026-11-19). Not while Thespian mode hides the game's wheel.

**The bands are ME1's.** The conversation movie draws its 1280x720 stage across the frame's width, centred top to bottom, on
both sequels as on ME1, so `cw::DefaultSubtitleCrop` (stage y 480..586) and `DefaultWheelCrop` (586..712) fit (measured on the
HUD snapshots of lane FPC4: ME2's 16:9 frame, Samara's line at rows 0.771-0.798 and the wheel at 0.822-0.938, inside the bands
0.667-0.814 and 0.814-0.989; ME3's 3072x2216 frame, the docking officer's line at 0.705-0.733 and a six-reply wheel at
0.755-0.881, inside 0.630-0.745 and 0.745-0.881: its bottom row ends at the band's edge). LE1's `HalcyonOverlays` has its own copy
of these steps; moving it onto `plugin/ConversationUi` is an ME1 host change for a batch with ME1's regression set.

### 10.3 The floor marker's Waits source (item 3)

The core's **`cw::WaitTrigger` / `cw::Armed` / `cw::WaitingTrigger`** (unit-tested, `TestWaitingTrigger`): a trigger is armed when
its touch event is enabled and one-shot with a touch left (`MaxTriggerCount` > 0 and `TriggerCount` under it; an unlimited one is a
door's or an ambient line's, never a scene's wait); the scene waits there when it is armed, contains where the scene wants
Shepard, and neither his pawn nor the player's feet stand in it. **`game/SceneWaits`** (every game, `ue3` handles): the level's
`Engine.SeqEvent_Touch` events (its games' subclasses too) whose `Originator` stands within 30 m of the wanted place, gathered at
most every 3 s (a walk over the object table), judged at most every 0.25 s with `Actor.PointCheckComponent` (ME1's trigger stop's
own check) and the pawn's cylinder as the box; log `scene waits: the script waits on <trigger> ...`.
- **The sequels:** in a held conversation, from where the scene wants Shepard: the stage's placements and track moves withheld
  (`gC.sceneWants`), else the opening's mark when the player's place is elsewhere (a Stay or WalkIn: `gC.mark`). The pin moves with
  the stick, so a player who walks into the trigger fires its touch with Shepard's pawn.
- **ME1** (its own commit): in a moment, from where the script wants Shepard (`gMoment.wanted`); his pawn stands there (the
  script's Shepard), so only a trigger nobody touches is found. ME1's conversations never wait by construction (a mark inside a
  trigger is a walk-in by the view, his pawn on the mark touches it) and get no Waits source.
- **ME1's black-move source** (its own commit): in a moment, under the game's fade to black in a curated walk (the walk with
  Anderson to the Council), where the player walks on to him: his place, until the player stands in it or the view joins him.

### 10.4 ME1's end facing (item 4)

ME1's `End` recorded the held facing for the next scene (`gFoot.rotation`) but never turned the controller or the pawn, so the
first frame on foot took the controller's yaw: after a Cut opening facing the owner (`FinishOpening`) or the right stick's turns
the view turned at once by their difference. The rule is now the core's **`cw::FacingOnFoot`** (unit-tested,
`TestFacingOnFoot`), used by ME1's `End` (commit of its own) and the sequels' `FaceOnFoot`; log `convo: conversation N ends: the
held facing X deg, the controller's Y, the pawn's Z` (ME1), `mevr convo endfacing off` the broken run.

### 10.5 ME2 in the game (fake headset, 2026-11-20 11:47-12:13)

Stretch `20261120-114652-676-LE2-fpc5` (`prep.ps1 -Holder FPC5`; restored with 0 differences). Tali's reintroduction as in section
6.2 (`load.ps1 -Save VR_31_Soldier_141126_336072f\Save_0004.pcsav`, `conversation-world.ps1 -Before 'god','mevr instances
SFXGame.SFXPawn_PlayerSoldier','mevr setloc 0 -9600 16600 -12060','sleep:12','mevr setloc 0 -9600 15250 -12060','sleep:3' -Start
'fire:Engine.SequenceAction:Tali_Conversation.BioSeqAct_CancelHint_0' -Stances -Hands chest -Pick 1`), Samara's starter (`load.ps1
-Save John_12_Soldier_190924_4ee650d\Save_0036.pcsav`, `-Start fire:SFXGame.SFXSeqAct_StartConversation:Dialog_Samara.
SFXSeqAct_StartConversation_0 -Pitch -25`):

1. **The circle** formed round the player toward Tali at 0.4 s (`5 places, 1.8 m across`); Prazza (2.9 m), Miranda (1.1 m) and Jacob
   (1.3 m) were all within the 3.5 m talking range and joined where they stood: nobody needed a walk in this scene (no ME2
   conversation with a speaker beyond 3.5 m was reached). The broken run's owner walk went through `game/AiWalk` and arrived 0.30 m
   from its place: the AI walk works in the conversation mode.
2. **The squad**, three faults found and fixed in order (commits ecf9f97c, debc8dc2): ME2's roster is empty in the conversation mode
   (`squad: ready (game mode 5); 0 squadmate(s)`: it reads the squad from the player's pawn on foot only), so the squad as it stood
   on foot stands in; the cutscene's tracks had moved both squadmates within the last second, so the track check is now 0.3 s and the
   formation starts a second after the opening; ME2's `MoveToGoal` went to the navigation point nearest each place, 1.4-1.8 m off it
   (Jacob ended 2.9 m away behind the player), so each walker now walks to a goal actor of ours at its place
   (`ai_walk::StartToGoal`). Then: `Miranda walks 1.6 m ... after 0.9 s`, `Jacob walks 1.2 m ... after 1.5 s`, both `arrived 0.30
   m from its place` 1.7-2.0 s later (session folder `convo-clean-120823`, its sheet and `findings.txt`).
3. **The audit:** the clean run has no owner-walked, squad-behind or speaker-behind (before the formation: Miranda speaker-behind 146
   degrees, Jacob squad-behind 161); its two remaining findings are face-off-you for the squadmates (44 degrees: their bodies face the
   owner, ME1's formation facing, and the game's look at the player turns their heads only so far). **The broken run** (`mevr convo
   circle ownerwalks on`, `mevr convo squad behind on`, `convo-canary2-120949`): owner-walked (Tali 1.7 m) and squad-behind (Jacob
   161, Miranda 175), both caught.
4. **The subtitle and the wheel:** `[MEVR-CONVO] the dialogue wheel 0.12 m from in front of the head, at (0.00, -0.25, -0.51) m, 0.70 m
   wide; the UI's part (340, 1992) 3672x429 of 4352x2448 (the default band)`, `[MEVR-CONVO] the subtitle at the speaker: ... (4.0 deg
   tall); the UI's part (272, 1632) 3808x361`; snapshot `2026-11-20_12-01-20-014-left.png` (Tali's wheel in front, its three replies
   whole) and `2026-11-20_12-12-12-282-left.png` (Samara's line under her head, the wheel in front). The first run showed the wheel
   on its quad **and** on the panel: a screen's UI was drawn unmasked (`hud_panel::Frame::screenMasks` since). The VR_31 career has
   the game's subtitles off (no line in any band); John_12 has them on. The wheel in front sits 26 degrees under a level gaze: out of
   the fake headset's 16:9 eye (18 degrees down), in a real headset's view.
5. **The marker's Waits source** ran in every held conversation: no trigger found in Tali's or Samara's (nothing waits there; no
   marker in an ordinary conversation). No fixture whose scene waits for the player was reached on any game.
6. **The end facing** (FPC4's rule, now through `cw::FacingOnFoot`): `conversation 5 ends: the held facing -14.0 deg, the
   controller's 68.7, the pawn's -1.4: both turned`.
7. **Moments this stretch:** ME2 6 held (Tali's reintroduction, once per load), 0 to the 3D screen.

### 10.6 ME1's regression set with the end facing and the marker's sources (item 5)

`tools/conversation-audit.ps1` (session `2026-11-20_12-14-06-audit`, the players' build at debc8dc2 with main 715dbd81 merged):
16 scenes, every body measured where a wrist was in view.
- **The end facing:** ME1 showed the jump in 5 of 13 conversations (`convo: conversation N ends: the held facing ..., the
  controller's ...`: Opold -146.0 against 56.2, Avina -21.1 against 180.0, the Spectre induction -141.2 against 0.0, the hearing
  -155.0 against 180.0, Wrex at Fist's -177.9 against 171.7); both are turned to the held facing now.
- **The black-move marker:** in the walk with Anderson to the Council `moment: the script moved Shepard under the game's fade to
  black in a curated walk ...`, `convo: marker: moment: under the game's fade to black the script put Shepard 3.00 m from the
  player in a curated walk: a marker there`; the walk's end marker as before (8.40 m, 24.04 m in the Spectre walk).
- **Against the baseline:** lav70's faces median 13 -> 23 degrees (the baseline's, as lanes EXIT and FPC3 found); Girard "looks at
  his body 0 -> 1" (the `begin` record at 0.0 s, Shepard's body 0.53 m from the eyes before the opening took its place: no look
  after it); a vanished-in-view at the hearing (`sta90_council_saren_dlg`, and `sta90_captain_dlg`) that was the records naming
  BioPawn_7 "Ambassador Udina" between two records (`tools/scene_audit.py` keys people by their `id` since: both clean when the
  run is judged again). Opold's 0.03 s of the flat panel at 12:17:33.146 came 7 ms before the mod's `End` (12:17:33.153): the game's
  shop screen a frame before the handover word, not the changed code.
- **The canaries** (`conversation-audit.ps1 -Canaries`, sessions `2026-11-20_12-29-33-canary-*` to `12-52-01-canary-popped-out`):
  every broken run caught, exit 0 (body left at the mark, the empty chamber by `expect`, the right stick ignored, the floating view
  by eye-height and opening-off-mark, the dark walk by dark-view and eye-flat, the popped-out person by vanished-in-view, and the
  rest of the set's).

## 11. Lane FPC-ME3 (2026-11-20): the presence rules at the opening, the cab-ride hang, ME3's checks

ME3's checks of lanes FPC to FPC4's work, and the owner's new presence rule. Numbers only from the code and the logs.

### 11.1 Everyone but Shepard hidden: the 3D screen (item 0, the owner's rule (a), 2026-11-20)

**The owner's decision** ("Yes, by rule (a)"): a conversation where every speaker except Shepard is hidden at the opening (ME3's
Khalisah interview `citprs_khalisah2_d_dlg`, the video calls) goes to the 3D screen at its start; a run-time rule in the spirit
of ME1's presence rules, not a hand list, not first person.

**The rule** (`core/vr/ConversationWorld`: `cw::PresenceFacts`, `cw::PresenceAtOpening`, `cw::Name(Presence)`; unit-tested in
`tests/ConversationWorldTests.cpp`): the facts read from the live scene once the stage has placed everyone decide, in ME1's order,

1. `ShepardHidden`: his pawn hidden by the script (ME1's first rule);
2. `ShepardAbsent`: farther than `worldAbsentM` (15 m) from the conversation's owner and no line between them (ME1's second);
3. `OthersHidden` (new): the conversation's people but Shepard (the owner, the speakers, the listener, ME3's found actors and
   extra participants: the reader's `Speakers`, persons only) found, and every one of them hidden (the actor's `bHidden` or its
   body's `HiddenGame`). Nobody found but Shepard (a terminal, a hologram that isn't a person) keeps its place.

**Where it acts:** `game/SequelConversationWorld`, at the end of the opening's settle (0.35 s, when the place would be taken), on
ME2 and ME3 alike, under ME1's keys: `[Cinematics] worldAutoScreen` (`on`, the default: the 3D screen; `log`: logged only, held in
the world; `off`), `worldAbsentM`. The verdict is logged at every opening (`conversation world: conversation N: the presence rules
at the opening: a place for the player (its people: SFXStuntActor_0 shown)`, or `... no place for the player in this scene
(everyone of the scene but Shepard is hidden: the presence rules at the opening; its people: ...; the owner 1.8 m away, in
sight): on the 3D screen (worldAutoScreen = on)`); `mevr convo world` counts them (`N conversations with no place for the player
on the 3D screen (M by the presence rules at the opening)`). A conversation held by hand (`mevr convo world on`) only logs the
verdict and stays held.

**ME1:** its own presence rules (`game/ConversationWorld`'s `Begin`) are the first two only; they don't cover the new case (the
Khalisah shape: the speaker 1.8 m from Shepard, hidden, Shepard shown). ME1 is not changed (its compiled code: `game/
ConversationWorld` 19,796 sections, 0 changed; `core/vr/ConversationWorld` 0 changed, the new function's 6 sections new).
Moving ME1's two rules onto `cw::PresenceAtOpening` is a no-op refactor left for an ME1 batch; adding the third to ME1 is the
owner's call.

**The docking officer's comm call** (`citprs_citadel_docking_v_dlg`, Save_0090's opening conversation, held by hand): its owner is
a point of interest (no person), its listener the officer, a stunt actor shown and drawn (`SFXStuntActor_0 hidden=0`, drawn 0.0 s
ago, 3.7 m away in its void): **the rule does not catch it** (a place for the player). It stays on the 3D screen only because the
game opens it around a load (the load rule). A comm call staged as a person in a void is not "everyone hidden".

### 11.2 The cab ride's hang: no scale set while the world isn't drawn

**What happened** (fake headset, 2026-11-20 11:15-11:28, stretch `<session>-LE3-fpcme3`): Save_0090 loads into the docking
officer's wheel (the rapid transit: Presidium Commons, Refugee Camp, Embassies, Purgatory, Hospital). Held in the world by hand
(`mevr convo world on`, twice: the first set the override, the second held the conversation the module had begun), the module
switched the engine's depth of field off at the opening (11:20:55): the slice's rule "only for a conversation begun after 3 s on
foot" assumed such a conversation is never placed. `mevr convo pick 2` (Embassies, wheel location 5); the officer's lines played,
the conversation ended at 11:22:14 in game mode 0; game/SystemSettings' menu-return `scale set DynamicShadows ...
LightEnvironmentShadows` at 11:22:14.7; the module's `depth of field on again (after 3 s on foot)` at 11:22:17.6. **ME3's cab ride
loads in game mode 0**, GWorld unchanged: both fell into the load, which never finished (the Citadel loading picture, snapshot
`2026-11-20_11-24-29-776`, `render levers: scene renders per frame 0` and `objects=135284` for six minutes). The same hang as the
slice's at the Citadel's arrival (2026-11-19 20:56, commit `950abe3f`). FPC4 and EXIT3 took the same ride without holding the
conversation (no depth of field switch) and it finished.

**The fix** (gotchas/me2-scale-set-during-load, its "Fix in place"):

1. `game/WorldDrawn` (`world_drawn::Tick` once a game tick from `Mod.cpp`, the sequels' for now; `world_drawn::Now(withinMs =
   500)`): the world drawn just now, the player's body drawn within the last 0.5 s of wall time (its mesh's
   `PrimitiveComponent.LastRenderTime` moving; a loading screen draws no scene and the world's clock may stand still).
2. Every `scale set` the mod sends on the sequels waits for it, retried, never dropped: `game/SystemSettings`' `Poll` (a new
   level, a return to gameplay, the shadows, an edit, the first apply; `#if` LE2/LE3, tests `mevr-le2-system-settings`,
   `mevr-le3-system-settings`); `game/DepthOfFieldHold` (`Off`/`Back` say what is wanted, `Step` sends it each tick: the sequels'
   conversations and ME2's galaxy projector flow). Logs `system settings: a scale set waits: the world isn't drawn just now`,
   `conversation world: the depth of field back on waits: the world isn't drawn just now (...)`.
3. A conversation opened around a load and held by hand never switches the depth of field.

**Check:** hold the docking officer's conversation by hand, pick a ride: the ride's load finishes (`mevr state` at the
destination, `tools/game-watch.ps1 -UntilWorld` exit 0), the log has the waits and the switch back after the load.

**The scale set was not the whole cause** (the stretches `...-LE3-fpcme3c` and `-fpcme3d`, 2026-11-20 13:05-13:18, the gate
built): with the docking officer's conversation held by hand the cab ride hung again although nothing was sent during the load
(`system settings: a scale set waits: the world isn't drawn just now` at the conversation's end); the same with the end's turn off
(`mevr convo endfacing off`), and the source hooks had no call at all (`placement 0 calls`). With the world mode off (`mevr convo
world off`) the same pick loaded in about 15 s (`-fpcme3d` 13:14, `-fpcme3e` 13:22; `tools/game-watch.ps1`/the lane's watch: drawn
on foot at the embassies). So **holding a conversation the game opened around a load stops the load that follows**: the ME3 slice
at the Citadel's arrival (2026-11-19), the cab ride twice (2026-11-20). The mechanism is [verify] (Save_0090 loads into this
conversation while the hub may still stream; the held main view is the suspect, as at the arrival). Players never hold such a
conversation (the load rule leaves it on the 3D screen); `mevr convo world on` now refuses it with a line (`conversation N not held
by hand: the game opened it around a load ...`) unless `mevr convo world on force`. Not reached: a conversation begun on foot that
ends into a cab ride (the docking start isn't loaded at the embassies), the player's own path; the rapid transit after arrival is
a GUI screen, not a conversation [verify].

**Khalisah's interview** (`-fpcme3e`, 13:22, fired from foot 9 s after the ride): `conversation 1: no place for the player in this
scene (everyone of the scene but Shepard is hidden: the presence rules at the opening; its people: SFXStuntActor_4 hidden; the owner
1.8 m away, in sight): on the 3D screen (worldAutoScreen = on)`; snapshot `2026-11-20_13-22-41-001-left.png` shows the 3D screen
(the director's shot of Shepard against a door). Before it, 0.35 s of the view on foot while the opening settled.

**Unexplained (2026-11-20 11:44:11):** the next stretch's game (`20261120-114240-*-LE3-fpcme3b`, Save_0090 loaded into the
docking officer's wheel on the 3D screen, mode 7) vanished while `load.ps1` polled it: both logs stop mid-stream, no crash report,
nothing in Windows' Application log, SteamVR's `vrserver.txt` only "exited after 58.87 seconds"; nothing of the coordinator's
stopped it. Not seen again yet.

### 11.3 Moments: the game's black takes the view with him; the seat in a moment

ME1's moment rules the sequels lacked (section 7.6 item 3): in a moment, a jump of Shepard's pawn past 30 units in a tick (ME1's
`kJumpUnits`) while the camera's fade is black or was within 1.5 s (`gBlackMs`, read in each camera update) takes the view with him
whatever the distance, at the same place relative to him, turned to his facing there, under a dip (`worldBlackMoves`; log
`conversation world: moment N: under the game's fade to black the script moved Shepard X m: the view goes with him`). ME2's
ANIMCUTSCENEs park his pawn at the world's origin: never followed there. Without the black, the view stays the player's and joins
him at rest (`worldMoments = view`). While the view is with him (his pawn shown, within 0.4 m), the view sits with him (core
`cw::StepSeat`, ME1's numbers, as in the conversations; the owner's "every sit-down in first person"). ME3's first fixture is
Purgatory's bar (`BioD_CitHub_WardsFlux`, `Main_Sequence.Drinking`: used at `SFXPointOfInterest_1`; `SeqAct_Interp_0` at the bar,
`SeqAct_Interp_2` walks him 1.5 m under a fade and a black-screen track, `SeqAct_Teleport_1` to a booth, `SeqAct_Interp_3` seats
him there, `SeqAct_Teleport_2` back).

### 11.4 The face axis

The records give each head bone axis's angle to where the game's look-at chain aims (`axesToAimDeg`; `python -I
scratch/.../faceaxis.py`: the median per axis over every record with an aim). **ME2: +X** (lane FPC4's Tali records: Tali +X 23,
Prazza 33, Jacob 19, Miranda 18 degrees, the other axes 64-92): ME1's `kFaceAxis 0` holds. **ME3: +X too** (the Prothean's
character moment below: Javik's and his double's heads `SFXStuntActor_1` 26, `SFXStuntActor_301` 26 degrees on +X, 92-116 on the
others; the hanar `SFXStuntActor_2` 74 on +X, a head with no face axis, ME1's `faceAxisUnknown`). The records' `toYouDeg` judges
heads on both sequels unchanged.

### 11.5 ME3 in the game (stretch `20261120-133029-875-LE3-fpcme3f`, main 60a1ed15 merged)

1. **A conversation whose lines walk Shepard** (item 1): the Prothean's character moment (`citprs_proth_char_moment_m_dlg`, from
   Save_0090's embassies: its remote event, the teleport, the start's input 1; `conversation-world.ps1 -Before ... -StartInput 1`):
   opening cut 11.3 m away, the eyes from his head bone as learned on foot (32.8 forward, 9.4 up), **2,220 of Shepard's track moves
   withheld at the source** in 35 s (ME1's `trackHeld`: the player's place is the player's), 7 people kept, 21 records from above,
   `0 findings` (session folder `convo-proth-133223`, its sheet). The owner's `citprs_miranda_talk1_m_dlg` (the docks) was not
   reached: the docking officer's ride to the Refugee Camp, the other routes and Purgatory's moments are the next stretch's.
2. **The wheel's picture** (FPC5's placement, asked by the coordinator): snapshot `2026-11-20_13-33-11-443-left.png`: the wheel in
   front, low in the centre, readable, Javik 2 m ahead at the window. **No subtitle in any of the six snapshots**, and the module
   still logs `wheel and subtitles fixed in the room 0.9 m ahead, 0.25 m below the eyes` on ME3: FPC5's subtitle under the speaker
   doesn't show there yet (reported to lane FPC5's owner; not changed here).
3. **Not reached on ME3:** Joker seated (`citprs_joker_talk1_d_dlg`, Presidium Commons: the ride and its start), a scene that
   seats Shepard (the hospital's Ashley/Kaidan, Purgatory's Aria), a level cutscene that walks him (Purgatory's bar, section 11.3),
   rides, the black move, the handover, the end facing on the Prothean fixture (the runner turned the world mode off before its
   end). Moments this lane: ME3 0 held, 0 to the screen (none reached); ME2 none run.

## 12. Lane FPC6 (2026-11-20): ME3's subtitles, ME3's fixtures by ride, the first circle walk-up

What was found and changed on both sequels, how to check it. Numbers only from the code and the logs. ME3 stretch
`20261120-135521-550-LE3-fpc6-le3` (fake headset, `prep.ps1 -Game LE3 -RendererPreview`, Save_0090; relaunched once for a host
change; restored with 0 differences), ME2 stretch `20261120-144049-857-LE2-fpc6-le2` (restored with 0 differences).

### 12.1 ME3's subtitle under the speaker (item 1)

1. **Not a fault of the placement: the career's subtitle option is off.** `mevr convo subtitles` (ME3, new) prints the game's own
   subtitle list (`BioWorldInfo.m_pSubtitles`, a `SFXGame.BioSubtitles`: its entries with their render mode, 0 none, 1 default,
   2 top, 3 bottom, 4 above the wheel; `m_bSubtitleVisible`), the controller's `m_bHideCurrentSubtitle` and the player's option
   (`SFXProfileSettings.GetSubtitleConfigOption`, the profile's setting 30: 0 on, 1 off). Save_0090's career: `the option off`.
   With the option off ME3 keeps only the last line above the wheel (mode 4) while the wheel is up; during spoken lines its list
   is empty, on the 3D screen as in first person (the refugee leader's conversation with the world mode off: 24 s of lines, 0
   entries; snapshot `2026-11-20_14-18-06-437-left.png`, no subtitle on the screen). So lane FPC-ME3's six blank snapshots were
   lines with nothing to show. In a held conversation the probe logs each change: `conversation world: the game's subtitles:
   the option on, visible 1, ... 1 entries [mode 4, 126 chars, running]`.
2. **With the option on** (`mevr convo subtitles on`, a test aid: the options screen's own `SetProfileSettingValueId(30, 0)` on
   `Engine.OnlinePlayerStorage`, then `BioPlayerController.UpdateLocalProfileSettingsCache`; the runner's restore puts the profile
   back) every spoken line reached the list (mode 4 on ME3 for all of them) and the quad under the speaker: Avina's line at her
   hologram (`2026-11-20_14-10-31-336-left.png`), Shepard's line under the refugee leader he talks to
   (`2026-11-20_14-23-22-244-left.png`).
3. **Fixed: the band's width.** A 126-character line wraps wider than ME1's stage x 80..1200 on ME3's frame: its first and last
   letters ("She", "your") stayed on the panel (the snapshot's `hud.png`, rows 0.671-0.696 at both sides). `plugin/ConversationUi`
   (the sequels' hosts only) now takes ME1's rows across the frame's whole width.
4. **Check:** a held ME3 conversation with the option on: `convosub.png` holds the whole line, `hud.png` has nothing at those rows.

### 12.2 ME3's fixtures from Save_0090 (item 2)

**The ride:** Save_0090 loads into the docking officer's wheel (world mode off). Its positions: 0 Presidium Commons, 1 Refugee Camp,
2 Embassies, 3 Purgatory, 4 Hospital, 5 No thanks (`mevr convo pick <position>`; wheel locations 0 middle right, clockwise to 5 top
right). After each pick `tools\game-watch.ps1 -UntilWorld` (all exit 0, 15-25 s). **ME3's starts here take input 0**
(`conversation-world.ps1 -StartInput 0`): input 1 started nothing at the Refugee Camp. The pawn for `mevr setloc` is
`mevr instances SFXGame.SFXPawn_Player TheWorld` (without the filter index 0 is an archetype, and setloc moves nothing visible).

1. **Not loaded in this career's plot:** Miranda's `citprs_miranda_talk1_m_dlg` (its start is in `BioD_CitHub_DockP2`; the Refugee
   Camp loads `BioD_CitHub_Underbelly`/`UnderbellyP3`), Joker's `citprs_joker_talk1_d_dlg` (`PresidiumP2`; the Presidium loads
   `Presidium`/`PresidiumP3`), Aria's `citwrd_rp1_aria_*` at Purgatory. `cat004_hangar_shuttle_m_dlg` needs the Cronos route.
2. **Refugee Camp:** Avina (`Avina.SFXSeqAct_StartConversation_1`) and the refugee leader (`Refugee_Leader.SFXSeqAct_StartConversation_0`,
   `citund_refugee_leader_d_dlg`, a person walks 6.5 m in its lines) held in first person; Kelly, Conrad and the others' starts
   began nothing in this plot. **Found and fixed: a Cut opening took the eyes from his head bone before his mesh followed the
   stage's teleport** (conversation 5, 30 m teleport: `the eyes from his head bone (-399, -91, 81 from his pawn)`, the body 4 m off
   the eyes all scene, `eyes-off-body` 6 records): a Cut now waits up to 1.5 s more for his head bone to stand within 80 units
   (flat) of his pawn (log `his head bone stands N units from his pawn ... the opening waits for it`), then takes his head over his
   pawn. Two later Cut openings (53 m and 44 m teleports at the Presidium) took the eyes 8-12 units from the pawn, no wait needed.
   **Found and fixed: the records listed ME3's stage and cameras** (a `CameraActor` judged `too-close`): people only now.
3. **Purgatory's `Drinking` sequence:** fired at `Drinking.SeqAct_Teleport_0` (`conversation-world.ps1 -Start
   fire:Engine.SequenceOp:Drinking.SeqAct_Teleport_0 -StartInput 0`; the `SeqEvent_Used` at `SFXPointOfInterest_1` leads there):
   each fire is one drink (`SeqAct_Interp_0`, 10.8 s), held as a moment (`a matinee's move track walks Shepard 0.0 s into the
   cutscene: held in first person`), the view joins at the end. Fired from the entrance the teleport put Shepard 83 m away at the bar
   and the view stayed (moment 2; a player uses it at the bar). At the bar (moments 3-5): **his animated head leans 1.05 m forward
   onto the bar while his pawn stays under the player's view, so the player sees Shepard's back and head in front of them**
   (snapshots `2026-11-20_14-30-31-320-left.png`, `14-31-23-668-left.png`; records `bodyFromEyesM` 0.81-1.12; the seat rule doesn't
   see it: his head drops 0.15-0.18 m). ME1's moment hides his pawn only by the pawn's distance (60 units), and follows his head only
   when seated: owner question (report). The fourth drink went on foot with the game's drunk filter (no Aria scene in this plot).
4. **Presidium:** Oraka (`Aria2.SFXSeqAct_StartConversation_1`, `citwrd_aria2_oraka_d_dlg`) and Sommers
   (`SEQ_Vengence_Sommers.SFXSeqAct_StartConversation_0`, Shepard walks 2.6 m in its lines) held: Cut openings, the stage's
   placements of the others withheld at the source (4), 0 findings and one `face-off-you` (41 degrees).
5. **The end facing on ME3** (FPC4's rule, through `cw::FacingOnFoot`): `conversation 2 ends: the held facing 24.9 deg, the
   controller's -171.3, the pawn's -0.0: both turned` (Sommers), the same at the refugee leader's end.
6. **Not seen on ME3:** seats (none of the reachable scenes seats Shepard by the seat rule), rides, the game's black moving the
   player, the handover into a GUI screen.
7. **Moments this lane:** ME3 5 held (Purgatory's drinks), 0 to the 3D screen; ME2 0 (no cutscene run).

### 12.3 A circle walk-up seen in the game (item 3)

ME2, VR_31's Save_0004 at Freedom's Progress, Tali's room streamed in as section 6.2 does, the player 8 m from Tali, then her
conversation's own start fired without its cutscene (`conversation-world.ps1 -Start
fire:SFXGame.SFXSeqAct_StartConversation:Tali_Conversation.SFXSeqAct_StartConversation_0`): opening walk in, the circle formed round
the player toward Tali (5.4 m, the owner stays), **`BioPawn_1 speaks and walks 5.4 m into the circle`**. ME2's `MoveToGoal` cleared
its goal 1.45 m short after 3.97 m and the walk was logged as stalled, the speaker left facing his walk: such a walk (within 1.6 m,
at least 1 m walked and at least as far as is left) now counts as arrived near its place and turns to the circle (`... walk ended
1.45 m from its place after 3.97 m (the AI's own stop): near enough, it turns to 118 deg`). Snapshot
`2026-11-20_14-47-00-053-left.png` (Prazza in front of the player after his walk, Tali beyond). The squad walked as before (Miranda
arrived 0.67 m off; Jacob's walk refused by the AI at once, 4.6 m from his place, `squad-behind` 173 degrees: his place had no path;
[verify] in a scene begun as play begins it). ME3's hub people are stunt actors with no AI: no walk-up there (section 9.3).

### 12.4 The presence rule on ME2 in the game (item 4): no fixture reached

None of the 23 starts loaded on the Normandy in John_12's Save_0036 (decks 3 and the henchmen's rooms) is in the generated table
(`scratch` match of the loaded starts against `src/core/vr/ConversationPresence.inc`); the table's Normandy entries are on other
decks (`nor_ai_tour_cargo_d` deck 4, `nor_yeoman_a` the CIC), which the elevator's GUI streams in, and Freedom's Progress's
(`profre_cover_tutorial_a`, `profre_hard_shield_tut_a`) have no start action. Not checked in the game; the next lane needs a deck
change by script (the elevator's Kismet) or a save on the CIC deck.

### 12.5 A scene that waits for the player (item 5)

No scan of the triggers a start's script waits on exists yet (`game/SceneWaits` judges at run time): no fixture found this lane, on
any game. The run-time source logged no wait in any held scene here (Avina, the refugee leader, Oraka, Sommers, Tali).

## 13. Lane FPC7 (2026-11-20): the player's head drives Shepard ("Your head drives him")

The owner's decision of 2026-11-20 for section 12.2 item 3 (Purgatory's drink): of (a) the view follows his head (a 1 m drift:
rejected for comfort), (b) his body hidden while his head is more than 0.6 m from the eyes and (d) **the player's head drives him,
as on foot**, the owner chose (d) with (b) as the fallback. One rule for the three games. ME3 stretch
`20261120-163450-338-LE3-fpc7` (fake headset, `prep.ps1 -Game LE3 -RendererPreview`, Save_0090, restored with 0 differences).

### 13.1 What happened to Shepard's bones in the drink before (item 1)

1. **On the sequels arm IK never ran in a moment.** `game/ArmIk`'s `OnFoot()` admits game mode 0, a wrist screen or
   `conversation_world::InWorld()`; on the sequels `InWorld()` is `sequel_conversation_world::InWorld()`, a held *conversation*
   (`gC.on && gC.placed`). A moment is ME3's cinematic mode (8): `Stop("not on foot")`, the body the matinee's. ME3's drink
   (`Main_Sequence.Drinking`, `SeqAct_Interp_0`) moves the body bones about 1 m forward onto the bar while the pawn stays: the
   drawn head 0.81-1.12 m from the eyes (records), the player saw his back.
2. **Where arm IK ran, the distance test dropped it.** `hand_targets::Current` keeps the view's frame (first person) only while the
   view is within 45 units of his animated head (75 to leave; `ik::FirstPersonAnchor`), unless the scene says the body is away
   (`BodyAway().on`). `ArmIk.cpp` and `BodyFollow.cpp` read `BodyAway()` only on LE1 (`#if defined(MEVR_GAME_LE1)`), so on the
   sequels a held conversation whose animation took his head 0.75 m off fell to the third person: the body the animation's there
   too. On ME1 a moment with the view with him (`!gC.detached`) has `BodyAway().on` false (it is on only detached or in a
   conversation), the same fall.
3. **ME1's hide is by distance and off by default.** `HidePawn` returns at once with `worldBody = player` (the default); the
   sequels' moment hides his pawn only past 60 units between the pawn and the view's place (`gM.hid`), never for his bones.
4. **The arms.** ME1: arm IK runs in moments and conversations (the arms on the controllers). The sequels: no arm IK in a moment
   (the arms the matinee's); in a conversation the arms on the controllers.

### 13.2 The rule (item 2)

- **Core** `cw::StepHeadDrive` (`core/vr/ConversationWorld`): facts `scene`, `withHim`, `seated`, `dip`, `headFromEyesM` (his drawn
  head bone from the drawn eyes, flat), `dtS`. `drive` = scene, with him, not seated, not under a dip. Driven: past `hideAboveM`
  0.6 for `dwellS` 0.25 hides, under `showBelowM` 0.4 for 0.25 shows; NaN holds. Out of the scene, apart or seated a hide is let go
  at once (`Shown`); under a dip nothing changes. `ik::kHeadDriveBendDegrees` 80 (the torso's bend limit while driven; on foot
  35) and `ik::kHeadDriveTiltDegrees` 30 with the new `TorsoGoal::maxTiltDegrees` (default 180: no limit, on foot unchanged): the
  lean's aim kept within 30 degrees of upright, so a body the capped slide (`bodyMoveMaxM`) leaves short leans toward the head,
  never lies back to reach it (with the bend alone the 2 m case lay back far enough to "absorb" it). Tests:
  `tests/HeadDriveTests.cpp` (`MEVR_HEAD_DRIVE_REPORT=1` prints): LE1's Shepard skeleton, the player standing, the animation
  leaning him; a 1 m lean (the body 0.37 m forward, the spine 88 degrees) 0.98 -> 0.08 m, never hidden (with the on-foot 35
  degrees 0.31 m); the drink's shape 1.17 -> 0.18 m; a 2 m lean 2.22 -> 0.79 m, hidden after 0.24 s, once; seated: no drive,
  no hide; the rule's hysteresis, dip, NaN and release.
- **Arm IK, every game:** `conversation_world::BodyAwayState` gains `headDrives` and `torsoOnly`. `OnFoot()` admits a head-driven
  scene; `hand_targets::Current(..., bodyAway || headDrives, ...)` keeps the view's frame; `game/BodyFollow` sets the bend and the
  tilt. The slide keeps its on-foot limit, or ME1's unlimited one where `BodyAway().on`.
- **The arms per game:** ME1 keeps them on the controllers (as before in its moments and conversations). The sequels' moments
  (`torsoOnly`): the torso and the planted legs only, the arms reach for the animation's hand bones (`bone_pose::AnimatedHands`)
  carried by the torso's last slide and lift, scaled as drawn, so the glass stays in his hand at the bar's height. Carried with
  the straightened chest instead (the first try), the hands rose into the air in front of the eyes. The sequels' conversations:
  the controllers, as before.
- **Each module steps it** where it holds the view: the sequels' `TickMoment` (with him: his pawn shown, within 0.4 m of the
  player's place) and the conversation tick (his pawn at the pin), ME1's `TickMoment` and conversation tick (not detached). The
  dip: 0.4 s after the scene's cut counter changes. The hide: `Actor.SetHidden` only over a pawn the scene shows; hidden, his mesh is
  posed each tick by `SkeletalMeshComponent.ForceSkelUpdate` (a hidden mesh isn't posed, its head would never come back; ME1's
  walk-in noted it); on the sequels a hide the view leaves is handed to the moment's distance rule (`gM.hid`), no show between.
- **Logs:** `conversation world: moment N: the player's head drives Shepard's body (...)`, `... his body hidden for the player (the
  head drive's fallback)`, `... shown again (...)`, `... drove Shepard's body for X s (his drawn head at most Y m from the eyes),
  hidden N times`; ME1's with `convo:`. **Records:** `player.headDrive`, `player.bodyHiddenBy` (`"head-drive"`), on the sequels
  `player.armsScene`. **Audit** (`tools/scene_audit.py`): a body hidden by the rule is not `body-not-drawn`; `eyes-off-body` judges a
  moment's records too where they carry `headDrive` (the view with him; before, moments were left out); `hands-off-controllers` leaves
  the scene's arms (`armsScene`) alone. ME1's live audit skips a body the rule hid. **Console:** `mevr convo headdrive
  [on|off|auto]` on all three games; off is the broken run.

### 13.3 ME3 in the game: Purgatory's drink (item 2)

Save_0090, the docking officer's position 3 (`mevr convo pick 3`, `game-watch.ps1 -UntilWorld`), Shepard put at the bar (`mevr
instances SFXGame.SFXPawn_Player TheWorld`, `mevr setloc 0 -17549 -2078 -176700`), each drink `conversation-world.ps1 -Start
fire:Engine.SequenceOp:Drinking.SeqAct_Teleport_0 -StartInput 0 -Hands chest -Stances`. **The first fire after the ride starts
nothing** (game mode stays 0; the second plays); the fourth drink of a series walks him to a booth (the view joins him 18.9 m away,
not with him, no drive), the fifth is at the bar again.

1. **Broken run** (`-Before 'mevr convo headdrive off'`, `convo-drinkoff-164149`): his drawn head 0.08-1.05 m from the eyes; findings
   `eyes-off-body` (6 records, at most 1.05 m) and `hands-off-controllers`; snapshot `2026-11-20_16-42-03-982-left.png` (his back
   and head in front of the eyes, as FPC6's).
2. **The rule** (`convo-drinkon3-164517`): `the player's head drove Shepard's body for 10.8 s (his drawn head at most 0.18 m from the
   eyes), hidden 0 times`; records 0.10-0.16 m; **0 findings**; snapshot `2026-11-20_16-45-26-453-left.png`: first person over the
   bar, his hand with the glass at the bar's height, nobody in front of the eyes.
3. **A replayed lean** (`make-walk-recording.py --plan stand:4,lean:6,stand:600 --lean-drop 0 --lean-forward 0.3 --hands chest
   --ease 0.8`, the drink fired during it): the drawn eyes moved 30 units forward in the records (y -2142 -> -2112) and his drawn
   head 26 units with them (-2127 -> -2101), 0.12-0.17 m from the eyes throughout; snapshot `2026-11-20_16-46-26-805-left.png`.
4. **The fallback** (a drink without controllers: no arm IK, nothing to drive): `his drawn head stays 0.81 m from the player's eyes,
   past what his body can take: his body hidden`, shown again at the moment's end (8.2 s hidden).
5. **Moments this lane on ME3:** 6 held (5 drinks at the bar, 1 to the booth), 0 to the 3D screen.

### 13.4 ME2 and ME1 (items 3 and 4)

1. **ME2** (stretch `20261120-171302-891-LE2-fpc7-le2`, VR_31's Save_0004, Tali's room streamed in as section 6.2, her
   conversation's start fired, hands at the chest; restored with 0 differences): the rule drove Shepard in the held conversation, his
   drawn head 0.09-0.10 m from the eyes in every record (3.73 m at the first driven tick only, before arm IK's first write: the
   0.25 s dwell keeps that from hiding him), no hide; one finding, `squad-behind` (Miranda behind the player at the opening, as
   Jacob was in section 12.3). **No ME2 moment with his pawn under the view was reached:** ME2's ANIMCUTSCENEs park his pawn at the
   world's origin (section 6.2), so the view is never with him there and the rule never acts; a level matinee that animates his own
   pawn in place (as ME3's drink does) is unseen on ME2. Moments this lane on ME2: 0.
2. **ME1** (research/69 item 45): the regression set drove him in all 16 scenes, `eyes-off-body` and the body rules never tripped,
   one hide of 0.6 s in Liara's intro moment as the script's track carried him off; ME1 moments with the view with him: 2 driven
   (the Spectre walk, Liara's intro), at most 0.12 m once driven.
3. **ME1's compiled code:** with the lane's first commit only ArmIk, BonePose, Mod and TorsoPose differ from main among the top-level
   LE1 objects (`TorsoGoal`'s new field and the head drive's reads); the ME1 commit changes `ConversationWorld` alone (212 objects
   compared, non-debug sections).

### 13.5 Left

- The owner's look in the headset (notes/headset-checklist.md): the drink's arms reaching for the animation's glass, a lean over the
  bar, the fallback's vanish.
- ME2: a level matinee that animates his pawn in place; ME3: a conversation in the world with the rule (none run this lane: the
  drinks are moments).
- The first fire of `Drinking.SeqAct_Teleport_0` after the ride plays nothing (the runner fires twice).

## 14. Lane FPC8 (2026-11-20): the scene's hands bring the glass to his face ("pick up the drink")

The owner's decision of 2026-11-20 on lane FPC7's drink: "He needs to actually move his arms, pick up the drink, and bring it up
to his face. This is the best for immersion." The drink stays Shepard's authored animation; his arms reach for the glass and
bring it to his face, which the head drive (section 13) keeps at the player's eyes. ME3 stretch `20261120-181523-465-LE3-fpc8`
(`prep.ps1 -Game LE3 -RendererPreview -BuildDir <worktree>\build-trilogy`, Save_0090, the docking officer's position 3,
`mevr setloc 0 -17549 -2078 -176700`), ME2 stretch `20261120-182957-755-LE2-fpc8-le2` (John_12's Save_0036); both restored with
0 differences.

### 14.1 What FPC7's arms did

In a head-driven moment (`BodyAwayState::torsoOnly`) each arm reached for the animation's hand bone carried by the torso's last
slide and lift (`game/ArmIk.cpp`, the `torsoOnly` block). The drink's animation leans the whole body about a metre forward over
the bar and brings the glass to that leaning face; the head drive keeps his head at the player's eyes, so the glass went where
the animated face was: **0.51 m from the drawn mouth at the sip on ME3, 0.70-0.97 m on ME2** (the broken runs below).

### 14.2 The rule (core `ik::scene_hands`, `src/core/ik/SceneHands.*`, MIT)

1. The mouth: the eyes' midpoint 8 cm along the body's down, expressed in the head bone's frame (`MouthInHead`), so the same point
   rides the animated head and the driven one.
2. Per hand, from the writer's own call (the animated pose before the torso solve, the driven head after it):
   - the face's goal: `Compose(Relative(animatedHand, animatedHead), drivenHead)`: the hand's place and tilt from the head, as
     authored, carried to the driven head;
   - the animation's place: the animated hand (component space: where the glass stands on the bar), within the arm's reach from
     the driven shoulder (upper arm plus forearm, the pose's own lengths); past it, the nearest reachable point on the line from the
     shoulder toward it (`WithinReach`);
   - the progress toward the face: 1 within `nearUnits` (0.30 m) of the animated mouth, 0 past `farUnits` (0.45 m), linear between
     (`FaceProgress`); stepped over the writes at most one full swing per `swingSeconds` (0.5 s, `StepProgress`); the weight its
     smoothstep (`WeightOf`). Position lerped, rotation normalized-lerped, the result held within the arm's length.
3. Why the swing: the animation brings the hand from the bar into the face's zone in about 0.25 s while the two goals stand up to
   0.7 m apart; by distance alone the glass crossed that in a quarter second (measured: 0.69 -> 0.20 m between two traces 0.25 s
   apart). Stepped, 0.70 -> 0.40 -> 0.07 m.
4. Tests (`tests/SceneHandsTests.cpp`): the drink's shape (head 1 m forward and 35 degrees down, driven back to the eyes): the glass
   on the bar reached exactly; past the reach on the line, at the arm's length; the sip's glass within 5 cm of the driven mouth with
   the authored tilt relative to the head; no goal past the arm's length over a 3,000-point grid; the blend continuous (halving the
   step halves the largest move); the measured lift's swing (each frame's move under 0.6 of the unstepped one, the face reached after
   0.5 s); NaN keeps the animation.

### 14.3 Where it runs

- `engine/BonePose`: `SetSceneHands(SceneHands)` (renewed every arm IK tick, lapses in 0.5 s, cleared at the start of every tick
  so no on-foot write ever sees it; not a `Request` field, so ME1's other objects don't change). In `Write`, when set and the request
  has `head` (and `eyes` for the mouth): the animated head and both hands are read after the goal-frame step and before the torso;
  each component-space arm goal is replaced by the retarget before the collar, `reachScale` skipped; `SceneHands::apply = false`
  measures only (the broken run). `LatestSceneHands()` for the records.
- `game/ArmIk`: set in the `torsoOnly` block (the sequels' head-driven moments). ME1 never sets `torsoOnly` (its moments and
  conversations keep the arms on the controllers): untouched.
- Console (both sequels): `mevr convo headdrive arms [blend|carry] [nearM farM [swingS]]` (carry: FPC7's goals, the rule measured
  only: the before picture), `mevr convo headdrive arms trace on|off` (a log line four times a second in a moment:
  `conversation world: moment N at T s: scene hands {...}`).
- Records (`player.sceneHands`): `applied`, per hand `source` (face, place, blend), `faceWeight`, `targetWeight`, `fromMouthM` (the
  animated hand from the animated mouth), `toDrivenMouthM` (the goal from the driven mouth), `clamped`, `shortM` (how far the reach
  leaves the hand short of the animation's place); `props`: every primitive hanging on his mesh (`engine/skeleton::Attachments`) with
  its bone, the `hand` holding it (the bone at or under a hand bone), `lagM` (its place against its bone's this frame) and
  `fromMouthM` (from the drawn mouth). `tools/scene_audit.py`'s rule **prop-off-mouth**: a hand all at the face, what it holds over
  0.25 m from the drawn mouth.

### 14.4 ME3: Purgatory's drink

1. **The prop rides the hand bone in the same frame:** the glass (`StaticMeshComponent_40`, its liquid `_41`) hangs on `Prop01`
   under the right hand; its place equals its bone's this frame (`lagM` 0.000 in every trace of every run), so it follows the
   retargeted hand with no lag; nothing to fix.
2. **With the rule** (`convo-blend4-182808`, the trace): the right hand is the animation's place until 5.0 s, swings 5.0-5.5 s, the
   face 5.5-6.8 s, back by 7.8 s; **the glass 0.03-0.22 m from the drawn mouth through the sip** (0.03 at 5.76 s), the liquid
   0.10-0.15 m; 0 findings; his head 0.10-0.21 m from the eyes all 10.8 s. `convo-blend1-182106` and `convo-blend2-182326` (before
   the swing: the glass 0.06 and 0.03 m from the mouth at the sip, but 0.69 -> 0.20 m in one quarter second on the way up).
3. **Snapshots:** `2026-11-20_18-21-18-133-left.png` (5.2 s, level gaze: the glass rising in his right hand into the view),
   `2026-11-20_18-23-40-253-left.png` (5.4 s, 25 degrees down: the glass at the face, the near edge of the view),
   `2026-11-20_18-28-21-776-left.png` (5.4 s, with the swing: the glass in the hand at chin height), `2026-11-20_18-21-16-122-left.png`
   and `2026-11-20_18-23-39-109-left.png` (3.2 and 4.3 s: the pick-up).
4. **The broken run** (`convo-carry-182636`, `mevr convo headdrive arms carry`): the glass 0.51-0.60 m from the drawn mouth at the
   sip; **prop-off-mouth** caught it (0.51 m at 6.0 s).
5. **The pick-up doesn't reach the glass.** The animation's hands are **0.83-0.91 m beyond the arm's reach** (`shortM`) while it
   reaches for the glass: the animated body leans that far over the bar, the driven body stands under the player. The arms stretch
   toward it and stop at the bar's near edge (the 4.3 s snapshot: both hands at the edge, the glass a third of a metre further); the
   glass then appears in his hand when the game equips its prop (4.37 s, the bar's glass hidden by its visibility track). An owner
   question (the report): the player steps up, the bar's glass is brought within reach for the scene, or as now.
6. **A stick walk breaks the drive** (`convo-walk-182902`, `-Walk 0.7`): the view walked 0.83 m toward the bar, the drive let go after
   3.8 s (the view no longer with his pawn: the moment's 0.4 m), the hands went back to the arm IK's own (`hands-off-controllers`
   0.40 m). Walking up to the glass would need the drive to follow a view that walks off its pawn.
7. The fourth drink (`convo-blend3-182720`) is the booth walk: no drive, `hands-off-controllers` 18.3 m (the view at the bar, his
   body at the booth; FPC7's case, not new).
8. Moments this lane on ME3: 6 held (5 drinks at the bar, 1 to the booth), 0 to the 3D screen.

### 14.5 ME2: Kasumi's bar (a moment that owns the arms, the first on ME2)

1. **Reached:** John_12's Save_0036 (the Normandy's crew deck) has `BioD_Nor_280Kasumi` loaded. `mevr instances Engine.SequenceOp
   Drinks.BioSeqAct_BioToggleCinematicMode_0`, `mevr activate 0 0`, then `conversation-world.ps1 -Game LE2 -Start
   fire:Engine.SequenceOp:Drinks.SeqAct_Interp_3 -StartInput 0` (6.6 s, the census's ME2 #1). The first fire from the crew deck
   takes Shepard 15 m to the bar (the view joins him under a dip); every later fire plays the drink with the view with him, held as
   a moment with the head drive (`a matinee's move track walks Shepard 2.5 s into the cutscene`).
2. **With the rule** (`convo-kblend-183421`): the glass (`RightIndexFinger`'s prop) **0.12-0.22 m from the drawn mouth** through the
   sip (5.3-6.5 s); `shortM` 0.78-0.97 m (the same over-the-bar lean). **The broken run** (`convo-kcarry-183448`): 0.70-0.97 m,
   prop-off-mouth caught it (0.85 m). ME2's armour hangs on `Chest`, `Chest2` and `LowerBack` (props without a hand, left out).
3. **Found, not fixed (section 13's rule):** the head drive leaves his drawn head **0.44-0.48 m from the eyes** in this drink (records;
   `eyes-off-body` in both runs), under the 0.6 m hide; 1.20 m at the first held tick before arm IK's first write. ME3's drink stays
   within 0.21 m. The lean here is beyond the torso's bend and the capped slide.
4. **The snapshots of ME2's moment show the room, not the bar** (the view's yaw, the drink faces elsewhere): the records are the
   evidence there; a run that turns the view to the bar is left.
5. Moments this lane on ME2: 4 held (Kasumi's bar: the walk there, then 3 drinks), 0 to the 3D screen.

### 14.6 ME1

No behaviour change: ME1 never sets `torsoOnly`. The LE1 mod's objects against 12357d08 (non-debug sections, `.chks64` aside): 207
identical; `ArmIk`, `BonePose` and `Skeleton` differ by the new code, `Mod` by `__DATE__`/`__TIME__` only, `ConversationWorld` by
its sections' order only; `SceneHands` new. No ME1 commit, so the regression set wasn't run.

### 14.7 Left

- The owner's look in the headset: the swing up to the face and back, the glass at the mouth, the arms stretched short of the bar's
  glass at the pick-up (notes/headset-checklist.md).
- The pick-up gap (14.4 item 5) and ME2's 0.45 m head gap (14.5 item 3).
- Other scenes that bring props to the face (research/74's census: ME3 drinks 74 in all, ME2's Afterlife bar as conversations: the
  arms there are the controllers').

## 15. Lane ACT1 (2026-11-20): scene actions, and the script's black screen on the sequels

The owner's drink ("We pick it up ourselves through the model. There's no animation") is a system of its own:
[research/75-scene-actions.md](75-scene-actions.md). What it changed here, in `game/SequelConversationWorld`:

1. **The script's black screen counts as the game's black** (`SFXGame.BioSeqAct_BlackScreen.Activated`, actions 0 and 2; ME1's
   `UnderGameBlack`): the pass-out's booth walk (section 13.3, 18.9 m apart) now takes the view with him (`under the game's fade to
   black the script moved Shepard 21.21 m: the view goes with him`, twice), and a walk under one black is followed under one dip.
2. **A moment whose host view is no world view** (ME3: its first seconds, a held matinee throughout) builds its frame from the held
   place and the fresh head (`the host's view is no world view yet`): before, arm IK and every rule needing the drawn eyes had no
   frame there.
3. `Moment()` for the action's adapter; a claimed matinee is held in first person at once; the head drive's arms are the
   controllers' while an action owns them (`!scene_action::OwnsArms()`).

## 16. Lane ACT2 (2026-11-20 night): the scene at once, the rule of first person

The owner: Shepard's authored animation never plays on the body the player sees in first person ("This is a rule"; then "a
general rule"). In scene actions every end (put down, B, the timeout) plays the held matinee through to its end in one tick
(`PlayRate` 1000), its `Completed` firing as at a normal end; the glass is put on the bar within reach. The design, the runs on ME3
and ME2 and what still conflicts with the rule in this module's moments (the authored animation under the head drive and the scene
hands of sections 13-14 wherever no scene action acts; ME2's Kasumi bar leaning Shepard over the bar at its first frame) are in
[research/75-scene-actions.md](75-scene-actions.md) sections 0 and 10. Nothing changed in `game/SequelConversationWorld`.

## 17. Lane FPC9 (2026-11-22): ME1's formation and remote shots on the sequels (research/69 item 46)

1. **The formation** (`game/SequelCircle.inc`, ME1's core rules): `FormSequelCircle` makes the ring through the player and the owner
   (`cw::MakeFormation`) with a place for the conversation's people and the squad within a walk of the player, as the squad
   gathers or when the player is first in the exchange; the squad's places are the ring's (`cw::FreePlaces`, `cw::AssignSpots`,
   `cw::JoinCirclePlace`); someone within talking range stays only where nobody then stands in a line (`cw::SeeEachOther`).
   `[Cinematics] worldCircleFormation`, `worldCircleLineDeg`.
2. **Remote shots** (`TickMoment`): with `worldRemoteShots = screen` (the default since the owner's yes, 2026-11-22) the game's camera past
   `worldRemoteShotM` (30 m) from the player's place (and from Shepard unless his pawn is parked at the origin, where ME2 plays a
   stand-in) for 0.3 s ends the moment's view: the 3D screen until the cutscene ends, the place on foot kept (`gMomentsRemote` in
   `mevr convo world`). Parking alone is no remote shot on the sequels (ME2's rule of section 6.2 stays). `mevr convo remote
   screen|follow|auto`.
3. **ME2 in the game** (fake headset, stretch `20261122-121021-944-LE2-fpc9-tali`, Tali's reintroduction as section 6.2, with
   `mevr convo remote screen`): the cutscene held in first person, **0 remote shots** (its camera films the room); the conversation
   `formed round you toward SFXPawn_Tali_1 (1.5 m away): a ring of 5`, Prazza and Miranda walked 1.3 m into it and arrived 0.30 m
   from their places, Jacob's walk ended 1.08 m short (the AI's own stop), so for one record Miranda stood in a line with the
   player seen from him (`in-a-line`); the moment's known findings (section 9.6) unchanged. ME3 not run this lane (its hub people
   are stunt actors that never walk: the formation changes nothing there but the squad's places).

## 18. Lane FPC10 (2026-11-22): ME1's clusters and authored formations on the sequels (research/69 item 48)

1. **The clusters** (`game/SequelCircle.inc`, ME1's core): `FormSequelCircle` plans with `SequelClusters` when
   `[Cinematics] worldCircleClusters` (1) and the formation are on: each of the conversation's people and the squad (`SquadPawns`)
   within a walk, their lines still ahead (`cw::LinesAhead` over `ReadDialogGraph`, `PersonOfIndex` for the actor), the most the
   primary, none silent (a silent one not of the squad farther than 3.5 m from both the player and the owner stays out),
   `CanCircleWalk` for who walks; `cw::PlanFormation`. Log `conversation world: circle: the clusters: <shape> round you and
   <owner> (N lines ahead), score S: ...`. The squad's gathering takes each squadmate's planned place; the silent of the
   conversation not of the squad join once ("stands with the group, silent"). The records' `circle` has `shape`, `innerPlaces`,
   `places`, `plan`, and its members at their places (they were drawn on the ring at their angle).
2. **Authored formations** (`JudgeSequelAuthored`, once, when the circle would form): the conversation's people and the squad and
   the people within 12 m of the owner (`NearPawns`), seated by the head over the place (`HeadPoseOf`), the eyes the player's;
   `cw::AuthoredFormation`. A group facing you: its people go to `gCircle.out` (never join) and never walk; an audience or a rank:
   `gCircle.authoredKept`, no circle (`worldAuthored = keep`, the default; `log`: named only). The records' top-level `authored`.
3. **ME2 in the game:** see the run below (Tali's reintroduction).

## 5. How to check ME1 is unchanged

The LE1 objects of every translation unit this lane touched (Mod, ConsoleRequest, ReflectCheck, ModLoader, PadMerge,
MainMenuSettings, SequelConversationWorld) are compared with main's build, COFF sections without the debug ones
(`scratch/fpc/objcmp.py`, private). Result in the lane's report.

## 19. The black box round the view (2026-11-29, the owner's report talking to Jacob)

**Symptom** (report `2026-11-29-193916-LE2`, Biop_Procer, the first conversation with Jacob, first person in the world): "a black
box around my eyesight so I can't see anything in my peripheral". The same thing as the cinematic detector's old "white box"
([CINEFLAT] in `src/halcyon/le2/me2_xr.cpp`): the scene in a window in the middle of the headset, black round it.

**Evidence.** The report's snapshot JSON: `stereo.submitted.leftFov` / `rightFov` = `[-0.5236, 0.5236, 0.31401, -0.31401]` (a
60 x 36 degree window, 16:9) while `stereo.runtimeFov` is about -54/+40 x +44/-55 degrees; the projection layers declare
`fov` +-30 x +-18 degrees. `cineScreen.active` false, `firstPerson.semanticMode` conversation and the log's `conversation world:
the view held at the player's place ...`: the conversation was held in the world (T49), not on the 3D screen. The heartbeat's
camera FOV was 70.0 on foot and 23.9 (the director's shot) in the scene.

**Cause, two parts.**

1. `SequelConversationWorld`'s placement took the held view's FOV from the player camera's POV at that moment, which in a
   conversation is the director's shot (23.9 degrees), clamped to 60 (`gC.fov = clamp(*pov->fov, 60, 110)`). The held view is a
   view on foot; its FOV should be the one on foot (70).
2. ME2's renderer (`calcview_hook.cpp` `ApplyFov` and the fill at the source) widens a view to the headset's window only when its
   FOV is gameplay's: a half-FOV under 0.59 rad (34 degrees) with no weapon out is taken for a cutscene and left raw
   (`[FOVEXIT] reason=narrowNoWeapon`), and the submit declares what was rendered. The held view at 60 degrees (half 0.5236) fell
   into that exit: rendered and declared at 60 x 36 degrees. ME3's tree has no such exit (it fills every gameplay view), so ME3
   didn't show it.

**Fix** (one rule for every first-person conversation and the galaxy map, not per scene):

- `src/halcyon/le2/calcview_hook.cpp`: a view the mod holds at the player's place (`MevrSeams::WorldViewHoldBegin` said yes for
  this build: `t_mevrWorldViewHeld`) is a view on foot: `ApplyFov` and the fill at the source never take the narrow exit for it,
  so it renders and declares the headset's window. The cinematic detector reads the raw FOV published before the fill, so it is
  untouched.
- `src/game/SequelConversationWorld.cpp`: the placement's FOV is the view on foot's (`gFootPov.fov`), the camera's only without
  one.

**Check:** in a held conversation on ME2 the snapshot's `stereo.submitted` FOV equals the eyes' (the symmetric window, not +-30 x
+-18), and `MELE2VR_Log.txt` has no `[FOVEXIT] reason=narrowNoWeapon` while the conversation is held.

## 20. The speaker relit at every shot; Jacob turned away (2026-11-29, the owner's reports talking to Jacob)

### 20.1 Lighting "on a cadence"

**Symptom** (report `2026-11-29-203333-LE2`, Biop_Procer, `procer_leading_intro_d`, held in the world): "different textures or
different lighting ... applied to him during this conversation ... on a cadence". The log's director's shots changed every 3-4 s
(`the director's near plane is N units in this shot` at 20:32:59, 33:03, 33:06, 33:10, 33:14, 33:18): the cadence is the
director's cuts.

**Cause [verify in the game].** ME2's and ME3's conversations carry a lighting track, `SFXGame.BioEvtSysTrackLighting`
(`m_aLightingKeys`, each a `BioConvLightingData`: `KeyLight_Scale_*`, `FillLight_Scale_*`, `RimLightColor`, `RimLightScale`,
`RimLightYaw`/`RimLightPitch`, bounced and wrap lighting, `bUseForNextCamera`), keyed per shot: the speaker is relit for each
camera angle. From the player's place the same person is relit every few seconds for a camera nobody looks through. LE1 has
no such track. The other candidate, the director's camera's post-process (`Camera.CamPostProcessSettings`,
`CamOverridePostProcessAlpha`), is untouched by this fix; if the change stays, it is next.

**Fix:** `game/SceneLighting` (shared by the sequels; called by `game/SequelConversationWorld` each tick while a conversation is
placed in the world): every live `BioEvtSysTrackLighting` gets the engine's own `Engine.InterpTrack.bDisableTrack` (the matinee
skips a disabled track); the ones it switched off are put back when the conversation ends. `[Cinematics] worldLighting = 1`
keeps the director's lighting. Log `scene lighting: ...: N of the director's lighting tracks switched off` and `... on again`.
ReflectCheck rows `CheckSceneLighting`.

**Check:** in a held ME2 conversation the log names the tracks switched off, and a pair of snapshots of the speaker taken
across a cut shows the same light on his face (A/B with `worldLighting = 1`).

### 20.1a The fix acted too late; the three games compared (2026-12-02)

The owner, on the build with 76d063b1 and 58e7ee86: "I didn't see any change with how Jacob looks". The log (23:42:42-44):
`scene lighting: ... 8 of the director's lighting tracks switched off` 1.7 s after `conversation 1 ... begins`, and no
`director's colour grade` line at all. Read offline with `tools/conversation-scan` (`--class-dump BioEvtSysTrackLighting --only
BioD_ProCer_200Catwalk_LOC_INT`, `--class-census` and `--class-dump CameraActor` / `InterpTrack*Prop` on every game):

- **Each lighting track has one key at time 0** of its line (`m_aTrackKeys = [{fTime=0}]`), `bLockEnvironment=true`, so the
  first line's light is set before the hold switches the tracks off and stays. Jacob's (`hench_leading`): key light scaled
  R1 G2 B2 (a cyan cast), a rim light at 4x, `RimLightControl=RLCT_Camera` (aimed from the camera: the game's camera is still
  the director's, so the rim swings at every cut), `LightingType=ConvLighting_Cinematic`. The player's: key R2.5 G4 B4, rim 2x.
  Switching the tracks off stops new keys only; the track instance keeps the light from before (`BioEvtSysTrackLightingInst.
  InitialLightingData`, `ResetLightingData`). The cinematic/exploration blend is native (`BioDynamicLightEnvironmentComponent.
  BioState`, `LastFrameWeight_Cinematic` / `_Exploration`) [verify where it is set: Ghidra].
- **No camera in any game carries a colour grade**: 0 `bOverride_*` set in the stored `CamOverridePostProcess` of 654 (ME1),
  1,240 (ME2) and 1,402 (ME3) camera actors, and no matinee track drives one (the float/vector/colour property tracks drive
  `FOVAngle`, `DrawScale(3D)`, light brightness, radius and colour, fog, ME3's radial blur). `game/DirectorGrade` (58e7ee86) is
  a no-op on all three games.
- **Per game** (exports in all packages): ME1 has **no** lighting track; its characters have the same light environment (key and
  fill scales, a rim light that can follow the camera, the cinematic/exploration weights), so what puts them in cinematic
  lighting there is native [verify]. ME2: 32,685 `BioEvtSysTrackLighting` in 1,223 packages. ME3: 80,226 in 1,368 packages, and
  its key adds a real light rig (`FBioConvLightingData.LightRig`, the environment's `CinematicLightRig`; 4,789 `SFXLightRig` in
  1,168 packages). Matinee-animated level lights (ME1 96, ME2 ~450, ME3 ~270 distinct brightness and colour tracks) are lights in
  the world, right from any eye: left alone. ME1's Normandy romance rooms insert a post-process by script
  (`BioSeqAct_InsertPostProcess` in `BIOA_NOR10_09{ashley,kaidan,liara}_DS2`): world-wide, the same in any view.
- **A lever that exists:** `[Cinematics] worldCamera = 1` holds the game's camera at the player's place after its update (all
  three games), so a rim light aimed "from the camera" comes from the player's eyes: the A/B for the swinging part.

**Next (one shared module, a per-game adapter):** the tracks off from the conversation's first tick; at the hold, each live
lighting track instance's `InitialLightingData` written back to its actor's light environment (ME3: its rig too); a log of the
speaker's environment (key, fill, rim, control, weights) at each cut, which is the measurement; ME1 measured the same way before any
change there. Checked by a snapshot pair across a cut on the fake headset (Jacob on ME2; an Eden Prime conversation on ME1).

**Built 2026-12-03 (not run):** `game/SceneLighting` `Hold` from the sequels' first tick of a conversation begun in the world
(`SequelConversationWorld`, before the placement), each person's first-seen `InitialLightingData` written back while it differs
(`Keep`, the environment's key, fill, rim fields, `bLockEnvironment`, ME3's `CinematicLightRig`, then
`bHasDirtyInterpProperties`); `Watch` logs each person's light on change (sequels: `conversation world: X's light: ...`, ME1:
`convo: X's light: ...`), measure-only on ME1. `game/DirectorGrade` removed. ReflectCheck: `CheckSceneLighting` (the track
instance, its group actor, `InitialLightingData`'s members), `CheckLightEnvironment` (all games).

### 20.2 Jacob walking backward and back

**Symptom** (the owner, the same session): "Jacob was standing still, and then a next animation frame where it's as if he was
walking backward and then stood up back to his position ... is our system too sensitive on user movements?"

**What the log shows** (report `2026-11-29-204118-LE2`, `procer_techpwrs_tutor_a_d`, 20:38:57): the stage put Jacob 1.7 m away
at the start and the squad rule put him back; the circle walked him 2.65 m to his place (the game's AI, `MoveToGoal`), where he
turned to face the player (-74 degrees); 0.1 s later the audit tripped `speaker-behind: Jacob speaks to the player 158 deg from
where his body faces`, and the stage's placements after that were withheld with their facing kept ("turned as the scene
wants"). The stage's facing for his mark, applied at the circle's place, turned him away from the player, and its next facings
turned him again. The player's movement does not move him (the circle formed once; nobody walked again).

**Cause:** the sequels have no body re-face: ME1 turns someone the stage turns toward Shepard's hidden mark or away from the one
they talk to, at an eased pace (`worldTurn`, `cw::MayReface`, `StageFacingForPlayer` in `game/ConversationWorld.cpp`); the
parity ledger's G36 names it as a gap. **Not fixed here**: the port of ME1's re-face to `game/SequelConversationWorld` is the
next step. (Done in section 21, where the measurement found a second, larger cause.)

## 21. Continuity: no drawn body pops (lane POSE1, 2026-11-29)

**The owner's words** (the session of report `2026-11-29-204726-LE2`, read only): "characters would almost have discrete animation
frames and they wouldn't transition"; of Jacob, "standing still, and then a next animation frame where it's as if he was walking
backward and then stood up back to his position"; and later, of the fix, "Ideally I want a robust fix. I don't know how we can have
a good enough rule that will make the scene more dynamic". Their design answers during the lane (relayed by the coordinator): continuity
first (a re-stage near where someone stands is dropped), no near-enough thresholds as the main mechanism but a layer that keeps
every drawn body continuous, dead blending as an A/B against inertialization, the camera's cheats dropped, a real re-stage carried
out out of the player's sight, and ME1's transitions not taken as the model ("ME1 still has some strange behaviors").

### 21.1 The measure (the property)

`cw::JudgeMotion` (`core/vr/SceneContinuity`, unit-tested): after the camera's update (the last game-thread point before the frame
is drawn; UE3 updates the cameras after every actor's tick), each person of a held conversation is sampled: the pawn's yaw and
place, and the pelvis and head bones in the body mesh's component space (against the pawn). A tick's change faster than a body
moves is a jump: the yaw past max(15 deg, 240 deg/s x the tick), the place past max(8 cm, 3 m/s x the tick), a bone past max(8 cm,
3 m/s x the tick); a real walk (ours, the circle's, a matinee's track) excuses the place and the yaw. The live audit's `pose-jump`,
per jump `conversation world: pose jump: ...` with the line's entry, the time into it, the director's shot count (each new near
plane) and the time into the shot; the end's `conversation world: continuity: ...`; the summary's and the records' counts
(`tools/scene_audit.py`'s `pose-jump`).

### 21.2 Before: what pops, and why (the fake headset, 2026-11-29 22:08-22:25, session `20261129-220653-228-LE2-pose1`)

Played with `tools/scene-reach.ps1` (Lazarus's fixtures; the fake headset runs at about 30 fps, so a tick is 31-37 ms) and
`mevr convo facing off`, `mevr convo poseblend off` (the old behaviour):

| Scene | Jumps | Facing | Pose | Within 0.25 s of a new line | Largest |
|---|---|---|---|---|---|
| `procer_leading_intro_d` (Jacob, the catwalk; 10 lines, 8 shots) | 9 | 3 | 7 | 5 | Jacob yaw 50 deg, pelvis 28 / head 35 cm |
| `procer_vixen_intro_d` (Miranda, Jacob, Wilson; 12 lines, 9 shots) | 21 | 6 | 16 | 12 | Jacob's pelvis 241 cm, Wilson's 134, Miranda's 83 |

Two causes, both seen in the per-jump lines:
1. **The facing set at once** at a cut or a line (`SetPositionRotator`'s facing-only path, section 2): Jacob 50 and 40 degrees in
   one tick on the catwalk, Wilson 25 and 37, Miranda 25, 31 and 45 at the shuttle bay. This is section 20.2's cause.
2. **The line's own start pose, metres off the pawn** (the brief's second suspect, now measured): at the first frame of entry 7
   Jacob's pelvis and head jump 241 and 238 cm in the mesh's own space, Wilson's 134 cm, and Miranda's 83 cm at entry 8; for the next
   0.2 s Jacob's pelvis moves 10 cm a tick (3 m/s) back toward the pawn. The flat game moves the actor onto the stage's mark and cuts;
   the line's animation walks the body in from its authored start. With the placement withheld (people kept where they stand,
   ME1's rule) the body starts metres from its pawn and walks back to it: the owner's "walking backward and then stood up back to his
   position". The mech beside Jacob on the catwalk (`SFXPawn_ProCer_SabotagedMech_0`) pops 12-22 cm at each of its line starts.

### 21.3 What was built (shared core, the sequels' adapter; ME1 unchanged)

- `core/ik/Inertial` (unit-tested, `tests/InertialTests.cpp`): the pose blend. Inertialization (Bollo, GDC 2018: an offset per bone
  in its parent's space, critically damped, the drawn velocity carried in) or dead blending (Holden 2023: the drawn pose carried
  along its decaying velocity, smoothstep to the game's), one key (`worldPoseBlendKind`); a pop is a bone moving faster than 4 m/s
  or 900 deg/s between two animated poses (the IK helper bones, `LHIK`/`RHIK`, left out of the test: they jump by design); the blend's
  time stretched so no bone glides faster than 2.5 m/s (`worldPoseGlideMS`; the critically damped offset's fastest is about
  1.74 x0 / T); the face (everything below the head) keeps the animation's own local transforms, so lip sync never lags. The root
  lock (`StepRootLock`): a pelvis that jumps more than 0.3 m in one pose is drawn where it stood, the whole pose shifted back, until
  the animation's pelvis is back within 5 cm (the walk-in played in place).
- `engine/ScenePose`: the stage in engine/BonePose's UpdateSkelPose hook for the published meshes (the sequels only; before the hair
  stage). No static initializer nor TLS: ME1's mod links its code (as every game's, unreferenced) and never runs it.
- `core/vr/SceneContinuity` (unit-tested, `tests/SceneContinuityTests.cpp`): the property, the facing (`StepSceneFacing`: kept within
  10 deg, the camera's cheats, ME1's hold for the player, out of sight at once, else a wait of up to 3 s, else ME1's eased turn at
  60 deg/s; ME1's re-face and way home on top), the cheat test (`JudgeCameraCheat`).
- `game/SequelContinuity.inc`: the adapter (the facts from the game, the writes after the camera's update: `Engine.Actor.SetRotation`
  and `SFXGame.BioPawn.BioSetDesiredRotation`, the meshes to the stage each tick, the deferred places, the trail for the menu's
  report); `docs/systems/conversations-world.md` "Continuity" has every key and log line.

### 21.4 After (the first stretch's second pass: the inertial blend and the facing, no root lock, no cheats nor out-of-sight yet)

| Scene | Jumps | Facing | Pose | Largest |
|---|---|---|---|---|
| `procer_vixen_intro_d` | 15 (was 21) | 0 (was 6) | 15 | 19 cm a tick (was 241 cm at once) |

Every one of the 15 left is the blend's glide of entry 7's and 8's big pops (10-19 cm a tick for 0.2 s, 3-6 m/s): the reason for the
stretched blend time and the root lock (21.5). The facing: Jacob eased 7 times (the scene's largest at once 28 deg), Wilson 6 (36),
Miranda 4 (127) with 2 re-faces for the player and 1 way home. The blend's cost: 8-11 us a pose on average, at most 657 us (Miranda's
first, binding her skeleton), 110-142 bones each (33-61 the face's). `procer_leading_intro_d`'s second play did not start (the
scene-reach fire found no start: section 21.6) and `procer_techpwrs_tutor_a`'s approach stalled in both passes (as in lane RUNS1).

### 21.5 The owner's additions, built the same day

- **The root lock and the glide limit** (21.3): from 21.4's data, the line-start pops were the body put metres off its pawn and
  walked back; the blend alone turned a 2.41 m pop into a 0.4 s glide (6 m/s). Now the pelvis is held where it stood and the blend's
  time is stretched to keep under 2.5 m/s.
- **Dead blending** as an A/B (`worldPoseBlendKind`, `mevr convo poseblend dead`).
- **The camera's cheats dropped** (`cw::JudgeCameraCheat`; `worldCameraCheats`, `worldCheatGainDeg` 10, `worldCheatPlaceM` 0.6): a
  re-stage whose new facing points toward the director's camera of the new shot (the game's camera after its update) 10 degrees or
  more than the old facing did, moving the place at most 0.6 m and turning no nearer the one the person attends to.
- **A real re-stage out of the player's sight** (`worldRestageMoves`, `worldRestageWaitS` 3, `worldRestageViewDeg` 70,
  `worldRestageKeepM` 0.5): a facing, or a bystander's place (never someone the circle, the squad or the owner's stay holds), carried
  out at once while the person is outside the drawn view's 70-degree cone about where the head faces (head and middle both), else
  waited for up to 3 s from the first deferred word (a newer word replaces the old one, the wait goes on), then turned to in view at
  60 deg/s or walked to with the game's AI. Never a teleport in view.

### 21.6 The numbers (fake headset, 2026-11-29; four launches, sessions under `%LOCALAPPDATA%\MEVR\sessions`)

The second stretch onward ran at about 125 fps (8 ms ticks; the first at 32 fps had builds of mine loading the machine), and from
the third the property counts what the player could see apart from what happened out of his sight (the replayed head looks one way,
so in Miranda's scene most of the line-start pops happen beside or behind the view).

| Scene, pass | Session | Drawn jumps (seen + out of sight) | Facing | Pose | Notes |
|---|---|---|---|---|---|
| catwalk, off (the old snaps) | `...220653-228-LE2-pose1` | 9 | 3 | 7 | Jacob 50 deg, 35 cm; the mech 12-22 cm at its lines |
| catwalk, off | `...224942-617-LE2-pose1c` | 3 + 6 | 3 | 1 | the same scene, the split measure |
| catwalk, all on (inertial) | `...223148-847-LE2-pose1b` | 0 | 0 | 0 | Jacob: 30 re-aims under 10 deg kept, 4 deferred (the wait's reset, fixed after) |
| Miranda, off | `...220653-228-LE2-pose1` | 21 | 6 | 16 | 12 at line starts; Jacob 241 cm, Wilson 134, Miranda 83 |
| Miranda, off | `...224942-617-LE2-pose1c` | 1 + 20 | | | |
| Miranda, blend and facing only (no lock) | `...220653-228-LE2-pose1` | 15 | 0 | 15 | every one the blend's glide of a 2.4 m pop |
| Miranda, all on (inertial) | `...223148-847-LE2-pose1b` | 6 | 6 | 0 | the 6: facings applied out of sight on purpose |
| Miranda, all on (dead) | `...223148-847-LE2-pose1b` | 7 | 7 | 0 | the 7 out of sight likewise; 4 camera cheats dropped |
| Miranda, all on (inertial, final) | `...224942-617-LE2-pose1c` | 0 + 8 | 0 | 0 | 12 facings out of sight, 1 waited 0.7 s, 2 cheats dropped |
| catwalk, all on (inertial, final) | `...230606-002-LE2-pose1d` | 0 + 1 | 0 | 0 | Jacob: 3 deferred, 2 timed out and turned in view; the mech's blend at most 0.98 s |
| Miranda, all on (dead, final) | `...230606-002-LE2-pose1d` | 0 + 7 | 0 | 0 | 10 facings out of sight, 1 waited 0.8 s |

So on both scenes, from the old snaps to the final defaults: the jumps the player could see 3 to 0 (catwalk) and 1 to 0 (Miranda),
every jump drawn 9 to 1 and 21 to 7-8, the pose jumps 7 to 0 and 16 to 0; what is left is out of his sight by design (a re-stage's
facing taken while he looks elsewhere).

The blend, per person and scene (inertial): Jacob 14-80 pops, Wilson 36-139, Miranda 6-24 (most from finger and IK-helper bones; the
helpers left out of the test since); the root lock engaged once each in Miranda's scene and held 84 cm (Miranda), 134 cm (Wilson) and
241-249 cm (Jacob) for the rest of their line; the longest blend 0.45-1.7 s; 9-20 us a pose on average, at most about 0.6 ms (binding
a skeleton). Dead blending and inertialization both leave no pose jump in sight; dead blending's blends ran longer (1.18-1.45 s
against 0.58-1.73 s) for the same pops; inertialization stays the default (`worldPoseBlendKind = inertial`), the A/B a key away.

**The mech**: on the catwalk the sabotaged mech's skeleton jumps up to 65 m between poses (a broken machine's parts), 751 pops in a
minute, and the blend had stretched to 45 s and drawn it in between poses the whole scene (the second stretch). Since then a gap over
3 m is taken as the game draws it, and no blend lasts over 2 s.

**The camera's cheats**: 0 on the catwalk, 2-4 in Miranda's scene (Jacob, 12 deg nearer the lens, his place unchanged, a little away
from whom he attends to). The rule fires rarely; the other re-stages' camera angles are now in their log lines.

**Not reached by script**: `procer_techpwrs_tutor_a` (Jacob and Wilson's tech-powers lesson): scene-reach's approach stalls 0.01 m short
of a waypoint (as lane RUNS1 found), and standing the player in its `BioTriggerVolume` by `mevr setloc` began nothing in 10 s (the
level's state gates it). `procer_leading_intro_d` plays once per launch: its second play's fire finds no start (both stretches).

### 21.7 What is not done, and the follow-ups

- **The headset**: nothing here was seen by a person; the property is a measure, not an eye (notes/headset-checklist.md has the
  line). Open questions for that check: does a 2.4 m walk-in played in place (the root lock) read as a shuffle; do bodies that
  blend for 0.4-1.7 s at a line start look slow; do the out-of-sight facings ever catch the eye at the edge of the view (the cone is
  70 degrees, `worldRestageViewDeg`).
- **ME3**: built and unit-tested, not run (its stunt actors take the pose blend, their facing stays the scene's).
- **The tech-powers lesson** was not reached by script (21.6).
- **Bones that flip**: a finger's or an IK helper's local rotation jumps 160-180 degrees at some pops (`offsets at most ... 167 deg
  (LeftRingFinger)`): blended, a finger turns over half a second; seen by no one yet.
- **The canary** for `pose-jump` on ME2 waits for the set's baselines played with the continuity on (`tools/scene-audit-canaries.json`).
- **ME1** (not changed here; for its batch with its regression set): its keep-in-place eases every facing set at once for anyone not
  engaged with the player (no keep under a few degrees, no camera-cheat test, no out-of-sight carry), so the director's per-shot
  re-aims become a string of small visible turns; its "gradual" test (under max(2, 360 x the tick) degrees: 12 degrees at 30 fps)
  follows the game's at-once facings below that size in one tick, and its eased turn's goal is dropped 1 degree short, so the stage
  re-asserting the facing ends each turn with a one-tick snap; it has no pose blend and no root lock, so a line's start pose pops (and
  a walk-in from a withheld mark would walk back to the pawn, as Jacob's did here); a placement the game repeats (`cw::Insists`, up to
  1 m) is accepted at once, a snap; its walk to the stage's marks (`worldWalk = 1`) walks people in view after 2.5 s with no
  out-of-sight carry. `cw::StepSceneFacing`, `cw::JudgeMotion`, `ik::inertial` and `engine/ScenePose` are written to take ME1's
  adapter as they are.

## 22. Stage once: one place per person for the whole conversation (lane STAGE1, 2026-11-30)

**The owner's rules that apply** (relayed with the lane): continuity first, "always prefer the prior movements to make the movements
more fluid ... remove jumps if it means they end up in a similar location"; "Ideally I want a robust fix" (a rule, no per-scene
list); the player stays where he engaged and walks only by his own stick (the approved walk rule); `worldStartPlace = scene`; an
authored formation kept moves nobody; no cut or dip within one space; ME2 continues ME1 (shared core, a per-game adapter). Mid-lane
the owner asked "Does this take into account walking?", and the lane was told to hold the rule up while the player walks (section
22.5) and to measure the root lock's walk-ins on the spot against a "skip the walk-in" A/B (section 22.4).

### 22.1 What a re-stage is, and what was left of it after section 21

A re-stage is a `BioEvtSysTrackSetFacing` key that puts a person on another stage node (`SetPositionRotator` with the new node's place
and heading). Since section 21 the place was withheld at the source for everyone kept (`KeepAtSource`), but its facing, meant for the
new node, was eased in view or set while the player looked away, and a bystander (someone the circle, the squad and the owner's stay
leave alone) was put on the new node out of sight or walked there. So each re-stage still showed as a turn toward a place the person
never reached, or a person moved somewhere else; and a circle's or squad's person, no longer on its node, was turned by every facing
meant for the node (Jacob turned away from the player at his circle place, section 20.2).

### 22.2 The rule (core `cw::JudgeRestage`, `core/vr/StageOnce`; the adapter `game/SequelContinuity.inc`)

Each ask the source hook withholds (`Kept::wantAt`) is judged where the person stands:
1. Within `worldRestageKeepM` (0.5 m) of the stage's last ask: **the same node** (a re-aim; section 21's facing rules).
2. Within it of the person's **home** (where the scene first had it, the stage's opening placement; moved only by a real move):
   **dropped** (back home: it never left).
3. A wall or a closed door between where it stands and the new node (`BlockerBetween`, chest high, actors too): **real**.
4. Within `worldStageOnceSimilarM` (2 m) of its home: **dropped** (a similar location), wherever it lies: a step near the space's edge
   is no way out of it (the first game run judged the owner's 1.2 m step at Miranda's first meeting "out of the space", as she stood
   at its edge; fixed the same hour, section 22.6).
5. Farther, and past the **space**'s edge: **real** (out of the space). The space is the centre of the conversation's people and
   Shepard's mark as it is placed and the farthest of them from it (`cw::SpaceOf`); its edge that radius (at least
   `worldStageOnceSpaceMinM` 2 m) plus `worldStageOnceMarginM` (1.5 m); it moves with the circle's centre when the circle follows a
   walk-and-talk, never with the player.
6. Farther, inside the space: **real** (far), except a squadmate (the squad's formation is the player's): **dropped**.
A dropped re-stage keeps the person's place and facing; while the stage's last ask is a node away from where the person stands, the
stage's facings set at once are that node's (`cw::FacingForAnotherPlace`; our own puts and gradual turns are never touched): whom
such a facing points at from the node (`cw::PointedAt`: the scene's people where the stage has them, Shepard's mark and the drawn eyes
for the player, the nearest the ray within `worldStageOnceTargetDeg` 30, between 0.3 and 15 m) is faced from where the person stands
through section 21's facing rules; pointing at nobody it is dropped. The look-at chain still turns heads, and ME1's re-face for the
player runs wherever he stands (its hold on Shepard's mark, `cw::MayReface`, assumed the stage's facings face him there). Both came
out of the game runs (section 22.6). A real move moves the person's home and goes through section
21's place rule for anyone the scene sends (put there at once while out of the player's view cone, else after `worldRestageWaitS`
walked there with the game's AI, facing on arrival what the stage set for the node), never on a way that passes the player
(`cw::WalkPassesPlayer`: within `worldMoveClearM` of the drawn eyes or of where his walk takes him in a second): such a move waits for
him to look away. A matinee's move track is the scene's own walk and never judged; a circle walk under way is never cancelled.

### 22.3 Offline, over every scene of the census (`tools/stage-once-plan.py`, the same rule)

The space offline is the stage nodes of the scene's opening keys (each person's first node and Shepard's); "where the person stands"
is the first way through the graph (each line from the first line that reaches it), a real move moving its home. ME2's scans carry
each node's place and yaw and the cameras (research/103); ME3's carry no stage type, so its re-stages are judged by the walk-in pose
pop that comes with them (the authored walk's size) or left unknown.

| | ME2 | ME3 |
|---|---|---|
| re-stages onto another node (scenes shown in the world) | 1,040 in 174 scenes | 544 in 98 scenes |
| dropped (camera cheats / shuffles) | 545 (52%): 3 / 542 (336 a similar location, 138 back home, 68 near by its walk-in) | 181 (33%), by their walk-ins |
| real moves (walked or out of sight) | 359 (35%) in 78 scenes: far 284, out of the space 64, past a door 11 | 27 (5%) in 16 scenes |
| unknown (no stage places in the scans) | 136 in 63 scenes | 336 in 79 scenes |
| who, real / dropped | the owner 171 / 289, others 180 / 124, the squad 8 / 132 | |
| how far a real move goes (from home) | median 5.4 m; quartiles 3.0 and 12.7 m | |
| facings of another place (first way through) | 76 (429 other facings of 10 deg or more left to section 21) | 0 |
| the space's radius (130 scenes with re-stages and stage places) | median 2.3 m; quartiles 1.3 and 6.0 m; 90% 10.3 m | |

What the player sees per re-stage: before (section 21 alone) ME2's re-stages made 170 turns of 10 degrees or more (eased in view or
set out of sight) and 293 bystander moves, in 93 scenes; after, the 545 dropped ones show nothing and 359 real ones are walks or
out-of-sight moves in 78 scenes (owners included, who section 21 never moved). ME3: 15 turns and 33 bystander moves before, 27 real
moves after (the rest judged in the game, where the places are known).

The thresholds across every ME2 scene (re-stages dropped / real): `worldStageOnceSimilarM` 1 m 334 / 570, 1.5 m 447 / 457, **2 m 545
/ 359**, 2.5 m 581 / 324, 3 m 628 / 277, 4 m 671 / 234 (the margin 1.5 m; 0.5 m or 3 m moves at most 5 either way since a similar
location stays one wherever it lies). 2 m is the "similar location" (two steps; the median re-stage is 1.76 m); the real moves it
leaves are mostly much farther (median 5.4 m).

**The pose pops over 3 m.** The census's "as is" class (196 pops in 73 ME2 scenes, 351 in 105 ME3 scenes) comes with a re-stage of
the same person in only 58 of ME2's (46 real, 12 dropped) and 15 of ME3's; the rest (138 and 336) are walks inside a line's own
animation. And by the code's order they are not drawn as is: engine/ScenePose runs the root lock before the blend, and the lock has no
upper limit (any horizontal pelvis jump past `worldPoseRootLockM` is held; the blend's 3 m `maxGapUnits` only sees what is left), so
these are walk-ins played on the spot, like the smaller ones (`tests/StageOnceTests.cpp` holds a 6.41 m jump; in the game: section
22.6). Stage once walks the real ones' with
the AI; the dropped ones' stay on the spot.

### 22.4 The root lock's walk-ins on the spot, and the hold (the coordinator's measure; `worldPoseWalkIn`)

The census's pelvis curves through the root lock (a horizontal jump past 30 cm in a tick held until the animation's pelvis is back
within 5 cm), first way through, ME2 (ME3): 2,102 (2,350) locks in 282 (283) scenes; the legs walking on the spot under one (the
animation's pelvis moving 0.8-4 m/s) 747 (740) times in 180 (177) scenes, 977 s (1,162 s) in all, each median 1.10 s (1.20 s), over 1 s
390 (405), over 2 s 117 (214); only 76 and 73 of ME2's came with a real or a dropped re-stage (598 with none: a line's own walk-in).

`worldPoseWalkIn = hold` (engine/ScenePose's `Request::walkInHold`) holds the body as drawn when the lock began, the face's bones still
the animation's, while the animation's pelvis still walks (at most 2 s), then the blend carries it into the animation's pose (the
arrival). Offline that is 1,773 s (1,522 s) of a body held still instead, with 201 s (331 s) of walking on the spot left past the 2 s
cap. It skips the walk without moving the animation's clock (the line's gestures keep their times); the true skip, starting the line's
animation at the frame where its root reaches the pawn, needs the gesture node's play position, which nothing of ours writes yet.
Not the default: the owner decides between the lock and the hold.

### 22.5 Walking (the owner's "Does this take into account walking?")

The places are where people stand in the room, never relative to the player, so the player's own walk (the wheel down, 1.4 m/s within
4 m, the approved rule) changes no verdict; the out-of-sight test is the drawn view as it is each tick (`OutOfSight`, the view's cone
about where the head faces now); the re-face for the player uses his drawn eyes each tick; the space moves only with the circle when it
follows a walk-and-talk (`cw::FollowSceneWalk`'s centre); and a real move's walk is refused when its straight way passes within the
clearance of the drawn eyes or of where the player's walk (the eyes' velocity, smoothed over a quarter second) takes him in a second.
The scene's own walks are untouched: a matinee's move track is never judged, and a circle or squad walk under way is never cancelled (a
real move waits for it to end).

### 22.6 In the game (fake headset, 2026-11-30 06:29-07:14, stretch `20261130-063112-020-LE2-stage1`)

One launch, hot reload between passes; each pass `tools/scene-reach.ps1 -NoPrep` (the run's walk check: the test stick pushed at
each wheel, 3 s back after each pick, so the player walked 8.9-9.1 m in every play of Miranda's scene) after the console's switches;
the fake headset at about 30 fps. Miranda's first meeting (`procer_vixen_intro_d`, Save_0991, the E0, E1, E2, E7, E8 ... path):

| Pass | Re-stages (dropped / real) | Facings of another place (faced from here / dropped) | Pose jumps seen / out of sight | speaker-behind | face-off-you mean, past 35 deg | too-close | eyes-off-body |
|---|---|---|---|---|---|---|---|
| off (section 21 alone) | (2 turned to out of sight, 9 facings out of sight, 5 cheats) | - | 0 / 7 | 22.5 s | 27 deg, 51 of 175 | 0.71 m | 1.1 s |
| on, the first rule (a step at the edge "out of the space") | 2 / 1 (Miranda put on her node out of sight) | - / 10 (repeats counted) | 0 / 6 | 18.1 s | 34, 60 of 169 | 0.70 | 1.1 s |
| on, all dropped | 3 / 0 | - / 8 | 0 / 4 | 17.3 s | 42, 74 of 172 | 0.70 | 1.0 s |
| on, all dropped, walk-ins held | 3 / 0 | - / 7 | 0 / 4 | 17.5 s | 40, 75 of 170 | 0.71 | 1.0 s |
| on, faced at whom they point | 3 / 0 | 5 / 3 | 0 / 10 | 17.4 s | 38, 89 of 204 | 0.70 | 1.0 s |
| **on, final** (also ME1's re-face wherever the player stands) | 3 / 0 | 27 / 30 | 0 / 13 | **17.4 s** | **30, 53 of 168** | 0.70 | 1.0 s |

What the runs taught, each fixed in the next build: (1) a similar location must stay one near the space's edge (the owner's 1.2 m
step at the edge had been "out of the space": the rule's order, section 22.2); (2) dropping every facing of another place left faces
meant for the player 15 degrees further from him (27 to 42): the stage's facings carry whom to face, so they are now faced from where
the person stands at whom they point (`cw::PointedAt`), and (3) ME1's re-face for the player was held while he stood on Shepard's mark
(`cw::MayReface`: the stage's own facings face him there), which no longer holds once those facings are another place's: it now runs
wherever he stands. Final against off: speaker-behind 22.5 to 17.4 s, face-off-you 27 to 30 degrees mean (51 to 53 samples past 35),
too-close and eyes-off-body the same (Shepard's head 0.41 m from the eyes for 1 s at the scene's end in every pass), no pose jump in the
player's sight in any pass. Left as found: Wilson speaks to the player from behind (his squad place) in every pass, off included; and
in the final pass the stage re-asserted Jacob's facings many times (31 taken for the camera's cheats, 25 faced from here, 29 dropped):
no jump in sight came of it, but whether he fidgets wants the headset (a retargeted word judged by the cheat test is a follow-up).

**The walk-ins (`worldPoseWalkIn`)**, the same scene, stage once on: under `lock` the drawn feet moved 392-400 cm while Jacob's 2.41 m
walk-in was held (3.4 s locked), 306 cm under Miranda's 0.83 m one and 34 cm under Wilson's 1.34 m one; under `hold` 72, 116 and 34 cm,
each hold ending in one blend into the animation's pose (60, 24 and 98 cm, blended, no pop). The legs' stepping on the spot is mostly
gone with the hold; whether a body held still for up to 2 s reads better than legs stepping is the owner's call.

**The second scene.** The play-next list's reachable Normandy scene, `norcv_starter_h` (Jack), was not streamed from the career's save
(`BioD_Nor_350Henchmen` not loaded; scene-reach refuses to teleport into a level not drawn), and no other play-next scene has a route
this machine's saves reach. `normw_starter_h` (Samara's, reached before) played off and on: the game ended it after 3 and 4 lines
(19 and 30 s) and its next conversation (`normw_relationship_01_h`, 20 s): the stage asked 0 and 1 times, nothing re-staged, 0 pose
jumps either way. So the A/B with re-stages rests on one scene; the census (22.3) is the breadth.

Not seen in a run: a real move walked (Miranda's was put out of sight in the first rule's pass), `WalkPassesPlayer` refusing one, the
blocked (wall) verdict, a walk-and-talk, ME3.

### 22.7 What is not done

- **The headset**: nothing here was seen by a person (notes/headset-checklist.md has the line).
- **ME3 in the game**: built and unit-tested, not run; ME3's hub people are stunt actors (no pawn): their re-stages are judged and
  counted, never carried out (the authored composition stays, as before).
- **The true skip of a walk-in** (the animation started at its arrival frame) is not built; the hold is its stand-in. CENSUS2's
  `walkins.csv` (`scratch\census2\run-le2-90`) now names each walk-in's arrival frame (set, sequence, time), the input such a skip needs.
- **A facing faced from here, judged by the camera-cheat test**: a retargeted word goes through section 21's facing rules whole, so
  the cheat test can drop a turn toward a person (Jacob's 31 in the final pass); a word of ours could skip that test. Not changed
  without a run.
- **Not seen in a run**: a real move walked, `cw::WalkPassesPlayer` refusing a way, the wall verdict, a walk-and-talk's moving space.
- **The offline plan** counts the facings of another place but does not model which are faced from here (it has no live places).
- **CENSUS2's test vector** (`tests/continuity-vector.json`, three one-bone cases through `StepRootLock` and `Advance`): not on this
  branch; the test that reads it is a follow-up for when the two land together.
- **ME1**: no re-stage onto another node exists there (research/103 4.3); its adapter does not call the core. Its objects compared
  with main's (both built in the same tree, COFF sections without the debug ones, COMDATs by symbol): `SequelConversationWorld` the
  same (its LE1 compile holds no code; only the debug-derived `.chks64` differs), ME1's own `game/ConversationWorld`,
  `core/vr/ConversationWorld`, `ConversationFlow`, `SceneContinuity`, `BonePose` and `Mod` the same; `engine/ScenePose` differs by
  this lane's additions only, all behind `scene_pose::Wants`, which ME1 never makes true (it publishes no scene); `StageOnce` is a new
  object nothing of ME1's calls.

## 23. One walk guard for the three games; the ledge's edge (lane WALK2, 2026-11-30)

The owner's standing rule is one shared system with a per-game adapter, never a copy per game (the parity ledger's "fork"). The
walk's guard and its own audit were two copies after lane ME1CONT (research/69 item 49): `game/SequelWalk.inc` (ME2 and ME3, lanes
AUD3, AUD2 and RULES1; research/97, research/96 section 4, research/98 section 10) and `game/ConversationWalkLe1.inc` (ME1, copied
from it). ME1CONT's audit also showed the guard's one fault, on ME1: a step was refused with the pawn's centre at a ledge's edge, and
the drawn eyes, which stand apart from the pawn, hung over the drop (the live audit's `eye-height`). The owner approved this lane
("Let's move forward with your recommendation"): one module, and the ledge fixed in it for all three games.

### 23.1 The split

- **The rules** (`core/vr/WalkGuard`, game-independent, unit-tested): `cw::GuardStep(world, rules, from, to, eyeOffset)` asks a
  `cw::WalkWorld` (the floor under a point, the first non-pawn thing on a line, level geometry's line, a trigger's edge) and decides;
  `cw::DropAlong` (the ledge fix's probe); `cw::KeepClearAtEyes` (the walking rule's clearance at the drawn eyes); the walk's own
  audit (`cw::WalkAudit`, `cw::AuditWalkStep`, `cw::AuditWalkStop`, `cw::JudgeWalkStretch`, `cw::WalkAuditJson`); the measures
  (`cw::WalkStats`, `cw::HeldText`, `cw::HeldJson`, `cw::WalkSummary`); the test stick's world aim (`cw::StickToward`).
- **The engine side** (`game/ConversationWalk`, every handle `ue3::kEveryGame`; ReflectCheck's `CheckConversationWalk` for every
  game): the floor (`Actor.Trace` down, level geometry then actors), the walls' line (`BlockerBetween`: `Actor.Trace` with actors,
  pawns passed; the sequels' other users of it, the stances and the start positions, call this one now), level geometry's line
  (`Actor.FastTrace`), the triggers (`Engine.Trigger`, `Engine.TriggerVolume` near the circle, the script's by an armed
  `Engine.SeqEvent_Touch`, `Actor.PointCheckComponent` with the pawn's cylinder), their gathering (per scene, 5 s, 3 m, the mode),
  the test switches (one set: `walkguard [floor|walls|doors|ahead] on|off`, `walktriggers`), the records' `player.walk` JSON.
- **The adapters** say only what the game knows: `game/SequelWalk.inc` the pin and the view's feet, the drawn eyes, the circle
  (`cw::FollowSceneWalk`), the conversation's people (`Speakers`, the squad, the owner) and a moment's (`NearPawns`), the seat, the
  game's black, a ride, a scene action, the cut serial, `worldMoveTriggers`, the `conversation world:` logs and the live audit's
  trips; `game/ConversationWalkLe1.inc` ME1's pawn and detached view, its eyes, its circle (`WalkCentre`), `gStay` and the tracked
  actors, `walkrule`, `UnderGameBlack`, the latch through a cut, its `convo:` logs and `AuditTrip`.

### 23.2 Every difference between the two copies, and where it went

| # | ME2/ME3 (`SequelWalk.inc`) | ME1 (`ConversationWalkLe1.inc`, `MovePlayer`) | Resolved |
|---|---|---|---|
| 1 | handles `kEveryGame` | ME1's default-reach handles | engine access: the shared module's `kEveryGame` (the same engine functions on all three) |
| 2 | one floor trace loop (level, then actors) | `FloorZ` (level), then an actor trace | the same traces in the same order: one `FloorZ(at, actors)` |
| 3 | `BlockerBetween` in floats, `NameText` | in doubles, `ShortName` (= `NameText`) | one; the same trace inputs (floats) and names |
| 4 | the walls' end `to + d/len*35` | `to + d*(35/len)` | the sequels' form (at most a last-bit double difference before the float cast) |
| 5 | callers skip the guard when off | the guard returns early when off | the same effect: `GuardStep` returns at once with the guard off |
| 6 | "no floor under his place" logged once a launch | not logged | unified: logged on all three (a log line) |
| 7 | trigger mode `override ?? (moveTriggers ? mode : 0)` | `override ?? (rule ? setting : moveTriggers ? 1 : 0)`, and the caller gated triggers on `worldMoveTriggers` too | the setting is each game's (ME1's `walkrule old`): adapter; the gate unified: `walktriggers all|script` now applies with `worldMoveTriggers = 0` on ME1 as on the sequels (a test switch only) |
| 8 | gather: one pass, the component alive checked, the placed count | all, then the script's; the component not checked alive | the sequels' (a dead component is skipped; safer) |
| 9 | gather per scene, 5 s, 3 m | per conversation, 5 s, 3 m | the same; the mode added to the key (both had reset their cache on a mode change by hand) |
| 10 | "scene N: the walk's triggers: ... within the circle ... (K placed there; ...)" | "convo: the walk's triggers: ... within the leash of the owner ..." | one wording, each game's prefix |
| 11 | the cylinder's fallback half height 90 | 78 | 90 (only when the cylinder can't be read; never seen) |
| 12 | the audit reuses the guard's list when it is the script's and fresh | always its own | the sequels' (the same list, one object walk fewer) |
| 13 | audit trips through `AuditWalkTrip(moment, serial, ..., atS)` | `AuditTrip`, `Seconds()` | adapter (each game's live audit) |
| 14 | the audit's places as `ue3::Vector` | `ik::Vec3` | `cw::Vec3` (the same values) |
| 15 | the circle's follow in `gC` | in ME1's `WalkStats` (number, follow, start) | adapter: ME1's `WalkStats` derives from `cw::WalkStats` |
| 16 | "the walk stops: ... (ME1's worldMove guard)" | "... (the walk's guard)" | "(the walk's guard)" |
| 17 | a refusal measured whatever the stick | only when pushed past 0.3 | pushed only, as every other hold (a measure) |
| 18 | n/a | `walkrule old`: its own floor (level geometry, no floor refused), `LineOfSight`, `StepChangesTouch` (every trigger), unmeasured | the same guard with the rules of then (`Step::before`: no floor actors, no floor refused, no doors, no drop ahead); the equivalence test feeds both; now measured, and the test switches (`walkguard off`, `floor`, `walls`) reach it too |
| 19 | the clearance at the eyes (guard on, eyes drawn, at most 0.8 m) in conversations | the same, rule on, not in a moment | `cw::KeepClearAtEyes`; when each passes the eyes stays the adapter's |
| 20 | a moment's people: `NearPawns`' places (the comment said "and their heads") | places and heads (research/69 item 38: a walker's head leads his place by up to 1.2 m) | unified toward ME1: the sequels' moments keep clear of the heads too (a behaviour change on the sequels' moments, named) |
| 21 | the test stick's world aim `(sin r, cos r)`, `r` by `pi/180` | by `/kRadToDeg` | `cw::StickToward` |
| 22 | the walk line "walk: conversation N: ... (guard; triggers); audited ..." | "walk: conversation N (the rule): ...; the circle followed X m; audited ..." | one line; the sequels' conversations print the circle's follow too; both "the eyes over a drop N" |
| 23 | `player.walk` without `rule` | with `rule` | ME1 keeps `rule`; both `guardChecks.ahead` and the audit's eye fields |
| 24 | `walkguard off`: the sequels' walk before research/97 (no squad nor owner clear, no eye clearance, no seat in moments) | no floor, wall or trigger judged (ME1 always kept the squad and the owner clear) | each game's walk before the guard: adapter |
| 25 | `walk <x> <y>|toward|to|off` | `walk ...` and `walk to owner` (Command) | each game's console: adapter |

### 23.3 The equivalence (tests/WalkGuardTests.cpp)

Both old guards are transcribed as they stood on main 55fddafa (the engine calls replaced by a synthetic level's answers: 60-unit
tiles of floor at 0, steps of 20 and 45, raised floors at 70, drops of 50 and 150, holes, a lift's floor found by actors only;
walls and doors; triggers, half of them the script's) and fed the same 40,000 random steps (from a random place, 1 to 12 units, a
random eye offset, random switches and trigger modes): with the drop ahead off, every verdict, reason, name (`which`) and height is
the same as both copies' (2,902 refused, 0 mismatches); with it on, every step they refused is refused the same, and the rest walk
or are refused as `a drop just ahead` (5,514 in these hole-riddled levels) with the same height; ME1's walk before the rule through
the shared guard's rules of then matches ME1's old code on every step. The audit's stretches over 100 random levels give the same
counts, names, ledge heights and trip texts as the old `JudgeWalkStretch` (116 trips, 0 mismatches). `cw::KeepClearAtEyes` matches
both adapters' inline clearance on 20,000 random steps and people.

### 23.4 The ledge fix

The guard judged the floor where the step ends (100 units above to 300 below the pawn's centre): a drop past 60 units there refused
the step, so the last step stopped with the pawn's centre at most one step short of the edge. The drawn eyes are not over the pawn:
ME1 draws them 0.43 m behind it (the held view's offset), ME2's learned eyes stand about 0.3 m ahead of it, ME3's 0.3 m ahead. Walking
toward a drop with the eyes leading (ME1 walking backward, the sequels forward), the eyes ended 0.3-0.43 m over it.

Now, last after the floor, the walls and the triggers (so every step those refused is refused as before, for the same reason), the
floor is probed along two short paths at the pawn's height, at most 25 units apart: from the step's end 35 units on in the step's
direction (the pawn's lead, as the walls' line), and, where the drawn eyes stand 5 to 80 units from the pawn, from the step's end to
where the eyes then stand and 35 units on (the eyes' lead). A probe with no floor, or a floor more than 60 units below the last
walkable one (a probe within 60 units of the one before it: stairs and ramps are followed; one higher, a table's top, is passed
over), refuses the step (`a drop just ahead`, `which` `past the step` or `under the eyes`). The eyes' lead is not judged while the
eyes already stand over a drop where he is (the scene put him there, or he leans): no place traps him, and the pawn's own lead
still keeps the pawn from the edge. A step down within the limit (ME1's 0.5 m raised floor at Anoleis's) and stairs (34 degrees, 3
m) are walked as before (the tests). The audit's new rule `walk-eyes-over-drop` (severity 3, never excused) counts a stretch that ends
with the drawn eyes over a floor more than 60 units below the pawn's, or over none.

Synthetic (the tests, Wrex at Fist's shape: a 1.9 m drop, the eyes 0.43 m ahead in the walk's way): before, the pawn stopped 1 unit
from the edge and the eyes 42 units past it; now the pawn stops 81 units short, the eyes 38 units short.

**What ME1CONT's two eye-height findings were** (read again from its records, research/69 item 49's sessions):
- *Wrex at Fist's, +1.16 m*: the ledge. The push toward world yaw 0 walked Shepard backward (the head faced 182 degrees), so ME1's
  eyes, 0.43 m behind the pawn, led the walk; the step at the top of the way was refused (`a ledge or a step past 60 units`) with the
  pawn's centre at the edge and the eyes over a floor 1.9 m lower. This is what the fix stops.
- *Anoleis, +0.52 m*: not a ledge. The record has the eyes 0.43 m behind the pawn over the room's floor (13204) and the pawn 0.53 m
  higher: the push toward 90 walked Shepard forward up onto Anoleis's raised floor (a 53-unit step, inside the 60-unit limit ME1's
  walk has always allowed), and the walls' line stopped the next step at `BioInert_8` with the eyes still trailing over the lower
  floor. The eyes trailing over a step while it is climbed is every step's state for 0.43 m; the drop ahead does not refuse it
  (judging the eyes against a 0.3 m tolerance would make every step of 0.3 to 0.6 m unwalkable forward, the eyes always trailing
  over its foot, and stairs too). The walk audit's `walk-eyes-over-drop` (60 units) does not count it either; ME1's live
  `eye-height` still would, if a walk stopped there. A fix for that case belongs to the eyes' height (`StepEyeHeight`: the floor under
  the eyes rather than under Shepard), not to the guard: left for the owner (section 23.6).

### 23.5 In the game

**ME1** (the fake headset, John02's validation saves, `-Pace full`, the stick pushed by `mevr convo walk toward <yaw>`; sessions
`%LOCALAPPDATA%\MEVR\sessions\2026-11-30_08-50-29-walk2` and `...08-55-06-walk2b`, restored; the players' build of this branch):
- *Wrex at Fist's* (slot 87), twice, pushes toward 0 at 17, 22 to 24 s: Shepard read as seated every time (ME1's seat rule: his
  animated head bone under 0.62 m above his pawn's place for half a second; the pawn's centre stands 1.02 m above the floor there),
  so the stick never walked (`held: seated 3.0 s`, `2.1 s`). ME1CONT's second launch had walked at 21 s; its first launch's off pass
  was held the same way. The ledge is not reproduced on ME1 in the game: the synthetic case above is its evidence.
- *Anoleis* (slot 83; the first launch's play was ended at 8.8 s by the runner's `-Stances`, which ends a scene where nothing will
  move; the second turned the records on by `-Before` instead): the shared guard ran on ME1 (`convo: the walk's triggers: 3 within
  the circle whose touch the level's script listens to (4 placed there; worldMoveTriggers 2)`), the stick walked 5.99 m (toward 0
  for 1.1 s, then the wheel came up; toward 90 for 2.9 s to the circle's edge), audited 4.72 m in 18 stretches: through a wall or door
  0, off a ledge 0, across the script's trigger 0, the eyes over a drop 0; no `eye-height`; the records carry `guardChecks.ahead` and
  the audit's `eyesOverDrop`. The walk took another way than ME1CONT's (its toward-0 push walked 3 s before the wheel came up), so its
  stop at `BioInert_8` was not met: the toward-90 walk ended at the circle's edge on the raised floor by Anoleis's desk, where the live
  audit's `eyes-off-body` tripped once (Shepard's head bone 0.55 m from the eyes for 1.1 s at 20.8 s) and Shepard then read as seated
  (5.3 s). Not attributed: that place was not walked in ME1CONT's plays, and the guard's change only refuses steps.

**ME2** (the fake headset, stretch `20261130-090122-886-LE2-sequel-audit`, restored with 0 differences; build-trilogy of this
branch; Miranda's first meeting, `procer_vixen_intro_d`, from its fixture in slot 991, the set's entry with the stick pushed forward
3 s instead of 0.8, played twice through `tools/sequel-conversation-audit.ps1 -Canaries` with a scratch set): with the drop ahead
judged the walk went 3.27 m (13 stretches audited, 3.26 m), with it off (`walkguard ahead off`, main's guard) 3.29 m (3.28 m); held
`never` in both, the guard's triggers the same three of six (`BioTriggerVolume_2`, `_7`, `_9`), the audit's four counts 0 in both,
the other findings the scene's own and the same in both (Wilson's pose jump, in-a-line, authored-motion; face-off-you in the first).
The same walk and the same stops: none on this path. The earlier lanes' pushes in this scene (POSE1, STAGE1: `mevr convo walk 0 1 3`
at the opening, the door still closed) met `InterpActor_0` (the sliding door) and then `a ledge or a step past 60 units` for a
tick at the doorway (a rise or a drop: the refusal doesn't say, and a refused step leaves nothing for the audit); with the entry's
push the door was open and the walk went through into the hangar. No drop was reached on ME2 in this budget.

### 23.6 What is not done

- **The ledge in the game**: not reproduced on ME1 (Wrex at Fist's: Shepard read as seated through both launches' pushes) nor on
  ME2 (no drop on the path walked). The fix's evidence is the unit tests (the synthetic ledge, stairs, a table, a step, the eyes
  trapped at an edge, along an edge) and the unchanged walks in the game. Next: ME3's Avina platform (`walk toward -90`, the
  walk-off-the-platform canary's push with the guard on), or Wrex with a replayed hands recording (ME1CONT's second launch walked).
- **Anoleis's step** (+0.52 m): a step up within the limit with ME1's eyes trailing; the eyes' height over the floor under Shepard
  rather than under the eyes (`StepEyeHeight`) is the place for it, an owner's question (a lower step limit would make 0.3-0.6 m
  steps and stairs unwalkable forward).
- **The sequels' moments with the heads kept clear** (difference 20) and every test switch's new reach on ME1's `walkrule old`
  (difference 18): built and unit-tested, not played.
- **The canaries**: `walk-eyes-over-drop` has a row with reasons per game, no canary yet (`walkguard ahead off` is its switch; the
  first scene that walks the eyes to a drop becomes it).
- **The headset**: notes/headset-checklist.md has the line.

## 24. The seat is the scene's: Jacob's meeting on Lazarus (2026-12-01, the owner's ask)

**The owner** (2026-12-01, after the fight with the mechs, `procer_leading_intro_d`, Shepard crouched behind cover beside Jacob):
"if I'm not sitting right next to Jacob, then I'll be immediately put into the crouched animation, which is fine. The problem is that
I'm just put in the crouched animation exactly where I stood. I think for this one, I would expect to just see a fade to black
transition so that we can be placed exactly where Jacob needs us to be placed for that type of a scene." The menu report
`2026-11-29-203115-LE2` was the same scene ("if you don't start on the right location, I won't be able to move").

### 24.1 Why

The report's log (2026-11-29 20:30): the stage's mark for Shepard 8.00 m from where the player stood, in sight, nothing between, so
ME1's opening rule (`cw::DecideOpening`) gave **WalkIn**: the player keeps his place, Shepard is kept there (his placement withheld
at the source), the boundary and the floor marker at the mark (`worldStartPlace = scene`). In the same tick the scene's crouch began
(his head 0.61 m above his place, under `SeatPlaceLimits::sitUnits` 62 without a standing sample; the pawn's `bIsCrouched` false, so
the seat rule takes the scene's crouch for a seat). The seat is a place (research/76 section 11), and since 2026-11-21 "a scene that
seats Shepard with no chair under him seats him where he stands" (research/76 section 6.2): the seat's dip took the view 0.59 m down
at the player's place, 8 m from Jacob, and the seat holds the stick (`cw::DecideWalk`: seated), so the walk-in could never be walked.

### 24.2 The rule

Core `cw::SeatAtScenePlace(SeatPlaceFacts, OpeningLimits)` (`core/vr/ConversationWorld`, unit-tested in
`tests/ConversationWorldTests.cpp`): at the seat's cut down, when the scene's place for Shepard is known, farther than
`OpeningLimits::stayUnits` (150) from the player's place on the ground and within `riseMaxUnits` (600) up or down, the seat is the
scene's. The sequels' adapter `SeatToScenePlace` (game/SequelConversationWorld.cpp, called from `StepSeatTick` when
`SeatPlaceTick`'s cut was a Down): the pin goes there (his pawn follows it at the next camera update), the view at his seated eyes
there (`EyeAtHead` from his animated head relative to his pawn), facing as his pawn faces (the seat's body frame is his); the
boundary and marker cleared, the circle's follow restarted. One dip: the seat's own (no second cut). The place: the opening's mark
(his pawn's centre where the stage put him) when the stage's latest placement is within 0.5 m of it, else that placement with its
height from the floor under it plus his half height. Within 1.5 m nothing changes (the 2026-11-21 rule for the near seat).
`[Cinematics] worldSeatAtMark` (1; 0 the old rule), `mevr convo seatmark on|off|auto`; log `conversation world: conversation N: the
seat is the scene's: the dip takes the player N m (N m up) to <the opening's mark | the stage's latest placement> (worldSeatAtMark);
the view at his seated eyes (x, y, z from his pawn), facing as he faces (N deg)`; the end line's `N seats at the scene's place`; the
records' `start.seatMoves`.

Chosen at the seat's cut rather than at the opening: one fade, not two (the opening's Cut and then the seat's), a sit later in a
scene is covered too, and the opening's head height (0.61 against 0.62) was too near the threshold to decide on.

### 24.3 In the game (fake headset, the arrival `lazarus-65`, the start fired, the player 2.94 m off the mark and 0.31 m below it)

- Run 1 (session `20261201-135847-621-LE2-seatmark`): `opening walk in`, `Shepard sits down (his head 0.62 m ...)`, the seat's dip,
  then `the seat is the scene's: the dip takes the player 2.94 m (-0.40 m up) to the stage's latest placement of him`. The height was
  wrong: the stage's placement is a point near its floor, and the half-height test borrowed from `StepScenePlace` (against the pin)
  skipped it because the player stood lower; the eyes stood 0.33 m over the floor (the snapshot: just over the cover's top, looking
  up at the catwalk). Fixed as 24.2 says (the opening's mark when the ask is the same spot, else the floor trace).
- Run 2: see 24.4.

### 24.4 Run 2 (session `20261201-141438-299-LE2-seatmark2`, the fix of 24.3)

- `opening walk in` (the mark 2.94 m off, +0.31 m up), `Shepard sits down (his head 0.61 m ...)`, 1.5 s later the seat's dip: `the
  seat is the scene's: the dip takes the player 2.94 m (+0.31 m up) to the stage's mark at the opening (worldSeatAtMark); the view at
  his seated eyes (17, -14, 16 from his pawn), facing as he faces (4 deg)`. One dip (the seat's), no second cut.
- The body under the player from then on: `arm IK: seated: Shepard's head bone 0.24 m from your eyes; his hips 0.17 m from under
  them, 0.66 m below; legs folded and folded` every 2 s to the end; the scene audit's Shepard's head from the eyes 0.22-0.26 m.
- The snapshot 12 s after: crouched behind the cover, its top below the eyes, the catwalk's fight across the gap; Jacob outside the
  frame beside the player (the snapshot faces the scene's way, the fake headset's head still).
- The stick held while seated and while the wheel was up (as before); no walk needed: the player is at the scene's place.
- Findings: the live audit's `speaker-behind` (Jacob speaks 131 degrees from where his body faces: the authored crouch, both looking
  over the cover, his line to the Shepard beside him); the records' `pose-jump` (the sabotaged mech's 19 cm, its broken skeleton:
  section 21) and `authored-motion` (Shepard's chest 3.6 units against his head, the seated body): neither is this rule's.
- Not run: the old rule's A/B at the same spot (the scene plays once per launch; the owner's report log of 2026-11-29 is the old
  rule's run at 8 m), ME3's seats, a seat that comes later in a scene, the owner's headset look (notes/headset-checklist.md).

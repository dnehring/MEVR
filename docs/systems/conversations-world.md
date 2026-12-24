<!-- SPDX-License-Identifier: MIT -->
# Conversations in the world, first person

First-person conversations and moments (ME1's, the rules the sequels' `game/SequelConversationWorld` follows), the body in scenes, and the audit. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

**New here? Start at [docs/knowledge/first-person-dialogue](../knowledge/first-person-dialogue/start-here.md)** (2026-12-01): who owns
the tuning, the owner's binding rules, a code map, the settings with their defaults, how to check a change, the open issues and
a lane brief. This file is the long form behind it.

## Conversations in the world, first person

- LE1 conversations in the world, first person ([research/59](../../research/59-conversations-in-world.md), HostServices v33
  `setConversationWorld`; `core/vr/ConversationWorld`, `game/ConversationWorld`, host `plugin/ConversationWorld`; **off by default**,
  `[Cinematics] conversations = world`, live): in game mode 5 the player stands at Shepard's place (the view on foot if fresh, else
  his head bone + the first-person eye offset, facing his pawn), head tracked, both eyes, full rate; the place follows his head
  bone's jumps past 0.8 m that last 3 ticks (`FollowHeadSettled`); the menu's Comfort > Conversations offers it as **First person (experimental)** since 2026-11-11 (the owner: "We can release this feature as experimental"; a labelled preview from 2026-11-10, out of the menu 2026-11-07 to 2026-11-10; the default still the 3D screen; one row's text in `assets/menu/main.rml`). The mod holds it at render time through the galaxy map's `CalcSceneView` swap and
  `view_anchor::Hold` (arm IK, body follow); `MevrBridge::ConversationInWorld` in five `[MEVR]` seams in xr_session.cpp (not a cine,
  the second eye's gate as gameplay, the conversation movie's authored layout, the cine capture boundary: else the UI stays in the
  eyes, `[NOLETTERBOX]`: else a 16:9 band) and one in head_aim.cpp (the first-person hides). The conversation movie goes to the
  HUD panel; its subtitle band goes on a quad under the speaker's face, the game's own wheel on a quad above the left hand (the
  stage centred top to bottom on the frame, unlike the HUD's: `DefaultSubtitleCrop`/`DefaultWheelCrop`). **The wheel in front
  (`wheelHand` 2, the default) faces the body and stays** (the owner's tester, 2026-12-20: it "follows vision and is too large"):
  placed along `world_panels::BodyYaw` (core/vr/BodyHeading, the 3D screen's too) once a conversation, and kept between openings
  while the head stays within 0.35 m of where it was placed and the body within 45 degrees (`body_heading::StillPlaced`); until
  then it went to wherever the eyes looked at each opening (plugin/ConversationUi, LE1's HalcyonOverlays). At a hand it is still
  placed at each opening. **Its size is the menu's** Comfort > Conversations > Dialogue wheel size (`cine_wheel_size`, 40-150% of
  0.40 m: `[Cinematics] wheelWidthM`, which the mod re-reads within a second). Not run in the game yet. The conversation camera's
  depth of field blurs the room: `scale set DepthOfField False` while it lasts, back to BIOEngine.ini's value **read before** (the
  game writes the live value there). On ME2 and ME3 the director's lighting track (`BioEvtSysTrackLighting`: a key at the start of each
  line that relights the person for the director's camera, a tinted key light and a rim light aimed from a camera that cuts) is
  switched off from the conversation's (or a held moment's) **first tick** while it is shown in the world, and **everyone stands in
  the level's own light** (since 2026-12-06, the owner: an earlier scene's custom light on the squad and NPCs "is incredibly
  distracting"): each person a lighting track lit this session and each of the scene's people gets the neutral light (key and fill
  scales 1, no rim, unlocked, the rim from the key, ME3's light rig none) written into their `BioDynamicLightEnvironmentComponent`,
  again whenever it differs. Not the track's `InitialLightingData` (the 12-03 rule): that was the earlier scene's leftover, and 46 of
  47 kept ME2 scenes had someone in it. **On foot too** (the owner, 2026-12-06): the people a track lit, in a held scene or one on
  the 3D screen, get the level's light on foot after it (`scene_lighting::OnFoot`, game mode 0); only while a scene is shown on the
  screen is the director's light left alone (`Survey` notes whom its tracks light). (`game/SceneLighting`; `[Cinematics]
  worldLighting = 1` keeps the director's everywhere; `mevr convo lighting director|level|auto` for one launch, the A/B; research/
  le2-conversations-in-world.md sections 20 and 20.1a; docs/first-person-quality-block-plan.md section 4a.) No game grades the
  picture per camera (20.1a): the look is the light on the person. The stance records carry each person's `light` (key, fill, rim,
  from, locked, rig, custom) and the judge's `relit` (severity 2) names anyone in sight, or the player's body, in custom light. Logs
  `scene lighting:` (the tracks withheld, `X in custom light (...): the level's light written`, the people a track lit, `on foot
  after a scene: N people put in the level's light`) and `conversation world: X's light:` / `on foot: X's light:` (10 s after a
  scene) / ME1's `convo: X's light:` (key, fill, rim, locked, the cinematic and exploration weights, whenever they change). ME1 has
  no lighting track, and its people's light environment answered no read in four audit runs: ME1 is unmeasured. A matinee that stops
  puts back its people's saved light (the director's, for someone who came in lit), so a scene's release settles the touched people
  once more (d5e302bc). Measured 2026-12-06 by A/B (level / director, `scene-scoreboard.py` `relit` and `directorLit`): ME2 relit in
  0 of 4 scenes against 4 of 4 (Samara, Tali's intro and return, Veetor's door; eye sheet: Samara's bronze rim gone); ME3's
  docking, Sommers and Avina had nobody in a director's light either way (their tracks leave the people's fields alone). Measured whatever the mode (logs `convo:`: moves, jumps at cuts, gaze, each shot against
  Shepard's place): conversations teleport actors onto marks at camera cuts and half the shots are Shepard's own face. **People
  are kept where they stand** (`worldStay = 1`; research/59 "Keeping people in place"): the placements are native, so a jump past
  30 units in a frame (under 6 m) is undone with `Actor.SetLocation` in the `Camera.UpdateCamera` post-handler (before the draw: 0 of
  25 seen in a drawn frame), bodies keep the facing the scene composed while the game's own look-at chain (eyes 25, head, neck and chest 50
  degrees each; `HMM_PLR_lookAt_Def`) does the looking, **by each person's part in the line** (`worldTurn = roles | look |
  always | off`, default roles; `cw::RoleOf`/`AttendAs`, research/69 "Who attends to whom", 2026-11-10, the owner: everyone
  pivoting toward each speaker looked unnatural, and when Udina speaks Anderson need not face him): the speaker and the one
  spoken to (`m_pSpeaker`, `m_pListener`) look at each other, a bystander glances at the speaker only within
  `worldGlanceDeg` (70) of its facing and never turns its body; targets go through the game's `BioPawn.SetLookAtTarget` at
  rank 100 (the game's own, authored tracks among them, are 99999 and stand; the pawn's target is `m_oLookAtData.m_oTarget`,
  the conversation's `m_LookAtList` is empty in staged scenes); the pair's chains reach further (`worldLookReach` 0.4: each
  controller's `mc_pDefinition` pointed at a copy with a stronger `m_fConversationStrength`, journalled, put back); a body
  re-faces only for the player, within `worldTurnWithinM` (4 m), past `worldTurnComfortDeg` (80) for a second, to
  `worldTurnSettleDeg` (40), and goes back `worldTurnHomeS` (3 s) after its last line with him, by an eased turn that also
  sets the pawn's desired rotation (else its physics turns it back; LE1 has no turn-on-the-spot animation for these people:
  `RequestTurnInPlace` does nothing for them); never while the player stands within 1 m of where the stage composed Shepard,
  nor for someone seated (head bone under 0.62 m above its place: Joker in his chair; `cw::MayReface`, research/69 "Virmire and
  the cockpit"). `worldTurnLog = 1` traces yaws. Checked in the ceremony on the fake headset:
  0 body turns, the speaker's head 12 degrees short of the player at 77. The player's place follows Shepard's
  head bone only when a jump lasts 3 ticks (`FollowHeadSettled`). **The director's near plane is kept off the player's view**
  (`worldNearPlane = 1`, 2026-11-10, research/69 "The first shot", gotchas/conversation-camera-near-plane: a conversation's camera
  writes `LocalPlayer.NearClipPlane` per shot, 0.3 to 2.8 m, which from the player's eyes removed the floor underfoot, the
  player's own body and whoever stood near; the `Camera.UpdateCamera` post-handler writes the on-foot plane back while a world
  view is held; `mevr convo body` / `worldBodyLog = 1` print every hide flag, the last render time and the near plane), and the
  camera hold below is **off by default since then** (it was built for that symptom, did not cure it, and with the Umbra
  eye-matrix lever culled the body). **The game's camera can be held there too** (`worldCamera = 1`; the
  owner's QA 2026-11-06: the render-time swap alone left culling and texture streaming at the director's camera, 5-9 m away in the
  comm room: assets missing): the `UpdateCamera` post-handler writes the place into the POV after reading the director's. The wheel
  is in front by default (`wheelHand = front|left|right`); **the scan's 21 set pieces go to the 3D screen** (`cw::IsSetPiece`,
  `worldSetPieces = screen|world`). **The opening is accepted** (research/59 "Part A and Part B", 2026-11-09; `worldOpening =
  accept|keep`): the stage's first placements stand until the first drawn world frame, then the player's place is taken from
  Shepard's mark facing the owner under a dip from black (`cw::State::cut`, `Fade::Cut`), and **everyone is brought into view**
  (`worldArrange`, `worldArcM` 2.5, `worldViewDeg` 60: the conversation's people and the squad checked with `cw::InView` and the
  shots' line of sight; those out of view seated on an arc around the player centred on the owner, `cw::ArcSeats`, on the floor,
  facing the group's middle, `worldFaceMiddle`, each in the seat that lets the pairs who talk to each other look at each other
  within `worldGlanceDeg` most easily: every line's speaker and listener from `m_EntryList`/`m_ReplyList`, `cw::CountPairs`,
  `cw::SeatsForPairs`, log `convo: seats for the pairs`, research/69 "Seats for the pairs"; squadmates outside the conversation beside the player, `cw::SquadSeats`,
  `worldSquadBeside`; research/69 "The composition of groups"). The Citadel arrival had put the player and squad at the spawn
  point. In an opening without a cut, the conversation's people out of view within `worldSeatWalkMaxM` (8 m) walk into their
  seats with the AI instead (`PlanSeatWalks`).
  **People walk to their marks with the game's own AI** (`worldWalk = 1`, the default with the world mode since 2026-11-11;
  research/69 "People walking to their marks"; `0` off, `2` the old slide, `3` the engine's walking, which moves nobody: measured,
  it falls back to the slide): a mark the stage asks for during a line (withheld at
  the source, logged `the stage asks X onto a mark`) is walked to after 2.5 s by `BioAiController.PushMoveToPoint`, once four
  holds are lifted for that walker only: its AI enable counters (`m_nALLEnabled`/`m_nStackEnabled`, raised to 1 and lowered by
  as much after, `cw::AiEnableDeficit`), the conversation's ban on AI movement (`DoesGameModeAllowMovement` answered true),
  its paused speed (`BioPawn.SetDesiredSpeed(1)`), and **the gesture mode** (`BioPawn.m_bInGestures` cleared: while set the
  animation tree's `Actions` node plays `Gestures` over `Posture`, where locomotion lives; put back however the walk ends,
  and a walk the stage retargets ends first, its AI move and counters let go: the Codex review, 2026-11-11). Only marks 1.5 m or more away, or steps within 60 degrees of the person's facing, are walked (`cw::WalkWorthIt`: a step
  back or aside keeps its place). Arrives within 0.25 m on the floor, then turns to the stage's facing; an AI that doesn't move it 8 units in 2 s
  leaves it where it stands (its gesture mode put back); a hidden person (C-Sec's Wrex where the plot hasn't reached his scene) is never walked,
  nor anyone whose animation tree has nothing under the action node's `Posture` (people animated by gestures only: out of the
  gesture mode they stood in the reference pose; `HasPosture`, research/69 "People animated by gestures only"). `worldWalkLog = 1`: the walker's gait (ankles), properties, controller state and
  animation tree to `%LOCALAPPDATA%\MEVR\walk-probe`. Seen on the fake headset (Anderson mid-stride in the medical bay).
  `mevr convo [dump | world on|off | pick <slot> | skip | end]` (pick only with the wheel up: a pick between lines crashed the game;
  `end` is the world's own early end, `BioWorldInfo.EndCurrentConversation`: the conversation's `EndConversation` alone left the
  world updating it, and its next tick crashed now and then, research/69 item 37).
  Snapshot `"mod"."conversationWorld"`. The host trusts the mod's word (sent every tick) 1.5 s, and through a stall of the game
  thread up to 10 s (`cw::StillFresh`, the engine ticks counted in `crash::gGameTicks`: a stalled tick's frame is presented before
  the mod sends again, and showed the 3D screen; research/69 item 40; `mevr convo stall <ms> [afterS]` tests it; log
  `conversation world: the game thread stalled`). **Every conversation, classified** (research/59 "The survey and the scan"):
  `tools/conversation-scan` (C# over Legendary Explorer's library, no game, 33 s) + `tools/conversation-scan.py` sort all 491 into
  free 78, stage 171, remote 19, walks 23, **framed 18** (authored camera cuts: the set pieces, Saren, Sovereign, the Council) and
  ambient 182 (every line ambient: barks, whatever their auto-continue replies), and gives each a **verdict** for First person (`--verdicts`: screen 21 = framed or Shepard walked by the game, check 26 =
  wide stand-off stages and NPC walks, world 387; `--set-pieces` prints `cw::IsSetPiece`'s list: generated, never typed); `tools/conversation-survey.ps1` (+ `.py`) plays a map's conversations in the game through its Kismet actions
  (`-Streams`: area by area) and tabulates the mod's `convo: summary` lines (28 played, 0 jumps drawn). It opens maps: back up the
  saves first. **Any conversation in two minutes, no save** (research/59 "The launcher"): `tools/conversation-launch.ps1 <name>
  [-World on] [-Snapshot]` (`-List <text>`) reads the catalogue (`conversation-scan.py --catalogue`: each start's persistent level,
  chunk, placed owner and facing), opens the level, streams the chunk's volume in, stands Shepard 1.5 m in front of the owner facing
  it and fires the start action. It waits for the chunk (`mevr stream chunks`: each streaming level `<package> loaded=<0|1>
  visible=<0|1>`) and teleports 50 units up (Virmire's teleport into an unloaded chunk fell to the kill plane); a chunk the plot
  shows through a named streaming state (the medical bay's wake-up; the catalogue's `streamStates`, from the volumes' states the
  scan records) is streamed with `mevr stream state <name> on` (a loaded `BioSeqAct_SetStreamingState`'s own `Activated`, else the
  world's `m_WorldStreamingStates` entry and every volume's `Retouch`; `mevr stream states` lists them; research/59 "The launcher's
  gaps closed", [verify] in the game); never `streamlevelin` (it froze the game, 2026-11-09). **From the career's own plot:
  `-Save <career save> [-Rewind beat.json]`** (research/59 "A save instead of open", "Replaying a beat"): `tools/le1-save.py` (MIT,
  our own reader/writer of LE1 `.pcsav` from Trilogy Save Editor's structs; round-trips every save byte for byte; level, area,
  place, facing, plot values; `diff <before> <after> --rewind-out` lists what a beat set, by the plot's names, and `write --rewind`
  puts it back; ctest `mevr-le1-save`) writes the career's quicksave at the owner over the game's own `QuickSave` (else `QuickLoad` refuses it: "cannot be
  accessed") and the console's `QuickLoad` loads it (the game must have that career loaded; `write --stream-state MAP:STATE=1`; a player's own quicksave is never replaced; `-Load menu`: `<career>_MEVR.pcsav` through the Load
  screen, which lists saves once at the game's start). Save folder backed up to `%LOCALAPPDATA%\MEVR\save-backups`, `-RestoreSaves`
  undoes it. A rewound beat (Avina's first meeting) replayed 6 of 6 times; console `QuickSave` makes the after-save. ME2 has
  the same commands since 2026-12-10 (`tools/le2-save.py plot|diff --rewind-out|write --rewind|--int N=V|--state|--level`, through
  its strict recipe; the shared part `tools/plot_beats.py`, ctest `mevr-plot-beats`; research/le2-save-adapter.md "Rewinding a
  beat": the Normandy debriefing from a later autosave by plot int 167 = 11). **The walk-up scenes flow**
  (research/59 "Flowing conversations", 2026-11-09, the owner's cheaper-but-riskier choice; `[Cinematics] worldFlow = all | off`,
  default all, with the world mode; `game/ConversationFlow`): the game plays a conversation start whose first entry is flagged
  `bAmbient` as its own barks (`UBioConversation::StartConversation` takes the first entry of `m_StartingList` whose plot
  conditional holds and copies its flag; no conversation mode, camera or stage; an ambient conversation never turns into one;
  interrupted beyond the start's `m_fInterruptRange`, else `BioWorldInfo.m_fConversationInterruptDistance`, 25 m), so the mod
  flags the **chain starts** (plays that can never reach a `REPLY_STANDARD` reply, the wheel: Garrus and the Executor arguing, Wrex
  at C-Sec, Udina's arrival lines) on every loaded `BioSeqAct_StartConversation`'s conversation before the script fires it, from
  the scan's generated table `cw::FlowEntries` (`conversation-scan.py --flow-list`: 64 conversations, 249 entries; chains behind an
  unconditional start, set pieces, transmissions, the game's own narration and chains with plot effects after their first line left out; `--flow` the table), journalled and put back when the setting goes off. The
  scan runs when the streaming levels' loaded/visible set changes (the object table's count doesn't move for a chunk; the flags
  land within a second of its load). **Checked on the fake headset 2026-11-09** (research/59 "Flowing conversations" > "In the
  game"): Noveria's Juleth ambush and Olar execution played as barks on foot, no camera cut; a chain start plays only when the
  game's start choice reaches it (its plot conditional, and no unconditional start before it: `sta30_krogan_cutscene`'s never
  does); the ambient subtitle on the HUD is [verify]. `worldFlowLeashM` (-1 never, metres) sets the live chain's interrupt range;
  `mevr convo flow [list | rescan | restore]`; logs `convo flow:`. **A flowed line keeps its subtitle** (`worldFlowSubtitles`,
  default 1; research/69 "Subtitles for flowed lines"): the game draws none for ambient lines, so with the player's subtitle option
  on (the conversation's `m_nSubtitlesMode` 0) the line's text goes to `BioSubtitles.DisplaySubtitle` every 0.25 s with a 0.6 s
  life, in the bottom render mode (3, journalled, put back after the scene): the ambient mode's text stayed in the eye images,
  6 pixels tall; the bottom one reaches the HUD panel. **The player walks during a conversation** (research/59
  "Walking during conversations", 2026-11-09, the owner's ambitious route; `worldMove = 1` default with the world mode,
  `worldMoveLeashM` 3.0, `worldMoveSpeedMS` 1.4): after the opening and while the wheel is down (its stick is
  the wheel's) the left stick moves Shepard's pawn along the head's facing inside a leash around the owner (`cw::StepPlayer`: slides
  along the circle, only nearer when outside), on the floor (`FloorZ`; a 60-unit drop or rise refused) and not through walls
  (`LineOfSight`), with `Actor.SetLocation`; the held view, the IK frame, the head-bone anchors and his kept place move with it, so
  keep-in-place and the jump follower never undo the walk. Nothing ejects a conversation by distance (the interrupt range is
  ambient-only). `mevr convo walk <x> <y> [seconds] | off` is the stick without controllers (the replay's don't reach it); without
  a VR view the facing is the held view's yaw. **Checked on the fake headset 2026-11-09** (research/59 "Walking during
  conversations" > "In the game"): 5.47 m walked during the Garrus wheel conversation at C-Sec, nobody snapped, the conversation
  ran on; the squad stays put. **Not through people** (`worldMoveClearM` 0.7, since the first walk went straight through Garrus):
  a step ending within the clearance of a conversation actor, a squadmate or the owner is pushed out along the line from them
  (`cw::KeepClear`), so the stick walks around people; someone already nearer (the squad's formation stands them 0.7 m off)
  keeps the distance they stand at and steps slide round them (refused whole, Zabaleta's sidestep moved 0.24 m in 3 s). **The work toward first person for every conversation
  is [research/69](../../research/69-conversations-everywhere.md)** (2026-11-09; a status table and a log; read it before touching this
  feature): a line's plot effects (its state transition, its Kismet node event) are on the path ambient and full conversations
  share, but an ambient one can be cut short (distance, any other conversation starting) and loses what it didn't reach, so
  chains with effects after their first line stay conversations, and during a flowed scene (ambient, on a line we flagged) the
  game's barks are refused and another level scene's start is **held and fired again when the scene and its follow-up are over**
  (`worldFlowNewcomers = hold | refuse | through`, `worldFlowProtect`; the first of the "scene rules": the decision
  `cw::DecideNewcomer` and the queue in the unit-tested core, facts and `SequenceOp.ForceActivateInput` in `game/ConversationFlow`;
  research/69 "Scene rules" is what a scene builder would take over; a let-through banter cut the Garrus argument to 0.5 s in the game); every stage placement goes through `UBioConversation::SetPositionRotator` (0xC862D0: PlaceActors at the
  start, each line's SetFacing track), pre-hooked to withhold the place and keep the facing (`engine/ConversationHooks`,
  `worldStaySource`; with `ABioWorldInfo::InterruptConversation` 0xB60460, both installed when the world mode is asked for);
  `Actor.SetLocation` is `UWorld::FarMoveActor` and fires touches, so a walk step that would change which `Trigger` /
  `TriggerVolume` Shepard overlaps is refused (`worldMoveTriggers`, `Actor.PointCheckComponent`); scenes with no place for the
  player (pawn hidden, far from the owner and out of sight, most shots from over 8 m) are named in the log and the summary
  (`worldAutoScreen = on | all | log | off`: on, the default since 2026-11-11, sends the presence rules' scenes to the 3D screen and
  only logs the far shots, which named the Council's hearing and Benezia, both good in first person; research/69 item 10). **In the game (fake headset, 2026-11-09):** the hooks install; the medical bay's wake-up
  scene, which `open BIOA_STA00` alone starts (its level is the docked Normandy's, under the Citadel's map), ran with 28 placements
  withheld and 0 undone; the walk found 9 triggers there and stopped at the first one's edge; at C-Sec two barks were refused over
  the flowed Garrus argument and Chorban's conversation was held and started 1 s after the wheel conversation that follows the
  argument. The presence rules are not seen in the game yet. **The sweep** (research/69 "The sweep: plan" and "progress"; every
  conversation run unattended and judged): `tools/game-slot.ps1 take -Holder <who> | return | status` borrows the game folder
  and gives it back hash for hash (a lock file; `tools/deploy-asi.ps1` refuses to deploy over a held slot); the catalogue's
  level per start comes from the levels' streaming lists (the scan's `level` records: the Normandy's plot chunks open the
  Citadel, Eden Prime or Ilos); `tools/conversation-sweep.py predict | plan | judge` (risks per conversation from the data,
  the runner's work list, and the judge of a pass with a baseline and a canary set; ctest `mevr-conversation-sweep`); a flowed
  scene ends with `convo flow: summary {...}`. `tools/conversation-sweep.ps1 -Plan <plan> [-Pace skip|shepard|full] [-Fire
  action|event] [-ReachOnly] [-Resume]` is the runner (per level open, per chunk stream with Shepard floating, per scene place,
  fire, drive; a watchdog restarts the game; never `tail` its log with a tool that locks it). **Sample, don't run everything**
  (the owner, 2026-11-09): `plan --sample --per-place 1 --reach <reach-scenes.jsonl>` takes every authored scene, a few of
  each other shape and of each level's place risks (133 of 290); `canary` writes the canary plan from
  `tools/conversation-canary.json` (run it before a pass; its broken run must fail); `conversation-sweep.ps1 -Pace opening` ends a scene once its opening has settled (the owner: only the transition matters);
  `tools/save-dictionary.py` says which scene each save on the machine was written for (or which scenes stand near a career's
  save) and the command that plays it (`%LOCALAPPDATA%\MEVR\save-dictionary.md`; research/69 "The saves and their tests");
  `conversation-sweep.py saves` writes validation saves for the headset, the player in front of each scene of
  `tools/conversation-headset-sample.json` before it starts with the plot its script checks set (the scan's chain records each
  plot check and the output taken; `--remove` deletes them); a rewritten career save loads into a level the career never visited (Therum's battlemaster scene from John02 through
  `conversation-launch.ps1 -Save`; the runner has no save mode yet; never run the launcher's `-RestoreSaves` after the game
  slot's return: its backup is from mid-session and put three files back over the restored ones, 2026-11-10); a council run
  needs a fresh game process each time (a repeat in one process ends the hearing for other reasons), and a dozen restarts
  in a row can stall the EA app (quit EADesktop.exe, `launch-game.ps1 -Steam` again); the scan's `via.chain` is the way from a matinee's event to it action by
  action, and the runner fires the action behind a plot check when nothing comes of the first one; `moments` lists the 21 level-script
  matinees that walk Shepard as a plan. 32 conversations are voice-over only (`BioSeqAct_FaceOnlyVO`) and never enter the
  conversation mode. **`worldOpening = auto` is the default of the first-person mode since 2026-11-10** (the sampled pass: 120
  scenes, 30 stay, 29 walk in, 11 cut, 8 dips in all; `accept` is the old dip at every staged opening): no dip when
  Shepard's mark is where the player stands or within a walk in the same space (`cw::DecideOpening`); Shepard is put back at
  floor height where the player stood and his mesh settles 1.5 s before his head bone is read again; after such an opening
  his head bone no longer moves the view. An actor a matinee's move track moves is left to it (an authored walk; the
  summary's `trackWalks`), and a track's move of the player's own pawn is withheld in a first-person conversation
  (`trackHeld`). **The set-piece list is 13** (`cw::IsSetPiece`; the dancer's seat a seated scene since 2026-11-16): six framed conversations seen in first person with a place
  for the player are out of it (the scan's `SEEN_IN_WORLD`: the council hearing, the comm room with Anderson and Nihlus, the
  approach to Ilos, the archive door, Wrex at Fist's). **A walk-in nobody walks is guided** (`worldWalkInS` 5, 0 at once, -1 never; `cw::StepGuide`; the summary's `guidedM`):
  after five seconds without the stick the player is walked to Shepard's mark by the walk's own step (floor, walls, people,
  triggers), the stick takes it back, 2 s blocked ends it; a mark inside a trigger is not reached (the trigger guard:
  the council's podium is 13 m past one). **A walk-in can be walked by the view alone** (`worldWalkInWay = auto | body | view`, `cw::DecideWalkIn`, research/69 "The
  view walks", 2026-11-10, on the branch until the owner's headset test): Shepard stays where the stage has him, hidden,
  and only the held view walks to him (no pawn move, so no touch and no trigger guard); the two are one again on arrival;
  **since 2026-11-11 the conversational circle replaces the opening-time seats and the guided walk** (research/69 item 28, the
  owner's design): `worldCircle = 1`: people stay put until they first speak or are spoken to, then walk with the game's AI into
  a circle with the player (`cw::MakeCircle`/`JoinCircle`, the nearest free place, nobody crossing), which gathers round the
  player again after the player walks off and stands (`cw::ShouldRegather`, off by default since the second design); staged
  scenes (`cw::IsStagedScene`, `worldStaged`: Kirrahe's camp, the Council's scenes, the ending's) keep their marks and facings, the
  opening under a dip; `worldWalkInS = -1`, `worldArrange = 0`, `worldLookReach = 0` (the game's nods kept), `worldMoveSpeedMS` 1.4 (0.9 on 2026-11-11, back to 1.4 on 2026-11-12: the owner, so the scripted walks keep up);
  **second design (2026-11-12, the owner's answers)**: the owner stays (`worldCircleOwnerStays`), the circle forms only once the
  player is in the exchange (`cw::PlayerSoon`), people within 3.5 m join where they stand (**since 2026-11-22 only where nobody
  then stands in a line**: the owner's formation, research/69 item 46, all three games: `cw::MakeFormation` is a ring through the
  player and the owner, a triangle for three, a square for four, `cw::SeeEachOther` 20 degrees, the squad on it by the least
  walking in all, `worldCircleFormation`; **since 2026-11-22 evening clusters round the speakers**, research/69 item 48, all three
  games: `cw::PlanFormation`, Kendon's F-formation by the count (a triangle, a square, two rows of 3 and 3 for six, a ring from
  seven), the most lines ahead across from the player (`cw::LinesAhead`), the silent in a second ring, `cw::FormationScore`
  (nobody in a line of sight, no lines, 1.2-2.0 m, the least walking), `worldCircleClusters`; authored formations kept by rule,
  `cw::AuthoredFormation`: an audience, a rank with a speaker, a group facing you keeps its people, `worldAuthored = keep`;
  `scene_audit`'s `speaker-hidden`; a cutscene that parks Shepard at the level's origin is never followed (ME1; on the sequels,
  since 2026-12-04, where its animation draws him is his place when his own mesh plays him, as on ME3: `ScenePlaceOfShepard`, the
  walk's circle, a WalkEnd floor marker that follows him and the remote-shot distance go by it; ME2's separate `PC_` stand-in
  leaves his parked head at the origin, so nothing changes there; since 2026-12-06 a moment that ends with his pawn still parked
  joins where the scene last drew him, else the player stays, and a conversation that opens on a parked pawn judges its opening
  by where the scene draws him: joined at the origin, ME2's Omega hideout return played its conversation and the next moment in
  the void 241 m off), and
  `worldRemoteShots = screen` sends a remote shot to the 3D screen, the default since the owner's yes 2026-11-22, `follow` off; the comm room's transmission is filmed in the comm room (its Eden Prime footage is video on the room's screens) and plays in
  first person, Ashley's introduction goes to the screen at its first far shot; a moment's authored Shepard standing over 1 m from
  the player's eyes is hidden until it ends (`StepAwayBody`, research/76), and a parked Shepard is no walk to wait for; a remote
  shot on the 3D screen plays at half the game's rate in every game, `[Cinematics] remoteRate = half | full`, the mods'
  `StepFootage`, `plugin/FootageHold`, research/85; `mevr convo footage on|off|auto`), whoever takes part within 4 lines sets
  off early (`cw::UpcomingPeople` over the dialogue's graph, `worldCircleLookahead`), non-walkers (not PHYS_Walking, seated) never
  walk, the boundary `worldMoveLeashM` 4 m is around where the conversation began and reaches within 1.2 m of each of the conversation's people up to 12 m (`cw::LeashReaching`, all three games, 2026-12-02: Ashley's culmination left her at the door 6.9 m off, her walk refused by the game's AI, and the 4 m stopped the player short of her; log `convo: ... the boundary reaches the conversation's people`), the right stick turns (`[Comfort] turn`);
  **the squad's formation** (`cw::SquadFormation`, `worldSquadGather`, on since 2026-11-12, research/69 "The squad's formation,
  held"): the conversation's start moves the squad onto the stage's marks, so a squadmate that stood with the player (within 10 m
  of Shepard, at his height, on a floor) is put back before anything is drawn; each takes the spot on its own side
  (`cw::AssignSpots`) and walks there with the AI, held by the squad's own HOLD formation written quietly into
  `BioBaseSquad.Members` (`vHoldPosition`, `eFormation`: the `SetSquadFollowFormation` call makes the squadmate answer out loud),
  or is put there under a cut's dip; the old formation is put back at the end. **The director's placement is kept** (the owner,
  2026-12-06, Miranda's first meeting: "If someone has a fixed animation state ... trust the game's director"; ME1 had it since
  `authored_moment::TrackMoves`, the sequels skip a track-moved squadmate too): on the sequels a squadmate who is one of the
  conversation's speakers, is not the party's (a scene's person the game lends to the squad for a mission: its tag not in
  `kPartyTags`, research/115's rule over the census, a hench_ tag in 15 maps or more) and whom the start moved more than 1 m stays
  at the start's mark: not put back, not walked into the circle, not in the squad's formation, facing as the scene turns it
  (`game/SequelCircle.inc` PutBackSquad's `directorPlaced`; ME2's Wilson at the door, shot where Miranda aims). The party's
  squadmates are put back as before: kept at the stage's marks too (the first version), Miranda's first meeting and Tali's
  introduction regressed in every play of the scene check (Jacob in a line, a speaker hidden, Jacob and Miranda kept 6-8 m off
  and vanishing at the end; 2026-12-06), as the ledger had predicted for 145 ME2 scenes. Logs `conversation world: squad: the
  conversation's start put <who> (tag <tag>) at its mark N m from where it stood with the player: one of the scene's people lent
  to the squad ... the director's placement is kept` and `<who> stays at the mark the conversation's start put it at`; the
  circle's end line counts `N kept at the director's mark`. The scene ledger lists the candidates (`tools/scene-ledger.py`
  `directorKept`: a non-party hench_ person of the scene; ME2 30 scenes, Joker 15, EDI 12, Liara 4, Morinth 2, of which only those
  where the person is in the squad at runtime are the rule's; ME3 none); the predictor's `kept` person stays where it stands. A walker that falls in a walk (its head under 0.2 m above its
  place) ends the walk where it lies (`fell`), the precise step stopped too (`Engine.Controller.StopLatentExecution`).
  **Far squadmates walk in while talking, and catch up out of sight** (the owner, 2026-12-06: "Jacob would talk wherever he was
  standing, even if I was far away. The ideal state is that he'd walk towards his ideal state while talking", and a squadmate
  30 m behind, out of view, may be put close behind the player for the scene; sequels only, `[Cinematics] worldSquadTalkWalk`
  0 by default, `mevr convo squad talkwalk on|off|auto`): a squadmate of the party (never one lent to the squad: the director's
  placement above) the conversation is with, farther than `worldSquadTalkWalkFarM` (3) from the eyes, walks to
  `worldSquadTalkWalkToM` (1.8) from them on its own bearing while its lines play (the conversation never waits; a walk-in
  opening: halfway, the marker asks the player to walk too), and the circle forms round where it will stand (walk kind
  `talkwalk`). Beyond walking range (`worldCircleMaxWalkM`) and out of the player's sight (the view's cone, `OutOfSight`, and a
  line of sight), a squadmate the conversation, the circle or the squad's formation needs is put `worldSquadCatchUpM` (2.5) from
  him, behind him (120 degrees or more off his facing), on the side it will walk to, with floor under it, unseen, in his room and
  with a clear way on, then walks in (kind `catchup`; under an opening's dip the formation's squadmate is put at its place). In
  his sight beyond walking range it stays (nobody vanishes in view). The player is never moved. Core rule `cw::DecideSquadReach`,
  `TalkWalkPlace`, `CatchUpCandidates`, `CatchUpJoinPlace` (unit-tested); `game/SequelCircle.inc` FormSequelCircle (the owner),
  StepCircle (a speaker), GatherSquad (the formation). A run's lever: `mevr convo squad talkwalk range <m>|auto` (the catch-up's
  walking range). ME2's hench AnimTree plays line gestures or locomotion, never both (the `Actions` node's `Posture` and
  `Gestures` children; the one per-bone blend from `LowerBack` carries powers): a walker gestures once it arrives; gestures over
  the walk would need a seam in the tree (not built). Logs `conversation world: circle: <who> (the squadmate you talk to) is N m
  away (worldSquadTalkWalk): it walks to N m from you while it talks`, `conversation world: squad: <who> was N m away, beyond
  walking range and out of your sight: put out of your sight N m from you`; the circle's end line counts them. **Stances from above** (research/69 "Stances from
  above"; the owner: judge conversations from a top view): `mevr convo stance [tag]` (or `mevr convo stances on`,
  `worldStances = 1`: after the opening, each walk, the end) writes everyone's place, facing, gaze, walk, held place, the circle,
  the boundary and a ray scan of walls and furniture to `%LOCALAPPDATA%\MEVR\stances`; `tools/conversation-stance.py` draws a sheet
  per conversation; `mevr convo ahead` says what still has to move, and `tools/conversation-from-save.ps1 -Stances` ends a scene
  once nothing will (the scan's stage walks too; `-Chunk` streams a chunk in by its volume; `--heads`: whom each face points at);
  **heads look at the player, not at Shepard's body** (`worldLookEyes`, research/69 "Heads that look past the player"): in a
  walk-in by the view his body stays on its mark and every look at "Shepard" (the game's at rank 99999, ours) aimed there, so
  while his head bone is half a metre (flat) from the player's drawn eyes a `SFXGame.BioLookAtTarget` kept at them takes his place
  (`StepEyes`; looks moved at their own rank and given back after; `GameLookTarget` reads it as the player); **the player is
  where the eyes are drawn, not the held place** (research/69 "Heads at the drawn eyes", the audit of 2026-11-12): `gC.hold` is
  the game's camera and the host draws the eyes 0.43 m behind and 0.18 m below it (its view offset), so `PlayerEyes()` (the tick
  frame's `headWorld`) is what the eyes stand-in, the re-face rule, the circle and the squad's formation take as the player, an
  opening's place from Shepard's head bone subtracts the offset (`FlatViewOffset()`, the last first-person view's offset,
  `gViewOffsetSeen`: the frame on screen as a scene opens can be another's; the eyes then checked once 0.3-1.3 s in,
  `gC.eyesMeant`; they had stood 0.34-0.75 m behind his head in staged scenes' cuts), and the right stick's turn (`TurnBy`)
  goes round the eyes (it swung them 0.85 m for a half turn); a facing the stage sets at once toward Shepard's body while the
  eyes stand in for him is turned to the player's eyes (`StageFacingForPlayer`, the summary's `facingsToEyes`: Girard's body
  faced the hidden mark); in a moment the stand-in runs over everyone shown within 20 m (`EyesPeople`, `NearPawns`; nobody in
  the six moments run had a look-at target: their faces are the matinee's) and the records follow it (`moment-begin`,
  `moment` every 1.5 s, `moment-end`; `mevr convo eyes on|off` for an A/B); **a scripted walk waits for a player who falls
  behind** (`worldWalkAlong`, research/69 "Walking along", the owner): with someone the matinee moves within 5 m of Shepard's
  track place, the matinee's `bPaused` is set while the player's eyes are over `worldWalkAlongPauseM` (3) behind, at a line's
  end (`BioIsPlaying`, `IsPlayingFaceFXAnim`), cleared within `worldWalkAlongResumeM` (1.5) or after `worldWalkAlongMaxS`;
  `cw::StepWalkAlong`; the view never joins a paused walk (**except where the player can't walk to him**, ME2 and ME3 since
  2026-12-24, `worldReachJoins` = 1, `mevr convo reachjoins on|off`: ME3's Earth put Shepard 35 m down a collapsing balcony and
  left the view at the top. `cw::StepReach`: he is over 2 m higher or lower and steeper than 45 degrees, at rest for 0.3 s or as
  the moment opens: the view goes with him under a dip, stands where his walk ends when that is within 15 m (`StepFell`), and until
  another track walks him the scene stays in first person: no remote shot, no pause, no seat. `cw::StepBlockedWalk`: a paused walk
  whose player pushes toward him for 2.5 s and comes no nearer lets the view join him. Check: `tools/le2-halcyon-run/
  earth-slide.ps1`); in a moment the walk's boundary (`worldMoveLeashM`) is around
  Shepard's track place (`gMomentShepardAt`; around where the moment began it was a wall 4 m into Anderson's walk);
  `mevr convo follow on|off` walks along in tests; a matinee's own camera fade is not drawn in a held moment (`Camera.bEnableFading`
  cleared each camera update, `StepMatineeFade`; a change it covered gets the mod's dip; the walk-along pause had held the Spectre
  walk near black for 10 s; `mevr convo matineefade off` is its broken run), and the walk in a moment keeps clear of the people
  shown near the player and their heads (`NearPawns`: the stick had walked the view into Anderson's back; research/69 item 38);
  the opening's place from Shepard's head scales that head about the floor under it (`ik::body_scale::StandingAt`; about the
  view's pivot the owner's body scale lifted the view 0.7 m at the council hearing), a conversation that opens under the game's
  fade to black (a script's black screen or a matinee's fade within 1.5 s) is a cut (`OpeningFacts::coveredByBlack`, the
  owner's rule), and a walk-in's boundary is around its mark (research/69 item 39, "The view that floated"); **scenes are
  audited by rule** (research/69 "Auditing scenes by rule"): `tools/scene_audit.py`'s rules over the records
  (`conversation-stance.py --findings`, `--baseline-write|--baseline-compare <file>`; ctest `mevr-scene-audit`), the regression
  set `tools/conversation-audit.ps1` (`conversation-audit-set.json`, baseline `conversation-audit-baseline.json`), and the same
  rules live in every scene (`StepAudit`: `convo: audit: <rule>` once, the summary's `audit`; faces per person, a head
  whose axis is no face, a hanar's, left out as `faceAxisUnknown`; **faces judged per look** since 2026-12-03 (research/110
  section 13: a record caught a turn wherever it was, Miranda 38 or 75 degrees by the staging): one core for the three games,
  `cw::LookAuditSample` at the audit's 10 Hz follows each look meant for the player from its first sample to its last and judges
  it settled, slow (from past 35 degrees, on the eyes later than its turn's time: 0.5 s plus the turn at 45 deg/s), drifted (on,
  then past 35 degrees for `aversionS` 5 s while it held: shorter is the person's own gaze aversion, a glance at a console or a turn
  in thought, since 2026-12-04; it was a second), off (never on: past 35 degrees for a second after its turn's time, or less
  than half its turn made in that time), near (within 35, never within 20) or short (ended in its turn's time, or still turning);
  **only looks owed to the player** (`cw::LookOwedToPlayer`, the owner's 2026-12-04 caution "make sure we don't go too wild with
  the ruleset"): the speaker's and the one spoken to, a bystander's only within `worldGlanceDeg`'s 70 degrees of its body's facing
  (its body never turns: Jacob looking at Shepard from 95 degrees off his), **the same for a speaker or one spoken to held in the
  director's pose** (since 2026-12-11, the owner: Thane at his window, Samara meditating; the circle can't walk it: seated, a stunt
  actor, off the ground, on a matinee's track; the records' `walks` false, `scene_audit.holds_pose`; re-judged over the records
  since 2026-11-20 it cleared 44 of the face-off-you findings: Avina 30, Lazarus's Miranda 7, Thane 3, Samara 1), never one **the scene faces to another of its people**
  (`cw::AddressesAnother`: the scene's own facing for the person points within 30 degrees at another of the scene's people, up to
  30 m, and the player's drawn eyes and Shepard's mark both lie more than 60 degrees off it; Udina before the Council, whose lines
  the game gives the player as their listener: the sequels by the stage's last facing for the person, `AddressesAnotherNow`, which
  also holds the re-face for the player and the speaker-behind rule for him; ME1 in staged scenes, whose bodies keep the stage's
  facings; the records' `addressesAnother`, `scene_audit.addresses_another` its twin), and never one past 30 m from the eyes (the
  Illusive Man's pawn in his own set while the player sees his hologram); `speaker-behind` is `cw::SpeakerBehind` (120 degrees
  from where the player faces, not within 1.5 m of the eyes, where ME3's owners stood in all 29 of its plays: research/117);
  the records' and the summary's `looks`,
  `scene_audit`'s `face-off-you` (off, drifted) and `face-slow` (minor), the baseline's `looksOff` count, and a staging note beside a
  regression whose people stood elsewhere than in the baseline's play; "behind" against the facing the scene gave, without the
  right stick's turns; `conversation-session.py` lists them); the records carry
  `player.eyes`, `bodyFromEyesM`, and `conversation-stance.py --audit` tabulates looks at the player against looks at his body;
  `conversation-from-save.ps1 -Lines N` (a stance per line), `-TurnAt N` (`mevr convo turn <deg>`); **a staged scene's
  new composition under its own black screen** (research/69 "Virmire's start from above"): the stage's moves of the others for a
  second after the script's black screen (`ScriptBlackScreen`, from game/AuthoredMoment) are taken at once (put on the mark by us
  where the game's call moved nobody); **the game's fade to black always moves the player** (`[Cinematics] worldBlackMoves = 1`,
  the owner 2026-11-16: a walk to the mark left players outside the elevator the script had put Shepard in, and the mission
  stalled; research/69 item 41): in every conversation in the world a mark over 1.5 m away is a teleport with Shepard under a dip
  (`TeleportPlayerTo`, a view walking apart joins him; a nearer one is walked by the simulated stick, `StartSteer`, `mevr convo
  goto [x y]`), and in a moment a jump of Shepard under the game's black (`UnderGameBlack()`) takes the view with him whatever
  the distance; **except the curated walks** (`cw::IsCuratedWalk`: the walk with Anderson to the Council; more by
  `worldCuratedWalks`), which keep the walk; `worldBlackMoves = 0` is the old rule (staged scenes only, a teleport only if the
  one spoken to moved, moments walked); **what Shepard stands on carries the player** (`RideBase`: his pawn's `Actor.Base`
  moving, a lift, moves the held view and every place the scene keeps; Therum's `lav70_trig04_elevator_ride` had left the view
  at the bottom of the shaft and `End` put Shepard back there; research/69 item 42), and **the stick walks everywhere but a
  seat** (`PlayerSeated`: his animated head under 0.62 m above his place for 0.5 s, not crouched); **the view sits with him**
  (`StepSeat`, any conversation in the world: his head 15 cm under his standing height, the view follows it into the seat and
  back up, 1 m/s, a 4 cm deadband, the legs the seat's), and the dancer's seat at Chora's Den is a seated scene
  (`cw::IsSeatedScene`, the scan's `SEATED_IN_WORLD`: staged, no longer a set piece; research/69 item 43); **the eyes are at the
  player's own height every frame, as on foot** (the owner, 2026-11-30; research/69 item 50; the floor lock's held views,
  [hands-and-body.md](hands-and-body.md)): in a conversation after its opening's first half second and in a moment, ME1 and the
  sequels alike, the held view's height is the floor under Shepard plus the live STAGE eye (a crouch lowers it, a ride carries it),
  the floor under the player's own place while the view walks apart from him, the seat's while he sits; the opening's head bone,
  a cut's re-hold and a ride set only the place on the floor (`StepHeldHeight`, `vr::floor_lock::StandFor`/`HeldBaseZ`; item 44's
  easing, `StepEyeHeight` with `cw::EyeHeightStep`, is the broken run `mevr convo eyeheight old`); the stances follow
  a whole scene (`begin`, after each dip and walk, whenever someone moved a metre or turned 40 degrees; bystanders as `others`);
  logs `convo: circle:`, `convo: squad:`, `convo: stance:`, `convo: eyes:`, `convo: steer:`;
  while it walks, his hidden (unposed) head bone never moves the view, nor for 1.5 s after he is shown again
  (`cw::HeadFollowFor`; research/69 "The hearing that went third person": the owner's slot-80 run ended 4 m behind him);
  auto takes it when a moment's walk was still on its way as the conversation began (putting Shepard back from the podium
  then ended the council's hearing in its first tick in 9 of 16 runs: "The hearing that ended at once"), when the mark
  stands inside a trigger, or when putting Shepard back where the player stood is refused (`SetLocation`; the cut until
  2026-11-11, Hackett's call at the galaxy console). The council's hearing: no cut, 21 m to the podium, 4 of 4. A moment's view is held in the
  cinematic mode too (it was never rendered before: found by the first snapshots of one; **check what the eyes show with a
  snapshot, not a log line**), and where the script turns its black screen on during a held moment the mod dips from black
  in its place **only if the black screen covered a change in the player's view** (`cw::CoveredChanges`: someone shown in
  view gone, moved at once or new within 0.3 s; the Spectre ceremony's covered nothing and blinked in the middle of the
  owner's own walk). From the owner's ceremony session (research/69 "The ceremony in the headset", 2026-11-10; built, [verify]
  in the game): **a far shot's camera mode is unreadable, and Halcyon then cleared the first-person hides: the player's own
  body vanished on every line of the council's** (a second `[MEVR]` seam in `head_aim.cpp`'s unreadable-mode branch keeps
  them while `ConversationInWorld()`); **the left stick is the wheel's until it has been let go after a pick**
  (`cw::StickWalks`: still out as the wheel closed, it walked Shepard half a metre after every reply). **The fast loop is scenes from validation saves** (`tools/conversation-from-save.ps1 -All`, research/69 "The script's
  Shepard, the player's view; the fast loop", 2026-11-10): each save loaded through the loaded career's quicksave, its
  scene's first action fired, the stretch of log judged: ten scenes in nine minutes, no restart; **the runner's `open` resets
  the plot**, so a scene behind plot checks is only itself from a save. Since 2026-11-11 (research/69 "The coverage pass from
  saves") it finalizes a landing's squad screen, streams a chunk in by its named plot state (`actions` rows' `streamStates`),
  tells a bark scene by its voice (`mevr voices census`, rows' `barks`) and starts a galaxy-map call through the console's
  use (`mevr galaxy use`, as play does); **after 16 loads without the pause menu Halcyon's
  first-person table was full and the camera third person** (`[MEVR]` `FpPruneDeadOwned` in head_aim.cpp drops the dead
  entries now; look at the snapshots, not only the judge). What it brought: **a scripted walk's Shepard is the
  script's** (`worldMoments = view`, the default: the track moves his pawn, hidden, through every trigger; the view stays
  the player's, walks by the stick or guided along the way the pawn went, `cw::TrailTarget`, and joins it at rest; with the
  move withheld the Spectre ceremony never began for a player who stood still); **no flash of the 3D screen at a scene's
  start** (the cinematic switch starts a moment's view at once, `MomentMayStart`; on foot the mod tells the host it is
  "armed", `State::holdPad[0]`, and the host counts a scene as coming for 150 ms, `MevrBridge::ConversationWorldOrComing`);
  depth of field off during a moment too; a facing the stage sets at once is taken as a turn; `BioPawn.RequestTurnInPlace`
  turns nobody in a conversation. **After a headset session run `python tools/conversation-session.py` first**: it
  reads the mod's and Halcyon's logs of the last run and names, per scene in the world, what the player would have noticed
  (flash, dip and its cause, body-hidden, screen, pivot, reply-move, drawn-jump, body-strayed; research/69 "A played session,
  judged"). **People leaving a scene walk away first** (the owner, 2026-11-19, of Udina: "He just disappears";
  `[Cinematics] worldExit = walk | hold | off`, walk by default with the world mode; research/conversation-exits.md; rule
  `core/vr/ConversationExit`, ME1 `game/ConversationExit`, hook `engine/ExitHooks` on `UBioActorBehavior::execSetActive`
  0xBAAB60, the native a Kismet `ModifyPropertyPawn`'s "Active" row reaches through ProcessEvent): a deactivation of one of the
  scene's people in the player's view is withheld, the person walks off with `game/AiWalk` (to a place out of sight, else
  straight away; only places the AI's own `Controller.PointReachable` admits, 11 m at most: Udina walked off in run 4), and the same `SetActive(false)` goes through ProcessEvent once they are out of sight (or the player looks
  away; under a dip after 3 s with no walk; 25 s at most), the pawn then put back where it stood; squadmates, the next scene's
  people and their doubles (same tag), swaps, anything under the game's black screen and anyone whose own level streams out go through at once; a load,
  a screen, the setting off or an unload applies every held one. Live audit `vanished-in-view` (fails a run); `mevr convo exit
  [on|hold|off|auto|status|hides on|off|auto|shots on|trace on|test <tag>]`; logs `convo exit:`; snapshot `"mod"."conversationExit"`.
  **The hide hold** (`[Cinematics] worldExitHides = 0`, off; runs turn it on with `mevr convo exit hides on`; 2026-12-06,
  research/conversation-exits.md section 7): a scene person seen last tick and hidden now by its hide alone (ME2's
  `SeqAct_ToggleHidden` during lines, ME3's line matinees' `InterpTrackVisibility`, ME3's prologue Anderson at the walk's end)
  is shown again in the same tick (`Actor.SetHidden(false)`, before the frame) and held by the same rule as a deactivation,
  never walked: hidden once out of sight, under a dip, or at 25 s; a `SeqAct_ToggleHidden` showing it again drops the hold
  (`Actor.OnToggleHidden` post-handler); another scene person shown where it stands within a second is a swap (applied); the
  next scene listing the same actor drops it shown. The matinee's own later show is not seen (native): an apply after it would
  hide someone the line showed again, the open risk before it can default on. Status `totals.hides`, `hidesShownAgain`. **The voices are placed** (`worldVoices = spatial | game`,
  research/69 "The voices, placed", 2026-11-10; the owner: the Council like an intercom, other scenes spatial): the game
  plays 82% of dialogue cues in the centre wherever the speaker stands (no attenuation node; LE1 is ISACT over OpenAL, not
  Wwise), so `engine/VoicePlace` post-hooks the ISACT source's update (`0x7BA90`) and, for a source whose audio component's
  `Owner` is a speaker within `worldVoiceWithinM` (8 m, kept to 10; `cw::PlaceVoice`), sends the head's place and "in the
  world" again through the game's own ISACT calls; further speakers stay the game's centred, full-level mix. ISACT only
  pans, so loudness is ours (`worldVoiceNearM` 2, `worldVoiceFalloffDb` 3 a doubling, `worldVoiceFloorDb` 6,
  `worldVoiceGain`). **Measure audio, don't guess:** `build\Release\mevr-audio-loopback.exe out.wav <seconds>` records
  what the PC plays and `python tools/audio-balance.py out.wav --from s --to s` gives each channel's level and the balance
  (Anderson 77 degrees to the right: +8 dB right, 0 in the game's mix; mirrored with the head turned round). Logs `convo:
  ... voice comes from where it stands`, `convo: voices:`, `voice place:`.

## Walking in the sequels' held scenes (research/97, lane AUD3; the owner's rule since lane WALK1, 2026-11-28)

- **One walk guard and walk audit for the three games** (lane WALK2, 2026-11-30, research/le2-conversations-in-world.md section 23):
  the rules are the core's (`core/vr/WalkGuard`: `cw::GuardStep`, `cw::DropAlong`, `cw::KeepClearAtEyes`, the audit's
  `cw::JudgeWalkStretch`, `cw::WalkStats`, unit-tested in `tests/WalkGuardTests.cpp` with the two copies it replaced transcribed and
  fed the same steps), the engine side one module (`game/ConversationWalk`: the floor and walls' traces, the triggers with the
  script's listeners, the test switches, the walk's JSON and console); each game's adapter only says where the pawn, the drawn eyes,
  the circle and the people are and when the stick walks (`game/SequelWalk.inc` for ME2 and ME3, `game/ConversationWalkLe1.inc`
  for ME1). Every rule below is now the three games' (ME1's walk before the rule, `mevr convo walkrule old`, goes through the same
  guard with its rules of then: level geometry, no floor refused, no doors, no drop ahead).
- **The ledge's edge** (lane WALK2): after the floor, the walls and the triggers, a step is refused (`a drop just ahead`) when the
  floor along 35 units past it, or from it to where the drawn eyes then stand and 35 units past them, has a probe (every 25 units at
  most) with no floor or a floor more than 60 units below the last walkable one (stairs and ramps followed, a table's top passed
  over). The guard had judged the floor where the step ends only, so it stopped ME1's pawn with its centre at a ledge and the eyes,
  0.43 m behind the pawn (walking backward: ahead of it), over the drop (Wrex at Fist's: the live audit's eye-height +1.16 m). Eyes
  already over a drop where he stands are not judged (no place traps him; the pawn's own lead still is), nor eyes past 0.8 m (a view
  walking apart). `mevr convo walkguard ahead off` is the guard before it (the A/B, and the broken run of the audit's new rule
  `walk-eyes-over-drop`: a stretch that ends with the drawn eyes over a floor more than 60 units below the pawn's, or over none; the
  records' `player.walk.audit` `eyesOverDrop`, `eyesDropM`, `eyesDropAtS`, the summary's `walkEyesOverDrop`, the walk line's `the
  eyes over a drop N`). A step within the limit (ME1's 0.5 m raised floor at Anoleis's) is walked as before.
- **ME1's walk on the sequels** (`game/SequelWalk.inc`, included by `game/SequelConversationWorld`): the left stick walks the pin
  (a conversation) or the view alone (a moment) along the head's facing at `worldMoveSpeedMS` inside `worldMoveLeashM` of the
  circle's centre (`cw::StepPlayer`), clear of the scene's people, the squad and the owner by `worldMoveClearM` (`cw::KeepClear`; in
  a moment the people shown within 4 m; from the drawn eyes, which ME3 draws 0.3 m ahead of his pawn), on the floor (`Actor.Trace` 1 m
  above to 3 m below, level geometry first, then actors: a lift's floor is an InterpActor; a drop or rise past 60 units refused, and a rise past 35 in
  one step since 2026-12-04, UE3's step height: a stair's riser is walked, a bench's or a kiosk's top is not, where ME3's walk had
  lifted Shepard 0.45 to 0.99 m onto furniture; `mevr convo walkguard stepup off` is the rule before it; no
  floor found under his own place either, ME2's Normandy deck: the step keeps its height), not
  through a wall nor a closed door (since research/96 the step's line is `Actor.Trace` with actors from his centre to 35 units past
  the step, people passed; `mevr convo walkguard doors off` is the world-only `Actor.FastTrace`, which walked through a closed door),
  and in a conversation never across a trigger's edge (`Actor.PointCheckComponent` against the
  pawn's cylinder; the pin is put there by `Actor.SetLocation`, which fires touches): `worldMoveTriggers` 1 every `Trigger` and
  `TriggerVolume` (ME1's), **2 only those whose touch the level's script listens to** (an enabled `Engine.SeqEvent_Touch` with a touch
  left naming it; the sequels' default: ME1's 1 stopped ME3's hub walks at a streaming volume after a metre), 0 none; `mevr convo
  walktriggers all|script|off|auto`. ME1's keys are read on the sequels since research/97 (they were constants). `mevr convo
  walkguard on|off` (off: the sequels' walk before research/97, the broken run). Never out of a seat (moments too).
- **The walk's own audit** (lane RULES1, 2026-11-28, research/98 section 10; a measure, no behaviour): the path the stick walked,
  judged apart from the guard's verdict, every 0.25 m stretch (and the rest of one where the walk stops for 0.2 s) traced end to
  end: through a wall or a closed door (`BlockerBetween`, actors too, people passed), off a ledge (the floor under its end more than
  60 units above or below the floor under its start, or none there with one here) and, where the walk moves his pawn, across the
  edge of a trigger the level's script listens to (worldMoveTriggers 2's list, whatever the key says). Per scene in the records
  (`player.walk.audit`: `stretches`, `auditedM`, `throughWall`/`wallBy`/`wallAtS`, `offLedge`/`ledgeM`/`ledgeAtS`,
  `acrossTrigger`/`triggerBy`/`triggerAtS`; `player.walk.guardChecks`: which guard checks were on), the scene's `walk:` end line
  (`audited N m in N stretches: through a wall or door 0, off a ledge 0, across the script's trigger 0`), the live audit
  (`conversation world: audit: walk-through-wall|walk-off-ledge|walk-across-trigger: ...`, a moment's `moment N: audit: ...`) and
  the summary's audit (`walkThroughWall`, `walkOffLedge`, `walkAcrossTrigger`); judged by `tools/scene_audit.py`'s rules of those
  names (never excused by a baseline). **Test switches** (broken runs; this session only, off by default): `mevr convo walkguard
  floor on|off` (the floor rule), `walkguard walls on|off` (the walls' line, both kinds), `walkguard ahead on|off` (the drop just
  ahead, lane WALK2), `mevr convo walk toward <yaw> [s]` and
  `walk to <x> <y> [s]` (the test stick turned each tick so the walk goes that world way or at that place), `mevr convo walk mark
  [s]` (the sequels: the test stick aimed each tick at the scene's current place for Shepard, the walk-in's floor marker, or a held moment's WalkEnd marker, standing
  within 0.3 m of it or with none: a player following the markers), `mevr convo nearplane
  on|off` (ME1's: off draws the director's near plane in the held view), `mevr convo circle inway face` (each circle or squad walk's
  first leg aimed 0.35 m in front of the eyes on the line to the owner: the too-close broken run; `inway off` ends both),
  `mevr convo walkpin hold|follow` (lane RUNS2, `game/SequelWalk.inc`: held, the stick walks the view alone in a conversation and
  Shepard's pawn stays on the pin, his body left behind: eyes-off-body's broken run, research/98 section 12; follow is the rule),
  `mevr convo bodyaway on|off` (ME1's broken run on the sequels: off, the body follower draws no body under the view in held scenes;
  with `walkpin hold` and `headdrive off` it is the canary body-left-behind).
- **When the stick walks** is one rule, the owner's answers of 2026-11-28 (research/97 section 5.6): the core's
  `cw::DecideWalk(latch, facts)` (unit-tested, `TestSequelWalk`). "When wheel is up we'll maintain not being able to walk": the
  wheel up keeps the stick, and the stick that picked walks only once let go (ME1's `cw::StickWalks`); a stick still out through a
  cut (a Cut opening, a dip) the same (ME1's 2026-11-13 rule). With the wheel down it walks at up to `worldMoveSpeedMS` (1.4 m/s),
  and is held while he is seated, during the game's black screen or fade and 1.5 s after (or the mod's dip), while what he stands on
  moves (a lift, a ride: `RideBase`) and while a scene action has his hands (the drink). The circle follows a walk-and-talk
  (`cw::FollowSceneWalk`, every tick, the walk held or not: the scene's withheld asks for Shepard, continuous steps only; a jump past
  1.5 m, a place for a shot, leaves it; a move under the black or a scene place starts it again round his new place). There is no
  switch: lane AUD3's wheel-up walk (built behind one the same day) was rejected and removed. ME1's `game/ConversationWorld` keeps
  `cw::StickWalks` and its seat (bringing this rule there is an ME1 batch with its regression set).
- **Measured** (`WalkStats`): per scene the seconds held, with the wheel up, the stick pushed (past 0.3), walked, and held by
  each reason (the wheel, the latch, the seat, the black, a ride, an action, the circle's edge, a person, no floor, a ledge, a
  wall, a trigger's edge); logged at the end (`conversation world: walk: conversation N: ...`), the first hold of each kind
  (`the stick is pushed and doesn't walk: <why>`), the first refusal (`the walk stops: <why>`), the gathered triggers
  (`scene N: the walk's triggers: ...`); the records' `player.walk` (`guard`, the seconds, `walkedM`, `wheelUpWalkedM`: a check
  that reads 0 under the rule, the held reasons, the circle's centre, `followedM`); `mevr convo walking`. ME1's test stick on the sequels:
  `mevr convo walk <x> <y> [seconds] | off` (no game pad: the game's wheel is not steered).
- **The walk's runner:** `tools/le2-halcyon-run/conversation-walk.ps1 -Holder <you> -Game LE2|LE3 -Start fire:<Class>:<text>|wait
  [-StartInput n] [-Guard on|off] [-Triggers ...] [-Wheels 2] [-PushS 3] [-Moment] [-FaceYaw <deg>] -Stances` pushes the test stick at each
  wheel while it is up (held: 0 m with the wheel up) and during the line after the pick (`-Moment`: every few seconds), then writes
  `walk.txt` and `findings.txt` in the stretch's session folder; a set entry with `walkCheck` plays through it. Since lane REACH1
  (research/99) `-Start a` presses A, `idle` waits for a trigger the approach walked into, several starts joined by ` || ` are tried
  in turn until the module's begin line (`-BeginWaitS`; `fire:...@<input>`), `-Before` takes `walk:X,Y[,within]` (the stick, steer-common's
  Walk-To) and `face:<yaw>`, and `reach.json` says what began (`-Expect <conversation>`: the right scene or another).
- **Any scene on demand:** `tools/scene-reach.ps1 -Holder <you> -Game LE2|LE3 -Scene <ledger key>` (research/99): the route from
  `tools/scene-reach.py` (the save, fixture, ride or the game's own `open` that brings the start's package; the nav graph's walk up
  from a door or a node, or from where the arrival left the player; how a player starts it), then conversation-walk.ps1 with the
  records; one line per run in `%LOCALAPPDATA%\MEVR\scene-data\<game>\reach\results.jsonl` (the scene tools' durable home,
  below). No console word was added for it.
- **The census of the sequels' scenes:** `tools/sequel-scene-census.py --game LE2|LE3 <plain scans>` (ME1's kinds and verdicts,
  the sequels' verdict, and per scene the classes that hold the player still: seat, ride, black, action, pace, far, trigger,
  wheel; moments; start positions, with `--doors <SFXDoor class dump>` research/96's: the scene's own door, a door the player opens,
  a placed door between, the owner past the 4 m circle from where he engages); ctest `mevr-sequel-scene-census`. The regression
  sets `tools/conversation-audit-set-le2.json` and `-le3.json` with their baselines, played by `tools/sequel-conversation-audit.ps1
  -Game LE2|LE3` (below).

## Placements the game repeats, moments

"In sight" for the opening is three lines (`InSight`).
**A small placement the game repeats is its own** (`cw::Insists`,
2026-11-10): keep-in-place undoes a jump once; one of at most 1 m that comes back at the same place the next tick is
accepted (a walk's last step onto its goal was fought 512 times; the summary's `yielded`, which the judge allows for).
**Moments** (research/69 "A moment in the world"; `worldMoments = walk | carry | log |
off`, default walk since 2026-11-10: the track's own place for Shepard is asked while its move is withheld,
`conversation_hooks::MoveTrackPlace`, so he ends where the script has him, walked or carried after
`worldMomentPatienceS`; a walk-in whose track starts more than 3 s into the cinematic mode is not held and plays on the
screen; `game/AuthoredMoment`, the view in `game/ConversationWorld`'s `TickMoment`; `mevr moment`): a
level-script matinee that walks Shepard (the walk to the council) is held in first person in the cinematic game mode (host
seams: host and mod deploy together), its move of him withheld through `engine/ConversationHooks`' pre-hook on
`AActor::MoveWithInterpMoveTrack` (0x4B75F0) or followed (carry); a script's teleport within the same space is not cut:
the place is where he is wanted (it may be what streams the next area in), he walks there or is carried after
`worldMomentPatienceS`. `moment: a matinee's move track takes Shepard ... : <path>` names the matinee (the track instance's
path, inside its `SeqAct_Interp`: which of `conversation-sweep.py moments`' 21 it is). After the cinematic switch the view
waits for a track up to 6 s while the game's camera is still the player's (the script's delays and black screens before its
matinee: Noveria's scene after the squad falls, 3.3 s), and lets go after 0.25 s once a camera of the scene's own has the view
(`cw::StepProvisional`); a cut to another composition inside a moment faces Shepard's way there; steps past a jump tick
after tick are a ride and carry the view (Eden Prime's tram, `cw::IsRideStep`); a moment seen on foot judges its track's first move. The council sequence ran so on the fake headset; its hearing opened as a walk-in 21 m from the
podium until the rule above made it a cut (2026-11-10). Logs `convo: ... the player walks`, `the player walked
N m ... people in the way N`; the summary's `playerWalkedM`, `clearHits`. **A moment on foot** (research/69 "A moment on
foot", 2026-11-11): a matinee whose director track takes the player camera's view target (`Engine.Camera.ViewTarget.Target`
a camera actor) in game mode 0 while its track walks Shepard (Chellik's bump) is held the same way, from where the player
stood; the on-foot record never takes such a camera for the player's eyes, and the host's `[NOLETTERBOX]` clear covers game
mode 0 while the mod's state is published (a `[MEVR]` seam in xr_session.cpp). Logs `moment: on foot the game's camera is a
matinee's: <actor>`, `moment: a matinee walks Shepard with its own camera on foot`. A conversation shown in the world leaves
its held place as the place on foot when it ends, and one that ends into the cinematic mode keeps the host armed for 300 ms,
so a moment straight after it (Benezia's intro) opens in first person from there; a guided walk waits on the mark while a
track still holds Shepard (research/69 "A moment after a conversation").

## The body in scenes in the world; the audit sees it

**In a scripted walk the body is the player's** (`worldBody = player`, research/69 "The body in scenes in the world" and
"The legs under the player"): the body follower slides Shepard's bones to where the player stands while the script moves
his actor, the legs stand by the writer's leg IK while the view rests and keep the script's walk while it moves
(`worldLegs = stand | walk`, `bone_pose::Leg::stand`), and a script's black screen is a dip from black only for a change
within `worldDipWithinM` (8 m; `cw::NearestChange`). **Since 2026-11-13 in every conversation shown in the world too**
(research/69 "The body that stayed at the mark", gotchas/arm-ik-third-person-anchor): `conversation_world::BodyAway` is on there,
so arm IK keeps the view's frame (it fell to its third person at the council hearing's opening and the body stayed at the mark
for the whole scene); what places the player by Shepard's head reads his animated head (`MarkHeadOf`,
`arm_ik::AnimatedHeadComponent`), never the one our body follower slid; a stick pushed through a cut walks only once let go.
**On the sequels the legs walk as ME1's** (the owner's reports of 2026-12-06 and 2026-12-10, missing leg walk animation and
hand/body jitter while walking in first-person dialogue; `SequelWalk.inc` `WalkConversationStep`/`WalkLegsStep`, `PoseCovers`,
`BodyBase`, `ArmIk`): `sequel_conversation_world::Tick` steps with the engine's `deltaSeconds` (not quantized `GetTickCount64`
ticks), `WalkConversationStep` moves Shepard's pawn immediately via `SetLocation` each walked tick with an axis-aligned
wall-slide fallback (matching ME1's `MovePlayer`, with a 0.05 uu pin tolerance while walking so `OnUpdateCamera` never snaps
back against `physWalking`), and `ArmIk`'s `GoalsInNextFrame` shifts the torso goal alongside the hands. For the walking legs,
each walked step updates the pawn's `Velocity`, `Acceleration`, `bIsWalking`, `fMoveMag`, `m_fDesiredMaxSpeed` and
`SFXModule_Locomotion.SetAcceleration` (restored on stop/end), exits the conversation's gesture branch via
`BioGestureAnimSetMgr.m_nGestureState` and `BioAnimNodeBlendByAction` (`Posture` child 0, restored 0.5 s after stop or at scene
end), feeds `BodyAwayState::walkSpeedUps` into `game/BodyBase` so `BodyBase` releases the leg bones (`weights.legs -> 0.00`)
even if physics zeroed `Actor.Velocity` before `ArmIk` ticked, redirects `ExploreLocomotion` (`BioAnimNodeLocomotion`) onto
`Moving` during `UpdateSkelPose` through `game/PoseCovers`, and advances the `EX_Walk` `AnimNodeSequence` via `SetPosition` at
the walk's speed while `cw::LegsStandWanted`/`cw::StepLegsStand` eases leg IK stand down over 0.25 s. Log
`conversation world: walk: the legs walk ...` and, at the end, `the legs walked N times`. A moment's stick walks the view alone
and keeps the stick rule.
**No walk-in past the guard's trigger** (the owner's report of 2026-12-10, Veetor's scene at Freedom's Progress: "a line on the
ground, so I can't enter into the building"): a scene's place for Shepard whose straight way crosses a trigger edge the walk guard
stops at (`conversation_walk::GuardedEdgeOnWay`, `cw::OpeningFacts::wayGuarded`) is no walk-in: the player goes there as the stage
put Shepard (log `the way to the scene's place crosses a trigger's edge the walk guard stops at (<trigger>): no walk-in there`).
**Walls hide people** (same report; Tali never drawn): out of the player's sight (`SequelContinuity.inc` `OutOfSight`) is outside
the view cone or behind the level's geometry (FastTrace from the drawn eyes), and a stage-once real move past a wall or a closed
door is never walked by the AI: it waits until out of sight, then is put there.
**A video in a conversation held in the world is a screen in the room** (same report: the Collector footage on Veetor's monitor
went to the flat movie view, and Tali's lines after it with it): ME2's renderer (`me2_xr.cpp`, `[MEVR]`) takes a decoding Bink in
game mode 5 for a fullscreen movie only when the conversation isn't the mod's in the world (`MevrSeams::ConversationInWorld`); a
fullscreen movie leaves the conversation mode (game mode 8).
**The audit set replays tracked hands** (its `hands`, `make-walk-recording.py --plan`): without controllers the fake headset
never runs arm IK; `eyes-off-body` and a 0.3 m gap are never excused by its baseline (`scene_audit.ABSOLUTE`).
**A scene the script shows only under its black screen is shown as the walk to it begins** (`cw::ShownEarlyFor`, a table of
exceptions; `[Cinematics] worldShowEarly`; research/69 "The council during the walk"): the walk with Anderson shows the
hearing's level (`LevelStreaming.bShouldBeVisible`) and unhides Udina and the councillors, not Saren (a hologram only once the
hearing attaches it) nor the hearing's own Anderson; the hearing still begins at the volume's streaming-done event; a walk
ended without its conversation puts both back. `mevr stream show <package> [on|off]`, `mevr stream people <package>`.
**The audit sees the body** (research/69 "Seeing the body in the audit"): `arm_ik::MeasureHands` (each drawn wrist against
its controller in the player's frame, in view within 35 degrees; snapshots' `mod.armIk.hands`, records' `player.hands`), the
rule `hands-off-controllers` (live and offline, never excused by a baseline; a hand that hand contact held off at a wall or a person
counts only past its hold: the records' `hands.<side>.heldOffM`, `hand_contact::HeldOffM`, since 2026-12-06, when veetor_door's
replayed right hand, 0.43 m ahead of the eyes, stood in a wall and was held 0.35 m), the replayed hands held up in view
(`make-walk-recording.py --hands view`), a snapshot every 12 s on the session's `contact-sheet.png`, and `tools/audit-report.py`'s
per-scene "what was measured" with `NOT MEASURED` lines and the set's `expect` checks (both fail a run; `mevr convo audit` prints a scene's live totals while it still plays). **Broken runs**
(`conversation-audit.ps1 -Canaries`; test switches `mevr convo bodyaway off`, `mevr convo showearly off`): each must be caught;
every bug the owner finds that the audit missed becomes one, next to its fix.
**It sees what is drawn, the stick and the pictures too** (research/69 "Obvious bugs, measured", item 38): `body-not-drawn`,
`person-not-drawn` (each mesh's `LastRenderTime`: the body with a wrist in view, people in view and in sight) and `near-plane`
(the frame's `NearClipPlane`); `moved-by-pick` and `turn-ignored` (`mevr convo stick left|right ...` is the controller's stick
through the wheel's latch; the runner's `-HoldThroughPick`, `-StickTurnAt`); the snapshots' `eye-flat`, `hud-black`, `wheel-cut`
(`audit-report.py`, a snapshot at each first wheel); `black-panel-on-foot` (game/AuthoredMoment); which scene played
(`sceneSeen`, a scene's `startEntry`); the session judge's `flash` (a conversation in the world handing over to a GUI screen,
mode 7, no longer flashes the 3D screen or the flat panel: `[MEVR]` seams in xr_session.cpp's decision, and the mod's
"handing over", `State::holdPad[1]`, for 300 ms after one ends: `MevrBridge::ConversationHandover`). `eye-height` (the drawn eyes over the floor under them against the headset's) and `opening-off-mark`; the set plays at body
scale 1.185 (`bodyScale`), `-Long` the hearing to its end. Any of them fails a run (`FAIL_RULES`). Their broken runs share one game
(`"game": "opold"`: `mevr convo hide body|person on`, `nearplane off`, `sticklatch off`, `stickturn off`).

## ME2's audit and start positions against the drawn scene (lane AUD2)

[research/96](../../research/96-me2-first-person-audit.md) is ME1's audit done on ME2 (2026-11-28; the census is
`tools/sequel-scene-census.py --game LE2 --doors ...`, above). ME2's walking gestures never moved Shepard's pawn (the pin put him
back 0 times in every held ME2 conversation logged). **The sequels' regression sets, one command:**
`tools/sequel-conversation-audit.ps1 -Holder <you> -Game LE2|LE3` (the game's `tools/conversation-audit-set-le2.json` or `-le3.json`
and its `conversation-audit-baseline-<game>.json`; `-Only`, `-NoPrep` in an open stretch, `-Canaries`, `-WriteBaseline`, `-Judge
<since>`, `-Plan`; `-StandEye M` replays version 2 recordings standing the player's eyes M metres over the floor, `-Before '<line>'`
adds console lines to every scene such as `mevr convo eyeheight old`: research/69 item 50's runs at the owner's height) plays each scene through the runner (`tools/le2-halcyon-run`: prep, launch, load or a fixture written into the
run's own slot 990-999, the entry's `route` of console lines, `conversation-world.ps1 -Stances`, or `conversation-walk.ps1` for an
entry with `walkCheck` or one its save starts, finish; ME3 with `-RendererPreview`) and judges it with `tools/scene_audit.py`'s
rules; the Lazarus fixture writer takes `--state 100` (Miranda's first meeting at the shuttle bay). **The records' `start`** (the sequels' stance
records): where the player stood, Shepard's mark, `markM`, `riseM`, `sight`, the first actor a trace meets between the eyes and the
mark (`markBlocker`: `Engine.Actor.Trace` with actors, people passed, so a door counts), the summed moves the pin undid (`walkTo`,
`walkM`), and the rule below's decisions; the opening logs `the stage's mark for Shepard is X m from where the player stood ...;
between them: <actor>`. **Walls count a closed door** (the walk guard above: `mevr convo walkguard doors on|off`; the refusal's
log names the actor met). **The scene's place**
(`[Cinematics] worldStartPlace = scene | player`, **`scene` by default** since the owner's answer of 2026-11-28, research/96
section 3.5 option (b), "Let's use your recommendation."; `mevr convo startplace player|scene|auto`): with `scene` a walk-in
opening puts the walk's boundary around Shepard's mark and the floor marker (a pale ring) on it (ME1's item 39 boundary; with
`player` the sequels' walk-in keeps the player where he engaged, the boundary there), and the stage's later placements
of Shepard (withheld at the source) or a walk the pin undid are judged where they rest by `cw::DecideOpening` (in the same space a
walk-in there, in another the player goes there under a dip, facing the owner); logs `the scene's place for Shepard rests ...`,
the end line's `the scene's place: N walk-ins, N moves under a dip`. **At rest** means the wanted place has stayed within 25
units for a second (`cw::StepWantRest`), not a second without asks: a move track asks every tick even while it holds him at
one point (until 2026-12-04 a track's place was never judged while the track played). **A parked place stays**: over no floor
with none of the scene's people within 10 m (a storey up or down), it is where the scene puts Shepard out of its camera, and
the player stays (`parked out of the scene's camera`; ME3's elevator, research/114 section 10.6). The scene's people standing
there count as a floor for a walk-in (that hall is a set no trace meets), and a stunt actor between the eyes and the place is
a person, not a wall. The floor is `FastTrace`'s, else the actor trace's (logged by name). "Decided already" compares
in three dimensions (a shaft's foot lies straight under its top).

## The circle's walkers out of the way (the sequels; lane CIRC1, 2026-11-28)

[research/96 section 6](../../research/96-me2-first-person-audit.md) is the record. **The fault:** the game's AI ends some of the
circle's and the squad's walks short of their places (ME2's `MoveToGoal` 0.8-1.1 m short when the walk bumps round Shepard's pawn,
which stands 0.35 m behind the drawn eyes), and `game/SequelCircle.inc` took the stop for an arrival (within 90 units once the AI
cleared its goal, or "near enough" within 160) wherever it was: in Miranda's first meeting Jacob stood 0.38 m from the eyes between
the player and her, Wilson on the line to her in the doorway (`too-close`, `speaker-hidden`, `in-a-line`). **The rule** (the
owner's: nobody stands between the player and the one speaking, nor in his face): where each walk ends is judged by the core's
`cw::InTheWay` (nearer the drawn eyes than `worldMoveClearM`, 0.7 m; or within 0.7 m of the line of sight from the eyes to a
speaker, between them: the owner, who speaks and is spoken to now, the plan's speakers; at its own place within 0.5 m only the face
counts, the plan's lines of sight being `cw::FormationScore`'s). In the way, the walker walks on with the game's AI after a beat
(0.4 s): to its place again (once, when that is not in the player's face and the walls' line to it, `BlockerBetween` with actors,
is clear), else to the first of `cw::AsideCandidates` (its place, then points round where it stopped, 0.4-2.2 m, out of the way by
0.25 m more and 0.75 m from everyone, nearest its place with a short walk) that has a floor and a clear line; at most three times,
then it stays. **The way there keeps the clearance too** (2026-12-06: Miranda's 9.1 m walk into the ring at Freedom's Progress came
to rest 0.52 m from the eyes and walked on past them): as each leg sets off, a straight line passing the drawn eyes nearer than
`worldMoveClearM` plus 0.25 m goes by a point beside them first (`cw::DetourAroundEyes`: off the leg's nearest approach on its own
side, far enough that both legs keep the clearance), when the floor is there and walls let both legs through; reached (or the AI's
stop within 1.2 m of it), the walker goes on to its place; a walk on asks again. Log `... walk (N m) would pass within N m of your
eyes: it goes by a point beside you first`; the circle's end line `went round your eyes N`. The owner never walks (unchanged),
seated people never walk, nobody is teleported. **Switches:** `[Cinematics]
worldCircleClear` (1), `mevr convo circle clear on|off|auto` (off: the walk ends where the AI stopped, as before, still judged and
logged: the A/B); the broken run `mevr convo circle inway on` aims each walk's first leg 45% of the way from the eyes to the owner
(the guard must walk it on; with `clear off` the set's canary `walker-in-the-way` must find `speaker-hidden`, `in-a-line` or
`too-close`). **Logs** `conversation world: circle|squad: <who> came to rest N m from its place, N m from your eyes | between you and
<speaker> (N m from the line to it): it walks on to its place | steps out of the way (N m)`, `... is out of the way now`, `...: it
stays there (worldCircleClear off)`; the circle's end line counts them (`came to rest in the way N (walked on to the place N,
stepped aside N, left there N)`); the records' `walk` carries `place`, `onward` and `inWay`, and the records' opening waits for a
walk on as it waits for the squad's (`CircleComposing`, at most 6 s after the placement). ME1 does not call the rule (its walk
counts only 25 units as an arrival; a stalled ME1 walker staying where it got to is the same gap there, never seen in its set: an
ME1 batch with its regression set).

## ME2's top faults of the repeated runs (the sequels; lane FIX2, 2026-11-29)

[research/96 section 7](../../research/96-me2-first-person-audit.md) is the record (lane RUNS1's ranked faults, research/98 section
11.5: the cause of each, what was fixed and what is the owner's choice). **Fixed, on by default:**
- **An authored formation kept is kept** (`game/SequelCircle.inc`): once `cw::AuthoredFormation` finds a group the scene arranged
  on purpose (`worldAuthored = keep`), nobody of ours moves anyone in that conversation, the circle nor the squad's formation:
  ME1's `CircleOn` (false once `gC.authoredKept`). The sequels had judged the group, logged it kept and formed the circle on the
  next tick (Tali's reintroduction: the quarians' rank kept, then Prazza, Miranda and Jacob walked into an oval). `[Cinematics]
  worldAuthoredHold` (1), `mevr convo circle authored on|off|auto` (off: the next-tick circle, the A/B); logs `conversation world:
  squad: an authored formation is kept: the squad stays where the scene has it`, the circle's end line `an authored formation kept
  (...), nobody moved`.
- **The absent rule's sight range** (core `cw::PresenceAtOpening(facts, absentUnits, sightUnits)`, the sequels' adapter): an owner
  farther than `worldAbsentM` (15 m) and past `[Cinematics] worldAbsentSightM` (40 m; 0 the trace alone, as before) is out of
  sight whatever the trace says, so the scene goes to the 3D screen (`worldAutoScreen = on`). The Illusive Man's call after
  Freedom's Progress (`profre_illusive_d`) found him 284 m away through a clear line across a void and was held in first person,
  facing a figure no one could see; its twin `procer_illusive_intro_d`, out of sight, went to the screen. `mevr convo absentsight
  <metres>|auto`; the presence line says `a clear line but past the sight range`. ME1's own inline rule does not call it.
- **The audit's not-drawn at a cut** (`tools/scene_audit.py`): `person-not-drawn` and `body-not-drawn` skip a record written on a
  cut (its `cut` counter changed since the record before: the teleport's tick, before a frame drew the new view). Thane at his
  table (`noras_starter_h`), behind the player for 38 s, read "not drawn for 38.4 s" in the record of the dip that sat Shepard
  facing him. The mod's live audit counts a second in sight and is unchanged.

**An option, off by default** (the owner's choice, research/96 section 7): `[Cinematics] worldSquadFallback` (0), `mevr convo squad
fallback on|off|auto`: a squadmate whose walk into the ring the game's AI refuses at once (no way there: Veetor's room behind its
door, the hangar past the doorway Miranda's line slides open) walks once to its own side of ME1's relaxed formation beside the
player (`cw::SquadFormation`, 1.7 m out, 0.5 m back, facing the owner) when the floor is there and no wall nor door is on the way,
instead of staying behind the player; log `conversation world: squad: <who>'s walk into the ring was refused by the AI at once: it
walks N m to its side beside you instead (worldSquadFallback ...)`, the squad's console line counts them.

**The squad's step-up, an option off by default** (the owner, 2026-12-03, research/110 section 13.5: Tali's re-introduction, an
authored formation kept because "this wasn't a friendly encounter", left Jacob and Miranda 161 and 146 degrees behind the player for
the scene's minute, Miranda speaking from there): `[Cinematics] worldSquadStepUp` (0), `worldSquadStepUpDeg` (120); `mevr convo squad
stepup on|off|auto` (the sequels), `mevr convo stepup on|off|auto` (ME1). Where an authored formation is kept and nobody of ours moves
the scene's people, a squadmate standing more than 120 degrees off the bearing from the player to the owner (core
`cw::SquadStepsUp`, `cw::OffFocusDeg`; squadmates are never part of an authored formation) still walks, in view, to its side of the
relaxed formation (`cw::SquadFormation`, 1.7 m out, 0.5 m back, facing the owner; every squadmate takes a spot so each keeps its
side, only those behind walk). One rule in the core, each game's squad gather in step-up mode (`game/SequelCircle.inc` GatherSquad,
`game/ConversationWorld.cpp` GatherSquad and `StepUpOn`). Logs `squad: an authored formation is kept; <who> stands N deg off the
owner's bearing, behind you: it steps up ...` or `: it stays where the scene has it`. The owner's headset decides the default; the
broader plan (each scene's authored composition as the target, research/115) builds on it.

**The squadmate you talk to, out of your clearance, an option off by default** (2026-12-06, the first-person block; research/121):
ME1's rule keeps the conversation's owner where it stands, but a squadmate's place is the game's follow or a transition's teleport,
not the scene's mark: twrmwa_hideout_returnobj's transition put Garrus 0.4 m and Zaeed 0.3 m behind the player (too-close, 3 of 3
plays). With `[Cinematics] worldSquadOwnerClear = 1` (`worldSquadOwnerClearM`, 1.5; `mevr convo squad ownerclear on|off|auto`;
the sequels) a squadmate the circle forms round that stands inside the eyes' clearance (`worldMoveClearM`) steps back on its own
bearing (core `cw::OwnerOutOfClearance`, never past the player) before the circle forms, through the floor and wall checks; its
walk's kind is `clear`, which the judge's `owner-walked` (circle and squad walks only) does not count. Log `circle: <who> (the
squadmate you talk to) stands N m from your eyes, inside your 0.70 m (worldSquadOwnerClear): it steps back to 1.50 m ...`.

## Continuity: no drawn body pops (the sequels; lane POSE1, 2026-11-29)

[research/le2-conversations-in-world.md section 21](../../research/le2-conversations-in-world.md) is the record (the owner, of
Jacob on Lazarus: "characters would almost have discrete animation frames and they wouldn't transition"; "Ideally I want a robust
fix"). ME2's director re-stages people at every camera cut (every 3-4 s) and each line starts its own pose; the flat game hides each
pop behind its cut, the player's place sees all of them. A continuity layer on the shared core, the sequels' adapter
`game/SequelContinuity.inc` (included by `game/SequelConversationWorld`); ME1's `game/ConversationWorld` is unchanged (its compiled
code compared) and free to adopt the core:
- **The property** (the live audit's `pose-jump`, `cw::JudgeMotion` in `core/vr/SceneContinuity`): no drawn body part of a scene's
  person moves faster than a body could, a real walk excused (ours, the circle's, a matinee's track). After the camera's update (the
  last thing before the frame is drawn) each person of a held conversation is sampled: the pawn's yaw (a turn past max(15 deg,
  240 deg/s x the tick)), its place (8 cm, 3 m/s) and its pelvis and head in the body mesh's component space (8 cm, 3 m/s).
  `conversation world: pose jump: <who> <what> in one tick of N ms (at N s, entry E (N s into it), shot S)` per jump (the first 40
  a scene), the audit's `conversation world: audit: pose-jump: ...` once, the summary's `audit` (`poseJumps`, `poseJumpYaw`,
  `poseJumpPlace`, `poseJumpPose`, `poseJumpMaxDeg`, `poseJumpMaxCm`, `poseJumpWho`, `poseJumpWhat`, `poseJumpAtS`, and the facing's
  `facingKept`/`Held`/`Eased`/`Reface`), the records' `motion` (judged by `tools/scene_audit.py`'s `pose-jump`), the end's
  `conversation world: continuity: conversation N: ...` (per person, and how many jumps came within 0.25 s of a new line or shot;
  shots are counted by the director's near plane changing). Keys `[Cinematics] worldPoseJumpDeg` (15), `worldPoseJumpCm` (8): the
  measure's floors only.
- **The pose** (`core/ik/Inertial`, `engine/ScenePose`): inertialization (David Bollo, GDC 2018) or dead blending (Daniel Holden,
  2023: the drawn pose carried on along its decaying velocity, half-life 0.15 s, blended to the game's new pose by a smoothstep over
  the blend time), one key `[Cinematics] worldPoseBlendKind = inertial | dead`, `mevr convo poseblend inertial|dead`: each person's
  body mesh goes
  through engine/BonePose's UpdateSkelPose hook (`scene_pose::AfterPose`, the sequels only, before the hair stage); where a bone moved
  faster than `worldPoseSpeedMS` (4 m/s, or 900 deg/s of its local rotation) since the last animated pose, the pose is drawn from the
  one drawn last plus an offset per bone in its parent's space (so bone lengths hold) that decays to nothing, critically damped,
  over `worldPoseBlendS` (0.4 s), the drawn motion's velocity carried in; between pops the game's pose is drawn untouched (the
  gestures, the look-at chain). The face's bones (everything below the head bone) keep the animation's own local transforms on the
  blended head, so the lip sync never lags. The helper bones (the IK targets `LHIK`/`RHIK`, the IK poles `*-Swivel`, `God`, `Camera`)
  are left out of the pop test. A big pop's blend is stretched so no bone glides faster than `worldPoseGlideMS` (1.4 m/s, a walking pace since the owner's
  report of 2026-12-10; 2.5 m/s capped at 2 s before, which took a 3.26 m gap at 2.8 m/s), at most 5 s; a gap wider than 3 m is no body's motion (a broken machine's parts, a teleport: the catwalk's sabotaged mech jumped 65 m) and
  is taken as the game draws it. **The root lock** (`worldPoseRootLock` 1, `worldPoseRootLockM` 0.3; `mevr convo rootlock
  on|off|auto`): a pelvis that jumps more than 0.3 m in one pose (a line's animation starting the body metres off its pawn, the
  stage having expected the pawn on another mark) is drawn where it stood, the whole pose shifted back, until the animation's pelvis
  is back within 5 cm. The held place is kept in the world while the pawn turns (`ik::inertial::KeepAnchorOnTurn`; the owner's
  report of 2026-12-10: the debriefing's Jacob and Miranda, held 6.4 m off their pawns, swung round them on 6.4 m circles, one
  each way, as the pawns turned about 170 degrees): a held person turns where they stand, and a placement still carries them;
  the pose blend line's `turned in place N deg`. A mesh not posed for 0.12 s or more starts over. `[Cinematics] worldPoseBlend` (1),
  `mevr convo poseblend on|off|auto`; log `scene pose: <mesh>'s skeleton bound: N bones, N of them the face's`, `conversation world:
  pose blend: conversation N: <who>: N pops (the last <bone> N cm / N deg at N s), blended in N of N poses, offsets at most ...,
  N us a pose`.
- **The facing** (`cw::StepSceneFacing`): a facing the scene sets at once (a cut's re-stage, a line's SetFacing key) is never drawn
  at once: within `worldTurnKeepDeg` (10) of the facing drawn it is dropped (they keep what they were doing); one that would turn
  someone engaged with the player (the speaker or the one spoken to, looking at him, within `worldTurnWithinM` 4 m, `cw::MayReface`)
  away from him past `worldTurnComfortDeg` (80) is held (ME1's rule); any other becomes a turn at up to `worldTurnDegPerS` (60, ME1's
  eased turn `cw::TurnStepDeg`), so they still end up facing where the director meant; a turn the game makes gradually is followed.
  ME1's re-face for the player (`cw::StepAttention`: past 80 degrees for `worldTurnDwellS` 1 s, to `worldTurnSettleDeg` 40) and its
  way home `worldTurnHomeS` (3 s) after the last line with him run on top. Written after the camera's update as the pawn's rotation
  and its desired rotation (`Engine.Actor.SetRotation`, `SFXGame.BioPawn.BioSetDesiredRotation`; ReflectCheck `CheckSceneContinuity`).
  ME1's key `[Cinematics] worldTurn` (roles; `off`: the game's facings, set at once), `mevr convo facing on|off|auto`; log
  `conversation world: facing: <who> at N s (entry E, shot S): facing kept|held|eased|re-face|home: ...` (the first 16 of each).
  ME3's stunt actors (no pawn) keep their facing; their pose is blended.
- **The camera's cheats dropped** (the owner's yes of 2026-11-29; `cw::JudgeCameraCheat`): many re-stages at a cut only frame the
  director's camera. A facing set at once whose new facing points toward the director's camera of the new shot (the game's camera
  after its update) by `worldCheatGainDeg` (10) more than the facing drawn, with its placement moving at most `worldCheatPlaceM`
  (0.6 m), and no nearer the one the person attends to (its look target, else its part's partner), is a cheat: dropped (they keep
  what they were doing). `[Cinematics] worldCameraCheats = drop | keep` (drop), `mevr convo cheats drop|keep|auto`; log
  `conversation world: facing: <who> ...: facing cheat dropped: the scene's facing N deg points N deg off the director's camera, the
  one drawn N (...)`.
- **A real re-stage out of the player's sight** (the owner's yes of 2026-11-29): one the rules above turn to is carried out at once
  while the person is out of the player's sight (both its head and its middle outside the drawn view's cone of
  `worldRestageViewDeg` 70 degrees, or behind him); seen, it waits up to `worldRestageWaitS` (3 s) for that, and then turns in view
  at the natural rate. The same for a place: someone the circle, the squad's formation and the owner's stay leave alone (bystanders),
  asked onto a mark farther than `worldRestageKeepM` (0.5 m; nearer is dropped), is put there out of sight (`Actor.SetLocation`, never
  in view) or walks there with the game's AI after the wait (the circle's walker, kind `restage`). `[Cinematics] worldRestageMoves`
  (1; 0 turns both waits off), `mevr convo restage on|off|auto`; logs `facing deferred`, `facing out of sight`, `facing timed out`,
  `conversation world: re-stage: <who> ...` (deferred, out of sight after N s, walked). The stage once per conversation (one place
  per person for the whole scene) is a later lane's.
- **The place** otherwise unchanged: the stage's placements of the people kept are withheld at the source and a jump of 0.3-6 m
  undone before the frame is drawn (above); the property measures what is left.
- **The report's trail**: the last 30 s of each person of the conversations held in the world (place, yaw, pelvis and head against
  the pawn at 10 Hz; every pose jump and facing decision), written to `%LOCALAPPDATA%\MEVR\reports\scene-trail.json` as our menu
  opens (`NoteMainMenu`, no host change) and as a scene ends, removed when no scene was held in those 30 s; MEVR Setup's menu report
  copies a fresh one (15 minutes) as `scene/scene-trail.json` and names it in REPORT.md's "The moment". `[Cinematics] worldSceneTrail`
  (1), `mevr convo trail` writes it now; `mevr convo motion` prints the scene's counts. Since lane CENSUS1 (research/103, version 2 of
  the file) it also holds the scene held last's **absorbed events**, whole (`absorbed`: each root lock's start, `cm` the pelvis's
  horizontal jump it held back; each blend's start, `cm` the pelvis's raw jump, the pop's bone, the widest gap, the blend time; each
  pop too wide to blend; each facing the scene set at once, `deg` the raw turn; with `who`, the actor's `tag`, `entry`/`intoLine`,
  `shot`/`intoShot`), its `lines` in the order shown and each person's `tag` (engine/ScenePose's `TakeAbsorbed`).
- **The trail ring** (lane CENSUS1; core/vr/SceneTrailRing): on a development machine (`[Report] mode = local`, or the developer
  request files: `[Debug] requests = 1`, a development build's default) each ended scene's trail is also kept as
  `%LOCALAPPDATA%\MEVR\scene-trails\<yyyymmdd>-<hhmmss>-<mmm>-<scene>.json`, the newest 50; players' machines keep none. The end's log
  line says `kept in the ring as <file> (N absorbed events)`. `tools/pose-census.py calibrate` reads it (the continuity census, below).
- **A root lock fix checked against the owner's play, no game** (2026-12-10, the owner: "how can you more quickly validate whether
  your fix is working?"): `python tools/scene-trail-replay.py latest [--scene <name>] | <trail.json>...` replays each stretch where a
  body was held far off its pawn (`--held-cm` 300) and says how far the drawn body moved in the world beyond the pawn's own moves:
  `recorded` (what the owner saw), `before` (the anchor fixed in the pawn's frame, the lock before 0a298a31) and `after`
  (`ik::inertial::KeepAnchorOnTurn` mirrored); a stretch is an `arc` (the bug as played), `held` (a trail from a fixed build) or
  `moved` (something else: read the trail's events). The Normandy debriefing's trail: Miranda 1281 cm and Jacob 1201 cm as played,
  both 0 cm after the fix; none of the other 49 trails on the machine held anyone. A change to the lock's rule changes the mirror
  in the same commit (ctest `mevr-scene-trail-replay`).

## Stage once: one place per person for the whole conversation (the sequels; lane STAGE1, 2026-11-30)

[research/le2-conversations-in-world.md section 22](../../research/le2-conversations-in-world.md) is the record (the owner: "always
prefer the prior movements to make the movements more fluid ... remove jumps if it means they end up in a similar location";
"Ideally I want a robust fix"). The sequels' director re-stages people onto other stage nodes at its cuts and lines (the census,
research/103: 1,040 such re-stages in ME2's scenes shown in the world, 544 in ME3's); the flat game hides each behind its cut. From the
player's place the continuity layer above already withheld the place (`worldStay`) but still turned the person to the new node's
facing (eased or out of sight) and moved bystanders there. Stage once (`core/vr/StageOnce`, unit-tested `tests/StageOnceTests.cpp`;
the sequels' adapter in `game/SequelContinuity.inc`, `StageOnceStep`; ME1 has no re-stage onto another node and is unchanged):
- **The space** (`cw::SpaceOf`): once per conversation, as it is placed, the centre of where its people stand (the stage's opening
  placements) and Shepard's mark, and the farthest of them from it. It moves with the conversation when the circle follows a
  walk-and-talk (`cw::FollowSceneWalk`'s centre), never with the player's own walk: places are where people stand in the room.
- **Each ask of the stage** (the placement `KeepAtSource` withholds, `Kept::wantAt`) is judged where the person stands
  (`cw::JudgeRestage`): within `worldRestageKeepM` (0.5) of the stage's last ask it is **the same node** (a re-aim: the facing rules
  above); back within it of the person's home, or onto a node within `worldStageOnceSimilarM` (2 m) of its home with no wall or
  closed door between (`BlockerBetween`, chest high, actors too), wherever it lies (a step near the space's edge is no way out of it),
  it is **dropped**: the person keeps its place and its facing. Past a wall, or farther from home and past the space's edge (its
  radius, at least `worldStageOnceSpaceMinM` 2 m, plus `worldStageOnceMarginM` 1.5 m) or simply farther (not a squadmate) it is **a
  real move**: the person's home moves there and it goes there with lane POSE1's rule (put there at
  once while out of the player's view's cone, `worldRestageViewDeg`; seen, after `worldRestageWaitS` a walk with the game's AI, the
  circle's walker of kind `restage`, facing on arrival what the stage set for the new node), for anyone the scene sends: the owner
  and the circle's people too; the squad only out of the space or past a wall (its formation is the player's). A stage that repeats
  a dropped facing for a few ticks is one decision (counted and logged once, written back each tick). **A real move never
  walks a way that passes the player** (`cw::WalkPassesPlayer`: within `worldMoveClearM` of his drawn eyes, or of where his own walk
  takes him in a second, the eyes' smoothed velocity): it waits for him to look away and is then put there. A matinee's move track
  (`TrackMovedLately`) is the scene's own walk and never judged; our circle's walks are never cancelled (a real move waits for them).
- **The facings of another place**: while the stage's last ask for a person is a node more than `worldRestageKeepM` from where it
  stands (a dropped re-stage, the circle's or the squad's place, a real move still waiting), a facing the stage sets at once is that
  node's (`cw::FacingForAnotherPlace`): whom it points at from the node (`cw::PointedAt`: the scene's people where the stage has them,
  Shepard's mark and the drawn eyes for the player; the nearest the ray within `worldStageOnceTargetDeg`, 30, between 0.3 and 15 m) is
  faced from where the person stands (the player at his current drawn eyes), through the facing rules above (a natural turn, or out of
  sight); pointing at nobody it is dropped, the facing drawn kept. The game's look-at chain and ME1's re-face for the player
  (`cw::StepAttention`, at the player's current drawn eyes) still turn the person, and with stage once the re-face runs wherever the
  player stands (ME1's `cw::MayReface` holds it while he stands on Shepard's mark, where the stage's own facings face him; those are now
  another place's). Our own puts (`NoteMovedByUs` within 0.5 s) and
  gradual turns are never touched. (The first game run dropped them all, and the faces meant for the player pointed further from
  him than with the stage's own facings: research section 22.6.)
- **A line's walk-in: a real walk to the scene's mark, never on the spot** (2026-12-03, the owner's report of people walking in
  place and Ashley left at the door; research/110; all three games): `[Cinematics] worldPoseWalkIn = walk` (the default). Each
  walk-in the root lock catches is judged once by the core's `cw::JudgeLineWalkIn` (`core/vr/WalkIn`): **carried** when the scene
  sends the person to a mark (stage once's pending place or stage node, past 0.5 m) whose way is 0.6 to 1.6 times the walk's
  (`worldWalkInRatioMin`/`Max`), with no wall and not past the player: the walk plays while the pawn moves to the mark in step with
  it, turned onto the way, the scene's facing at the end, the arrival measured against the mark (`OFF ITS MARK` past 50 cm);
  **as made** when the person and the walk's start are both out of sight (`worldWalkInAuthored` 1); else **stood** still until the
  walk arrives (no legs stepping), as made once out of sight. ME1 stands or plays as made (no carry: its withheld placements are its
  AI walks: the mark lifted to a pawn's height; when the AI doesn't move the person in 1 s the engine's walking takes over, but only
  where a box the person's width finds the way clear (`conversation_walk::BlockerBetween(..., extent)`: a line misses a mesh within a
  pawn's width, gotchas/line-clear-is-not-person-clear); a mark no walk can make is taken once the person is out of the player's
  sight (`KeepForUnseen` / `TakeUnseenMark`, `worldRestageMoves`, the conversation's owner included; never a move in view).
  Ashley's culmination: the AI refuses her 7 m walk, a static mesh stands 1.3 m along it, and she is put on her mark unseen). `lock` (POSE1's, on the spot) and `hold` (still at most 2 s, then blended; `engine/ScenePose`'s
  `Request::walkInHold`) remain as A/Bs: `mevr convo walkin walk|lock|hold|auto`; `mevr convo walkin canary on` (sequels) aims each
  carry 2 m off, so the arrival check must fire. **Legs never step on the spot, whatever the way** (the guard, research/110 section
  12; `engine/ScenePose`, rule `ik::inertial::StepSpotGuard`, tests in `tests/InertialTests.cpp`): under the root lock, a body whose
  animation steps (a foot moving 25 units/s within the last 0.35 s, the pelvis 15 units/s) while its origin goes nowhere in the
  world (under 0.35 of the walk's speed, smoothed over 0.1 s) is held still at once, from the pose drawn the call before, until it
  travels with its walk (a carry), the steps stop (0.25 s) or the lock lets go; then the blend takes it into the animation's pose.
  A sway (the pelvis moving, the feet planted) is not held. It covers a walk not judged yet (the 3% wait), a carry that stalls, a
  stand past its 20 s cap and steps late in a long lock; every way but as made; off only under `lock` (`Request::stepOnSpot`, so
  the canary still sees the legs step). Each hold logs `scene pose: <mesh>: the guard held ...` (the first 20 a body). Logs `conversation world: walk-in: ...` / `convo: walk-in: ...` and the end line
  `walk-ins: conversation N: ...` (the seconds on the spot: 0 under `walk`; `held by the guard N times (N s)`); the audit's
  `walkIn*` fields (`walkInGuards`, `walkInGuardS`). The pose blend's line
  says how long the locks held and how far the drawn feet moved meanwhile (`root locks N (..., N s, the feet moving N cm meanwhile;
  walk-ins held N poses, N ends, the widest blended in N cm)`). `tools/scene_audit.py` judges the records' tally: `walk-on-spot`
  (legs on the spot 0.5 s or more; canary `walkin-on-spot` in ME2's set) and `walk-in-off-mark` (a carry arriving over 50 cm off;
  no canary yet: no scene the set reaches carries in the game, research/110 section 11.4).
- **A test's start: `mevr convo startat <conversation name or part> <entry> | off`** (ME2/ME3, research/110 section 11.3): before a
  conversation starts, its `m_StartingList` gets that start first (the others' order kept), so the game plays it if its condition
  holds; put back as the conversation ends, at `off`, or never once the object is gone (logged). Refused while a conversation runs.
  Logs `conversation world: startat: ...`; runners `-StartAt` (scene-reach, conversation-walk).
- **Keys** (`[Cinematics]`, read only while a conversation is held in the world, on by default there): `worldStageOnce` (1),
  `worldStageOnceSimilarM` (2), `worldStageOnceMarginM` (1.5), `worldStageOnceSpaceMinM` (2), `worldStageOnceTargetDeg` (30),
  `worldPoseWalkIn` (walk), `worldWalkInRatioMin` (0.6), `worldWalkInRatioMax` (1.6), `worldWalkInAuthored` (1); and POSE1's
  `worldRestageKeepM`, `worldRestageWaitS`, `worldRestageViewDeg`. With `worldStageOnce = 0` POSE1's layer is as it was (its
  bystander re-stages and the facings eased). Console `mevr convo stageonce [on|off|auto]` (the A/B; prints the scene's tally).
- **Logs**: `conversation world: stage once: conversation N: the conversation's space round N places ...`, per decision `...: <who>
  at N s (entry E, shot S): the stage asks it onto a node N m from its last, N m from its home, N m from the space's centre: dropped
  (a similar location | back home) | a real move (far from its home | out of the conversation's space | past a wall or a closed door:
  <actor>)` (the first 12 per person), `...: the scene's facing N deg, N deg from the one drawn, is for its stage node N m from where
  it stands: it points at <who>: faced from here, N deg | it points at nobody: dropped, it keeps N` (the first 8), `...: still in sight
  after N s, and its N m way passes the player: it waits for him to look away`, and the end's `conversation world: stage once:
  conversation N: on (...); the space ...; the stage's asks N: on the same node N, re-stages dropped N (N back home), real N (far N, out
  of the space N, past a wall N): put there out of sight N, walked N, waiting on a way past the player N; facings of another place
  faced from here N (...), dropped N; <who>: ...`. The summary's audit adds `stageOnceDropped`, `stageOnceReal`,
  `stageOnceFacingsDropped`; the records' `motion.stageOnce` the whole tally (`facingsRetargeted` too); the trail the events `re-stage
  dropped`, `re-stage real`, `facing of another place retargeted|dropped`, `place waits`. Since lane STAGE1 also for every scene (stage
  once or not): a facing set out of sight at once is among the trail's absorbed events with its raw turn, and each pose jump out of
  the player's sight is logged with its line (`conversation world: pose jump out of the player's sight: <who> <what> (at N s, entry E
  (N s into it), shot S) in one tick of N ms`, the first 40 a scene; CENSUS2's asks).
- **Offline**: `python -I tools/stage-once-plan.py run --game LE2|LE3 --census <pose census facts> --scans <scan folder> [--doors
  <dump>] [--similar M] [--margin M] [--sweep]` judges every census re-stage by the same rule (the space from the stage nodes of the
  scene's opening keys; ME3's scans carry no stage nodes, so its re-stages are judged by the walk-in pose pop that comes with them or
  left unknown) and says what the player would see before and after, and how long the root lock plays walk-ins on the spot; `scene
  <key>` lists one scene. Game data out (`scratch\stage-once`). Tests `tests/StageOncePlanTests.py` (ctest `mevr-stage-once-plan`).

## The continuity census: every line's pops from the game files (lane CENSUS1)

[research/103](../../research/103-continuity-census.md) (2026-11-29) predicts, for every conversation of ME2, ME3 (and ME1) and every
line, the pops the layer above has to absorb: each line's start pop (the body a tick into the new line against the body at the end of
the one before, its way through the graph), the jumps inside a line, the facings set at once (a `BioEvtSysTrackSetFacing` key: the
stage node's heading plus `fOrientation`) and the re-stages onto another node, each sorted by what the layer does with it at its
defaults (blend, root lock, drawn as is over 3 m; facing kept, eased or jump). The facts: `conversation-scan <BioGame> <out.jsonl>
--pose-census --game LE1|LE2|LE3` (PoseCensus.cs: the graph, each line's gesture, facing and camera tracks, each animation's pelvis
curve from the conversation's own `BioDynamicAnimSet`s; seconds); the plain scan's `stageNodes` carry each node's `yaw` since.
`python -I tools/pose-census.py run --game LE2 --census <facts> --scans <scan folder> --doors <doors>` prints the distribution and
the play-next list and writes `census.jsonl`, `pops.csv` and `report.txt` into `scratch\pose-census\<game>` (game data); `scene
<key>` lists one scene line by line; `calibrate --logs <...> [--trails <ring>]` compares the census, over the lines each play showed,
with the jumps measured with the layer off and the trail ring's absorbed events (on POSE1's sessions: 11 of 14 pose jumps within
10 cm, median 0.5 cm; 10 of 11 facings exact; the misses the sabotaged mech, a human set on a mech skeleton, and a turn our squad
formation made). The scene ledger takes it as the rule `pose-jump` (`scene-ledger.py run ... --pose-census <facts>`). Tests
`tests/PoseCensusTests.py` (ctest `mevr-pose-census`), `tests/SceneTrailRingTests.cpp`.

## The scene sweep: a sampled audit, unattended (2026-12-03)

[research/114](../../research/114-scene-sweep.md): `tools/scene-sweep.ps1` samples a percentage of each game's startable scenes per
kind and per hold (`tools/scene-sweep.py sample`: ME2/ME3 the scene-reach routes, ME1 the conversation sweep's plan; a seat, a ride,
a black screen, a walk-and-talk and a far scene in every sweep; ME1's seats named in `SEATS`), plays them on the fake headset
(ME2/ME3 `tools/scene-reach.ps1 -NoPrep -RunId -ApproachM 10` a scene at a time in stretches it opens and closes; ME1
`tools/conversation-sweep.ps1 -Maps` a level at a time inside `tools/fake-headset-session.ps1`, the stance records on), under the run
lock with its cap (`tools/le2-halcyon-run/lock-budget.ps1`: `Lock-Room` before each scene, `Lock-Progress` after), and judges the
plays as a sample (`tools/scene-sweep.py report`: per kind the share with a severity 2+ finding, its Wilson interval, what it stands
for in the game, the trend, what varied between plays, the reach failures apart, the eye checks, the seats). `-Plays N` plays each
scene N times in one launch; the regression sets' runners take `-Plays N` too, and `scene_audit.merge_plays` / `compare` judge
several plays of one scene (a baseline from several plays excuses what any showed; a regression says in how many plays).
ctest `mevr-scene-sweep` (`tests/SceneSweepTests.py`).

**The fast defaults** (research/114 section 9, the owner's yes 2026-12-03): the sets, scene-reach and the sweep play a scene a
second time only when its first play calls for it (`scene_audit.replay_reason`, `conversation-stance.py --replay-check`; `-Plays`
2 the most, `-AllPlays` every one); lines move on after 5 s (`-LineSeconds`; ME1 `conversation-from-save.ps1`, ME2/ME3
`tools/le2-halcyon-run/line-pace.ps1` in `conversation-world.ps1` and `conversation-walk.ps1`; the pace and the run's window written
into a baseline); `tools/scene-check.ps1` runs only what a change calls for (`tools/scene-select.py`: the judge alone judged again
with no game, a runner a smoke, a set or the scene code the whole set, other mod code a smoke everywhere; ctest `mevr-scene-select`);
and the sweep samples the scenes proven to start in the world (`scene-sweep.py proven()`, `-Explore N` unproven ones apart,
`-Unproven` the old pool).

## The scene ledger: every scene's error rate without playing it (lane SCN1)

[research/98](../../research/98-scene-ledger.md) (2026-11-28) answers the owner's "which scenes are troublesome, without playing
them": `python -I tools/scene-ledger.py run --game LE1|LE2|LE3 --scans <scan folder> --doors <door class dump> [--out <folder>]`
prints the predicted error rate per kind and rule over every scene shown in the world, the calibration per rule against every
scene played (hit and false-alarm rates; the places' errors; the rules only the game shows with their per-scene frequency) and a
play-next list, and writes one row per scene (`ledger.csv`, `ledger.jsonl`) into `%LOCALAPPDATA%\MEVR\scene-data\<game>\ledger`
(game data).
**The scene tools' durable home** (2026-12-11, the owner, after a drive cleanup took the reach chain from `scratch\` on 2026-12-05:
gotchas/scene-data-lost-in-a-cleanup): `tools/scene_data.py` (PowerShell `Get-MevrSceneData`, `tools/common.ps1`) owns
`%LOCALAPPDATA%\MEVR\scene-data\<game>\{scan, doors.txt, ledger, reach, cutscene}`, shared by every worktree; the ledger, scene-reach,
the sweep, the session ledger, the headset tour and offline-gap read and write there by default. `python -I tools/scene_data.py
status` says what is there; `rebuild [--games LE2] [--only scans,doors,ledger,routes,cutscenes] [--force]` makes again whatever is
missing (the scans 1-3 min a game, the routes longer: the nav graphs) and keeps the scanner it ran in `scanner\`. The runner's
history (`reach\results.jsonl`, the proven pool; `reach\arrivals-seen.json`) can't be made again: a dated copy a day goes to
`history\`, and the guard row `scene-data-delete` refuses deleting the folder.
`diff <before> <after>` lists the scenes whose predicted findings rose or fell between two runs (before and after a change to the
core's rules); `inventory` counts what was ever played and judged. **The predictor** is the mod's own code:
`tools/scene-predict` (`mevr-scene-predict`, every tree) runs `cw::DecideOpening`, `cw::SquadFormation`, `cw::AuthoredFormation`,
`cw::LinesAhead`, `cw::PlanFormation`, `cw::JoinCircle(Place)`, `cw::LineOfSightBlocked` and `cw::SeeEachOther` over the scene's
places from the files: Shepard's mark is the stage's `Node1` (the scanner's `stageNodes`: a stage type's mesh bones in the world;
ME3's from the stage's own mesh component since research/115, before which its mark was the stage place or 1 m before it when
its owner stood on it), the people their speaker tags' pawns (the scanner's `pawn`
records) on the stage's nodes in the list's order (ME2, ME3) or where the level stands them (ME1), the squad beside the player.
It predicts `too-close`, `speaker-hidden`, `in-a-line`, `doorway`, `unreachable`, the census's `walk-out` and the opening's `cut`,
and since 2026-12-04 `face-off-you` and `speaker-behind` by **the scene-intent model** (`core/vr/SceneIntent`,
[research/117](../../research/117-offline-gap.md) section 5): who can turn and who the circle walks (`cw::MobilityOf`, `TurnsBody`,
`JoinsCircle`: standing, seated, lying, fixed), whom a look is owed to (`cw::LookOwedToPlayer`, `cw::AddressesAnother`, within 30 m),
where a face ends up (`cw::ExpectedFaceOffDeg`: the attention rule, then the neck's 85 degrees, fitted to the stance records) and
`cw::SpeakerBehind` (not within 1.5 m), the same functions the live audits use. `--intent <compositions.jsonl>` feeds it the
composition census's facings and seats (opt-in: it raised false alarms while the player's place is guessed). Research/117 is why
the ledger misses what the game shows, by cause (`tools/offline-gap.py`): the player's engage place first. Since its section 6 the
sequels' engage place follows how the scene starts (the scan's `via.eventClass`): A on the owner puts the player at Shepard's mark
(1.5 m from the owner toward it when the level stands the owner over 3 m away), a remote event, a level's load or a console is
`not the player's` (`engageKnown` false), a trigger or a door `past the event`; the place rules (`unreachable`, `cut`) are calibrated
only over plays begun where a player engages (the reach runner's A or trigger, or a start within 1.5 m of the predicted place), not
over the runner's console starts. The ledger runs the
newest `mevr-scene-predict` of `build`, `build-mono`, `build-trilogy`;
ctest `mevr-scene-predict` (`tests/ScenePredictTests.py`). **The sequels' live audit** (`AuditStep` in `game/SequelConversationWorld`,
ME1's `StepAudit` rules and thresholds, records on or off): `conversation world: audit: <rule>: ...` as a rule trips, and at each
held conversation's end `conversation world: summary {..., "opening", "markM", "cuts", "playerWalkedM", "audit": {...}}` with ME1's
field names; `tools/conversation-session.py --game LE2|LE3` reads the sequels' sessions as ME1's. A log only: no behaviour changed.

**Where each scene ends up** ([research/115](../../research/115-scene-composition.md), 2026-12-03): `tools/scene-composition.py`
(or the ledger's `--composition`, which needs `--pose-census`) follows every line's facing keys, matinee moves and gesture walks
and writes each scene's compositions (who stands where, about Shepard's mark), the dominant one (most line time), the opening
and the final, every change with its cause (re-stage, walk, scene change, matinee move), whether the dominant composition is
anchored to the world (seat, low pose, world interaction, door, authored formation) and the **composition distance**: the
predictor's circle and squad against the dominant composition, fitted about the player. Columns `compositions` ...
`compWorldM` in the ledger, `compositions.jsonl` and the report's distribution per kind; ctest `mevr-scene-composition`
(`tests/SceneCompositionTests.py`). Data and a metric: no behaviour changed.

## Continuity and the walking rule on ME1 (lane ME1CONT, 2026-11-30)

[research/69 item 49](../../research/69-conversations-everywhere.md) is the record (the owner: "ME1 still has some strange behaviors
due to how it handles the transitions"; "always prefer the prior movements ... remove jumps if it means they end up in a similar
location"; and, relayed 2026-11-30, "We can try the new walking rule"). ME1's `game/ConversationWorld` runs the sequels' continuity
layer and walking rule through the same shared core, with ME1's adapter in two files it includes: `game/ConversationContinuityLe1.inc`
(before `KeepInPlace`) and `game/ConversationWalkLe1.inc` (before `MovePlayer`). Every key but `worldPlaceGlide` is the sequels' and
read the same way (`[Cinematics]`, `[Cinematics.LE1]` over it), on by default in the world mode only (waiting for the owner's yes):
- **The property**: the live audit's `pose-jump` on ME1 (`cw::JudgeMotion` after keep-in-place in the camera's update; Shepard left
  out: his body is the player's). `convo: pose jump: <who> <what> in one tick of <ms> ms (at <s> s, entry <e> (<s> s into it), shot
  <n>)[; out of the player's sight | ; under the black (not seen)]; tag <Tag>[ (the owner)]`, the sequels' wording with `convo:` for
  `conversation world:` and the census's actor at the end; the end's `convo: continuity: conversation <n>: ...` and `convo: pose
  blend: ...`; the summary's `audit` and the records' `motion` carry the sequels' fields (`poseJumps`, ...; ME1 adds
  `poseJumpsBlack`, `facingToEyes`, `placeGlided`, `placeGlidedUnseen`, `placeUnseen`, `rootLocks`, `poseBlends`). What the pose stage
  absorbed: `convo: absorbed: <who> root lock|pose blend|refused: pelvis <cm> cm, <bone> ...` (the first 60 a scene).
- **The pose** (`worldPoseBlend` 1, `worldPoseBlendS`, `worldPoseSpeedMS`, `worldPoseGlideMS`, `worldPoseBlendKind`,
  `worldPoseRootLock` 1, `worldPoseRootLockM` 0.3): the conversation's people's body meshes (not Shepard's) published to
  `engine/ScenePose` once the opening is done (`engine/BonePose`'s hook calls it on LE1 too since this lane).
- **The facing** (`worldTurn = roles`, ME1's default): keep-in-place's facing through `cw::StepSceneFacing`: a facing the stage sets at
  once is kept within `worldTurnKeepDeg` (10), dropped as the camera's cheat (`worldCameraCheats`, `worldCheatGainDeg`,
  `worldCheatPlaceM`: the director's camera is the game's before the hold), held for the player (ME1's), carried out at once out of
  the player's sight or waited for (`worldRestageMoves`, `worldRestageWaitS` 3, `worldRestageViewDeg` 70), else turned to at
  `worldTurnDegPerS`; ME1's re-face and way home on top (`worldTurnComfortDeg`, `worldTurnSettleDeg`, `worldTurnDwellS`,
  `worldTurnWithinM`, `worldTurnHomeS`); the stage's facing at Shepard's body away from the player is taken as one at the eyes
  (ME1's `facingsToEyes`). `worldTurn = look | always | off` keep ME1's own rules; `worldTurnWay` (the game's turn in place) is not
  used under the core (its default, slide, is the core's eased turn).
- **The places**: a placement ME1 used to take at once is drawn at `worldWalkSpeedMS` in the player's sight and taken at once out of
  it (`cw::StepPlaceGlide`; **`worldPlaceGlide`** 1, ME1's own key): the small move the game repeats (`cw::Insists`, up to 1 m) and a
  placement under the 30-unit jump that moves someone faster than a body (past max(8 units, 3 m/s), not the engine's own movement,
  which the pawn's velocity explains). A stage's mark someone would walk to (`worldWalk`; the stage's or a placement kept back, not
  the circle's, the squad's, a seat's, nor the owner's) is taken at once while out of the player's sight (`worldRestageMoves`), walked
  to as before otherwise; a walk to a stage's mark that can't be made (the AI refused, a person-wide box blocked, the engine's walking
  stalled; the owner's included) is taken once the person is out of sight (since 2026-12-03, research/110 section 8).
- **The walking rule** (the sequels' since lane WALK1, "Walking in the sequels' held scenes" above): `cw::DecideWalk` holds the stick,
  besides the wheel, the latch and the seat (ME1's), during the game's black screen or fade and 1.5 s after, while a lift or ride
  moves him, and while a scene action has his hands; the circle (`worldMoveLeashM` 4) follows a walk-and-talk (`cw::FollowSceneWalk`
  on his withheld move track's place, else the stage's withheld asks for him); only the triggers the level's script listens to stop
  a step (`worldMoveTriggers` 2, read 0..2 on ME1 now; 1 is ME1's every trigger before); the walls' line takes a closed door
  (`BlockerBetween`, 35 units past the step); the floor's trace takes actors (a lift) and no floor here either keeps the height; people
  kept clear of the drawn eyes. The walk measured (`convo: walk: conversation <n> ...` at the end, the summary's `audit.walk`, the
  records' `player.walk` with its `audit`: `tools/scene_audit.py`'s walk-through-wall, walk-off-ledge, walk-across-trigger now judge
  ME1's records too; the records' `walk.kind` and `walk.from` for `owner-walked`). Unchanged: 1.4 m/s with the wheel down within
  4 m, the guided walk-in off (`worldWalkInS` -1), ME1's steer after a black screen and the view's walk-in; no walk-in ring.
- **Console** (`mevr convo ...`): `poseblend on|off|auto|inertial|dead`, `rootlock`, `facing` (off: ME1's own facing), `cheats
  drop|keep|auto`, `restage`, `glide`, `continuity on|off|auto` (every part at once: the A/B), `motion`; `walkrule new|old|auto` (old:
  ME1's walk before the rule), `walkguard [floor|walls|doors|ahead] on|off`, `walktriggers all|script|off|auto`, `walking`, `walk toward
  <yaw> [s]`, `walk to <x> <y> [s]`, `walk to owner [s]`.
- **Shared with the sequels**: the core (`core/vr/SceneContinuity`: `StepSceneFacing`, `JudgeMotion`, `JudgeCameraCheat`, and new
  `StepPlaceGlide`, `InViewCone`; `core/ik/Inertial`; `engine/ScenePose`; `cw::DecideWalk`, `FollowSceneWalk`, `StepPlayer`,
  `KeepClear`) and, since lane WALK2, the walk's guard and audit (`core/vr/WalkGuard`, `game/ConversationWalk`: "One walk guard and
  walk audit for the three games" above); ME1's adapter keeps only what ME1 knows (its pawn, its eyes, its circle and people, the
  seat, the black, the latch through a cut, `walkrule`).

## The seat is the scene's (the sequels; 2026-12-01, the owner's ask)

[research/le2-conversations-in-world.md section 24](../../research/le2-conversations-in-world.md) is the record (the owner, of ME2's
meeting with Jacob on Lazarus, crouched behind cover beside him: "I would expect to just see a fade to black transition so that we
can be placed exactly where Jacob needs us to be placed for that type of a scene"). A scene's crouch or sit is a seat (the seat is a
place, research/76 section 11), and a seat holds the stick; a seat taken where the player stood while the scene's place for Shepard
was elsewhere left him crouched 8 m from Jacob, unable to walk there.
- **The rule** (core `cw::SeatAtScenePlace`; the sequels' `SeatToScenePlace`, called at the seat's cut down): when the scene's place
  for Shepard (the opening's mark, or the stage's latest placement of him, its height the floor under it plus his half height) is past
  "where he stands" (`OpeningLimits::stayUnits`, 1.5 m) from the player's place and not another deck (6 m up or down), the seat's own
  dip also takes the player there: the pin at that place, the view at his seated eyes, facing as he faces. Nearer, he sits where he
  stands (research/76 section 6.2's rule of 2026-11-21, now the near seat's).
- **Key** `[Cinematics] worldSeatAtMark` (1; 0 the old rule for every seat), console `mevr convo seatmark on|off|auto` (prints this
  conversation's moves). Logs `conversation world: conversation N: the seat is the scene's: the dip takes the player N m ...`, `the
  seat stays where the player stands: ... (another deck)`; the end line's `N seats at the scene's place`; the records'
  `start.seatMoves`.
- **Not covered**: moments (a level cutscene's seat keeps the old rule); ME1 (not ported: its game seats set the eye at the seat
  through `StepSeat`, research/76 section 12.4; whether an ME1 scene seats Shepard away from a walk-in is not checked).

## The wheels are on foot for the around-a-load guard (the sequels; 2026-12-02, report 2026-11-29-203801)

- **The guard**: a conversation the game opens with less than 3 s on foot before it (or with a movie, a load or a GUI between) is
  left on the 3D screen, as opened around a load (`gC.skipped`, `gFootSettledAtStart`; the Citadel's docking officer, 2026-11-19).
- **The fault**: the power and weapon wheels (ME2's game modes 1 and 2) ended the stretch on foot. Wilson's second conversation on
  Lazarus follows the medi-gel tutorial's First Aid, chosen on the game's power wheel: 16 s of wheels, 0.7 s on foot, and the
  conversation went to the screen with no load anywhere.
- **The rule**: while a wheel (`engine::adapter::IsFootOrWheelMode`) is open over a stretch on foot, the stretch goes on
  (`gOnFootSinceMs` kept, `gLastFootRunMs` growing); a wheel opened with no stretch on foot before it starts none. The things that
  need the player truly on foot (the armed publish, the foot's place and eyes) still ask for game mode 0.
- **The same world** (2026-12-04): the stretch on foot counts only in the world the conversation or cutscene opens in
  (WorldInfo and its index). ME3's docking ride loaded from a save while on foot in the Citadel opened 1.4 s after the player
  stood in the old world; the guard took those minutes on foot for a stretch before it, held the ride in the world (and a moment
  over its movie), and the load after it never finished (game-watch: no world drawn in 250 s). Now `a conversation opens in
  another world than the stretch on foot N s ago (a save's load from gameplay): the load guard's`, and `worldAfterLoad` decides
  once the world settles; checked twice the same way: both loads finished.
- **Not changed**: a real movie before a conversation (the shuttle, report 204442) still opens it on the screen; since 2026-12-03 it
  goes into the world once the world is settled (the next section). Our own wheels (the left hand's, the squad's at the right hand)
  keep game mode 0 and never broke the stretch.

## The screen to the world after a movie (the sequels; 2026-12-03, report 2026-11-29-204442)

- **The report**: ME2's Lazarus shuttle, "when I'm in the actual shuttle it should go into first person". The log: Miranda's
  conversation in the shuttle bay ended, 0.1 s on foot, a 14 s movie (game mode 8), then `procer_vixen_shuttle_d` opened in the
  same world with no load: the guard above left it on the 3D screen to its end, so the seat and ride rules never ran.
- **The rule** (core `cw::DecideAfterLoad`, unit-tested; `StepAfterLoad` in game/SequelConversationWorld): a conversation the
  guard alone left on the screen (not the presence or acted-on rules, not one held by hand) goes into the world under the host's
  dip once the world is the one of the last tick on foot (WorldInfo and its index: a save's load or a level change makes another,
  and then never), no streamed level is still loading or being shown (`WorldInfo.StreamingLevels`: `bShouldBeLoaded` without a
  `LoadedLevel`, or `bShouldBeVisible` without `bIsVisible`), the world has been drawn without a 1.5 s break for 2 s
  (game/WorldDrawn) and the conversation is 2 s old. The opening then runs as any other's, as a Cut (the place on foot is from
  before the movie): his place, the eyes from his head facing the conversation's owner, the seat rule (`worldSeatAtMark`) and what
  he stands on (RideBase) from there; the director's depth of field off as for a conversation begun on foot (DepthOfFieldHold sends
  it only while the world is drawn). The opening's held view on foot is never shown for it (it is from before the movie).
- **Why the waits**: holding a conversation the game opened around a load stopped the load after it (the docking officer's, ME3,
  2026-11-19 and -20, mechanism [verify]: the held view while the hub still streamed). Another world is a load; a level still
  streaming and a world not drawn are a load in progress.
- **Another world too** (`worldAfterLoad = 2`, the default since 2026-12-04, the goal "total immersion"): ME3's opening on Earth
  (`proear_walk2trial_m`, `proear_elevator_v`, `proear_trial_m`) opened right after a new game's load and stayed on the screen in
  the owner's play of 2026-12-03 (no world on foot before it). With 2 a conversation the guard alone put on the screen goes into
  the world in another world as well (a save's load, a level change, a new game), once the world is read, nothing streams and it
  has been drawn 3 s (not 2): the opening is the same Cut to his place under the host's dip as a load's own fade. Log `... the
  world is settled N s into it (a world new since the last stretch on foot: a load, a level change or a new game, ...)`.
- **Key** `[Cinematics] worldAfterLoad` (2; 1: the same world only, the rule of 2026-12-03; 0: on the screen to its end, the rule
  before). Logs `conversation world: conversation
  N: on the 3D screen at N s, the world to follow when settled: waits for <a streamed level: X (loading) | the world not drawn for
  2 s yet | ...>`, `... the world is settled N s into it (...): from the 3D screen into the world, first person (worldAfterLoad)`,
  `... stays on the 3D screen: another world than the last one on foot`; the summary's `"afterLoad": true`; `mevr convo`'s count.
- **The seat's dip when the view is there already**: a seat cut whose view move is under 2 cm makes no dip (`SeatDip`; log `the
  seat's view move is N m (the view at his seat already): no dip`) unless the seat also takes the player to the scene's place. The
  shuttle's opening is taken while Shepard sits, so its seat cut moved the view 0.00 m and dipped again 0.45 s after the opening's.
- **Check** (fake headset, 2026-12-03): a state-100 fixture of a Lazarus save (`lazarus-fixture.py <save> <Save_0095> --state 100`),
  loaded by `mevr load <career> Save_0095 95 0` (load.ps1's identity check timed out on it though the load had finished), `mevr
  convo world on`, then `lazarus-shuttle.ps1 -Phases ls100,ls110`. Seen: `procer_vixen_shuttle_d` began on the screen, went into
  the world 2.0 s in (the same world, nothing streaming), an opening Cut 13.2 m and 42 m down from the shuttle bay, seated, held
  56.5 s, the summary's `"afterLoad": true`; the snapshots show the shuttle's cabin, Miranda and Jacob seated across, the wheel.
- **Not covered**: ME1 (its guard is its own; no ME1 scene is known to open after a movie in the same world).

## First person until the acted-on line (all three games; 2026-12-02, the owner's choice, report 2026-11-29-173718)

- **Before**: a conversation with one line where someone acts on Shepard (the acted-on table: a kiss, a hug, a blow, a grab, a
  fall) went to the 3D screen whole from its opening (research/76 section 10.1). Ashley's, Liara's and Kaidan's squad chats on ME1
  were always on the screen for the four romance lines among Ashley's 477 entries.
- **The rule**: such a conversation is held in the world until the node of one of its acted-on lines, then the rest of it goes to
  the 3D screen under one dip (one way: it never comes back). A line's node is its entry (the conversation's `m_nCurrentEntry`) or
  Shepard's reply (the chosen reply, `thespian::ChosenReply`: `m_nSelectedReply` mapped through the current entry's
  `ReplyListNew`, read only while the player speaks). Shared core `cw::ActedOnLineAt(name, game, entry, reply)` and
  `cw::ActedOnWhole(name, game)` over the generated `kActedOnLines` (core/vr/ActedOnTable.inc; `tools/acted-on-scenes.py` maps each
  line matinee's conversation node to the conversation's `entryIds`/`replyIds`, which the hands census now writes). A conversation
  with a line whose node is not known still goes whole (ME1 0, ME2 4, ME3 2 conversations).
- **The switch**: the sequels' `ActedOnToScreen` ends the hold as a conversation's end does (`End`), then puts the kept people back
  on the stage's places (their latest ask, else where the scene first had them) and Shepard on his (the stage's latest placement,
  else the opening's mark), facing the nearest of them, and keeps the conversation followed as skipped; the host dips from black on
  the cut counter sent with no scene held (`FootCut`). ME1's `ActedOnToScreen` puts Shepard at `gC.composedAt` facing the nearest
  person, sets it a set piece (`CheckFarShots`' mid-scene path: people go back to their marks by the lines' facing tracks), and
  sends the cut the same way.
- **Logs**: ME1 `convo: someone acts on Shepard in some of its lines ...: in the world until one of them` at the opening, `convo: at
  N s an acted-on line (entry E | Shepard's reply R): the rest on the 3D screen under a dip; Shepard at ...`; the sequels
  `conversation world: conversation N: an acted-on line at N s (...): the rest on the 3D screen under a dip; Shepard to ...; N of
  its people put back where the stage had them`. `mevr convo actedon` counts the switches.
- **Not checked in the game** (2026-12-02): built and unit-tested only. The paired animation's alignment after the put-back (a
  facing guessed as toward the nearest person) and whether the dip lands before the line's first frames need a run; a reply's line
  is caught once `m_nSelectedReply` is set, a tick or two into it. The scene ledger (`tools/sequel-scene-census.py`) still counts
  these conversations as `actedon` (screen) whole.

## The romance ride (ME1; 2026-12-02, the owner: "this experience would only be for the romance scenes")

A special exception to the rule that Shepard's authored animation never plays on the body the player sees (research/76), for the
romance scenes only. **Off by default, experimental**: `[Cinematics] romanceRide = 1`, or `mevr convo ride on|off|file` for the
session; only with `conversations = world`.

**Parked as research** (the owner, 2026-12-03, after the first ride: "this would probably take too much curation to be able to
get a good, reliable experience ... keep this as experimental as a research and not worry about a user engaging with this anytime
soon"): it stays off by default and unoffered; no sequel port, no further tuning until the owner asks. The romance conversations
keep "first person until the acted-on line", then the 3D screen.

- **When**: from the acted-on line of a romance conversation (`cw::IsRomanceConversation`: ME1's `cha00_humanfemale_ashley`,
  `cha00_asari_liara`, `cha00_humanmale_kaidan`), in place of the 3D screen, and through the love scenes' level cutscenes
  (`cw::IsRomanceMatinee`: every `ANIMCUTSCENE_ROM_` matinee: the clearing, the lead-in, the finale, the morning after;
  `acted_on::PlayingRomanceMatinee`, looked for twice a second in the cinematic mode). It lasts while its conversation plays, a love
  scene's cutscene plays, or for 2.5 s between them out of the on-foot mode; then the game's own presentation again under a dip.
- **What**: the view rides Shepard's head (`TickRide` in `game/ConversationWorld`): the held place follows his head bone each tick,
  the eye 0.10 m in front of his face along the face itself (`cw::RideEyeAlong`, the head bone's forward axis: lying down too),
  the yaw his face's level direction (`cw::RideFaceYawDeg`; the body's own rotation stays 0 in these cutscenes while the
  animation turns him, the owner's first ride 2026-12-03; a face pointing more than 60 deg up or down keeps the yaw there was),
  never his head's tilt, so the horizon stays level and the
  player's head supplies pitch and roll; the player's drawn eyes keep the offset they had at the start or the last cut
  (`cw::RideHold`), so the player's head still moves the view (6DOF). A cut (a new cutscene, another body, a 1 m jump of the head)
  takes the yaw and the player's head afresh under a dip. Nothing of ours drives his body (not `InWorld`: arm IK stands down), so
  the game's animation plays on it; the stick does nothing. The cutscene's Shepard may be a stand-in pawn (`cw::IsRideStandIn`:
  `Human_Male_Naked`, `Human_Female_Naked` in the finales, from the census): the ride follows Shepard's pawn while it is shown, else
  the nearest shown stand-in, whose head meshes (head, hair, headgear, visor, face plate) are hidden while ridden and shown again at
  the next body or the ride's end (the renderer hides only the player pawn's head; the owner saw clipping, 2026-12-03).
- **Logs**: `convo: at N s an acted-on line of a romance (...): the view rides Shepard's head (the romance ride)`, `convo: ride
  N: a love scene's cutscene (...)`, `convo: ride: <why>: the view on <who>'s head, facing N deg from <his face | the facing there
  was | his body> (his body's rotation N), under a dip`, `convo: ride N: <who>'s head hidden (N meshes)`, `convo: ride N ends
  (...)`; the status line's `"ride"` with `"eye"` (where the drawn eyes are meant to be: a snapshot's eyes against it).
- **The sequels**: none yet (`IsRomanceConversation` answers false for 2 and 3); their romance scenes and stand-ins come from the
  census as ME1's did (docs/trilogy-plan.md).
- **The owner's first ride** (2026-12-03, Ashley's): the conversation part went to the 3D screen (the romance check compared the
  bare name, the game hands the full one: fixed d7d67ea9); from the love scene's cutscenes it rode, but "the angle was always a
  little strange" (the facing from the body's rotation: 0 at 4 of 6 cuts), at the kiss "looking down on them instead of being
  where Shepard's head was" (not explained by the code: the status line's `"eye"` against a snapshot's eyes is the check), lying
  down "close, but we were clipping" (the eye beside the head, the stand-in's head shown), and the closing lines were on the 3D
  screen. Built since: the facing and eye from the face, the stand-in's head hidden. Open: Liara's finale's stand-in (its census
  binding is empty).

## The presence rules end the after-load handover (the sequels; 2026-12-04)

- **The fault**: a conversation the load guard left on the 3D screen and `worldAfterLoad` handed into the world ran the opening's
  presence rules, which sent it back to the screen (`gC.skipped`) without clearing `gC.guardOnly`, so `StepAfterLoad` handed it
  over again on the next tick: world, screen, world... every tick while it played. Seen as 470 pairs of `the world is settled ...:
  from the 3D screen into the world` and `no place for the player in this scene (...the owner 284.4 m away...)` in the headset
  tour's ME2 runs of 2026-12-03 (`profre_illusive_d`, the Illusive Man's call after Veetor's door), found by
  `tools/scene-coverage.py`'s first read of the logs.
- **The rule**: the presence rules' screen clears `gC.guardOnly` (game/SequelConversationWorld, the opening): a conversation they
  send to the screen stays there, as one they send at the begin always did.
- **Check**: `python -I tools/scene-coverage.py --log <LE2MEVR.log> --game LE2` counts such a conversation `flat` once; the log has
  one `the world is settled` line and one `no place for the player` line for it.

## Overheard where the player stands: the presence table to the presence rules (the sequels; 2026-12-04, `worldNoPlace`)

- **What**: the sequels' presence table (`cw::NoPlaceForPlayer`, `core/vr/ConversationPresence.inc`: conversations none of whose
  line matinees has a Player actor, so Shepard is never placed; ME2 109 of 581, ME3 156 of 757 by the census) went to the 3D
  screen by rule. `[Cinematics] worldNoPlace = screen | presence` (default `screen`; `mevr convo noplace screen|presence|auto`):
  `presence` holds them for the run-time rules at the opening instead, where the player stands (nothing places Shepard), first
  person only when `cw::OverheardHere` agrees: the presence rules find a place for the player (`cw::PresenceAtOpening` is `Here`)
  and the nearest of the scene's people shown (flat) stands within `worldAbsentM` (15 m) with a clear line to it (the trace at
  0.6 m above both). Else the 3D screen: nobody shown, everyone far or behind a wall (a call, a hologram elsewhere, a scene the
  game's camera films in another place). Not the player's default until the owner's yes.
- **Logs**: the begin line `held for the presence rules at the opening (worldNoPlace = presence ...)`; then `overheard where the
  player stands (... the nearest shown N m away, in sight)` or `no place for the player in this scene (a conversation that never
  places Shepard, nobody of it near and in sight: worldNoPlace = presence; its people: ...; the nearest shown ...): on the 3D
  screen`. Counted with the presence rules' screens (`gPresenceScreens`). A screen for hidden people (this one, or the presence
  rules' everyone hidden) reads the scene's people again 3 s and 8 s in: `its people N s in, after a screen for hidden people:
  ... (still hidden | everyone shown now: the screen was early)`, a measure only.
- **Tests**: `tests/ConversationWorldTests.cpp` (`OverheardHere`: nobody measured, no clear line, worldAbsentM 0, past it,
  everyone hidden). The game: research/114 section 10.

## Cutscenes watched where the player stands (all three games; 2026-12-04, `worldWatch`)

- **What**: a cutscene that begins from the player's own view is held as a provisional moment until a track moves Shepard
  (`cw::StepProvisional`); when none does (6 s, or a camera of the scene's own takes the view after 0.25 s: an enemy's entrance,
  a ship landing, the others acting) it went to the 3D screen. `[Cinematics] worldWatch = 0 | 1` (default 0; the sequels' `mevr
  convo watch on|off|auto`): 1 holds it in first person instead (`cw::WatchCutscene`): the view stays the player's where they
  stood, the stick walks and turns as in any moment, the scene's camera is ignored. Never with Shepard's pawn hidden or while a
  matinee of the acted-on table plays; a camera filming past `worldRemoteShotM` goes to the screen by the remote-shot rule as in
  any held moment. `game/ConversationWorld` (ME1, `moment: no track walks Shepard (...): watched in first person`) and
  `game/SequelConversationWorld` (`moment N: no track walks Shepard (...): watched in first person where the player stands`).
- **Reach, by the game files** (`tools/cutscene-census.py` over the hands census, research/85's rules; flavour and story kinds,
  near shots, no player track): ME1 58 cutscenes (14 min), ME2 166 (27 min), ME3 546 (148 min; the sequels' Shepard binding is
  undercounted, so these are upper bounds). In every log on the dev machine on 2026-12-04 no cutscene reached the no-track step
  (the sequels' 53 cutscenes not from the player's view were load transitions), so it is unit-tested and built, not yet seen in
  the game. The census's "no track" is wider than the run time's: Feros's geth intro (ME1, `John02_93`) is on its list, but the
  script teleports Shepard as it starts, which the moment rule counts as his move, so it was held in first person with the key
  off and on alike (research/114 section 10.4). The counts are upper bounds on every game. ME1's console: `mevr convo watch
  on|off|auto`.

## The vantage: a walk to a place to watch from instead of a cut (ME2, ME3; 2026-12-05, `worldVantage`)

- **What** (the owner's choice of 2026-12-04, "a floor marker, the scene plays while the player walks"; research/119): where the
  opening rule (`cw::DecideOpening`) or the scene's place rule (`StepScenePlace`) says **Cut** only because Shepard's mark is out of
  the player's sight, too far or a deck away, while the scene is still the same space (`cw::VantageWanted`: the place was known,
  Shepard is drawn, nobody in view was put elsewhere, no black screen covered it, no acted-on line holds it), a place to watch from
  is chosen instead: rings round the conversation's owner (2, 3.5 and 5 m, 12 bearings; `cw::VantageCandidates`, the near ring on
  the player's side first, a penalty behind the owner), the first with a floor (`conversation_walk::FloorZ`), a clear line from
  eye height there to the owner's head (nothing but people between), a clear line from the player's eyes to it, within 80 m and
  1.5 m up or down (`cw::VantageValid`). The opening becomes a **walk-in** to it: the player keeps his place and eyes, the boundary
  and the floor marker (`cw::MarkerNeed::Vantage`, "a place to watch the scene from") go there, the lines play meanwhile; standing in
  it ends the marker. No place passes: the cut stands. Read only (traces); nothing is written into the game.
- **Settings**: `[Cinematics] worldVantage = 0 | 1` (default 0); `mevr convo vantage on|off|auto`. Not on ME1 (its own
  `game/ConversationWorld`: the night's measured share there was 97%). The reach, for runs measuring the owner's option C
  (research/119 section 4, "the reach relaxed"; 2026-12-06): `worldVantageWalkM` (80) and `worldVantageRiseM` (1.5), or `mevr convo
  vantage reach <walk m> <rise m>|auto`.
- **Logs and records**: `conversation world: conversation N: vantage (the opening|the scene's place): (x, y, z), d m from the
  player ...` or `vantage (...): none (K places: a no floor, b out of reach (b1 farther than 80 m, the nearest x m; b2 more than 1.5 m
  up or down, the least y m), c no sight of the scene's people, d out of the player's sight): the cut stands` (the split since
  2026-12-06: which of the two limits option C would have to relax, and by how much); the opening's line `the opening's cut is a walk to the vantage`; the marker's `convo: marker: ... a place
  to watch the scene from`; the stance record's `start` block `vantage`, `vantages`, `vantagesNone`; the end line's `vantage
  (worldVantage): n walks to one, m cuts with none`. Unit tests: `TestVantage` in `tests/ConversationWorldTests.cpp`.

## Eye contact on the sequels and the drawn-eyes target (all three games; 2026-12-11)

- **Why** (the owner's report `2026-12-11-195024-LE2`, Miranda on the Normandy, `norvx_relationship_00_h_dlg`): in ME2's second
  conversation Miranda stood ~1.9 m in front of the player at ~57 deg off facing the desk with zero head or eye turn. Three causes:
  (1) ME1's role-based look-at (`RoleLook` / `cw::AttendAs`) had never been ported to `game/SequelConversationWorld` — `EyesStep`
  only redirected an *existing* game look-at targeting Shepard, so when the game cleared or omitted `m_oLookAtData.m_oTarget`,
  nothing gave the speaker/listener a look-at target on the player; (2) `cw::EyesStandIn` waited for a 0.50 m flat gap between
  Shepard's animated head and the player's drawn VR eyes, so while walking or leaning 0.35-0.49 m off (plus vertical eye-height
  difference), looks aimed at Shepard's animated head rather than the headset eyes; (3) after `StageOnce` dropped a facing meant
  for another stage node (`119 deg`), `TurnBodyTo`'s `BioSetDesiredRotation(..., bForce = false)` let pawn physics turn Miranda
  ~4 deg/tick, slipping under `StepSceneFacing`'s `max(2, 360 * dt)` gradual-turn check and ratcheting `shownYaw` from -3 to 120 deg.
- **What changed**:
  - **Role-based eye contact on ME2 and ME3** (`game/SequelContinuity.inc` `RoleLookStep` / `ReleaseRoleLooks`, through
    `game/SequelLook.inc` `LookOf` / `SetLookRanked`): when `worldTurn = roles` (the default) and the game leaves an NPC without a
    look-at target, `cw::AttendAs` assigns the speaker and listener to look at each other (directly at the drawn-eyes
    `BioLookAtTarget` when looking at the player, and skipping anyone composed to address another NPC via `AddressesAnotherNow`) and
    bystanders within `worldGlanceDeg` (70; keep `worldGlanceKeepDeg` 85) to glance at the speaker, at `worldLookRank` (100, so
    game-authored rank-99999 looks stand). Released on scene end before `EyesEnd`. Logs `conversation world: role look:`.
  - **Drawn-eyes `BioLookAtTarget` always active while `worldLookEyes = 1`** (all three games; `cw::EyesStandInLimits` default
    `onUnits = 0.0, offUnits = 0.0`, `cw::EyesStandIn` returns true when `onUnits <= 0`; ME1 `StepEyes` now calls `cw::EyesStandIn`
    and ME1 `RoleLook` measures off-angle to `PlayerEyes()`, not `gC.hold`; sequels' `EyesStep` also redirects looks aimed at
    `ConversationPlayer`).
  - **No stage-once facing ratchet** (`TurnBodyTo` passes `bForce = true` on all three games; `cw::FacingFacts::ignoreGradual` keeps
    sub-threshold per-tick pawn yaw drift from advancing `shownYaw` when `forAnotherPlace` holds; `cw::FacingStep::goalYawDeg`
    fixes the `re-face` log showing the start yaw twice).
- **Tests**: `tests/ConversationWorldTests.cpp` (`cw::EyesStandIn` default always-on and explicit 50/35 hysteresis),
  `tests/SceneContinuityTests.cpp` (`ignoreGradual` anti-ratchet and `FacingStep::goalYawDeg` on `Reface`).

### Player attention by role and mobility (2026-12-12)

`core/vr/SceneIntent` shares `PlanAttention` between the live adapters, audits and predictor. Lying people,
another addressee and remote actors have no obligation to look. Held actors and bystanders owe a glance only in
front. A free speaker or listener can turn when the existing staging, range and dwell rules allow. The game's
own look target wins. `AttendToPlayer` keeps bystander hysteresis and the pair's timing. On the sequels, an
aim at Shepard from a displaced stage node also respects a held body. The adapters leave NPC-to-NPC targets alone.

Run `python -I tools/scene-attention.py build-mono/Release/mevr-scene-predict.exe` to compare isolated decisions
with the Python audit using recorded poses. See [the debriefing study](../../research/normandy-debrief-height.md)
for the ME2 development-only plot command and the placement log.

---
type: Status
title: First-person dialogue - open issues
description: Everything known to be wrong, unverified or undecided in first-person conversations on 2026-12-01 - the owner's reports, the lanes' follow-ups, what was never seen in the game - each with its evidence and the check that would close it. Updated in every landing that moves one.
tags: [conversations, first-person, status, open-issues]
status: living
timestamp: 2026-12-11T23:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-01T18:30:00Z }
---

# How to keep this page

One row per issue. When a landing closes one, delete its row and name the commit in the system doc and CHANGELOG; when the
owner reports a new one, add it with the report's id. The installed builds on 2026-12-01: ME1 0.5.0+022dabf4-dirty, ME2 and
ME3 2852c480 (all of the dialogue work is in both; `tools/mevr-status.ps1 -Has <commit>` tells).

# The owner's reports (menu reports, all 2026-11-29, before most of the 11-29/30 fixes; none marked seen)

| report | game, place | the owner's words, short | known so far | next |
|---|---|---|---|---|
| 2026-11-29-173718-LE1 | ME1, Citadel (BIOA_STA00) | First person with Ashley fails; she "likely has to turn around to face me" | the acted-on table, not `worldSetPieces` (corrected 2026-12-02; the "set piece" in the log is only the shared label): `cha00_humanfemale_ashley`, `cha00_asari_liara` and `cha00_humanmale_kaidan` are in `kActedOnConversationsLe1` (`core/vr/ActedOnTable.inc`), so one acted-on line anywhere (likely the romance lines, inferred) sends the whole squad chat to the screen (research/76 section 10.1, "whole conversation, not the line"); her turning to face him is not the cause. 2026-12-02 the owner chose "first person until that line": built on every game (`cw::ActedOnLineAt`, docs/systems/conversations-world.md "First person until the acted-on line"), unit-tested, not run | Ashley's chat in the world, a romance line switching to the screen under one dip with Shepard and Ashley on their marks (a save on the Normandy with Ashley's romance open) |
| 2026-11-29-203801-LE2 | ME2, after saving the service personnel | the cinematic "should be a first person experience" | Wilson's second conversation (`procer_wilson_intro_d`, after the medi-gel tutorial) was left on the screen as "opened around a load" with no load: the weapon wheel (ME2's mode 2) and the power wheel (mode 1) open for 16 s restarted the 3 s-on-foot clock, leaving 0.7 s; fixed 2026-12-02 (the wheels count as on foot, `game/SequelConversationWorld.cpp`), built, not run | `lazarus-fixture.py --state 85`, First Aid on Wilson: `shown in the world, first person`; the owner's headset |
| 2026-11-29-203115-LE2 | ME2, Jacob's meeting | start off the mark and you can't move; Shepard seen in third person | the scene's crouch is a seat, taken where the player stood, and a seat holds the stick; 2026-12-01 the owner asked for a fade and the place: `worldSeatAtMark` (research/le2-conversations-in-world.md section 24), checked on the fake headset | the owner's headset look; ME3's seats not run |
| 2026-11-29-203333-LE2 | ME2, Jacob | lighting changes on a cadence | the director's lighting key at the start of each line (a cyan key, a rim aimed from the cutting camera), set before the hold of 76d063b1 began, which then kept it: the owner saw no change on 2026-12-02. 2026-12-03 the tracks off from the conversation's first tick and each person's light from before the key written back (`game/SceneLighting`, research 20.1a); built, not run. A per-camera colour grade (DirectorGrade, 58e7ee86) was removed: no game has one | a snapshot pair of Jacob across a cut and the `scene lighting:` / `light:` log lines; the owner's eye |
| 2026-11-29-193916-LE2 | ME2, Jacob | a black box round the view | fixed in aaa02837 (the held view fills the headset), not seen in the headset | [its page](../workstreams/paused/me2-convo-black-box-and-lighting.md) |
| chat 2026-12-03 | all three; ME1's Ashley culmination (BIOA_LOS00, NOR10_09ashley_DS2) | people "do the walking animation but stay in place"; Ashley enters the quarters and stays at the door instead of walking over | two causes (investigated 2026-12-03, from the code, the census and the 2026-12-03 01:21 ME1 log, no run). (1) The walk-ins on the spot: a line's gesture whose root starts the body metres off its pawn and walks it back (the flat game hides the start behind its cut) is drawn by the root lock (`worldPoseRootLock` 1, `worldPoseWalkIn = lock`) where the person stands, the legs stepping until the animation arrives: research/103 section 9, ME2 598 locks in 176 scenes, ME3 571 in 151, ME1 63 in 33, median 1.7-1.8 s, longest 8.1 s (`quatll_admiraldove2_d`) and 16.5 s (`cat004_core_confront_m`); the existing alternative is the `hold` A/B (still, then blended). (2) A placement withheld with no walk to replace it: ME1's stage asks a person onto a mark (the flat game's teleport under a cut), `worldStaySource` withholds it and the AI walk replaces it; when `StartAiWalk` refuses or the AI stalls 2 s, the person stays (`convo: walk: <who> ai unavailable: <why>; it stays where it stands` or `didn't move it 8 units`). Ashley: none of the 27 animations in her scene's package travels over 1 m (no walk-in); the 2026-12-02 play left her at the door 6.9 m off by (2) (188798d3 only widened the player's boundary); which refusal is not in any kept log **Built 2026-12-03 (research/110):** (1) `worldPoseWalkIn = walk` (the default, all three games, core `cw::JudgeLineWalkIn`): carried to the scene's mark in step with the walk when the way matches it, as made out of sight, else stood still; offline on ME2 the legs on the spot 2,157 s to 0. (2) ME1's AI walk: the AI refuses Ashley's 7 m walk at once (no path; lifting the floor-level mark to a pawn's height didn't change it) and the engine's walking stalled 1.26 m in on a static mesh a line trace missed; the engine's walking now asks with a box the person's width (`StaticMeshActor_7 stands in a person's way (1.31 m on): not walked`), and a mark no walk can make is taken once the person is out of the player's sight (`worldRestageMoves`); verified on the fake headset (run 4: she is put on her mark 6.98 m off, out of sight) | the owner's headset (notes/headset-checklist.md "Walk-ins": kept in view she stays at the door until looked away from); an ME3 sample in the game; a carry seen in the game (Lazarus's second start E4, Miranda) with its canary; a carry for the over-long walk-ins (ratio 1.6-3, 102 on ME2) if a faster pace reads naturally |
| 2026-11-29-204717-LE2 | ME2, the Illusive Man's hologram | an idea: reveal his world as the scanner goes up | a design idea, not a bug. 2026-12-17 the owner asked for the inverse: stay in Shepard's room and see only his projection there. Feasibility in [research/132](../../../research/132-me2-illusive-man-projection.md) (the game's own 3Dizer; two head-tracked captures, option A; this idea is option D) | the owner's choices in research/132 section 6 |
| 2026-12-11-195024-LE2 | ME2, Normandy (Miranda, `norvx_relationship_00_h_dlg`) | Miranda isn't talking to me or facing me after I moved | three causes fixed 2026-12-11: ME1's `RoleLook` (`cw::AttendAs`) ported to ME2/ME3 (`SequelContinuity.inc` `RoleLookStep`), `cw::EyesStandIn` now always uses the drawn-eyes `BioLookAtTarget` while `worldLookEyes = 1` on all three games, and `StageOnce` facing drop no longer ratchets through pawn physics (`bForce = true` in `TurnBodyTo`, `FacingFacts::ignoreGradual`); unit-tested and built | confirm in the headset with Miranda on the Normandy (and check whether `worldTurnComfortDeg` 80 / `worldTurnSettleDeg` 40 still feel right once eye contact fires) |

# The lanes' follow-ups (coordinator's page, 2026-11-30)

1. **ME3's walk lifts Shepard onto furniture** (HEIGHT2): +0.45 then +0.54 m over four frames at Aria's booth, +0.99 m in one
   frame at Avina's kiosk; the walk's audit counted no ledge. Fix in the shared guard (`core/vr/WalkGuard`,
   `game/ConversationWalk`): refuse a rise past a step height like a ledge. Check: `tools/sequel-conversation-audit.ps1 -Game
   LE3 -StandEye 1.869` on Aria and Avina, the `eye-height` rule quiet. **2026-12-04:** built (`GuardRules::stepUpUnits` 35,
   tests/WalkGuardTests `TestStepUp`; `walkguard stepup off` the A/B).
2. **The sequels' seated held view was never reached** (HEIGHT2): Aria's seated lines not reached; the old seat detection
   flickered 18 times. Needs a seat fixture per game. ME1's Chora's Den seat: the shared `SeatedBody` with `StepSeat` setting
   the eye (f5781ea5), never seen; the seat may face about 175 degrees off; a few-cm `cw::SeatScale` against `BodyScaleNow`
   mismatch possible; ME2/ME3 seats have no `StepSeat` yet. **2026-12-03:** seats are a stratum of every scene sweep
   (`tools/scene-sweep.ps1`, research/114 section 2: ME2's 17 and ME3's 33 seated routes, ME1's two seats by name), so each
   sweep plays at least one per game instead of a fixture per scene; the report lists the seated plays.
3. **ME3's moments have no live audit**; the Purgatory drink said its stand but the host drew no held frame. Replay once and
   read `floor lock: a held view stands` / `the held view ended` in the host log.
4. **ME3's Avina route is a bad fixture** (0.95 m above the floor): a new route from the ride's arrival and a new baseline.
5. **RUNS2 partial**: ME3 19 plays of 6 scenes, 53% with a finding no baseline excuses (Oraka's too-close and speaker-behind,
   the wounded batarian's in-a-line and face-off-you, Aria's seat in-a-line); ME2's set rerun with per-entry keys not played
   (research/98 section 12.3). **2026-12-03:** faces are judged per look (research/110 section 13) and every audit runner takes
   `-Plays N` (findings "in k of N plays", the baseline merged over the plays: research/114 section 5).
6. **What reset ME2's DesiredRange to Auto** (not dialogue, but ME2's float swap chain follows it).
7. **The pose census**: rule 8 seen on one scene only (confirm on `noras_starter_h`); the mech's rig misses; ME3 never checked
   in the game.
8. **The true walk-in skip** is not built (`worldPoseWalkIn = hold` is only an A/B).
9. **ME1's audit baseline**: the two standing "regressions" ([Testing](testing.md) "Traps").

10. **Coverage, 2026-12-04** (research/114 section 10, `tools/scene-coverage.py`). (a) ME3's prologue (`proear_walk2trial_m`,
    `proear_elevator_v`, `proear_trial_m`) was flat in the owner's 2026-12-02 play as "opened around a load" (a new game: no world
    on foot before it). `worldAfterLoad = 2` (the default since 2026-12-04) hands all three over in the game (the owner's chapter
    save, loaded only: 2.0 s, 2.0 s and 16.6 s in, the last after `BioD_ProEar_140Invasion` streamed). The elevator
    (research/114 section 10.6): no ride; the scene walks Shepard through its halls by a move track whose place was never judged
    (it asks every tick) and once parks him 51 m down a shaft. Fixed 2026-12-04 (`cw::StepWantRest`, the parked place, people as
    a floor and not a wall): the player ends 0 m from the scene's place (was 64 m), the body hidden 13.4 s (was 18.5 s). The people-as-floor
    run (05:33): the hall's 8 dips became 7 walk-ins and 1 dip (a door between); the walk to the hearing 3 walk-ins, no dip.
    A scripted player following the markers (`mevr convo walk mark`, 06:15): 47 m through the hall and 7 m to the hearing
    with no dip, ending in the authored formation round Anderson. Its hidden body (43 s of each walk) was the test's: no
    controllers, so arm IK and the body follower never ran; with replayed hands (06:38) the same walks hid him 0 times, his head
    within 0.3 m of the eyes all but 0.1 s (research/114 section 10.6). Judge Shepard's body in sequel runs only with a replay.
    The chain after the load (2026-12-04, three fixes): the cutscenes between the conversations are held in first person now
    (a stale decline, a place with no world), and a conversation straight after a held scene is no longer guarded as "around a
    load" (the hearing walk opens in the world, no screen, no cut). The walk to the elevator parks his pawn at the origin and
    draws his own mesh where the animation puts it: that place is followed now (walk circle, a following marker, the remote-shot
    distance), so it is held 51.5 s and the elevator opens with a walk-in (research/114 section 10.6 items 4, 5). Left: the
    owner's walk after the markers in the headset, and the facing at each Cut; ME2's parked cutscenes (a separate `PC_`
    stand-in) still stand the view where the player stood.
    (b) Balak's soldier (`citprs_batmil_balak_d`) goes to the screen 0.35 s in because both its stunt actors are hidden at the
    opening; Donnelly's and the engineers' recruit scenes did the same and stayed hidden at 3.4 s and 8.4 s with nobody in the
    game's shot (the route fired them without their people set up): a scene whose people the fixture's plot shows is needed. (c) The partial
    acted-on path (first person until the line) was seen on ME2 (Liara's first meeting: 19.8 s in the world, entry 4 on the
    screen under a dip) and the whole-scene path on ME3 (Khalisah); ME1's and ME3's partial path not yet run. (d) `worldWatch` has never fired: on ME1 the census's no-track cutscenes tried (Feros's geth intro, Benezia's phase 2)
    are moments already (a teleport or a track moves Shepard); the sequels, whose provisional rule asks for a track only, are
    where it can matter, and no sequel route reaches such a cutscene yet. Illium's taxi (`ANIMCUTSCENE_TwrHub_MassTransit`) fired from inside its
    sequence never entered the cinematic mode, so it tested nothing (research/114 section 10.4). The fair route found in the census
    (2026-12-04): ME2's CIC galaxy map, `GalaxyMap.SeqAct_Interp_1` in `BioD_Nor_103CIC` (8 s, no track for Shepard, started by
    `Used`): `tools/le2-halcyon-run/galaxy.ps1` already walks to the projector and uses it; run it with `mevr convo watch on`.
    Run 2026-12-04 05:43 (Save_0036): not a test either: the galaxy projector holds the view at Shepard's through the map's
    opening itself (game modes 0 -> 6 -> 9 in 0.12 s, "the map's opening cinematic held at Shepard's for 0.1 s"), so the
    conversation module never saw a cutscene to judge (`0 watched, 0 to the screen`). That opening is first person already.
    Next, on ME3 (the census, `%LOCALAPPDATA%/MEVR/scene-data/le3/cutscene/cutscenes.jsonl`: started by `Used`, Shepard bound but not animated or
    moved): Flux's `Dancing.SeqAct_Interp_3` (`BioD_CitHub_WardsFlux`, 7 s), Khalisah's `SeqAct_Interp_22`
    (`BioD_CitHub_Embassy`, 2 s), Miranda's `SeqAct_Interp_0` (`BioD_CitHub_DockP2`, 5.5 s). scene-reach routes conversations,
    not cutscenes: reaching one needs a walk to its use from the `citadel-gameplay` fixture and the plot that shows it.
    Others started by the player's use or touch: Joker's ladder cutscenes (`BioD_Nor_CR3_100`/`200`, 6-7 s), Illium's taxi by
    its terminal's use. (e) `worldNoPlace = presence`
    met its first scene with something to decide on ME2: Omega's gang log, voices only; it now holds such a scene in first person
    (`cw::OverheardHere`, no people but Shepard). A scene with people on stage near the player is still unseen (Serrice's and
    Tali and Garrus's never began on the `open-late` save's plot). The next candidates (2026-12-04, from the presence table):
    Lazarus's radio tutorials (`procer_powers_tutorial_a`, `procer_shooting_tutorial_a`, `procer_grenades_tutorial_a`,
    `procer_deadsci_a`) never place Shepard and play with Jacob beside him, but `tools/scene-reach.ps1 -Plan` finds no start for
    any of them in the scans. Routed ones with people near: the engineers' poker game (`nor_engineers_a`) and the Citadel's
    vendor ambients (`cithub_zakcafe_amb_a`, `cithub_citsouv_amb_a`), run with `mevr convo noplace presence`. Expect
    `overheard where the player stands (... the nearest shown N m away, in sight)`. Run 2026-12-04 05:45-05:54 (Save_0036, the
    only ME2 save near them): none began. The engineers' level `BioD_Nor_350Henchmen` never streamed (`not-streamed`); the
    café's start fired and nothing began; the souvenir vendor's walk began the Citadel's first visit instead
    (`cithub_first_time_d`: this save has never been there); Kelly's `nor_yeoman_a` at the CIC (streamed by the elevator
    arrival): its gate and its `BioSeqAct_StartConversation_1` force-activated (`called true`) and nothing began in 10 s each.
    Still unseen with people near: it needs a save at a plot where such a scene plays (a later Normandy or a Citadel visit).
11. **The circle's near tie on Lazarus (2026-12-04, research/114 section 10.6 item 6).** `procer_vixen_intro_d` (Miranda,
    Wilson, Jacob) scores its square 2.2-2.7 depending on where the game has walked Wilson by the scene's start (put back 3.2 to
    4.3 m). Above about 2.5 Wilson takes place 0, below it place 1, and that staging adds a 9 cm head jump in his walk-in and two
    looks that miss the player; scene-check flags it as a regression whenever the run lands on the other side. Make the
    assignment stable (judge it from where the squad is put back, not where Wilson happened to be) or accept both stagings in
    the baseline. **Tried 2026-12-04 and reverted:** planning from where `PutBackSquad` put each squadmate (`stagedAt`) made the
    staging the same in both plays, but on the worse side (Jacob and Wilson 106-109 degrees round from the baseline's): Wilson's
    9-13 cm pose jump and 2 looks off in 2 of 2 plays. A stable fix must pick the baseline's side, not just any side.
    **The owner's report of 2026-12-06** (the owner's play at 7d415f3f: "he's teleported and walking up to it ... placed at the left
    instead of the right ... she shoots the wrong location"): the stage puts Wilson at his opening mark, `PutBackSquad` takes him
    back where he stood with the player (8.4 m), the circle walks him 7.5 m to place 91 deg (the earlier reports: -84 and -87),
    and Miranda's shot (E1-E2, Wilson down at 8.9-10.9 s in every play) comes while he walks. The line timing is the game's (E7
    12.3 s, E8 14.1 s with or without our staging). A/B in one stretch (squad, circle, stage once on / squad off / all three off):
    only the last keeps him at the stage's mark (no teleport, no walk; he falls 1.5 m from Miranda, still not on the door's node,
    which the stay rule withholds). The slide of his body after the fall is fixed (78bb85c4). **The owner's rule (2026-12-06):
    the director's placement is kept** (docs/systems/conversations-world.md "the squad's formation"): a squadmate lent to the
    squad who speaks and whom the start moved stays at the start's mark; the party's squadmates are put back as before. Checked in
    2 plays of the first version (run `vixen-director`, Jacob kept too): Wilson at the same place from the opening through the shot
    and falling where he stands, Miranda facing -42 deg at the shot line (the bearing to Wilson -34). Keeping the party's
    squadmates too regressed this scene and Tali's introduction in the scene check (in-a-line, speaker-hidden, vanished-in-view),
    so it was narrowed to the lent ones. Left: the stage's later re-staging onto the door's node (1.27 m) is still dropped by
    stage once and the stay rule, so he stands 1.5 m from Miranda at his opening mark rather than on the door's node. **Open:
    `pose-jump` on Wilson at 9.4-10.4 s** (2 of 2 plays since 56b1c7de, not in the baseline): 5 pose jumps of 9-14 cm (head),
    none of place or facing, while his body stays at its mark, his head goes down to the floor, and he is out of the player's
    sight (`inSight` false). On 2026-12-12 the fastest pelvis descent in three plays overlapped the authored transition,
    with zero pawn drift. See [motion evidence](../../../research/dialogue-motion-evidence.md). Keep the warning until
    contiguous frames and higher-rate head samples establish whether a separate snap remains during the fall.
12. **Faces after the owed-look rule (2026-12-04).** `face-off-you` was the commonest finding in the ledger (ME1 11 scenes, ME2
    and ME3 7 each). Re-judged with only the looks owed to the player (`cw::LookOwedToPlayer`, `cw::AddressesAnother`) and 5 s of
    gaze aversion, the records since 2026-12-03 keep five: (a) `nor10_oculon_approach` BioPawn_2 never turned toward the player
    (from 71-76 degrees, nearest 21); (b) `twrhub_main_contact_d` BioPawn_1, seated, a listener 18 degrees off its body whose face
    stays 96 degrees off (the look-at chain, not the body); (c) Avina, an ME3 stunt actor that keeps its facing, 5.6-5.8 s at 38
    degrees; (d) Tali's re-introduction, Miranda's look from 156 degrees reaching 54; (e) older: Lazarus's Miranda (5 of 22 on
    2026-12-03, none on 2026-12-04). A "where the player stands" class stays in the older records: speakers who cannot turn (seated:
    Thane at the bar, the Illusive Man; stunt actors: Avina at 141 degrees) with the player behind them. **Decided 2026-12-11** (the
    owner, owner-rules "the people"): a person held in the director's pose is not turned toward the player, and a look is owed to it
    only within a glance of its front. The judge and the mod's live audit apply it (`holds_pose`, `cw::LookOwedToPlayer`'s
    `bodyHeld`); re-judged over the records since 2026-11-20 it cleared Avina (30 of 31 plays), Lazarus's Miranda (7 of 12), Thane
    (3), Samara (1) and Kirrahe (1). Still owed, real faults: (a) Oculon BioPawn_2; (b) the Illium contact, seated with the player in
    front and her face 96 degrees off (the look-at chain); (d) Tali's re-introduction, Miranda (12); Wilson (9, 50 degrees off,
    within his front); Benezia (18, ME1, staged: minor).

# Owed from the block of 2026-12-06 to 12-11 (gathered 2026-12-11)

The second block's work and the owner's reports since, as one list (research/121 sections 6-8 hold the block's evidence).

| item | state | the check that closes it |
|---|---|---|
| The Normandy debriefing's arcs (Miranda, Jacob, report of 2026-12-10) | fixed by rule (`0a298a31`, a held body turns where it stands); checked offline only: the owner's trail replayed by `tools/scene-trail-replay.py`, 1281 and 1201 cm as played, 0 cm after | the owner's next play of a scene that holds people far away, then `scene-trail-replay.py latest` reads "held"; or the debriefing replayed once a save can start it in first person (next row) |
| A save before the debriefing | Slot 998 stalled at load. The [on-foot trigger](../../../research/normandy-debrief-height.md#on-foot-setup) in slot 999 verified mode 0 and the write on 2026-12-12. Mode 6 fell back to cinema after six seconds. No dialogue. | Trace stream dependencies and the start event offline before retrying. Require first-person opening, advancing lines and return to gameplay. |
| Attention to the player | [Shared policy](../../../research/normandy-debrief-height.md#attention-across-scenes) checked offline across three games. | Verify a mobile speaker, a held pose across a turn, an authored look at another actor and a bystander crossing the glance boundaries in game. |
| Miranda and Jacob under the floor in the debriefing (owner, 2026-12-10) | [Offline review](../../../research/normandy-debrief-height.md), 2026-12-12. The 1.90 m was camera to pawn. Root lock corrects horizontal motion. The retained bone samples are in component space and begin after all four placements per person. Cause open. | Capture the first 40 s with world feet against local floor, pawn and camera separately, and stereo images across the first failure. |
| The director's placement kept (`56b1c7de`, lent squadmates, Wilson) | checked in 2 plays, awaiting owner confirmation. Wilson stays 1.5 m from Miranda. The authored fall matches the timing of the descent, with a head warning still open (item 11) | the owner's headset and contiguous head motion through the fall |
| Far squadmates walk in while talking (`5b7dd64b`, `925d7867`, off) | its A/B was stopped by the owner before it ran (Jacob's intro, Miranda's meeting, Tali's intro; off, on, range 3): `tools\scene-ab.ps1 -Plan tools\scene-ab-plans\talkwalk.json` runs it in one stretch | the A/B, then the headset line (notes/headset-checklist.md, 2026-12-06) |
| The hide hold (`febd68c7`, key off) | built, never reached in a run; for a person the script hides in the player's sight (`omghub_greeter_c` 1 of 1, `procer_vixen_shuttle` 1 of 17, `profre_tali_intro` 2 of 74) | one run of those scenes with the key on: no `vanished-in-view` |
| Veetor at Freedom's Progress (`7e5929da`, `98aefbd6`, `8c56b8fe`, `d9e9120c`) | walk-in refused past the guarded trigger, walls hide people, the footage a screen in the room, the legs walk; the footage moment was not reached in the check; report `2026-12-06-003901-LE2`'s hand/body jitter and missing walking leg animation fixed (2026-12-12, verified on ME2 fake headset: moving hand jitter reduced from 4.17–4.56 cm median / 8.48–12.87 cm p95 to 0.00 cm median / 0.00–0.34 cm p95; `BodyBase` releases legs to 0.00 weight at 140 u/s while `PoseCovers` + `EX_Walk` drive the stride) | the owner's headset confirmation on ME2/ME3 |
| The circle's walk keeps the eyes' clearance (`85cedcf9`) | unit-tested, not exercised in the game | a sweep play with a circle walk past the player |
| ME3's prologue (`proear_elevator_v`, `proear_trial_m`, `proear_walk2trial_m`) | unplayable: stunt actors in sight not drawn, Shepard's body off the eyes in the elevator's walk-in, a look at his body at the hearing's end; every ME3 player's first scenes | ours; reached through the caught load (research/121 section 4) |
| One-scene faults | `twrhub_main_contact_d` head 100 deg off its look (item 12b); `nor10_oculon_approach` (item 12a); `omghub_shisk_d` too-close 1 play; `sta30_girard` pose-jump 1 play | each needs reach, then an eye sheet |
| ME1's lighting | ME1's people report no light environment the mod reads (2 runs, 0 readings) | an in-game probe listing a person's components' classes |
| `worldSquadOwnerClear` (`01e66312`, off) | moot since `4d69d1a7` (the hideout's case was the origin-parked pawn) | drop it, or the owner's yes |
| Reach at scale | ME2 581 and ME3 757 conversation scenes against about 30 and 15 judged; the reach chain (`scene-reach.py` routes, the scene ledger, the cutscene census), lost in the 2026-12-05 drive cleanup, was rebuilt on 2026-12-11 in its durable home (`tools/scene_data.py`: ME2 577 routes, ME3 755; ME2's runner history kept, 31 runs; ME3's lost) | sweeps to grow the proven pools (ME2 5, ME3 0); ME2's save tool (`tools/le2-save.py write`, `0d24e93c`) now writes plot and place for a scene's start |
| The decision pack (2026-12-06, research/119 "For the owner") | waiting: the provisional body base, the moment-end pop-in (a, b or c), the vantage (A to D), the levers `worldWatch` (ME3 546, ME2 166, ME1 58 cutscenes) and `worldNoPlace = presence` (265 scenes, 121 of them conversations) | the owner's answers |
| People who can't turn (`face-off-you`: Wilson, Avina, Thane, Samara, Benezia) | decided 2026-12-11: a person held in the director's pose is not turned; a look is owed only within its front (judge and live audit; item 12) | the faults left: Oculon, the Illium contact, Tali's re-introduction's Miranda, Wilson |

# Never seen in the headset

All of continuity (POSE1), stage once (STAGE1), ME1 on the continuity core and the walking rule (ME1CONT, WALK2), the held
height (HEIGHT1/2), ME2's black-box and lighting fixes. The owner planned a dialogue test on the evening of 2026-11-30; no
results had reached the coordinator by 2026-12-01. `notes/headset-checklist.md` "Galaxy map, conversations" lists the checks.

# Decisions waiting on the owner

See [Settings](settings.md) "Waiting on the owner": ratifying the continuity and stage-once keys on by default, ME1's walking
rule's triggers, and the two options left off. Since 2026-12-04 also `worldWatch` (cutscenes with no track for Shepard watched
in first person) and `worldNoPlace = presence` (the presence table overheard when near and in sight), both off.

# Body and hand offsets during a move, 2026-12-12

The ME2 briefing's entry 18 at 35.9 s showed a 31.07 m eye-to-body gap
and 31.15/31.04 m grip errors. At 36.4 s after the dip the gaps were
0.05 m and 0.28/0.29 m. Similar spikes occurred on the moves into entries
14 and 16. The wider recording set has 27 `moved` samples in ten conversations
with body and both grip errors over two metres, across ME2 and ME3.
This is a diagnostic screen. Visibility and duration remain unknown.

Two briefing moves used nearby background people as support at floorless
marks. The [development placement and tracking probes](../../../research/dialogue-motion-evidence.md)
are separate. Repeat runs had no cut and left the placement guard inactive.
Require a positive case and a supported move control before promotion.

Compare a large move and a clean move in consecutive frames, with the
dip opacity, camera, last drawn body, both grips and render timestamps.
Determine whether a stale pose is visible after the fade. Keep warnings
until the first visible frame and subsequent recovery are verified.

# Citations

- `tools/mevr-reports.ps1` (the inbox `%LOCALAPPDATA%\MEVR\reports\inbox`); [the coordinator's lanes](../workstreams/paused/coordinator-lanes.md);
  research/69 item 50 (HEIGHT1/2), research/98 section 12 (RUNS2), research/103 (the census), research/76 sections 11-12 (seats).

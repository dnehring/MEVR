---
type: Report
title: "Seats like the Mako (ME1 game seats: Chora's Den), plus ME2's Jacob black box"
description: "Game seats handled like the Mako's (the dancer's seat at Chora's Den, every sit-down interaction), with ME2's Jacob black box: state and how to resume."
tags: [paused-work, seats, no-authored-shepard, me1]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# Seats like the Mako (ME1 game seats: Chora's Den), plus ME2's Jacob black box
- Session: the seated view at Chora's Den (Claude Code session 31abb94e-a087-437e-bb70-c8455b4dc958); Written: 2026-11-30

## Goal
The owner: when Shepard sits in an interaction (the dancer's seat at Chora's Den, "any of the types of sit down based
interactions"), "we need to use the same seated logic as we do in something like the mako". In first person, Shepard's sit
animation must never show on the player's body (research/76, the owner's rule of 2026-11-20).

## State
Landed on main:
- c9633983, 181017a1, 6a204004, 87352c52: lane SEAT2 landed. One seated body for the Mako and every game seat:
  `core/ik/SeatedBody` (`SlideBack` = the Mako's hips; `PlaceHips` = the hips stay on the game's seat and move only for the
  spine's reach, tolerance `kReachToleranceM`; `SeatedLeg` = chair/folded/hanging legs), `ik::TorsoGoal::seated`,
  `engine::bone_pose::Leg::seated`, `base_pose::Seated`, game/BodyBase seated frame, game/CockpitProbe using `SlideBack`,
  tests/SeatedBodyTests.cpp. Also `tools/fake-headset-session.ps1` (merged with main's `$mono` modpath check).
- 0d0606c5: first attempt at "the seat sets the eye". At the cut down (`StepSeat` in game/ConversationWorld.cpp), the view
  was moved by (upright head minus the sit's animated head), from `arm_ik::SeatUprightHeadComponent()` (new in
  game/ArmIk.hpp/.cpp). research/76 section 12.4 written; notes/headset-checklist.md line added. Console:
  `mevr convo seat upright on|off`.
- f5781ea5: the real fix after the owner's second run. 0d0606c5 only moved the view 0.03 m, because the sit's head was
  already upright. The real error was the player's eye: 0.54 m over the seat's hips and 0.5 m off them, with the audit's
  eye-height tripped at -0.74 m. At the cut down the view now goes from this tick's eye (`view_anchor::Current()->headWorld`)
  to the seat's eye:
  - Horizontally, straight over the seat's bottom spine joint (`SeatUpright::bottom` in world).
  - Vertically, at the floor plus (upright head z minus the floor) times the seat scale.
  - Plus `ik::seated_body::kHeadBoneBehindEyeM` (0.10 m) ahead along the head's flat forward.
  - The move is refused at 2 m or more. It is stored in `gSeatUpright` and taken back exactly at the cut up.
  - Log line: `convo: seat: the seat sets the eye (the Mako's rule): ...`.
- Installed: LE1 0.5.0+f5781ea5 via tools/play-latest.ps1 on 2026-11-29. Other sessions may have installed newer builds
  since; check with `tools/mevr-status.ps1 -Has f5781ea5`.
- Nothing uncommitted from this session. The main checkout's dirty files (GamepadMapping, HandCalibration, Reload,
  SupportGrip, PadMerge, tests/Main.cpp) belong to other sessions.

ME2 Jacob black box (the session I started, local_0748c66f-6cf2-4c22-b916-7573f9ea5c89):
- aaa02837 on main. The held conversation took its FOV from the director's shot (about 24 degrees, clamped to 60), and ME2's
  renderer kept the narrow no-weapon view as a cutscene (`[FOVEXIT] narrowNoWeapon`), drawing a 60 x 36 degree window with
  black round it. A view the mod holds at the player's place now fills the headset as on foot
  (src/halcyon/le2/calcview_hook.cpp), and game/SequelConversationWorld keeps the on-foot FOV. Written up in
  research/le2-conversations-in-world.md section 19.
- That session reported that build-trilogy and build-mono build and 96/96 tests pass. The cover-crouch session was to put it
  in the owner's play-latest build.

## Verified
- Offline tests pass (`tools/build.ps1 -Tree build -Test`), except ctest `mevr-parity-ledger`, which fails on other sessions'
  stale ME2/ME3 rows. This work moves no ledger fact.
- The owner's run on 87352c52 (2026-11-29, Chora's Den, `sta60_stripperseat_dlg`). The LE1MEVR.log lines `arm IK: seated:`
  and `torso: large correction` showed head bone 0.13 m from the eyes, hips 0.48-0.51 m flat and 0.54 m below, and a 61-62
  degree bend. The owner's screenshot showed the N7 shoulder in view.
- The owner's run on 6cbc82a7 (contained 0d0606c5): `convo: seat: the view at his upright seated head, 0.03 m` showed the
  first fix was a no-op. That led to f5781ea5.
- f5781ea5 has NOT been run in the game.
- aaa02837: not checked in the headset.

## Not verified / known problems
- f5781ea5 in the game. Expected after the cut down:
  - `convo: seat: the seat sets the eye` logged with a move under 2 m.
  - `arm IK: seated:` hips about 0.1 m flat from under the eyes and about 0.7-0.8 m below.
  - `torso: large correction` gone or with a small bend.
- The scale used for the seat's eye height is `cw::SeatScale` (the player's stage eye over Shepard's standing height). The
  drawn body uses `arm_ik::BodyScaleNow()` about its own floor pivot. If they differ, `PlaceHips` will shift the hips a few
  cm; this is within tolerance but unmeasured.
- The seat's facing: the log showed pawn yaw -80 while the body and the player faced about +100, with "turn wanted ~175". The
  hips may face away from where the player looks on the dancer's seat; not investigated.
- The cut up returns the view by exactly the down move. If the player physically moved a lot while seated, the standing view
  comes back where it was, not under the head. This is intended, but unchecked.
- ME2 and ME3 seats: `StepSeat` is ME1's game/ConversationWorld. The sequels' seated scenes (e.g. shuttles) go through
  game/SequelConversationWorld and do not get this yet (the trilogy plan's seat rows).

## To resume
1. Read research/76-no-authored-shepard.md sections 12 and 12.4, core/ik/SeatedBody.hpp, and `StepSeat` in
   src/game/ConversationWorld.cpp (search `gSeatUpright`).
2. `tools/mevr-status.ps1 -Has f5781ea5`. If it is not installed: `tools/play-latest.ps1 -Games LE1`.
3. Owner or fake headset (skill `fake-headset-run`): play Chora's Den's dancer seat conversation (`sta60_stripperseat_dlg`,
   BIOA_STA60). Then `tools/mevr-log.ps1 -Game LE1 -Tag seat` and check the lines listed under "Not verified".
4. If the hips are still far off: compare the target eye with the drawn hips (`arm_ik::MeasureSeat`). Check the scale (use
   `BodyScaleNow` and the body's floor pivot) and the seat's facing (`PlaceHips`'s `forward`).
5. A/B with `mevr convo seat upright off` (the sit's own move, the old behaviour).
6. Once checked: delete the seats line in notes/headset-checklist.md, write the result into research/76 section 12.4, and
   update the trilogy ledger row for seats.

## Waiting on the owner
- Headset check of f5781ea5 at Chora's Den: does the seated view now show the legs below and no shoulder or N7 plate, with the
  body upright under the head? Options: yes, close it / still bent (send a snapshot) / the eye is too high or too low.
- Headset check of aaa02837 on ME2 (meeting Jacob): does the conversation fill the headset with no black box? Options: yes /
  still boxed / the view is now wrong in another way (FOV, zoom).

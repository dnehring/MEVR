---
type: Report
title: "ME2 intro bug report: Thespian lines and Shepard's body in held moments"
description: "The owner's ME2 intro report: Thespian lines not engaging and Shepard's body missing in Joker's held moment, with the view flying to his head."
tags: [paused-work, thespian, moments, me2]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# ME2 intro bug report: Thespian lines and Shepard's body in held moments

- Session: ME2 intro bug report (Thespian, body in Joker scene); Written: 2026-11-30

## Goal
The owner's ME2 intro report: "Thespian mode or speak to talk is not currently engaged", and in the first Joker scene
"my avatar body was not present", after the first line the view went "right up to Joker's head" with "a weird black box
that was following my eyesight".

## State
Landed on main (local; not pushed, the owner pushes):
- `a8099b26` LE2 Thespian: Shepard's line from the reply's `srText`. `src/game/Thespian.cpp`: on LE2 a card whose line
  has no tokens reads the reply node's `srText`, else `SFXGame.SFXGame.GetSimpleString(StrRef, bParse=true)` on
  `WorldInfo.Game` (`FullReplyText`). ReflectCheck row in `CheckThespian` (`SFXGame.BioConversation` `m_ReplyList.srText`).
  research/70 section 12.
- `ff5c9e11` Sequels: Shepard's body goes with the player in held moments (ME1's rule). `game/ArmIk.cpp` (bodyAway on
  every game; OnFoot true while away on LE2/LE3), `game/SequelConversationWorld.cpp` (per-moment `cw::AwayBody`,
  `cw::StepAwayBody` against the drawn eyes instead of the pawn-distance hide; `BodyAway()` sets `riseFloorZ` from
  `player::CollisionHalfHeight`), `ConversationWorld.hpp` (`BodyAwayState::riseFloorZ`), `core/ik/TorsoPose.hpp`
  (`TorsoGoal::bodyRiseFloorZ`), `game/BodyFollow.cpp`, `engine/BonePose.cpp` (corrects bodyRise when the animated floor
  is >100 units from the rise floor: ME2 ANIMCUTSCENEs park the pawn at the origin but animate bones at the scene),
  `game/Player.hpp/.cpp` (`CollisionHalfHeight`). research/76 section 13.
No branch, worktree or uncommitted files from this work. Not installed for play (offered, not accepted).
Settings: ME2 first-person conversations on (`[Cinematics] conversations=world`); ME3 stays on the 3D screen
(`[Cinematics.LE3] conversations = 1`), the owner's choice 2026-11-30.

## Verified
- Builds and offline tests (unrelated network checks mevr-setup-network / mevr-setup-updates fail without network).
- Body in moments: fake-headset ME2 run (holder `fpbody`) at Tali's reintroduction, Freedom's Progress: first run showed
  the body 120 m below (hands 120.30 m off the controllers); after the riseFloorZ fix, hands 0.0 m from their goals and
  the body drawn with the player.

## Not verified / known problems
- Thespian on ME2 in the game (cards now have lines; speak-to-talk not run).
- The Joker intro scene itself (needs a new career's save) and the "black box following the eyes" (assumed to be the
  hidden-head/body view inside Joker's mesh; not reproduced).
- A held moment where the pawn walks; ME3 moments; the headset.

## To resume
1. Read research/76 section 13 and research/70 section 12.
2. `tools/play-latest.ps1 -Games LE2` to install, or a sequel run (skill `sequel-run`) on a save with a conversation:
   check Thespian cards show lines in `LE2MEVR.log` (`thespian:`) and that a spoken line picks the reply.
3. With a new ME2 career: the Normandy intro with Joker; confirm the body is present and the view stays at the head.

## Waiting on the owner
- Headset check of ME2 conversations on an existing save: Thespian picks the reply when spoken? (yes / no, what happened)
- Joker intro on a new career when convenient: body present, no jump to Joker's head? (yes / no)

---
type: Reference
title: First-person dialogue - the settings a tuner reaches for
description: The [Cinematics] keys of first-person conversations by area with their defaults as the code reads them on 2026-12-01 (ME1 and the sequels where they differ), which defaults still wait on the owner's yes, the console A/Bs, and how to list every key from the code.
tags: [conversations, first-person, settings, tuning]
status: living
timestamp: 2026-12-01T18:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-01T18:30:00Z }
---

# Where they live and how they are read

- One file for the three games: `%LOCALAPPDATA%\MEVR\settings.ini`. `[Cinematics]` is every game's; `[Cinematics.LE1]`,
  `[Cinematics.LE2]`, `[Cinematics.LE3]` override the keys they name. Write it with `vr::settings_file`, never by hand from
  code ([settings-file.md](../../systems/settings-file.md)).
- Most keys are read **only while a conversation is held in the world** and are live: change the file, the next held scene
  (often the next tick) uses it. The mod reloads with a rebuild of `MEVR-<game>-mod` (hot reload); a host change needs the game
  closed.
- **The code is the truth for a default**, not this page and not a hand-over: on 2026-12-01 a hand-over said
  `worldStartPlace = player` while the code reads `scene` (the owner's answer of 2026-11-28, f5d9cfa9). List them all:

```
rg -o --no-filename "\"world[A-Za-z]+\"[^)]{0,40}" src/game src/core src/plugin | sort -u
```

  (142 keys on 2026-12-01; ME1 reads through `number("key", default, min, max)` in `game/ConversationWorld.cpp` `LoadSettings`
  and `ConversationContinuityLe1.inc`, the sequels through `number(L"key", ...)` / `metres(L"key", ...)` in
  `SequelConversationWorld.cpp`, `SequelCircle.inc`, `SequelContinuity.inc`.)

# The mode

| key | default | what |
|---|---|---|
| `conversations` | empty = the 3D screen | `world` = first person (the menu's Comfort > Conversations > First person) |
| `worldSetPieces` (ME1) | `screen` | the scan's 21 set pieces on the 3D screen; `world` plays them in first person. Ashley's `cha00_humanfemale_ashley_dlg` is one ([Open issues](open-issues.md)) |
| `worldOpening` (ME1) | `accept` | the stage's first placements stand until the first drawn frame; `keep` |
| `worldStartPlace` (sequels) | `scene` | start where the drawn scene has Shepard; `player` where the player stood |
| `worldSeatAtMark` (sequels) | 1 | a seat or crouch whose scene place is past 1.5 m: the seat's dip takes the player there (2026-12-01); 0 sits where he stands. Console `mevr convo seatmark on\|off\|auto` |
| `worldAfterLoad` (sequels) | 2 | a conversation the load guard put on the 3D screen goes into the world once the world is settled (nothing streaming, drawn 2 s), in another world than the last on foot too (a load, a new game: ME3's opening; drawn 3 s; 2026-12-04); 1 the same world only; 0 the screen to its end |
| `worldMoments` | `view` | a level cutscene that walks Shepard is held in first person from the player's place |
| `worldWatch` | 0 | 1: a cutscene from the player's view with no track for Shepard (an entrance, a landing) watched in first person where the player stands instead of the 3D screen (2026-12-04, off until the owner's yes). Sequels' console `mevr convo watch on\|off\|auto` |
| `worldNoPlace` (sequels) | `screen` | `presence`: the presence table's conversations (Shepard never placed) overheard in first person when one of their people is shown within `worldAbsentM` and in sight, else the screen (2026-12-04, off until the owner's yes). Console `mevr convo noplace screen\|presence\|auto` |
| `worldExit` | `walk` | people leaving walk away with the AI out of sight; `hold`, `off` |
| `worldFlow` (ME1) | `all` | walk-up chains played as barks on foot |
| `worldLighting` (sequels) | 0 | 0 = the director's per-shot lighting off while held; 1 keeps it |
| `worldNearPlane` | 1 | the director's near plane kept off the player's view |
| `worldCamera` | 0 | hold the game's camera at the player's place too (culling, streaming) |
| `wheelHand` (ME1) | `front` | where the game's wheel quad sits: `front`, `left`, `right` |

# The people: looks and facing

| key | default | what |
|---|---|---|
| `worldStay`, `worldStaySource` | 1, 1 | people kept where they stand; the stage's placements withheld at the source |
| `worldTurn` | `roles` | attention by part in the line (`RoleLook` on all three games since 2026-12-11); `look`, `always`, `off` (the game's facings, at once) |
| `worldGlanceDeg`, `worldGlanceKeepDeg`, `worldLookRank` | 70, 85, 100 | A bystander starts a glance within 70 degrees and keeps it to 85. A held speaker or listener can receive a fallback look toward the player within 70 degrees and keeps the pair's response time. Rank 100 leaves the game's 99999 in control. |
| `worldLookEyes` | 1 | keep a `BioLookAtTarget` at the player's drawn VR eyes so every look at Shepard meets the headset eyes (all three games; always on since 2026-12-11) |
| `worldLookReach` (ME1) | 0 | a stronger look-at chain for the pair; 0 keeps the game's authored strength |
| `worldTurnKeepDeg` | 10 | a facing the stage sets within this of the drawn one is dropped |
| `worldTurnDegPerS` | 60 | the eased turn's rate |
| `worldTurnComfortDeg`, `worldTurnDwellS`, `worldTurnSettleDeg` | 80, 1, 40 | re-face for the player: past 80 deg for 1 s, turn to within 40 |
| `worldTurnWithinM`, `worldTurnHomeS` | 4, 3 | only within 4 m; back home 3 s after the last line with him |

# Continuity (lane POSE1; on in the world mode, **waiting for the owner's yes**)

| key | default | what |
|---|---|---|
| `worldPoseBlend`, `worldPoseBlendKind` | 1, `inertial` | pop blending; `dead` = dead blending |
| `worldPoseBlendS`, `worldPoseSpeedMS`, `worldPoseGlideMS` | 0.4, 4, 1.4 | blend time; a bone faster than this is a pop; no bone glides faster than this |
| `worldPoseRootLock`, `worldPoseRootLockM` | 1, 0.3 | a pelvis jumping past 0.3 m is drawn where it stood |
| `worldPoseWalkIn` | `walk` | a line's walk-in carried to the scene's mark, stood still, or played as made out of sight (research/110, 2026-12-03, the owner's "realistic walks"); `lock` = on the spot (POSE1's), `hold` = held still at most 2 s (the A/B: Jacob's feet 392 -> 72 cm) |
| `worldWalkInRatioMin`, `worldWalkInRatioMax`, `worldWalkInAuthored` | 0.6, 1.6, 1 | a carry only when the way to the mark is 0.6 to 1.6 times the walk; as made when it and its start are out of sight |
| `worldCameraCheats`, `worldCheatGainDeg`, `worldCheatPlaceM` | `drop`, 10, 0.6 | re-stages that only frame the director's camera are dropped |
| `worldRestageMoves`, `worldRestageWaitS`, `worldRestageViewDeg`, `worldRestageKeepM` | 1, 3, 70, 0.5 | real re-stages out of the player's sight, or after 3 s in view; ME1: also a stage's mark no walk can make, once out of sight (research/110) |
| `worldPlaceGlide` (ME1) | 1 | ME1's small repeated moves drawn at walking speed in sight |
| `worldPoseJumpDeg`, `worldPoseJumpCm` | 15, 8 | the audit's floors only (no behaviour) |

# Stage once (lane STAGE1, sequels; on in the world mode, **waiting for the owner's yes**)

| key | default | what |
|---|---|---|
| `worldStageOnce` | 1 | one place per person for the whole conversation |
| `worldStageOnceSimilarM` | 2 | a re-stage within this of home, no wall between, is dropped |
| `worldStageOnceMarginM`, `worldStageOnceSpaceMinM` | 1.5, 2 | the conversation's space: its radius (at least 2 m) plus 1.5 m |
| `worldStageOnceTargetDeg` | 30 | a dropped facing re-aimed at whom it points within 30 deg |

# The circle and the squad

| key | default | what |
|---|---|---|
| `worldCircle`, `worldCircleFormation`, `worldCircleClusters` | 1, 1, 1 | the circle; a formation, never a line; clusters round the speakers |
| `worldCircleClear` (sequels) | 1 | a walk that ends in the player's way walks on (a bug fix) |
| `worldAuthoredHold` (sequels) | 1 | an authored formation moves nobody |
| `worldCircleGapM`, `worldCircleNearM`, `worldCircleInRangeM`, `worldCircleMaxWalkM` | 1.1, 2.5, 3.5, 12 | the ring's spacing and reach |
| `worldCircleOwnerStays` | 1 | the conversation's owner keeps its place |
| `worldSquadGather`, `worldSquadGatherSideM`, `worldSquadGatherBackM` | 1, 1.7, 0.5 (sequels) | the squad beside and behind |
| `worldSquadFallback` (sequels) | 0 | an option: a squadmate whose ring walk fails walks beside the player |
| `worldAbsentM`, `worldAbsentSightM` (sequels) | 15, 40 | an owner farther than 15 m and out of sight, or farther than 40 m whatever the trace says, sends the scene to the 3D screen (`cw::PresenceAtOpening`) |

# The player's walk

| key | default | what |
|---|---|---|
| `worldMove` | 1 | the left stick walks (wheel down only) |
| `worldMoveSpeedMS`, `worldMoveLeashM`, `worldMoveClearM` | 1.4, 4, 0.7 | speed, the circle's leash, clearance round people |
| `worldMoveTriggers` | 2 | 2 only triggers the level's script listens to; 1 every trigger; 0 none |
| `worldWalk` (ME1) | 1 | people walk to their marks with the game's AI |
| `worldWalkInS` (ME1) | -1 | the rejected guided walk-in: off |

# Logs and records

`worldTurnLog` (0), `worldWalkLog` (0), `worldSceneTrail` (1); `[Debug] requests = 1` lets a players' build answer the request
files.

# The console A/Bs (`mevr convo ...`, this session only)

`continuity on|off|auto` (every continuity part at once), `poseblend on|off|auto|inertial|dead`, `rootlock`, `walkin
lock|hold|auto`, `facing`, `cheats drop|keep|auto`, `restage`, `glide`, `stageonce [on|off|auto]`, `startplace
player|scene|auto`, `walkrule new|old|auto`, `walkguard [floor|walls|doors|ahead] on|off`, `walktriggers all|script|off|auto`,
`walkpin hold|follow` and `bodyaway on|off` (broken runs for the canaries), `motion` (the scene's counts), `trail` (write the
trail now), `dump`, `world on|off`, `skip`, `end`, `pick <slot>` (only with the wheel up). Send them through
`tools/console.ps1` (the skill `test-loop`), only into a game whose run lock you hold.

# Waiting on the owner (from the coordinator's page, 2026-11-30)

- Ratify on by default in the world mode: POSE1's continuity keys, `worldStageOnce` (1) and its thresholds,
  `worldPlaceGlide`, `worldMoveTriggers` 2 on ME1.
- Options, off: `worldPoseWalkIn = hold` or `lock`, `worldSquadFallback` (0). (`worldPoseWalkIn = walk` is on by the owner's ask of
  2026-12-03; its feel is a headset line.)

# Citations

- The code on main 022dabf4: `src/game/ConversationWorld.cpp` (`LoadSettings`), `src/game/SequelConversationWorld.cpp`
  (settings near line 530-600), `src/game/SequelContinuity.inc` (lines 60-120), `src/game/SequelCircle.inc` (lines 90-110),
  `src/game/ConversationWalkLe1.inc`.
- [docs/systems/conversations-world.md](../../systems/conversations-world.md) "Keys" and each section's key list;
  [the coordinator's lanes](../workstreams/paused/coordinator-lanes.md) "Waiting on the owner".

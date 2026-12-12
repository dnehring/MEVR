---
type: System
title: First-person dialogue - architecture and where each behaviour lives
description: The modules of first-person conversations on the three games - the shared core, ME1's module, the sequels' one module with a reader per game, the engine hooks, the host's hold and the renderer seams - how a frame flows through them, and which file holds each behaviour a tuner changes.
tags: [conversations, first-person, architecture, code-map]
status: living
timestamp: 2026-12-01T18:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-01T18:30:00Z }
---

# The shape

```
            core/vr (pure rules, unit-tested; namespace cw = mevr::vr::conversation_world)
   ConversationWorld  SceneContinuity  StageOnce  WalkGuard  ConversationExit  SceneTrailRing  core/ik/Inertial
                 |                                      |
   game/ConversationWorld (ME1)                game/SequelConversationWorld (ME2 + ME3, one module)
     + ConversationContinuityLe1.inc             + a reader per game at the top of the .cpp
     + ConversationWalkLe1.inc                     (ME2 BioConversation, ME3 BioConversationController)
     ConversationFlow, AuthoredMoment,           + SequelLook.inc, SequelConversationUi.inc, SequelCircle.inc,
     ConversationExit, AiWalk, SceneWaits          SequelWalk.inc, SequelContinuity.inc
                 \                                      /
        game/ConversationWalk (the walk's traces, triggers, audit; all three)   game/SceneLighting (sequels)
        engine/ConversationHooks (withhold placements at the source)   engine/ScenePose (+ BonePose's UpdateSkelPose hook)
                                    |
        host: plugin/ConversationWorld (HostServices v33 setConversationWorld), plugin/WorldUi (the hold),
              plugin/ConversationUi (subtitle and wheel quads), plugin/CineScreen (the 3D screen otherwise)
                                    |
        Halcyon's renderers: MevrBridge::ConversationInWorld (LE1, xr_session.cpp + head_aim.cpp),
                             MevrSeams::ConversationInWorld / WorldViewHoldBegin / WorldViewHeld (LE2, LE3)
```

- **The rules are in the core** and are pure functions over plain data (places, yaws, lines, flags): unit tests in
  `tests/` (WalkGuardTests, StageOnceTests, SceneTrailRingTests, the conversation-world tests). A tuning change to a rule
  goes there and reaches the three games.
- **The adapters know their game**: where the pawn, the drawn eyes, the circle and the people are; when the stick walks; how
  to read the live conversation (speaker, listener, entry, reply list, stage nodes); how to write a place or facing
  (`Actor.SetLocation`, `SetRotation`, `BioSetDesiredRotation`, `PushMoveToPoint`). Every engine field and function goes
  through `src/ue3/` with a row in `engine/ReflectCheck` (a failed lookup stands the feature down with a log line).
- **The host holds the view**: the mod sends its word every tick (trusted 1.5 s, up to 10 s through a game-thread stall:
  `cw::StillFresh`); the host swaps the player's place into the player camera's POV around the main view's build, keeps the
  world in stereo instead of the cinematic presentation, hides Shepard's head, and puts the conversation movie's subtitle and
  wheel on quads. Host changes need the game closed and a redeploy; the mod hot-reloads.

# A held conversation's tick (the order matters)

1. The game ticks the conversation (its director stages people, starts lines, cuts the camera).
2. `engine/ConversationHooks` withholds the stage's placements of the kept people at the source (`worldStaySource`); the
   adapter records the stage's ask (`Kept::wantAt`) for stage once.
3. In the `Camera.UpdateCamera` post-handler (the last thing before the frame is drawn): keep-in-place undoes jumps of 0.3-6 m,
   stage once judges each ask (`cw::JudgeRestage`), the facing rule steps (`cw::StepSceneFacing`, `cw::StepAttention`), the
   circle and squad walks advance, the near plane is written back, the live audit samples (`cw::JudgeMotion`).
4. `engine/BonePose`'s UpdateSkelPose hook runs `scene_pose::AfterPose` per person: pop blend, root lock, walk-in hold
   (`core/ik/Inertial`; the face's bones keep the animation's own transforms so lip sync never lags).
5. The host draws the world from the player's drawn eyes; arm IK and the body under the player keep running
   (`view_anchor::Hold`).

# Where each behaviour lives

| behaviour | core | ME1 | sequels |
|---|---|---|---|
| Mode, menu, set pieces to the 3D screen | `cw::ParseMode`, `cw::IsSetPiece`, `cw::NoPlaceForPlayer` (generated tables) | `game/ConversationWorld` `LoadSettings` | `SequelConversationWorld.cpp` settings, presence table |
| The opening (accept, cut, start place) | `cw::DecideOpening` | `ConversationWorld.cpp` | `.cpp` (`worldStartPlace`) |
| People kept in place | `cw::Insists` | keep-in-place in `ConversationWorld.cpp` | `.cpp` + `engine/ConversationHooks` |
| Who looks at whom | `cw::RoleOf`, `AttendAs`, `EyesStandIn` | `ConversationWorld.cpp` (`RoleLook`, `StepEyes`) | `SequelLook.inc` + `SequelContinuity.inc` (`RoleLookStep`), `SequelConversationWorld.cpp` (`EyesStep`) |
| Facing and re-face for the player | `SceneContinuity`: `StepSceneFacing`, `JudgeCameraCheat`, `StepAttention`, `MayReface` | `ConversationContinuityLe1.inc` | `SequelContinuity.inc` |
| Pose pops (blend, root lock, walk-in) | `core/ik/Inertial` | `engine/ScenePose` via `ConversationContinuityLe1.inc` | `engine/ScenePose` via `SequelContinuity.inc` |
| Stage once | `StageOnce`: `SpaceOf`, `JudgeRestage`, `FacingForAnotherPlace`, `WalkPassesPlayer` | none (ME1 has no re-stage onto another node) | `SequelContinuity.inc` (`StageOnceStep`) |
| Place glide (ME1's small repeated moves) | `StepPlaceGlide`, `InViewCone` | `ConversationContinuityLe1.inc` | n/a |
| The circle, formation, squad | `MakeFormation`, `SeeEachOther`, `AssignSpots`, `JoinCirclePlace`, `ArcSeats`, `SquadSeats` | `ConversationWorld.cpp`, `AiWalk` | `SequelCircle.inc` |
| People walking to marks | `WalkWorthIt`, `AiEnableDeficit` | `ConversationWorld.cpp` (`PushMoveToPoint`, gesture mode) | `SequelCircle.inc` (walkers of kind `restage`) |
| The player's stick walk | `DecideWalk`, `StepPlayer`, `KeepClear`, `FollowSceneWalk`; `WalkGuard` (`GuardStep`, `DropAlong`, `KeepClearAtEyes`, `JudgeWalkStretch`) | `ConversationWalkLe1.inc` | `SequelWalk.inc` |
| Traces, triggers, the walk's audit | | `game/ConversationWalk` | `game/ConversationWalk` |
| Moments (scripted walks of Shepard) | | `AuthoredMoment`, `SceneWaits` | `.cpp` (`worldMoments`) |
| People leaving | `ConversationExit` | `game/ConversationExit` | `game/ConversationExit`, called from the `.cpp` (EXIT2, EXIT3) |
| Flowing walk-up chains as barks | `cw::FlowEntries` (generated) | `ConversationFlow` | not ported |
| Per-shot lighting off | | n/a | `game/SceneLighting` |
| Near plane kept off the view | | `ConversationWorld.cpp` (`worldNearPlane`) | `.cpp` |
| Held height on foot | | host floor lock (`HEIGHT1`) | host floor lock |
| Seats (a scene's sit or crouch) | `StepSeatPlace`, `SeatAtScenePlace` | `StepSeat` (a game seat sets the eye) | `StepSeatTick`, `SeatPlaceTick`, `SeatToScenePlace` |
| The live audit and summary | `JudgeMotion`, `WalkStats` | `StepAudit` | `AuditStep` |
| The report's trail and the ring of the last 50 | `SceneTrailRing` | not wired (ME1's records carry the motion fields) | `.cpp`, `SequelContinuity.inc` |

# ME1 against the sequels

- ME1's director keeps people on one node and teleports them onto marks at camera cuts; the sequels' director re-stages people
  onto other stage nodes at cuts and lines and starts each line's pose fresh (hence stage once and the root lock).
- ME1 reads `%LOCALAPPDATA%\MEVR\settings.ini` through `ini::` in `LoadSettings`; the sequels through
  `vr::settings_file` with `[Cinematics.LE2]` / `[Cinematics.LE3]` over `[Cinematics]`. Same key names, same words; a few
  defaults differ where the game forced it ([Settings](settings.md)).
- ME3 draws Shepard's eyes 0.3 m ahead of his pawn; its stunt actors have no pawn (their facing kept, their pose blended); its
  scans carry no stage nodes (stage once judged by the walk-in pop offline).
- Not on the sequels yet: ME1's flowing chains (`ConversationFlow`), a seated eye from `StepSeat` (ME1's Chora's Den seat
  only), a live audit for ME3's moments.

# Citations

- [docs/systems/conversations-world.md](../../systems/conversations-world.md) (each mechanism's long form and logs);
  `src/game/SequelConversationWorld.hpp` (the sequels' contract in its header); `src/core/vr/ConversationWorld.hpp`.
- research/59, research/69, research/le2-conversations-in-world.md (sections 21 continuity, 22 stage once, 23 the walk).

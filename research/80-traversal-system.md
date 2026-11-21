<!-- SPDX-License-Identifier: MIT -->
# 80. One traversal system: ladders, climbs, vaults, and the hands against the world

The owner, 2026-11-21: "For ladders we may need to make an actual physics/collision system. Similar to vaulting I assume. Ensure
that we maintain the build once/reuse."

Lane TRAV1, 2026-11-21: a census of every whole-body traversal move in the three games, a map of what already exists, and a design
for the owner to choose from. **Nothing a player sees changed.** The census comes from the game files through a new read-only mode
of the scanner (`--traversal-census`, section 1.1); the in-game check is section 7. Everything not measured is marked **[verify]**.
Written as an implementation guide: a later lane should be able to build section 4 from this note alone.

**In one paragraph:**

- **ME1 has no ladders.** Its traversal is **mount and fall**: 491 `BioMountFallVolume`s in 36 level packages (Feros, the
  finale's climb up the Presidium, the uncharted worlds' bases, Ilos); a tap of A at one climbs onto a ledge or drops off it
  (`SFXGameModeDefault.TryFallOrClimb`, native actives `BioActiveMount` / `BioActiveFall`). **The mod doesn't know these moves
  exist today**: on ME1 `traversal::Moving()` is always false, so the floor lock, the base body and arm IK treat a mount as
  standing still [verify what plays].
- **ME2 has no ladder class at all.** Its moves are the cover **vault** (9,036 slots) and **climb up** (2,301 slots), both built
  on ME2 (`game/Le2Traversal`); its few ladders are scripted scenes (a use plays a cutscene and teleports).
- **ME3 has real ladders**: 129 in the campaign (77 level packages, 2-15 m tall, median 5 m) and 15 in multiplayer, plus vaults
  (10,548 slots), climbs (4,186), gap jumps (319 jump nodes) and rolls. **Its ladder climb is not root motion**: after a short
  start animation the game moves the pawn itself, at its own speed, toward the top node (a "procedural move", PHYS_Flying), and
  a short end animation lifts him onto the landing. That middle stage is the seam a hand-over-hand climb can pace.
  **ME3 starts a climb by itself when the stick pushes into a ladder** (every `PlayerTick`), so in VR today walking into a
  ladder climbs it at the game's pace with no button [verify].
- **One system**: the moves grow `core/vr/Traversal` (a route, a grip, a pace); the hands against rungs, rails and ledges grow
  `core/ik/HandContact` (the same capsules and push-out, plus a pin); one game module drives them; each game keeps a small
  adapter for its names and calls. ME2's vault moves onto it unchanged.
- **The owner decides** how a ladder is climbed: **grip the ladder, then a short dip to the other end** (the owner's leaning,
  recommended as the default: the game's climb runs fast under the black so its end logic fires), hand over hand paced by the
  pull (recommended as the option), a grab that rides the game's climb, or a use under a dip. All four are one build behind
  `[Traversal] climb` (section 3.2.3). Also how it is mounted and left, the weapon, and how far the hands collide with the world
  (section 3.2, docs/trilogy-plan.md T56 and its questions).

## 1. The census

### 1.1 How to repeat it (no game run)

The scanner is `tools/conversation-scan` (C#, over Legendary Explorer's library; build it as its README says, into a private
folder). The new mode reads every package of a game (the base `CookedPCConsole` and every DLC's; not other languages, sound or
texture packages) and writes one JSONL file of game data: keep it out of git.

```powershell
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o <private>\scanner -p:LexDir=<LegendaryExplorer folder> `
    -p:BaseIntermediateOutputPath=<private>\obj\
<private>\scanner\conversation-scan.exe "<game>\ME1\BioGame" <private>\census-le1.jsonl --game LE1 --traversal-census --threads 6
<private>\scanner\conversation-scan.exe "<game>\ME2\BioGame" <private>\census-le2.jsonl --game LE2 --traversal-census --threads 6
<private>\scanner\conversation-scan.exe "<game>\ME3\BioGame" <private>\census-le3.jsonl --game LE3 --traversal-census --threads 6
```

It takes 9, 18 and 23 s. Records (`TraversalCensus.cs`'s header): `ladder` (each ladder node or volume: its place, whether it is
placed in a level or a prefab's archetype, its destination, the height and flat distance between them), `cover` (per package:
links, slots and the count of each true slot flag), `classes` (per package: exports whose class names a move), `named` (objects
named for a ladder or a climb, for scripted ladders), `defs` (the class definitions with a move's word in the name), `summary`
(totals). The console prints the totals. A package copied by a DLC (ME3's `DLC_METR_Patch01`) is counted twice in the totals;
the per-package numbers below keep the DLC's copy.

The script functions quoted in words below were read with the same scanner's `--script grep:<word> --only SFXGame.pcc` (game
code: it stays in the private folder, never in git).

### 1.2 The table

| Game | Move | Trigger | Classes and functions | Geometry it carries | How the pawn moves | Its end | How many |
|---|---|---|---|---|---|---|---|
| ME1 | **Mount** (climb onto a ledge) | a tap of A (`SFXGameModeDefault.TapAction`: `Used`, then `TryFallOrClimb`, then the vehicle, then `TryExitCover`) inside a mount volume near something mountable | `SFXGame.BioMountFallVolume` (`Enabled`, `AllowMount`, `AllowFall`; its `Touch`/`UnTouch` count `BioPawn.m_nBioInMountVolCount`); native: `BioPawn.m_bNearMountLocation`, `CanMount` (not flying, not zoomed), `BioArtPlaceableBehavior.CanBeMounted`; the move is the behaviour's active `BioActiveMount` | the volume's brush; the ledge itself is found natively [verify how] | an active (an animation) [verify root motion] | the active's end [verify] | 491 volumes in 36 packages (with the fall below): Feros `BIOA_FRE31`-`35` (FRE34 40), the finale `BIOA_END80_*` (END80_10 38), the uncharted worlds `BIOA_UNC*` (UNC31/81/90 34 each), Ilos `BIOA_LOS10`/`50` |
| ME1 | **Fall** (drop off a ledge) | the same tap, out of the combat stance | the same volume (`AllowFall`, `m_nBioInFallVolCount`); native `BioPawn.m_bBioFarFallAvailable`; the active `BioActiveFall` | the volume; the drop's landing natively [verify] | an active [verify] | [verify] | (in the 491) |
| ME1 | Cover moves | none: the cover builder flagged 1,626 slots `bCanMantle` and 607 each `bCanCoverSlip_*`/`bCanSwatTurn_*`, but ME1's script has no mantle, slip or swat-turn function (0 of 5,224) | - | - | - | - | n/a |
| ME1 | Ladders | none: no ladder function in `SFXGame`; the engine's `LadderVolume`/`Ladder`/`AutoLadder` classes exist and 0 are placed | - | - | - | - | 0 |
| ME2 | **Vault** (mantle over low cover, custom action 10) | ME2's A in cover (`TryClimbOrMantleCover`); **in VR the mod's double A** (`game/Le2Traversal`, the game's own `CanPerformMantle` admitting it out of cover for one call, then `SFXPlayerController.MantleCover`) and the step to the vault | `CoverLink` slots with `bCanMantle` and a `MantleTarget`; `MantleReachSpec` 14,686, `MantleMarker` 2,544; `BioCustomAction_CoverMantle` | the slot's place and direction (`GetSlotLocation`/`GetSlotRotation`), the target slot, the cover's top (a trace: 0.75 m at the fixture) | **root motion** in 1.1-1.5 m steps; actor collision off 0.40 s; physics none, then walking | `BodyStanceAnimEndNotification` → `EndCustomAction`; the stance blends out over 1.0 s | 9,036 slots in 202 packages (most: `BioD_N7VIQ1` 265) |
| ME2 | **Climb up** (onto high cover, custom action 9) | the same route, `CanPerformClimb`/`ClimbCover` | slots with `bCanClimbUp` | as the vault | root motion [verify: never seen] | as the vault | 2,301 slots in 97 packages; Freedom's Progress' warehouse `BioD_ProFre_500Warhouse` 8 (the spaceport has none) |
| ME2 | Ladders | **scripted**: a use plays a cutscene under a black screen and teleports (the Normandy crash site's maintenance shaft, `ANIMCUTSCENE_Crit03_JokerLadder1`: `SeqEvent_Used` → `BioSeqAct_BlackScreen` → `SeqAct_Teleport`) | level Kismet; ladder-named animations in the crash site (`BioD_Nor_CR3_*`), Arrival (`BioD_ArvLvl*`) and Lair of the Shadow Broker (`BioD_Exp1Lvl*`) | none (a matinee) | the matinee | the sequence's `Completed` | a handful (6 named sequences, 40 named animations) |
| ME2 | Cover slip, swat turn, roll | none (1 slot flagged for a slip, none for a swat turn; no roll exists, research/le2-traversal.md) | - | - | - | - | n/a |
| ME3 | **Ladder up** (custom action 46) | **(1) the stick pushed into it**: `BioPlayerController.PlayerTick` → `TickJumpDown` → `FindLadderNode` (native) and `DetectPressInto` (the stick's `MoveStickMag` ≥ 0.9, the stick's direction and the controller's facing each past `LadderAimDot`/`LadderFaceDot` toward the top), then `TryUseLadder`; **(2) sprinting into it** (`AutoUseFromStorm`: the camera within 45 degrees, 2.5 m flat); (3) a use of the node [verify]; (4) the mod's staged request (`mevr traversal ladder`, off) | `SFXGame.SFXNav_LadderNode` (`bTopNode`, `LadderDest`, `bDisabled`, `bBlocked`, `MaxJumpHeight`, `AnimInfo`; every node registers itself in **`BioWorldInfo.Ladders`**), `SFXLadderReachSpec` (`BlockingPawn`), `SFXCustomAction_ReachSpecMove` (`MovementPath`), `SFXCustomAction_LadderClimb*Base`, `SFXCustomAction_ProceduralMoveBase` | the bottom node, the top node (`LadderDest`) on the landing **1.45 m flat beyond the bottom** (median); the ladder's own face is between them [verify by a trace]; rungs: none in data (the ladder is a static mesh) | `OnUse` checks the pawn faces the top (dot > -0.5) and nobody stands within 1.25 collision radii (3.5 at the top), then starts the action; **Sync** (align the pawn) → **Start** (a body stance, root motion) → **Loop** (`RMM_Ignore`, physics `PHYS_Flying`, the pawn moved by the game toward the top node, `fLoopTimeout`) → **End** (within `fEndAnimDist` of the top: a body stance with root motion onto the landing) | `BodyStanceAnimEndNotification` → `EndThisCustomAction`; `StopCustomAction` sets walking physics back; `SFXGameModeDefault.TryExitLadder` interrupts (up: falls; down: stops) | **129 campaign ladders in 77 packages** (2 m 5, 3 m 16, 4 m 29, 5 m 35, 6 m 14, 7 m 4, 8 m 23, 9 m 2, 15 m 1); 15 in 5 multiplayer maps; 194 more nodes are prefab archetypes (`PREFAB_Ladders_2M`..`8M`) |
| ME3 | **Ladder down** (47) and **jump down** (30) | the same starts at a top node: down if the drop is over `MaxJumpHeight`, else a short jump down | as above | as above | as above (`SFXCameraMode_LadderDown` aims the camera along the path) | as above | (the same ladders' tops) |
| ME3 | **Vault** (31, 32), **climb up** (33) | A at cover (`PressAction` → `TryCoverAction`), the sprint's early mantle (`TryEarlyMantle`); the mod's staged requests (off) | `SFXCustomAction_MantleOverCoverBase` (`MyMantleInfo`), `CanPerformMantleSlow` → `FindMantleDistance` → `VerifyLandingClear`; the Adept package's `SFXCustomAction_PlayerMantleUp` | the slot, the landing | root motion (start, loop, end stances) | its end notify | vault 10,548 slots in 221 packages; climb up 4,186 in 138 |
| ME3 | **Gap jump** (29 standing, 28 from a sprint) | A's first binding, `Exclusive TryStandingJump` (`FindJumpPoint`, native); `AutoUseFromStorm` | `SFXNav_JumpNode` 319 (51 packages), `SFXJumpReachSpec` 419; `BioPlayerController.CurrentPath` | the jump's two nodes | a custom action [verify] | [verify] | 319 nodes; **not in `Le3Traversal`'s kinds**: not a floor move today [verify] |
| ME3 | Roll, evade (54-57) | A sideways or back, the tap forward | `TryRoll`, `TryForwardRoll` | - | root motion | the action's end | **refused on foot in VR** (research/76 section 10.3) |
| ME3 | Cover slip, cover turn, swat turn | in the game's cover only | `CoverSlipReachSpec` 25,705, `CoverTurnReachSpec` 26,140, `SwatTurnReachSpec` 7,045 | - | - | - | n/a with no cover snap |
| ME3 | AI only | - | `SFXNav_LargeMantleNode` 595 and `LargeClimbNode` 395 (the Atlas mech's `TryAutoMantle`, a vehicle mode), `ClimbWallNode` 334, `JumpDownNode` 450, `LeapNode*` 40, `BoostReachSpec` 802 (each reached through `BioPawn.SpecialMoveTo_*`, which needs an AI controller) | - | - | - | n/a for the player [verify `JumpDownNode`] |

Related, not traversal: ME1's elevators (`TrySkipElevator`), the vehicles (T35), the powers that move the body (ME2's and ME3's
Charge, ME3's Nova: a whole-body move by a power, T44's).

### 1.3 Fixtures

| Game | Move | Fixture | How to reach it |
|---|---|---|---|
| ME1 | mount, fall | Feros (`BIOA_FRE34_00_DSG`: 40 volumes, e.g. `BioMountFallVolume_30` at (-16194, -13198, -3122)); the uncharted worlds' bases (`BIOA_UNC31_02_DSG` 34) | a career save at Feros (`python tools/save-dictionary.py`); else `tools/le1-save.py write` puts the career's quicksave at a volume's place (CLAUDE.md "From the career's own plot"), loaded by `conversation-launch.ps1 -Save`'s route; in the game `mevr instances SFXGame.BioMountFallVolume`, then `mevr findplayer pawn` and `mevr props 0` (the pawn's `m_nBioInMountVolCount`, `m_bNearMountLocation`, `m_bBioFarFallAvailable`) |
| ME2 | vault | Save 4, Freedom's Progress, `CoverLink_10` slot 0 | `tools\le2-halcyon-run\vault.ps1` (research/le2-traversal.md "The fixture") |
| ME2 | climb up | the same mission's warehouse, `BioD_ProFre_500Warhouse` (8 climb slots) | Save 4, then the mission's way to the warehouse (the owner's barrier, `CoverLink_5` slot 1, leads there) [verify streamed]; `mevr traversal slots` lists them once loaded |
| ME3 | ladder | the prologue on Earth `BioD_ProEar_200` (6.2 m and 4 m), Mars `BioD_ProMar_240ExteriorWalk` (8.5 m, 4.5 m) and `_710Chase` (6.1 m, 4 m), the Citadel `BioA_CitHub_000BSP` (three of 8 m) | John_12's `Save_0090` (the Citadel docks) is the only campaign save on this machine; section 7 says what it reaches. A save at Mars or the prologue is wanted (T05's fixtures) |
| ME3 | vault, climb, roll | research/le3-combat-fixtures.md | as there |

## 2. What exists, and what a ladder reuses

| Piece | Where | What it does today | What a ladder (or a mount) reuses | What it lacks |
|---|---|---|---|---|
| The traversal rules | `core/vr/Traversal` (unit-tested, `tests/TraversalTests.cpp`) | `Kind` (None, Vault, ClimbUp, LadderUp, LadderDown, JumpDown, Evade, Ladder), `PressTracker` and `Judge` (the double A), `ActionLifecycle` (requested, started, ended, interrupted, unclassified), `MoveRecord` (the pawn's and camera's path per move), `LevelView`, `AuthoredYaw`, `Presentation`, `MaskAmount` (vignette, blink), the `Cue`, `StepWalk` (the step to the vault) | all of it: a ladder is another `Kind` through the same lifecycle, record, mask, cue and presentation | a route (bottom, top, the face, rungs), a grip, a pace; `Kind`s for ME1's mount and fall and ME3's gap jump |
| ME2's vault | `game/Le2Traversal.cpp` (1,682 lines) | the slot finder (`RefreshSlots` over `WorldInfo.CoverList`), the game's own admission with one-call writes (`GameAdmits`, `CallWithOneCallWrites`), the commit (`CallMove`), the move's observer and report, the step's stick (`WriteStepStick`), the cue | the pattern: find targets, ask the game, call the game's move, observe it, hand back | it is a whole module, not an adapter: section 3.5 splits it |
| ME3's adapter | `game/Le3Traversal.cpp` | staged requests (ladder through `FindLadderNode`/`CanUseLadder`/`TryUseLadder`, vault, climb, evade), off by default; **observes native starts too** (`gRequested = "native"`); the roll refused; the level/yaw presentation | the ladder's start, observation and end | no route geometry, no grip, no pace; the gap jump (28, 29) not in `KindOf` |
| The cue | `plugin/TraversalCue` (every host; HostServices v40) | "Vault", "Climb up", "Use ladder" labels at a world point, the blink | the ladder's label at the bottom or top node | an arrow along the ladder [the owner's look] |
| The floor lock's hold | `core/vr/FloorLock` `MoveHold`, `PawnSample::traversalMove` | the eye rides the game's camera plus a constant through a move and joins the player's floor once the camera settles | the climb's start and end stances (root motion steps); the loop is smooth | nothing for ME3 (its sample asks `Le3Traversal`); **ME1 never sets it** (no ME1 adapter) |
| The base body | `game/BodyBase` `TraversalBody()`, `engine/BonePose` `Leg::floorZ` | through `traversal::FloorMoving()` the body is the player's base pose, the legs tucked toward the pawn's floor, arm IK first person | the whole climb | the legs on rungs (below) |
| The stepping legs | `core/ik/Stepping` (research/79), `game/BodyBase`'s floor callback `si.floor` | planted feet that step, on a floor given by a trace | **a ladder's rungs as the floor** (the callback returns the nearest rung under the foot instead of a trace) | the ladder's plane (the feet step up the face, not forward) |
| Hand contact | `core/ik/HandContact` (`Capsule`, `PushOut`, `PressAmplitude`), `game/HandContact`, `engine/BonePose` `ApplyContact` | people near the player as capsules from their bones; each hand's goal pushed out of them before the arm is solved; a click and a hum | **rungs and rails are capsules**: the same `PushOut` keeps the hands on the ladder's face; the same haptics | a pin (a hand that holds a rung stays there), world sources (a ladder, a cover top), traced geometry |
| The floor traces | `game/BodyBase` `TraceFloor` (STEP2's fix: a trace that begins inside a mesh answers its own start, so no floor), and 16 more modules each with their own `Engine.Actor.Trace` handle | a floor under a point | the ladder's face and the landing found by traces | **one shared world-trace helper** (17 copies of the same handle and call) |
| The seat rule's dip | `cw::StepSeatPlace` (core/vr/ConversationWorld), `game/TransitionFade`'s dips | one move under a dip, nothing while the game moves him | option (c)'s dip at each end | - |
| Scene actions | `core/vr/SceneAction`, `game/SceneAction` (research/75) | **the pattern "the game's move runs, the player's body does it"**: the game's matinee held while the player performs the gesture, then its logic completed at once | the climb's shape: the game's ladder action runs for its logic (start, collision, triggers, end), the player's hands do the climbing; ME2's scripted ladders can become a scene action of kind "climb" later | a ladder is not a matinee: it is paced, not held |
| Comfort | `game/Comfort`, `[Comfort] vignetteWhen = move` | the walking vignette; the step to the vault counts as walking (`traversal::Stepping()`) | the climb counts as moving | **its ladder rule reads `PHYS_Ladder` (9); ME3's climb is `PHYS_Flying` (4)**: the mod's own turn would turn the player on an ME3 ladder [verify] |
| The game's camera hold | `game/ViewLevel` (`in.ladder` from `PHYS_Ladder`) | level camera off on a ladder | - | the same `PHYS_Ladder` test misses ME3's ladders |

## 3. The design

### 3.1 The principles (the owner's rules this design keeps)

1. **The game's move runs; the player's body does it** (rule 33, research/76; the pattern of research/75). The game's own
   ladder, mantle or mount action starts, owns the pawn's collision, path, triggers and end, and ticks underneath. What the
   player sees is the base body under the head tracking, the hands on the controllers or on what they hold. Never move the
   pawn from hand IK or from a hit against scenery (research/le2-le3-vr-traversal.md); the pawn moves only by the game's move.
2. **Build once**: one core (`core/vr/Traversal` grown, `core/ik/HandContact` grown), one game module, a small adapter per game.
   No ladder-only copy of anything the vault already has.
3. **No head aim, only holsters draw, no cover snap, nothing on a menu button** (CLAUDE.md); a new gesture is the owner's choice
   (memory: ask before interaction designs): every option below is off or today's behaviour until a yes.
4. **One-handed, seated and assisted** must reach every route (research/le2-le3-vr-traversal.md: HL2VR's and Alyx's lesson).

### 3.2 The decisions, with options (the owner's; recommendation first)

**D1. How a ladder is climbed.** Four ways; every one judged against the owner's bar (2026-11-21, through the coordinator: "I'm
curious if we need to grip the ladder and then it would do the fade transition. It just needs to feel natural"). Their leaning,
(d), is worked out in full in section 3.2.1; the comparison and the shared pieces are 3.2.2 and 3.2.3.
- (d) **Grip the ladder, then a short dip from black to the other end** (recommended as the default; the owner's leaning).
  A hand closing on a rung or rail starts the game's own climb; the view dips to black at once, the game's climb runs under the
  black at a raised pace, and the view comes back at the other end with the player standing there, the body as on foot.
  Section 3.2.1.
- (a) **Hand over hand, paced by the pull** (recommended as the option for players who want to climb: the owner's first words,
  "an actual physics/collision system"). A grip on a rung
  starts the game's ladder action. Through its middle stage (the Loop: the game's own procedural move) the pawn's
  `Actor.CustomTimeDilation` is set each tick so that the height the game has climbed follows the height the player's held hand
  has pulled down: no pull, the pawn hangs still; a fast pull, up to `maxPace` (1.5) times the game's speed. The held hand is
  pinned to its rung (its drawn hand stays there in the world while the body rises), the free hand collides with the rungs
  and grabs the next; either hand alone climbs. The start and end stages (short, root motion) play at the game's speed under
  the floor lock's hold. **[verify] that the pawn's time dilation scales ME3's loop move** (its native move and its
  `DestTimeout` timer, both the pawn's) and holds at a near-zero value. A fallback seam if it doesn't: the Loop's destination
  moved along the path (riskier: it ends the loop early).
- (b) **Grab and ride.** A grip on the ladder starts the game's climb at its own speed; the base body rides it, the hands are
  free and collide with the rungs; letting go changes nothing. Cheaper (no pace), less physical.
- (c) **A use, under a dip.** The climb plays as today (the stick or A starts it), the view blinks at the start and the end
  (`[Traversal] mask = blink`), the body hidden below the shoulders during it.
- Whatever is chosen, (d)'s dip and (b)'s ride are the **assisted** options (seated, one hand busy, a player who doesn't want
  to climb): under (a) the left stick pushed up or down on a ladder rides at the game's speed.
- D2-D6 below are written for (a) and (b); under (d) the grab zone, the end, letting go, the weapon and comfort are 3.2.1's.

#### 3.2.1 Option (d) in full: grip, then a dip to the other end

1. **Where the grab zone is.** The route (3.3) gives the ladder's face: a vertical rectangle `width` (0.45 m) wide from the bottom
   floor to the top floor, `faceDistance` out from the bottom node toward the top, plus its rungs and two rails as capsules (rungs
   2 cm radius every `rungSpacing`, rails 2.5 cm). **From below** the zone is the face from 0.3 m to 2.2 m over the floor the
   player stands on (what a standing or seated arm reaches; seated play uses the calibration's reach, research/25 section 11), and
   0.10 m either side of the rails. **From the landing** it is the top 1.0 m of the face and the rails' tops (the hand reaches
   down or forward to the ladder's head; ME3's ladders have no grab bars in data: the rails' tops are the face's top edge
   [verify the meshes]). A hand counts when its palm (HandContact's palm point) is within `grabM` (0.08 m) of a rung or rail
   capsule and the pawn is within `climbReachM` (1.0 m flat) of the approach node.
2. **What the hand feels and sees.** Entering the zone: a light tick and the rung under the palm drawn as the hand's contact
   (HandContact's capsules: the drawn hand stops on the rung, it doesn't pass through). The grip closing (the grip's edge with
   scene actions' hysteresis 0.6/0.35): a firm click; the drawn hand closes on the rung (the fingers module's grip curl, the
   hand pinned to the rung for the 0.15 s before black). A refusal (the game said no: blocked, someone on it, facing away):
   two short buzzes and the cue says why ("Someone is on the ladder", "Face the ladder"). The cue (`plugin/TraversalCue`'s
   "Use ladder" row) shows over the ladder when the player is within 1.5 m, as the vault's does.
3. **Which end it takes you to.** The other end of the pair the game chooses: `FindLadderNode` returns the approach reach spec
   whose `Start` is the node at the pawn (the bottom from below, the top from the landing), and `OnUse` picks up (46), down (47)
   or the short jump down (30). The mod never chooses a destination: the grab only says "now"; the game's node says where.
   Chained ladders (a ladder to a platform, then another) are separate pairs, one grab each.
4. **What the game's own climb does under the dip.** In order: the grab → `TryUseLadder(node)` (its `CanUseLadder`, the node's
   `SeqEvent_Used` for Kismet, `OnUse`'s checks and the action's start) → the dip's fade out (`fadeS` 0.15 s, the existing
   `TransitionFade`) → the game's stages Sync, Start, Loop and End all play, the pawn moving along the path by the game's move
   (so every touch volume on the ladder fires, the reach spec's `BlockingPawn` is set and cleared, AI waits as it does for any
   climb) → `BodyStanceAnimEndNotification` → `EndThisCustomAction`, walking physics back → the floor lock's hold releases once
   the camera settles → the fade in. **The black is short because the game's climb runs fast under it:** the pawn's
   `Actor.CustomTimeDilation` = `dipPace` (6) from the fade out to the action's end (journalled, put back at the end, on a load,
   in `Shutdown`), so a 5 m ladder's black is about 0.5-0.8 s [verify the climb's speed and that dilation scales every stage,
   section 4 step 2]. The black has a cap (`dipMaxS` 2.5 s): past it the view comes back wherever the pawn is (on the ladder,
   the base body on it). **If dilation does not pace the climb**, the black would last the game's whole climb (seconds:
   [verify]); then (d) waits for another seam, or is shipped with the cap and the rest of the climb shown under the vignette.
5. **The body there, as on foot.** At the fade in the floor lock solves fresh from the landing's floor (the player's own eye
   height), the base body stands under the view, the hands are on the controllers, the head's yaw is the player's (the pawn's
   facing after the climb only turns the body). Nothing of the climb is seen; the arrival is a place, like a seat (Q2 (a)'s rule).
6. **When the climb stops before the end.** The game's action can be interrupted under the black (a knockdown, a Kismet that takes
   control, a cinematic a touch volume starts, `TryExitLadder` by the game): the observer's `Interrupted` phase fades the view in
   at once and leaves the game's state as it is (going up, the game's interruption makes him fall: he lands where the game puts
   him; a cinematic takes the view by its own rule, T49/T15). A ladder whose top is blocked when the grab comes is refused before
   any black (2). The census found no ladder with a node between its ends: no level stops mid-ladder by design.
7. **Combat.** Allowed (recommended): the game's own climb is exposed too, and ours is shorter; ME3 puts ladders in combat levels
   (`BioD_Lev003_*`, `BioD_Gth001_*`), so refusing would block the way. The alternative is a refusal while a hostile is aware of
   the player within 20 m (the cue: "Not in combat"). Damage under the black still lands (the game's); the hit's haptic still plays.
8. **The weapon.** The hand that grabs must be empty: with the gun in the right grip, the left hand grabs. At the grab the game's
   holster puts the gun away (only holsters draw: drawn again at the landing by a holster grab).
9. **Down.** From the landing the same grab at the ladder's head: the game's ladder down (47) under the dip, or its short jump down
   (30) when the drop is under `MaxJumpHeight` (no difference to the player: a dip to the bottom).
10. **Seated and one-handed.** The same grab (the seated reach); no other input needed.

#### 3.2.2 The four ways against "feels natural" and comfort

| | (d) grip, dip | (a) hand over hand | (b) grab and ride | (c) use under a dip |
|---|---|---|---|---|
| Feels natural | a real grab of the real rung, then a cut, as Alyx's teleport is a cut; the climb itself is skipped | the most physical: the body rises as the arms pull (Alyx's, HL2VR's ladders) | a grab, then being carried: the arms do nothing while the body rises, which reads as an escalator | a button: no hand at all |
| Comfort | the best: no motion is seen; a dip of about half a second | good when the motion is the player's own pull (no vection without effort); arm fatigue on 8-15 m ladders | the weakest: seconds of vertical motion the player didn't make | as (d), but with no grab |
| One hand, seated | yes | yes (one hand climbs; seated arms reach the rungs) | yes | yes |
| What it needs that isn't there | the grab, the pace seam for a short black | the grab, the pins, the pace seam as a controller, the rungs' spacing | the grab | nothing |
| Risk | the pace seam [verify]; a long black without it | the pace seam's precision (the drawn hand slips against the rung); fatigue | low | low |

**Recommendation:** (d) as the default (the owner's leaning, the most comfortable, and natural where it counts: the hand closes on
the ladder), (a) as the option for players who want to climb (`[Traversal] climb = paced`), (b) only as (a)'s assisted ride.

#### 3.2.3 One build, four settings

The four are one system; a switch between them is `[Traversal] climb = dip | paced | ride | use`, not a rewrite:

| Piece | (d) | (a) | (b) | (c) |
|---|---|---|---|---|
| the route (face, rungs, rails), the grab zone, the rung capsules in HandContact | yes | yes | yes | - |
| the grab (`ClimbHands`' grab edge), its tick, click and refusal buzz | yes | yes | yes | - |
| the start through `TryUseLadder`, the refusal's reason | yes | yes | yes | the game's own start |
| the lifecycle and stage observer, `MoveRecord`, the floor lock's hold, the base body | yes | yes | yes | yes |
| the pace seam (`Adapter::SetPace`) | a constant (`dipPace`) | `ClimbPace` from the pull | 1 | 1 |
| the pins (a held hand stays on its rung) | 0.15 s before black | the whole climb | the grab only | - |
| the mask | the dip (`TransitionFade`) | the vignette as moving | the vignette | the blink |
| the cue | "Use ladder" | "Use ladder" | "Use ladder" | "Use ladder" |

So the build order (section 4) builds (d)'s pieces first and (a) adds only `ClimbPace`'s controller and the long pin.

**D2. Getting on.**
- (a) **A grip on a rung within reach** (the palm within `grabM` 0.08 m of a rung, the ladder within 1.0 m), or the assisted
  stick into it (recommended). The game's own walk-in (`TickJumpDown`) and sprint-in (`AutoUseFromStorm`) are answered "no" in
  VR on foot (their `DetectPressInto` and `AutoUseFromStorm` through `engine/call_function` answer handlers, as the roll's is),
  so walking past a ladder never climbs it by accident; the assisted stick is ours.
- (b) The double A at the ladder (the vault's press), as today's staged request.
- (c) The game's own walk-in kept as the only start (today's behaviour, [verify]).

**D3. The top and the bottom.**
- (a) **The game's end stage** (its root-motion lift onto the landing) plays at the game's speed once the loop is within its
  end distance, under the floor lock's hold and the vignette (recommended: the landing's collision and triggers are the game's).
- (b) The same with a blink (`mask = blink`).
- Getting off at the bottom of a climb down: the game's own end (ladder down, 47). A short top (the drop under `MaxJumpHeight`)
  is the game's jump down (30): played as is, masked by the blink.

**D4. Letting go mid-ladder.**
- (a) **The pawn hangs where he is** until a hand grips again (pace 0), recommended; after `hangS` (8 s) with no grip the
  assisted ride takes him the rest of the way he was going (never a fall the player didn't ask for).
- (b) The game's own let-go: `TryExitLadder` (going up he falls, going down he stops), after both grips are released for 0.5 s.
- (c) Nothing special: the ride continues at the game's speed.

**D5. The weapon on a ladder.**
- (a) **Put away at the grip that mounts** (the game's holster, the rule "only holsters draw" brings it back at the top by a
  holster grab), recommended. The game's ladder action itself may already put it away [verify].
- (b) Kept in the hand: that hand can't climb; the other climbs alone, at half the pace cap.
- No shooting on a ladder either way (the game's custom action refuses firing [verify]).

**D6. Comfort.**
- (a) **The climb counts as moving** for `[Comfort] vignetteWhen = move` (the step to the vault's rule), the start and end
  stages under the floor lock's hold, nothing else (recommended): a paced climb is the player's own motion, the comfort case
  that VR ladders are known for (Alyx, HL2VR).
- (b) The vignette always on during the climb.
- (c) The blink at both ends (D3 (b)).

**D7. The hands against the world.**
- (a) **Shaped colliders only** (recommended first): people (today), ladder rungs and rails (from the route), a vault's cover
  top edge (from the slot and its `CoverTop` trace), all capsules in the same `PushOut`. Cheap and exact where the game knows
  the shape.
- (b) Plus **traced world geometry** around each hand (a swept box trace of the hand's radius from the shoulder to the hand's
  goal, `Engine.Actor.Trace` with an extent), behind a key, after its cost is measured: walls, crates and doors stop the drawn
  hand too (the controller goes on, as with people).
- (c) People only (today).

**D8. The vault with the hands** (ME2 today, ME3's vault and ME1's mount later).
- (a) **The double A stays; a two-handed brace is an extra commit** (recommended): both palms on the cover top (within 0.10 m of
  its edge capsule, pressed down) start the same vault; the move itself unpaced (0.9 s).
- (b) The brace replaces the double A.
- (c) The double A only (today).

**D9. The legs on a ladder.**
- (a) **Tucked toward the pawn's floor** as through the vault (built: `Leg::floorZ`), recommended first.
- (b) **The feet on the rungs** by the stepping legs with the rungs as their floor (`core/ik/Stepping`'s floor callback), a later
  step.
- (c) Hidden below the shoulders.

**D10. ME1's mount and fall.**
- (a) **Observe the game's own A tap** (today's input: it already works in VR [verify]) through an ME1 adapter, so the floor lock
  holds, the base body rides and the cue shows "Climb up" or "Drop down" where the game would act (recommended first).
- (b) Also the hands: a brace on the ledge (D8's) commits a mount.
- (c) Nothing (today: the game moves the pawn under a solved floor every frame [verify what the player sees]).

**D11. ME3's gap jump** (A's first binding, a jump between two jump nodes).
- (a) **Observed as a traversal move** (a `Kind::GapJump`: the floor lock's hold and the base body through it), the game's A as
  the trigger (recommended).
- (b) Refused in VR on foot, as the roll is.

### 3.3 The shared core (game-independent, unit-testable)

All in MIT files, no engine types, tested in `mevr-tests`.

1. **`core/vr/Traversal` grows "moves of several kinds"**:
   - `Kind` gains `MountUp`, `DropDown` (ME1), `GapJump` (ME3); `Label` "Climb up", "Drop down", "Jump".
   - `struct Route` (world units): `kind`; `bottom`, `top` (`Vec3`); `faceNormal` (flat, pointing out of the ladder toward the
     climber), `faceDistance` (the face from the bottom node along the flat direction to the top, from a trace; 0 unknown);
     `width` (0.45 m default); `rungSpacing` (0.30 m default [verify against the meshes]); `firstRung` (0.25 m); a ledge's `edge`
     (two points) for vaults and mounts. `RungAt(route, i)` and `NearestRung(route, point)` give each rung's capsule.
   - `class ClimbHands` (per hand: `Free`, `Holding{rung, worldPoint, gripAtS}`; `Step(hands' palms, grips, triggers, route, now)`
     → which hand holds what, `grabbed`/`released` edges, and `pull`: the height the holding hands' controllers moved down along
     the ladder's up since the last tick (the larger of two holding hands; a hand pushed up climbs down).
   - `class ClimbPace` (`Step(pulledTotal, climbedTotal, dt, nativeSpeed, settings)` → the time dilation for the next tick:
     a position controller keeping `climbedTotal` on `pulledTotal`, clamped `0..maxPace`, `holdPace` (0.02) when nothing pulls;
     the assisted ride: 1).
   - `enum ClimbPhase { Approach, Mounting, Climbing, Hanging, TopOut, Done, Ended }` and `ClimbPhase Advance(...)` from the
     adapter's observed stage (Sync, Start, Loop, End) and the hands.
   - The tests: a pull of 0.3 m climbs 0.3 m; no pull holds; a hand released and another grabbed carries on with no jump; a
     push up descends; the pace never exceeds `maxPace`; the route's rungs and nearest rung; the phase table.
2. **`core/ik/HandContact` grows world sources and a pin** (one collision core, not a second one):
   - `Capsule::source` (`Person`, `Rung`, `Rail`, `Ledge`, `Traced`); `PushOut` unchanged (it already slides along any capsule);
     the rungs, rails and ledge edges are capsules the route gives (`RouteCapsules(route, near, radius)`).
   - `Pin` (per hand: a world point the drawn hand holds while a grip lasts): the writer places that hand's goal at the pin
     (the controller untouched, as with people); `PressAmplitude` reused for the hum while pulling.
   - Later (D7 (b)): `Swept(previousGoal, goal, hit)` turning a trace's hit into a stop point and a capsule for the next tick.
3. **`core/vr/FloorLock` `MoveHold`**: unchanged; a paced climb is one long move (held from the Start to the camera settling
   after the End).

### 3.4 The game side: one module and three adapters

- **`game/Traversal.cpp`** keeps the settings (`[Traversal]` grows `climb = dip | paced | ride | use` (today's behaviour is
  `use`, the default until the owner's yes), `dipPace` 6, `dipMaxS` 2.5, `climbReachM` 1.0, `climbMount = grip | doubleA | game`,
  `climbLetGo = hang | fall | ride`, `climbWeapon = holster | keep`, `climbCombat = 1`, `maxPace`, `rungSpacingM`, `grabM`,
  `worldHands = 0`),
  the one command surface (`mevr traversal ...` grows `ladders`, `route`, `climb`, `grip left|right`, `pull <m>`), and the shared
  move driver that turns the core's decisions into calls through the adapter.
- **One adapter interface** (a `struct Adapter` of function pointers filled by each game's `.inc`, the way `SceneActionSequel.inc`
  fills scene actions):
  - `Targets(pawn) -> vector<Target>`: what the game offers near the pawn (ME2's slots, ME3's ladders from
    `BioWorldInfo.Ladders` and its slots, ME1's mount volumes the pawn is in);
  - `Admits(target) -> optional<bool>`: the game's own admission (ME2 `CanPerformMantle`/`CanPerformClimb` with its one-call
    writes; ME3 `CanUseLadder`, `CanPerformClimb`; ME1 `CanMount` and the pawn's `m_bNearMountLocation`/`m_bBioFarFallAvailable`);
  - `Commit(target)`: the game's own move (ME2 `MantleCover`/`ClimbCover`; ME3 `TryUseLadder`, `MantleCover`, `ClimbCover`; ME1
    `TryFallOrClimb`);
  - `Observe(pawn) -> {kind, stage, action}`: the current custom action or active and, for a procedural move, its stage
    (ME3's `MoveStage`: Sync 0, Start 1, Loop 2, End 3);
  - `SetPace(pawn, dilation)` and `RestorePace(pawn)`: `Actor.CustomTimeDilation`, journalled (`write_journal::Wrote
    ("Traversal.pace", ...)`), put back at the move's end, on a load and in `Shutdown`;
  - `Route(target) -> Route`: the geometry (ME3 from the two nodes plus a face trace; ME2 and ME1 a ledge from the slot or the
    volume plus `CoverTop`).
- **Per game** (each a `.inc` beside the module, names in `engine/GameAdapter.hpp`):
  - `game/Le1Traversal.inc` (new): the mount and fall (`SFXGame.BioMountFallVolume`, the pawn's counters and flags,
    `SFXGameModeDefault.TryFallOrClimb`, the behaviour's `BioActiveMount`/`BioActiveFall` observed through
    `m_oBehavior`'s active [verify the field]). First step: observation only (D10 (a)).
  - `game/Le2Traversal` (today's file, shrunk to its adapter: the slot finder, `GameAdmits` with its one-call writes, `CallMove`,
    the custom action ids 9 and 10).
  - `game/Le3Traversal` (today's file, shrunk likewise; gains `BioWorldInfo.Ladders`, the `MoveStage` read, 28 and 29 in
    `KindOf`, the answer handlers that refuse the walk-in and sprint-in starts under D2 (a)).
- **Hands**: `game/HandContact::Fill` takes the traversal module's capsules and pins beside the people (`Request::contact` gains
  `pins`); `engine/BonePose` `ApplyContact` places a pinned hand before the push-out.
- **The shared world trace**: `game/WorldTrace` (`Floor(at)`, `Along(from, to, extent)`, the inside-a-mesh rule of STEP2), one
  `Engine.Actor.Trace` handle with its ReflectCheck rows; new code uses it, the 17 old copies move to it when touched.

### 3.5 ME2's vault on the core, unchanged

1. Move, without changing a line of behaviour, `Le2Traversal.cpp`'s shared parts into `game/Traversal.cpp`: the camera-update
   sample and `MoveRecord`, the move report, the press handling, the step (`StepWalk` driving `WriteStepStick` through
   `Adapter::Stick`), the cue publication. What stays in ME2's file: the names, `RefreshSlots`, `GameAdmits`, `CallMove`,
   `OnTryClimbOrMantle`, the action ids, ME2's one-call writes. (The ledger's Forks 4 steps 2-3.)
2. Put ME2's observer on `ActionLifecycle` (ME3's already is).
3. **The check:** `tools\le2-halcyon-run\vault.ps1 -Runs 3 -Mode tap` before and after, the same build otherwise: three vaults
   each time, the same custom action 10 FromCombat 0.90-0.92 s, the pawn 2.44-2.45 m on and 1.12 m up, both wrists within 0.15 m
   in every tick, the floor lock's hold released 0.59-0.61 s after the move; `vault.ps1 -Holster` and the step from 1.2 m
   (`mevr traversal place CoverLink_5 1 1.2`) three of three. ME1's compiled code unchanged but for the new adapter's
   observation (shown by objects, as lanes do).

### 3.6 What the game depends on, and how each is kept

| The game needs | Kept by |
|---|---|
| its ladder action's admission (facing, nobody in the way, the reach spec free) | only the game's `CanUseLadder`/`TryUseLadder`/`OnUse` start it; a refused start is logged with the game's answer |
| the climb's path and collision (`PHYS_Flying` toward the top node; the start's alignment) | the pawn moves only by the game's move; the pace only scales its time |
| `SeqEvent_Used` on the node (`TryUseLadder` fires it: Kismet may wait on it) | the climb always starts through `TryUseLadder` |
| the end notify (`BodyStanceAnimEndNotification` → `EndThisCustomAction`), walking physics back | the AnimTree keeps ticking under the base body; the end stage plays at the game's speed |
| the loop's timeout (`DestTimeout`, a timer on the pawn) | dilated with the pawn [verify]; a hang longer than the timeout is ended by the assisted ride (D4 (a)'s `hangS` under it) |
| AI and squadmates who follow up the ladder (`SpecialMoveTo_LadderClimb`, the reach spec's `BlockingPawn`) | the player's pawn leaves the reach spec as the game's move does; a hang keeps it blocked: the squad waits [verify] |
| the camera (`SFXCameraMode_LadderDown`, the camera's pitch along the path going down) | Halcyon renders the head-tracked view; `[Traversal] view = level` and the floor lock's hold keep the view level and smooth |
| a save during a climb | the game's own (a paced climb is a slow climb) [verify] |
| ME1's mount and fall actives, their animations | observed only (D10 (a)) |
| ME2's mantle (root motion, `BodyStanceAnimEndNotification`) | unchanged (section 3.5) |

### 3.7 The ledger rows

- New row **"Traversal, ladders"**: ME1 n/a (no ladders; its mount and fall is the next row) · ME2 n/a (scripted ladders: scenes,
  T49/T54) · ME3 forked U today (`game/Le3Traversal`'s staged request) → shared once section 4 steps 1-6 land.
- New row **"Traversal, mount and fall"**: ME1 missing (native, unobserved) · ME2 n/a · ME3 n/a.
- **G59 Hand contact** grows "and the world's shaped colliders" (rungs, rails, ledges), shared.
- **Forks 4** gains steps 2-3 of section 3.5.
- `tools/parity-ledger.py --write` after the first code lands (a new module gate and a host list change regenerate its facts).

## 4. The build order (for a later lane, each step its own commit and check)

1. **The census in the game (one run per game, no code):** ME3 `mevr instances SFXGame.SFXNav_LadderNode`, `mevr props <n>`
   (`bTopNode`, `LadderDest`, `bDisabled`), the native `FindLadderNode` near one; ME1 `mevr instances SFXGame.BioMountFallVolume`
   and the pawn's counters at a volume; one native climb on ME3 and one mount on ME1 recorded with `mevr camera trace 10` and the
   log (what plays, how long, root motion or not, `MoveStage`'s times, the camera's path). Section 7 has what this lane reached.
2. **The pace seam, measured before anything is built:** on ME3, during one native climb, `mevr setprop` the pawn's
   `CustomTimeDilation` to 6 (option (d)'s dip), 0.5, 0.02 and 1, and record the pawn's height per tick (`mevr camera trace`):
   the climb must speed up, slow, hold and resume, and the end stage must still fire. If it doesn't, (d) ships with its cap and
   the vignette, (a) waits for another seam, and (b) is the first build.
3. **The core** (`core/vr/Traversal`: `Route`, `ClimbHands`, `ClimbPace`, `ClimbPhase`; `core/ik/HandContact`: sources, pins),
   unit-tested; nothing wired.
4. **The adapter interface and ME2 on it** (section 3.5), with its unchanged-vault check.
5. **ME3's ladders on it, option (d) first:** `BioWorldInfo.Ladders` as targets, the route from the two nodes plus a face trace,
   the grab zone and its haptics (3.2.1), the start, the stage read, the dip with `dipPace`, the floor lock's hold through the
   whole climb, the base body; then (a)'s `ClimbPace` and the long pins behind `climb = paced`; the
   `Comfort`/`ViewLevel` ladder tests read the adapter's "on a ladder" instead of `PHYS_Ladder` (ME3's is `PHYS_Flying`); every
   option behind its key and off (D1-D6 today: the game's own climb). Check: a scripted climb on the fake headset
   (`make-walk-recording.py`'s hands with a grip and a pull, a new `make-climb-recording.py`), the pawn's height against the
   pulled height per tick, both wrists on their rungs or controllers, one climb up and one down, a let-go, a blocked ladder.
6. **ME1's observer** (`game/Le1Traversal.inc`): the mount and fall observed, `PawnSample::traversalMove` set, the base body
   through them, the cue; ME1's compiled code otherwise unchanged.
7. **The world's shaped colliders** for the vault (the cover top edge), D8's brace behind its key.
8. **ME3's gap jump** observed (D11 (a)).
9. **Traced world geometry** (D7 (b)) behind `worldHands`, after a cost measurement (`tools/perf-probe.ps1`).
10. The headset (notes/headset-checklist.md lines for each).

## 5. [verify]

- ME1: what a mount and a fall play (an animation with root motion?), how far they move the pawn, how the ledge is found, and
  whether A's tap reaches `TryFallOrClimb` in VR (the pad's A is the game's on ME1; `[Hands] noCover` touches only cover).
- ME1: what the player sees through a mount today (the floor lock solving every frame from a pawn moved by root motion).
- ME2: the climb up (custom action 9) has never been seen; the warehouse's slots are its first fixture.
- ME3: `bTopNode` at runtime (the packages leave it out on most placed nodes: the census reads it set on 12 of 262); the ladder's
  face distance; the rung spacing of the ladder meshes; the loop's speed and timeout (the action's `fLoopTimeout`,
  `fEndAnimDist` defaults); whether the native walk-in climbs in VR today and whether `Le3Traversal` observes it (its native
  observation says it should); whether `CustomTimeDilation` paces the loop; whether the ladder action puts the weapon away;
  `SFXNav_JumpDownNode` player use; the gap jump's action and motion; Comfort's mod turn on an ME3 ladder.
- All: the comfort of a paced climb, the hands' pin (no snap at a grab), a one-handed climb, seated play, in the headset.

## 6. Owner questions

D1-D11 above; asked once in docs/trilogy-plan.md "Open owner questions" (T56), with the recommendations: D1 (d) by default and
(a) as the option (3.2.2), with 3.2.1's grab zone, end, interruption, combat (allowed) and weapon; for (a): D2 (a), D3 (a),
D4 (a), D5 (a), D6 (a), D7 (a) first, D8 (a), D9 (a) first, D10 (a), D11 (a). Today: nothing changes until a yes.

## 7. In the game

One ME3 stretch, fake headset, the build of main `4fe26838` with no code of this lane (none was needed: the probes are the
existing `mevr instances`, `mevr state` and `mevr traversal status`). Session `%LOCALAPPDATA%\MEVR\sessions\20261121-095654-234-LE3-trav1`:
`prep.ps1 -Game LE3 -RendererPreview`, `launch.ps1`, `load.ps1 -Save John_12_Vanguard_021024_46e6e39\Save_0090.pcsav`. As before,
`load.ps1` timed out on the docking conversation, but `game-watch.ps1 -UntilWorld` found the world drawn. Then `open BioP_ProMar`.
Restored with `verification: 0 differences`, and the lock was released.

- **The Citadel docks (Save_0090):** the loaded levels are `BioP_CitHub`, `BioA_CitHub`, `BioD_CitHub`, `BioD_CitHub_DLC`,
  `BioSnd_CitHub` and `BioA_CitHub_000Docking`. `BioA_CitHub_000BSP`, which holds the three 8 m hub ladders, is not among them.
  The probes found 0 `SFXNav_LadderNode`s, 0 `CoverLink`s and 0 `SFXNav_JumpNode`s.
- **Mars at its start (`open BioP_ProMar`):** game mode 8 (the shuttle's cinematic), with `BioD_ProMar_110Shuttle`,
  `_120Gatehouse`, `BioA_ProMar_100Surface` and `_110Road` loaded. There were 0 ladder nodes: `BioD_ProMar_240ExteriorWalk`
  streams in later in the mission. Reaching it needs the mission played to that point (a save there) or the level's own
  streaming, which this lane did not attempt.
- `mevr traversal status`: `{"adapter":"LE3","started":true,"requests":false,"phase":"idle",...,"note":"observer ready; requests
  off"}`. The adapter's ladder class and functions resolve at runtime.

So section 4 step 1 still needs an ME3 save at a ladder: the prologue on Earth (`BioD_ProEar_200`) or Mars' exterior walk. A new
game reaches the prologue's ladders within its first minutes. Until then, every ME3 ladder fact in section 1 comes from the
packages and the script, not from play.

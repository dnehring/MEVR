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
  (section 3.2, docs/trilogy-plan.md T57 and its questions).
- **ME3's first hours need the double A** (section 9, lane BETA4): by the levels' own navigation graph (`--nav-graph`) the
  prologue, Mars and Menae have 18 places only a vault (6) or a climb-up (12) crosses, besides 7 ladders (the grip), 6 gap
  jumps (ME3's own A) and 7 drops (walked off); ME3's double A is opt-in and never asks for a climb-up. Recommended: on by
  default as ME2's, with ME2's step and cue, once a lane adds the climb and B3's run-through passes. The Citadel has nothing.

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

D1-D11 above; asked once in docs/trilogy-plan.md "Open owner questions" (T57), with the recommendations: D1 (d) by default and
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

## 8. The build (lane TRV3, 2026-11-26): the one climb driver, ME3's ladders, ME1's mount and fall

The owner's decisions D1-D11 ("All recommendations", 2026-11-21) built on lane TRV2's core (its WIP commit `bf40e0ea`, brought
onto main as `a9c0f503` with one conflict resolved: `core/ik/HandContact`'s `Part` keeps main's `Gun` and `Wall` and adds `Rung`,
`Rail`, `Ledge`; TRV2's `Traced` is main's `Wall`). Every piece below is behind `[Traversal]` keys with the decided defaults.

### 8.1 Where each piece lives

| Piece | File | What it does |
|---|---|---|
| The rules (unit-tested) | `core/vr/Traversal` (TRV2's): `Kind` MountUp, DropDown, GapJump; `Climb` dip/paced/ride/use; `ClimbSettings`; `Route`, `LadderRoute`, `RungAt`, `RailAt`, `Segments`, `NearestSegment`, `InGrabZone`; `ClimbHands`; `ClimbPace`; `ClimbPhase`/`Advance`; `Dip` | the ladder's geometry from its two nodes, the hands' grab (hysteresis 0.6/0.35), the pull, the pace controller, the dip's opacity with its cap |
| Hand contact's world colliders (unit-tested) | `core/ik/HandContact`: `IsWorld`, `WorldCapsule` (rung 2 cm, rail 2.5 cm, ledge 4 cm), `Pin`/`PinnedWrist` | a rung is a capsule the same `PushOut` slides the drawn hand along |
| **The one climb driver** | `game/TraversalClimb.cpp/.hpp` (new) | over a per-game `climb::Adapter`: discovery, the route (floors and the face by `game/WorldTrace`), the hands from the controllers in the world (`engine::ToWorld(view_anchor::Current(), grip)`), the tick/click/refusal haptics, the game's start, the state machine Idle, Requested, Running, Settling, the pace (`setPace`), the dip as the traversal cue's `blink` (every host draws it: no host change), the "Use ladder" cue on the ladder's face, the rungs and rails for hand contact (`WorldSegments`), the console |
| The shared world trace | `game/WorldTrace` (TRV2's) | `Along`, `FloorZ`; a trace that starts inside a mesh is no hit |
| ME3's adapter | `game/Le3Traversal.cpp` ("The ladder adapter") | `nearest`/`all` from `BioWorldInfo.Ladders` (falls back to `FindLadderNode`), `guard` (the staged requests' guard without its "every control released" rule: a grip on a rung is a closing grip), `commit` (`CanUseLadder`, then `TryUseLadder(node)` with the lifecycle's request, so the node's `SeqEvent_Used` and `OnUse` run), `observe` (the lifecycle's phase and kind, `SFXCustomAction_ProceduralMoveBase.MoveStage`), `setPace`/`restorePace` (`Engine.Actor.CustomTimeDilation` on the pawn, journalled `Traversal.LE3.climbPace`, the game's own value put back at the end, in `Shutdown`, and only on the same pawn: `ue3::Kept`), the walk-in and sprint-in refusals; custom actions 28 and 29 are `Kind::GapJump` (D11 (a)) |
| ME1's adapter | `game/Le1Traversal.inc` (new; included by `game/Traversal.cpp` on LE1) | `BioPawn.m_oBehavior.m_oCurrentModalActive` IsA `BioActiveMount`/`BioActiveFall`: `traversal::Moving()`/`FloorMoving()` (the floor lock's hold, the base body, the features that wait out a move), each move logged with its time, rise and run; the cue "Climb up" at `Engine.Pawn.m_vBioMountLocation` while `m_bNearMountLocation`, "Drop down" ahead while `m_bBioFarFallAvailable`. Nothing is asked of the game: A's tap stays the game's |
| Hand contact | `game/HandContact.cpp` | the driver's rungs and rails as capsules beside the people, only where there are ladders (`engine::adapter::kLadders`, ME3) |
| Comfort | `game/Traversal.cpp` `Stepping()` | on ME3 a ridden or paced climb counts as walking for the vignette (D6 (a)); the dip shows nothing |
| Rows | `engine/ReflectCheck` `CheckTraversalSystem` | ME3's `BioWorldInfo.Ladders`, `MoveStage`, `bDisabled`, `LadderDest`, `CustomTimeDilation`, `TickJumpDown`, `AutoUseFromStorm`, `TryUseLadder`, `CanUseLadder`; ME1's modal active, the three Pawn fields, the two active classes |
| The check | `tools/le2-halcyon-run/ladder.ps1` | section 8.5 |

### 8.2 The settings

`[Traversal]` in `%LOCALAPPDATA%\MEVR\settings.ini` (the console overrides `climb` for the session): `climb = dip` (D1 (d);
`paced`, `ride`, `use` the other three; `use` is the old behaviour), `dipPace` 6, `dipMaxS` 2.5, `climbFadeS` 0.15, `climbReachM`
1.0, `grabM` 0.08, `rungSpacingM` 0.30 [verify the meshes], `firstRungM` 0.25, `ladderWidthM` 0.45, `ladderFaceM` 0.45 (when the
face trace finds nothing), `railAboveM` 1.0 (section 8.7), `maxPace` 1.5, `holdPace` 0.02, `hangS` 8, `climbLetGo = hang` (D4 (a)), `climbWalkIn` 0 (the game's
walk-in refused, D2 (a); 1 keeps it). The cue is the vault's `[Traversal] cue`. Nothing is appended to the file: the code's
defaults are the decisions.

### 8.3 What happens, tick by tick (ME3, `climb = dip`)

1. Idle, VR on foot, no menu or authored scene, a climb setting other than `use`: the nearest ladder node within 1.6 m (flat) at
   the pawn's level (`|node.z - pawn.z|` under 160 units) from `BioWorldInfo.Ladders`. A new ladder logs `traversal climb: a
   ladder near: <node> (ladder up|ladder down), N m tall (R rungs every 0.30 m), the face F m from the bottom node
   (traced|assumed) ...`.
2. Its rungs and rails within 2.5 m go to hand contact; the "Use ladder" cue stands on the face (1.5 m over the bottom floor
   from below, 0.2 m over the landing from the top) while the pawn is within 1.5 m of the approach node.
3. A palm (the grip pose) within `grabM` of a rung or rail inside the grab zone (from below 0.3-2.2 m over the floor; from the
   top the face's top metre) ticks (0.015 s at 0.3). The grip closing there clicks (0.03 s at 0.8) and asks the game:
   `CanUseLadder`, then `TryUseLadder`. A refusal buzzes twice and logs why.
4. The game's ladder action starts (46 up, 47 down, 30 the short jump down: the game picks; `traversal climb: the game's ladder
   up began X s after the grip (dip)`). The dip starts (0.15 s to black) and the pawn's time dilation goes to `dipPace`.
5. The action ends (its end notify or an interruption): the dilation goes back; Settling until the pawn walks again (no action,
   walking physics, movement not ignored), at most 1.5 s; then the dip fades back (an interruption fades back at once). The
   summary: `traversal climb: <node> ladder up (dip): H m climbed in T s, walking again (its end), pace 6.0, black B s`.
6. While a climb setting other than `use` holds in VR on foot, the game's walk-in (`BioPlayerController.TickJumpDown`, skipped
   whole: it does nothing else) and its sprint-in (`AutoUseFromStorm` answered false only with a ladder near, so its jump-point
   branch, the sprint's gap jump, still runs) stand down: walking into a ladder never climbs it.

`paced` (D1 (a)) adds `ClimbPace` in the loop stage (2): the held hand's controller going down is the pull (up a ladder; going
up is the pull down one), the dilation keeps the climbed height on the pulled height (at most `maxPace`, `holdPace` while
nothing pulls), and after `hangS` with no hand the climb rides on at 1 (never a fall unasked). **Not wired yet:** the pin (the
held hand's drawn palm kept on its rung by `PinnedWrist` in `engine/BonePose`): with an exact pace the room-fixed controller
rising with the body stays on the rung by itself; the pin only takes out the lag. `ride` is a grip, then the game's climb at its
own speed.

### 8.4 ME1 unchanged where it should be (compiled code)

The ME1 mod's objects of the final build compared section by section against the build before this lane's code (main plus
TRV2's core; code and data sections, debug sections and the COFF timestamp left out; the lane's `objcode.py`, in its
scratchpad). What differs: `game/Traversal.cpp` (the observer, the intended change), `engine/ReflectCheck` (the new ME1 rows),
`core/vr/Traversal.cpp` (`RailAbove` and `InGrabZone`'s rails above the landing: shared rules ME1 never calls), the new
`TraversalClimb.obj`, and `Mod.obj` by its build date strings only. `HandContact`, `Le3Traversal`, `Comfort`, `ViewLevel`,
`Player`, `BodyBase` and every other user of the changed headers are identical in code (`if constexpr (kLadders)` and the
LE3-only status keep them so). ME1's behaviour changes only by the observer (D10 (a)): during a mount or a fall `Moving()` is
true.

### 8.5 The check

`tools\le2-halcyon-run\ladder.ps1 -Holder <you> [-Ladder <n>] [-Modes ride,dip] [-Grip console|hand] [-WalkIn]`, with an ME3
renderer-preview stretch on Firebase Dagger (`me3-combat.ps1`, after Save 31): it lists the ladders (`mevr traversal climb
ladders`), puts Shepard 0.45 m before the foot of the lowest one over 1.5 m (`mevr setloc`), faces him to it (`Steer-Face`), then
per mode grips it (`mevr traversal climb grab`, or a replayed right controller on the nearest rung from `mevr traversal climb
reach` with its grip closing: `rat@X@Y@Z+grip`), polls `mevr traversal status` every 0.25 s into `status-*.jsonl`, traces the
camera (`mevr camera trace`), snapshots while black and after. Modes alternate up and down (it turns him back over the ladder for
the climb down). Console: `mevr traversal climb [status | dip | paced | ride | use | ini | grab [left|right] | route [withinM] |
reach | ladders]`.

### 8.6 In the game (fake headset, 2026-11-26)

Session `%LOCALAPPDATA%\MEVR\sessions\20261126-223750-391-LE3-ladders` (restore: `verification: 0 differences`, the lock released):
`prep.ps1 -Game LE3 -RendererPreview`, Save 31, `me3-combat.ps1` (Firebase Dagger's single-player copy, Cerberus firing, god on),
then `ladder.ps1`. The run's mod log is the session's `logs\LE3MEVR.log`.

- **The adapter resolves everything** (`traversal climb: LE3 adapter: ladders from BioWorldInfo.Ladders, move stage read, pace on,
  walk-in rule on, sprint-in rule on`). `BioWorldInfo.Ladders` lists the map's 4 nodes (two 3 m and 3.5 m ladders of
  `BioD_MPDish`, streamed into `BioP_SPDish`). The route of `SFXNav_LadderNode_4`: 3.01 m, 10 rungs, **the face traced 0.58 m from
  the bottom node** (the 0.45 m default was 13 cm short), the floors -349/-49 (the nodes stand 89 units over their floors: the
  fallback's 90 was right).
- **The pace seam works (research/81 section 4 step 2, the design's main [verify]).** The same ladder up, the game's own
  `SFXCustomAction_PlayerLadderClimbUp`: `ride` (dilation 1) **3.09 s**; `dip` (dilation 6) **0.53 s** and 0.55 s (5.8x). Down, the
  game picked its short `SFXCustomAction_JumpDown` (30: the drop is under `MaxJumpHeight`): `ride` 2.38 s, `dip` 0.36 s and 0.56 s.
  Every climb ended by the game's own end (`walking again (its end)`), the pawn on the other floor, no interruption, the
  dilation put back. At a normal frame rate **the black lasted 0.45 s up and 0.47 s down** (the fades 0.15 s each way on top);
  in a moment the fake headset ran at 8 fps the same climb took 1.61 s of black (13 frames): the dilation scales game time, so
  the black follows the frame rate. The cap (2.5 s) was never reached.
- **The whole hand path**: a replayed right controller put on rung 4 (1.45 m over the floor, `mevr traversal climb reach`'s
  point), its grip closing there: `entered` 1 (the tick), `grabs` 1 (the click), the game's climb up 0.55 s later at the top. From
  the landing the hand on the ladder's head (rung 9, at floor level, 1.82 m under the eyes) took the jump down: reachable only
  crouched or kneeling, so **the owner chose "Both" (2026-11-27): the rails also count 1.0 m above the landing** (`railAboveM`,
  `vr::traversal::RailAbove`; a grab only, never a collider). Section 8.7 has its run.
- **Refusals**, both by the game and both answered with the two buzzes: once `CanUseLadder` said no, and once `TryUseLadder`
  was accepted but `OnUse` started nothing, with a hostile trooper 0.3 m from Shepard at the ladder's foot (`OnUse` refuses
  anyone within 1.25 collision radii); the driver gave up after 0.6 s (`the game didn't start the climb ...`), the lifecycle's
  request cancelled.
- **The floor lock and the base body through the climb:** `floor lock: a traversal move began: the pawn's floor held 143.0 units
  below the game's camera`, released as the move ended; `body base: a traversal move: the base body through it, the legs tucked`.
- **Hand contact** took the ladder near as 12 capsules (10 rungs, 2 rails) beside a person's 18 (`mevr contact`: `30 capsules (12
  of a ladder's rungs and rails)`).
- **The walk-in rule**: `TickJumpDown` skipped every tick in VR on foot (about 90 a second at the game's rate) while the climb
  setting is not `use`. With `use` (the rule off) a scripted walk into the ladder's face did not start the game's climb either
  (the stick's short pushes from `Walk-To`): whether ME3's own walk-in climbs in VR stays [verify]; with the rule on it can't.
- Not seen: `paced` (the console's grab gave no pull; its one try met the trooper's refusal), the sprint-in refusal (no sprint
  run), the gap jump (no jump node on this map).
- Console requests stop while `slomo` is below 1 (the mod's console tick): a dip can't be slowed down for a snapshot that way.
  The snapshot 0.12 s after a grab shows the eyes going dark over the landing.

### 8.7 From the landing: the head and the rails above it (the owner's "Both", 2026-11-27)

From the top the ladder's head is at floor level (Firebase Dagger's rung 9: 0.05 m under the landing, 1.82 m under a standing
player's eyes) and this prefab has no rails above the landing. The owner chose both: the head (the face's top metre, as designed)
and the two rails continued `railAboveM` (1.0 m) above the landing (`vr::traversal::RailAbove`, only in `InGrabZone` from the
top; never in `Segments`, so hand contact never meets an invisible bar; `tests/TraversalTests.cpp` `TestClimbFromTop`).
`mevr traversal climb reach` prints the rails' points 0.8 m over the landing. Session
`%LOCALAPPDATA%\MEVR\sessions\20261127-062217-825-LE3-ladders2` (restore: 0 differences): `ladder.ps1 -Grip hand -Modes dip,dip`;
up by a hand on rung 4 (`ladder up (dip): 3.50 m climbed in 0.62 s ... black 0.53 s`), down by a hand on the right rail 0.80 m
over the landing, 0.97 m under the eyes (`jump down (dip): 3.02 m climbed in 0.58 s ... black 0.47 s`); `entered` 2, `grabs` 2,
`refusedGrabs` 0.

### 8.8 What is left (for the next lane)

1. `paced`: wire the pin (`hand_contact::Pin` per hand in `engine/BonePose` `Contact`, `PinnedWrist` before the push-out, the
   driver's held point in component space) and replay a pull (`make-walk-recording.py`'s `rat@` part moved down over a segment:
   a new plan part or a recording of its own); judge the pawn's height per tick against the pull.
2. ME2's vault onto `climb::Adapter` (section 3.5), `vault.ps1 -Runs 3` before and after, then a ledge collider and the brace (D8).
3. ME1's mount in a game: a level with mount volumes on foot (Feros `BIOA_FRE34`, the uncharted worlds' bases, the finale's
   `BIOA_END80_*`), the pawn put at a volume (`le1-mfv` places from the census, section 1.3), A by a replay (`--plan stand:2,a:0.15,
   stand:6`), then `traversal LE1:` lines, `floor lock: a traversal move began`, a snapshot. The players' build is installed
   in the game folder (another session's): back the ASI folder up and put it back after a fake-headset session.
4. ME3's gap jump on a map with `SFXNav_JumpNode`s (the census: 319 nodes in 51 packages); the sprint-in refusal.
5. The rungs' spacing and the face against more ladder meshes (the prefabs `PREFAB_Ladders_2M`..`8M`; the census' places).
   Until then the grip doesn't depend on them (section 8.9).

### 8.9 The owner in the headset: the face, not the rungs (2026-12-03)

Priority: Earth (`BioD_ProEar_200`, `SFXNav_LadderNode_6`, 3.9 m, the face traced 0.49 m). The owner saw the "Use ladder" label,
pressed A (the double A hands a ladder to the grip and does nothing else), then reached for the bars: 19 touches (`entered`), 5
grips refused `not on a rung or rail`, none taken. Only a grip on the side worked (with `grabM` raised to 0.25 in the settings
file: `traversal climb: ... ladder up (dip): 4.27 m climbed in 0.62 s ... black 0.53 s`). The cause: the rungs' heights are a
guess (`rungSpacingM` 0.30, `firstRungM` 0.25), so a bar the player sees can sit halfway between two of ours, up to 15 cm off,
while a rail is vertical and doesn't care about height. Hand contact made it worse: it stopped the drawn hand on a guessed rung
(`held off up to 11.8 cm at the rung`), so the drawn hand looked on a bar while the controller was past the 8 cm window.

The fix (the owner's yes, "do that"):
- `vr::traversal::InGrabZone`: a palm at or under the landing counts anywhere on the face, within `grabM` (now 0.15 m) in front of
  or behind it and up to `grabM` outside a rail; the point is the palm projected onto the face, clamped between the rails. The
  rails above the landing (8.7) are unchanged. The refusal reads `not on the ladder`.
- `game/TraversalClimb`: hand contact takes the rails only (`WorldSegments`), never the guessed rungs.
- The cue: `Kind::LadderGrip` ("Grip ladder", the ladder icon, row 3 of `plugin/TraversalCue`'s label strip) for the climb
  driver's cue; `Kind::Ladder` ("Use ladder") stays the double A's, shown only with `climb = use`.
- Tests: `TestLadderRoute` (a palm halfway between rungs 3 and 4, 10 cm behind the face, grabs; 8 cm outside a rail grabs, 20 cm
  doesn't; 20 cm in front doesn't) and `TestClimbHands`.

## 9. ME3's first hours: what a player must cross (lane BETA4, 2026-11-27; offline)

The owner's question (beta blocker B2, docs/knowledge/workstreams/sequels-beta.md): should ME3's double A (ME2's vault with the
step to the slot) be on by default? Today ME3 has no default route over a vault or a climb-up: the double A is opt-in
(`gTraversalGestures` false in `src/mod/Mod.cpp`, `gRequests` false in `game/Le3Traversal.cpp`), A at cover finds no cover
(`[Hands] noCover` answers `SFXGameModeDefault.FindCover` false inside `TryAcquireCover`, `game/Posture`), so `TryCoverAction`
(the climb and the mantle, in cover only) never runs and A's press falls to `TryRoll` (refused on foot in VR, research/76
section 10.3), and the sprint withdraws the storm intent (`game/Sprint`), so neither the
sprint's mantle (`BioPawn.TryEarlyMantle`) nor its jump (`AutoUseFromStorm`) runs. **Answer: yes, and it can't wait: the
prologue's first minutes, Mars and Menae have 18 places where only a vault or a climb-up leads on (12 of them climb-ups, which
ME3's double A never asks for today), besides ladders, gap jumps and drops that already have a route.** Read from the game
files only (no game run); everything the game would have to show is **[verify]** (section 9.7) and belongs to B3's scripted
run-through.

### 9.1 How to repeat it (no game run, 4 s a level)

The scanner's new read-only mode `--nav-graph` (`tools/conversation-scan/NavGraph.cs`, README "Navigation graph"). Build it
privately as the skill `game-data-census` says, then:

```powershell
$g = "<Mass Effect Legendary Edition>\Game\ME3\BioGame"
conversation-scan $g scratch\nav\proear.jsonl --game LE3 --nav-graph BioP_ProEar --threads 6      # Earth: 99 packages
conversation-scan $g scratch\nav\promar.jsonl --game LE3 --nav-graph BioP_ProMar --threads 6      # Mars: 117
conversation-scan $g scratch\nav\krogar.jsonl --game LE3 --nav-graph BioP_KroGar --threads 6      # Menae: 123
conversation-scan $g scratch\nav\cithub.jsonl --game LE3 --nav-graph BioP_CitHub --threads 6      # the Citadel: 117
```

`--with-nodes` adds every nav point (`node`, with its region) and floor spec (`floor`), enough to follow a route between two
nodes offline; `--doors-shut` walks no spec at a door marker (`SFXDoorMarker`: what a door the script keeps shut would cut). The
console prints each `<move> <verdict>/<need>` count; a `crossing` record per traversal spec carries the answer (record list:
the file's header). Check: `python -I tests/ConversationScanTests.py --scanner <yours> --lex-dir <lex> --le3-cooked
"<ME3>\BioGame\CookedPCConsole"` (the prologue's 6.2 m ladder must come out a `bridge`). The outputs are game data: scratch only.
The Kismet half (section 9.4) was read with the same scanner's `--class-census "Seq(Act|Cond|Evt)_"`, `--sequence <package>:`
and `--script <Class.Function> --only <package>` (a level's own Kismet classes, `SFXGameContentLiveKismet.*`, are compiled into
each level package: `--only` that package).

### 9.2 The rule (by data, never per scene)

1. **The levels.** The persistent level and every package it streams, transitively: ME3's `BioP_` streams its `BioA_`/`BioD_`
   through a `BioTriggerStream`'s states (`VisibleChunkNames`, `LoadChunkNames`), and they stream the sub-levels the same way;
   `LevelStreaming*.PackageName` and the streaming actions count too. A DLC's copy of a package replaces the base's
   (`DLC_METR_Patch01` copies `BioD_ProEar_200`, `_300` and `BioD_KroGar_100Landing`; `DLC_HEN_PR` `BioP_Global`).
2. **The graph.** Every placed NavigationPoint (`TheWorld.PersistentLevel.<name>` with a `NavGuid` or a `PathList`) is a node;
   every placed `*ReachSpec` an edge from its `Start` to its `End` (`End.Actor` in the same package, else `End.Guid` matched to a
   node's `NavGuid` in any streamed package, as the engine's cross-level fix-up does). On the three missions no end stayed
   unresolved.
3. **The floor.** `ReachSpec`, `ForcedReachSpec` and the cover moves that stay on the floor (`SlotToSlotReachSpec`,
   `CoverSlipReachSpec`, `CoverTurnReachSpec`, `SwatTurnReachSpec`: a player out of cover walks those steps). A floor spec joins
   its nodes both ways when its reverse exists, it rises at most 64 units or its slope is at most 0.7; otherwise it is a one-way
   drop, followed downward only. A gap jump's two nodes also carry a plain `ReachSpec` (the path builder walked the gap over the
   jump node's `PathBlockingVolume`): that spec is the jump, not floor. A plain spec beside a climb-up stays floor (25 on Earth,
   34 on Mars, 182 on Menae: the builder found a walk there too). `ProscribedReachSpec` is never walked. A node no floor spec
   reaches joins the nearest floor node of its package within 300 units flat and 64 up or down, never the other end of its own
   move (1 to 7 nodes a mission: weapon benches).
4. **Regions** are the floor's connected sets; a region's **plain nodes** are its nodes that are not a move's own node (jump,
   jump-down, ladder, climb-wall nodes).
5. **Each traversal spec** (`MantleReachSpec`: `vault`, or `climbUp` with `bClimbUp`; `SFXJumpReachSpec`: `gapJump`;
   `SFXLadderReachSpec`: `ladder`; `SFXJumpDownReachSpec`: `jumpDown`; the AI's `SFXClimbWallReachSpec`,
   `SFXLargeClimbReachSpec`, `SFXLargeMantleReachSpec`, `SFXBoostReachSpec`) gets a **need**:
   - `bridge`: the player's moves between its two regions (every player kind, either way) are the only link, by floor or by
     other moves, between two parts of the level holding at least 20 plain nodes each. **Required.**
   - `unpathed`: one of its regions has no plain node: the move's nodes stand on a stretch the level built no AI navigation for
     (ME3's scripted walks with Anderson). **Required by placement** where the level's own objective marks it (below).
   - `perch` (it leads to a small region off the way: a table top, a ledge, a gondola's roof), `alternative` (other moves link
     the same two areas), `optional` (the floor reaches its end), `ai` (an AI-only move).
6. **Second evidence: the levels' accessibility objectives.** ME3's prologue places a sequence per move,
   `SEQ_ACCESS<COVER|LADDER|DROP|JUMP><n>_OBJECTIVE` (an `SFXSeqAct_SetObjective` whose target is the move's node or a
   `TargetPoint` at it, ended by the player touching a `BioTriggerVolume` past it). On Earth every unpathed move has one.
7. **What "required" means.** The graph is the AI's. A script that moves the player (a teleport, an elevator, a cutscene, a
   slide) can bypass a bridge, so `bridge` is a strong lower bound, not proof; doors only remove ways. **An `optional` verdict
   is not proof either**: ME2's Freedom's Progress barrier (research/le2-traversal.md "The vault Freedom's Progress requires",
   `CoverLink_5` slot 1), which the owner could not pass without the vault, is `walk` by this rule (`--nav-graph BioP_ProFre
   --game LE2`): the AI's way runs round the barrier's west end through `BioD_ProFre_300Drones`' `PathNode_107` and
   `PathNode_117`, closed for the player by something the path builder ignored **[verify: a blocking volume with
   `bPathColliding` false, or a prop placed after the build]**. So optional vaults and climbs on ME3's main path may be required
   too; only the game can say which.

### 9.3 The census

Required places (a place: one pair of regions; specs both ways counted once), from `--nav-graph`; `B` bridge, `U` unpathed.
Heights are node to node (the ledge or drop itself is a little more).

**Earth, `BioP_ProEar`** (99 packages, 749 nav points, 2,694 reach specs, 37 regions):

| Package | Vault | Climb up | Gap jump | Ladder | Jump down |
|---|---|---|---|---|---|
| `BioD_ProEar_200` (with Anderson; tutorials `Seq_Tutorials_Cover_and_Climbup`, `Seq_Tutorials_Ladder`, `Seq_Tutorial_Jump`, `Seq_Tutorial_DropDown`) | 1 B (16 specs, low cover, 64 / 15 plain nodes) | 2 B (one ledge, 14 nodes on top, joining the 65- and 81-node areas: up 0.8 m) | 1 U (4.8 m, `SFXNav_JumpNode_8`/`_9`; `SEQ_ACCESSJUMP10_OBJECTIVE` marks `_9`) | 1 B (6.2 m, `SFXNav_LadderNode_4`/`_5`; the shooting tutorial's `SEQ_ACCESSLADDER10_OBJECTIVE` marks `_5`), 1 U (4.0 m, `_6`/`_7`; `Seq_200_Anderson_Movement`'s marks `_6`) | 1 U (2.9-3.2 m, `SFXNav_JumpDownNode_6`..`_13`; `SEQ_ACCESSDROP10_OBJECTIVE`'s `TargetPoint_16` 1.1 m off them) |
| `BioD_ProEar_300` | - (8 specs optional) | - (12 optional) | - | - | - |
| `BioD_ProEar_400` (the last stand; `Seq_Tutorial_Cover_And_Shoot`) | - (40 optional) | 1 B (10 specs, 157 / 183 plain nodes) | 1 U (4.1 m, `SFXNav_JumpNode_0`/`_2`/`_3`; `SEQ_ACCESSJUMP20_OBJECTIVE`'s `TargetPoint_6` 0.7 m off) | - | 1 (3.9-4.1 m from the jump's 7-node landing, `SFXNav_JumpDownNode_2`..`_11`; `SEQ_ACCESSDROP20_OBJECTIVE`'s `TargetPoint_3` 0.7 m off) |

**Mars, `BioP_ProMar`** (117 packages, 3,570 nav points, 12,759 reach specs, 53 regions):

| Package | Vault | Climb up | Gap jump | Ladder | Jump down |
|---|---|---|---|---|---|
| `BioD_ProMar_120Gatehouse` (the landing) | - (58 optional) | 2 perches | - | - | 1 (3.7-3.8 m, `SFXNav_JumpDownNode_4`/`_5`: the only way from the landing area, 14 plain nodes with `_110Shuttle`'s, into the gatehouse's 598) |
| `BioD_ProMar_210Parking` (`QuickMantle_Tip`) | 1 B | - (12 optional) | 1 B (3.8 m, `SFXNav_JumpNode_3`..`_8`) | - | - (3 optional) |
| `BioD_ProMar_240ExteriorWalk` | - | - | 1 B (3.8 m, `SFXNav_JumpNode_10`..`_17`, 20 specs) | 2 B (4.5 m down `SFXNav_LadderNode_2`/`_3`, then 8.5 m up `_0`/`_1`) | - |
| `BioD_ProMar_310Cafeteria` | 1 B (18 specs: over the glass-topped counter of `Shootable_Glass`, its three glass trigger volumes on the same line) | 20 perches (table tops) | - | - | - |
| `BioD_ProMar_530Gondolas` | 1 B (30 specs) | - | 1 B (3.8 m, `SFXNav_JumpNode_2`/`_3`, 44 / 51 plain nodes) | - | - |
| `BioD_ProMar_620Security` | 1 perch (31 optional) | 2 perches | - | - | - |
| `BioD_ProMar_710Chase` (`EVA_CoverSection_A`..`C`, `Escape_to_the_Ladder`) | 2 B (a chain of 15- to 19-node cover sections) | 1 perch | - | 2 U (6.1 m `SFXNav_LadderNode_0`/`_1`, 4.0 m `_2`/`_3`) | 1 U (2.0 m, `SFXNav_JumpDownNode_0`/`_1`) |
| `_220MeleeHall`, `_230Lockers`, `_320Dormatories`, `_400Labs`, `_520_GStation` | optional only | optional only | - | - | - |

**Menae, `BioP_KroGar`** (123 packages, 4,211 nav points, 15,373 reach specs, 43 regions):

| Package | Vault | Climb up | Gap jump | Ladder | Jump down |
|---|---|---|---|---|---|
| `BioD_KroGar_200NorthCamp` | - | - (84 optional) | - | 1 B (3.05 m, one way up: `SFXNav_LadderNode_0` to `_1`, whose top has no `LadderDest`) | - |
| `BioD_KroGar_300Tower` | - | - (90 optional) | - | 1 perch (3.8 m, `_6`/`_7`) | - |
| `BioD_KroGar_500Gate` | - | 1 B (30 specs) | - | - | - |
| `BioD_KroGar_600WalkA` (`Controlled_Slide`: a scripted slide with input off) | - (31 optional) | 4 B | 1 B (2.8-3.2 m, `SFXNav_JumpNode_7`..`_10`) | - | - |
| `BioD_KroGar_700WalkB` | - | 2 B | - | - | 2 B (1.95 m, `SFXNav_JumpDownNode_0`..`_3`; 2.6-2.9 m, `_8`..`_11`), 1 U (4.0 m, `_4`/`_5`) |
| `BioD_KroGar_800SouthCamp` | - (96 optional) | 2 B, 2 perches | - | - | - |
| `_100Landing`, `_400Airstrip` | optional only | optional only | - | - | - |

**The Citadel, `BioP_CitHub`** (117 packages, the first visit's `BioD_CitHub_000ProCit`, `_001ProCit`, `_002ProCit` among them, and
the Embassy, Hospital, Presidium and Dock parts): **1 nav point, 0 reach specs**. The hub has no AI navigation and no traversal
node at all: nothing to cross. Its only ladders (`BioA_CitHub_000BSP`, three of 8 m) are in a package neither `BioP_CitHub` nor
`BioP_CitSam` streams.

**Totals, the main path:** vault 6 places (Earth 1, Mars 5), climb up 12 (Earth 3, Menae 9), gap jump 6 (Earth 2, Mars 3,
Menae 1), ladder 7 (Earth 2, Mars 4, Menae 1), jump down 7 (Earth 2, Mars 2, Menae 3).

### 9.4 The Kismet checks that wait for game state VR refuses or routes differently

| Node (count) | Where | What it gates | VR today | Missing |
|---|---|---|---|---|
| `SFXSeqAct_IsPawnInCover` (4, native) | `BioD_ProEar_200` `Seq_Tutorials_Cover_and_Climbup`, `Seq_200_Anderson_Movement.SEQ_ACCESSCOVER10_OBJECTIVE`; `BioD_ProEar_400` `Seq_Tutorial_Cover_And_Shoot` and its `SEQ_ACCESSCOVER10_OBJECTIVE` | the cover tutorials' hint steps (a counter, then the next hint and a plot flag) and an objective marker polled every 0.1 s (in cover: one marker, out: another); no level progress found waiting on them | `game/ScriptedCover` answers from the body near the asked cover's slots (`engine/KismetCoverCheck`, LE3 `0xC2E150`) | the hints' end in a headset **[verify]** |
| `SFXSeqCond_IsInCover` (4) | `BioD_ProMar_220MeleeHall` `Melee_from_Cover_Tutorial` (2: its hints, and the step that plays its matinee and finishes the sequence), `BioD_ProMar_520_GStation` `Cover_Movement_Tutorial` (1); `BioD_ProMar_210Parking` `Power_Tutorial` (1: the squad's, `BioSeqAct_GetMembersOfSquad`) | tutorial steps; the squad's is AI | the player's three: the `BioPawn.IsInCover` answer handler inside a Kismet `Activated` (ScriptedCover); the condition also lists the pawn's cover link (none in VR) | whether `Melee_from_Cover_Tutorial`'s finish holds the hall's next step **[verify]** |
| `SFXSeqAct_ForcePlayerIntoCover` (11) | `BioD_KroGar_500Gate` `Brute_Intro_Cutscene`; `BioD_ProEar_400` `Seq_Last_Stand_CombatA`; `_410Survivors` `Seq_Crashed_Chopper_Crew`; `_430FinalFight` `Seq_Last_StandCombatB` (2); `BioD_ProMar_120Gatehouse` `Soft_Weaponwheel_Tutorial`; `_210Parking` `Liara_Introduction` (3); `_520_GStation` `Cover_Movement_Tutorial` (2) | nothing waits: its output fires at once. Mostly after a matinee, a cinematic switch or a teleport, it draws a weapon if none is (`SetWeaponImmediatelyByClass`), puts the pawn on the slot (a trace down from it, `SetLocation`, `SetRotation`) and calls `BioPlayerController.AcquireCover` itself | **refused for the VR player** since lane BETA5 (2026-11-27; research/le2-tutorial-gates.md "Lane BETA5"): while `[Hands] noCover` applies, `game/ScriptedCover` answers `Engine.Pawn.IsDead` yes inside `SFXGame.BioPlayerController.Internal_AcquireCover` for the player's pawn (`vr::scripted_cover::DecideEntry`, `engine::adapter::kCoverEntryFunction`), so the entry returns untouched and the op's output fires; Shepard stays where it put him. Seen on ME2 (LS65); **[verify on ME3]** | the forced draw against only-holsters-draw, and the teleport's look in the headset **[verify]**; nothing blocks |
| `SFXSeqAct_AcquireCover` (1) | `BioD_ProMar_210Parking` `Power_Tutorial` | AI only: sets `bAcquireNewCover` on AI controllers | n/a | - |
| `SFXSeqEvt_PerformedMeleeOverCover` (1) | `BioD_ProMar_310Cafeteria` `Shootable_Glass` | removes the counter glass's collision (`SeqAct_ChangeCollision`) and picks the nearest pane: **on the main path, before the cafeteria's required vault** | never fires (no game cover); the same glass takes damage events (`SeqEvent_TakeDamage` on its three `BioTriggerVolume`s, the hint sequence `Shoot_Glass_Hint`) | whether shooting it clears the collision as the melee does **[verify]**; then the vault needs the double A |
| `BioSeqAct_ShowHint` (60) / `CancelHint` (51) | the tutorial sequences: Earth `Seq_Tutorial_Run`, `Seq_Tutorials_Cover_and_Climbup`, `Seq_Tutorials_Ladder`, `Seq_Tutorial_Jump`, `Seq_Tutorial_DropDown`, `SEQ_Tutorial_BasicMelee`, `SEQ_Tutorial_BasicShooting`, `Seq_ReloadTutorial`, `Seq_Tutorial_Cover_And_Shoot`; Mars `Soft_Weaponwheel_Tutorial.Weapon_Hints`, `Power_Tutorial`, `QuickMantle_Tip`, `Melee_from_Cover_Tutorial.Hints`, `Shoot_Glass_Hint`, `Cover_Movement_Tutorial.Hint_Popups`, `Introduce_Movement_Tutorial`, `EVA_CoverSection_A`..`C`, `EVA_RunFromVault`; Menae 1 | hints (string references; the sequence names say which move); none gates progress | shown as the game's own (pad wording) | - |
| `SFXSeqAct_TogglePowerWheelTutorial` (1), `SFXSeqAct_ToggleTutorialTracking` (2) | Mars `Power_Tutorial`; the persistent `BioD_ProEar`, `BioD_ProMar` | tutorial bookkeeping | - | - |
| `SeqAct_ToggleInput` (Mars 4 places, Menae 3) | Mars `Broken_Elevator`, `Henchman_Control_Tutorial`, `Cablecar2_GoToArchiveCore`, `Bossfight_NEW`; Menae `Shuttle_Entrance` (2), `Controlled_Slide` | scripted moves with the player's input off | the script moves the pawn | the slide's look **[verify]** |

`Cover_Movement_Tutorial` (Mars, 1,724 sequence objects: `REF_CoverSlip_Left`/`_Right`, `REF_SwatTurn_Left`, `REF_PlayerCoverLocationMonitor`)
teaches the cover slip and the swat turn, which VR can't do; its six door changes (`SFXSeqAct_SetDoorState`) follow the streaming,
the auto-save and the turret's `RE_TURRET_DISABLED`, not the cover moves **[verify that no step waits for a slip]**. No node
anywhere on the three missions waits for a roll, an evade, a sprint or a mantle: the only move event is the melee over cover.

### 9.5 Each kind on ME3 in VR, and the double A's missing pieces

- **Ladders (7):** the grip and the dip (`climb = dip`, section 8): covered. ME3's own walk-in stands down in VR
  (`TickJumpDown`, which does nothing but the ladder walk-in, is skipped). The longest, Mars' 8.5 m, should take 1-1.5 s of
  black at `dipPace` 6 (estimated from Firebase Dagger's 3 m: 3.1 s at the game's pace), under `dipMaxS` 2.5 **[verify]**. Menae's 3.05 m ladder has no way
  down (its top has no `LadderDest`).
- **Gap jumps (6):** A's first binding is `TryStandingJump` (native `FindJumpPoint`, then custom action 29) and A reaches the
  game on foot in VR (`game/GamepadMapping`), so a plain A at the jump node jumps; `game/Le3Traversal` observes 28 and 29 as
  `GapJump` (the floor lock's hold, the base body). Nothing to build **[verify FindJumpPoint's admission with the VR pawn's
  facing, and the 3.8-4.8 m flight in the headset]**. The sprint's jump (`AutoUseFromStorm`) never runs in VR (no storm).
- **Jump downs (7):** `SFXJumpDownReachSpec` is the AI's (`BioPawn.SpecialMoveTo_JumpDown` wants an AI controller; the native
  `BioPlayerController.FindJumpDownPoint` has no script caller): the player is expected to walk off the edge **[verify that
  ME3 lets the player fall there and how the floor lock and comfort take a 2-4 m fall]**. Nothing in the mod stands in the way.
- **Vaults (6) and climb-ups (12): the double A, which is missing four pieces on ME3.**
  1. **It never climbs.** `Le3Traversal::Tick` asks `Request(ladder ? "ladder" : "vault")`: a double A at a climb-up slot asks
     `MantleCover` (custom action 31), which `CanPerformMantleSlow` refuses at a slot without `bCanMantle` **[verify]**. The
     `climb` request (`FindCover(bWideCheck)`,
     `BioPlayerController.CanPerformClimb`, `ClimbCover`, action 33) exists but nothing calls it. Choose by the found slot's
     flags (`bCanClimbUp` before `bCanMantle`, ME3's own order in `TryCoverAction`), or ask the vault and then the climb.
  2. **No step to the slot.** Out of cover `CanPerformMantleSlow` anchors on `FindCover(wide)`'s nearest slot only while the
     pawn has no valid anchor; ME2 needed the step (`vr::traversal::StepWalk`, research/le2-traversal.md "The step to the
     vault"). ME3 needs its adapter: the stick written for the walk and the admission asked every 0.05 s
     (`CanPerformMantleSlow(out MantleInfo)` read-only; `CanPerformClimb` with `FindCover`'s answer).
  3. **No cue for a vault or a climb** on ME3 (only the ladder's, and only with the opt-in): the shared `tv::Cue` with
     `Kind::Vault`/`Kind::ClimbUp` at the slot, as ME2's.
  4. **The ladder branch** predates the grip: with `climb` other than `use` a double A near a ladder should leave it to
     `game/TraversalClimb` (or the two can start the same ladder).
  Then the default: `le3DoubleTap` from the shared `[Traversal]` setting (on, as ME2's), `gRequests` on; `mevr traversal
  gestures off` stays the off switch. `Guard`'s rules stay (no menu or scene, movement admitted, not storming, no reload or
  zoom, every control released).

**The lane, step by step** (each step its own commit; ME1's compiled code unchanged, ME2's `vault.ps1 -Runs 3` unchanged):

1. `game/Le3Traversal.cpp`: a slot finder over `FindCover(wide)` (as `game/Le3Cover.inc` already calls it) giving the slot,
   its `bCanMantle`/`bCanClimbUp` and its place; the double A asks `climb` or `vault` by it; ladders go to the grip.
2. The step: `vr::traversal::StepWalk` (shared, unchanged) with ME3's stick write and the admission poll above; the same
   settings (`stepTo`, `stepReachM` 1.5, `stepFacingDeg` 60).
3. The cue from the same finder, published as ME2's (`plugin/TraversalCue`, no host change).
4. Defaults on; `engine/ReflectCheck` rows for every new name (`CanPerformMantleSlow`, `MantleInfo`, the slot flags).
5. The check (B3's run-through, the fixtures below): per place a replayed double A (`make-walk-recording.py --plan
   stand:2,a:0.15,stand:0.1,a:0.15,stand:6`), then `traversal LE3:` lines naming the request, the game's action 31 or 33 and
   its end, the pawn on the far side; the ladders by grip (`ladder.ps1`), the jumps by A, the drops by walking.

**Fixtures (B3):** Earth `BioD_ProEar_200` (the climb-up tutorial's ledge, the vault, both ladders, the jump, the drop) and
`_400` (the climb, the jump and the drop); Mars `_210Parking` (jump then vault), `_240ExteriorWalk` (both ladders, the jump),
`_310Cafeteria` (shoot the glass, vault), `_530Gondolas`, `_710Chase`; Menae `_600WalkA` and `_700WalkB` (seven climbs, a jump,
three drops). No save on this machine reaches them (section 1.3): a new career by script, or `open BioP_ProEar` /
`BioP_ProMar` / `BioP_KroGar` with Shepard placed at a crossing (`mevr setloc`, the crossing's `fromAt` from `--nav-graph`).

**Built by lane BETA7 (2026-11-27; section 9.8):** steps 1-3 and the ladder hand-off, offline, the double A still off by
default; step 4's flip is written down below and left for the game-run lane; step 5's run is
`tools/le2-halcyon-run/me3-crossings.ps1`. The game's own order turned out to be the admission's, not the flags': ME3's
`TryCoverAction` asks `CanPerformClimb(CoverInfo)` first and climbs if it says yes, then `CanPerformMantle(CoverInfo)` and
`BioPawn.CanPerformMantleSlow` and mantles (read from the game's script, 2026-11-27); the slot's `bCanClimbUp` before
`bCanMantle` is only the cue's word before the game is asked.

**The default's flip (prepared, not made).** One line: `src/game/Le3Traversal.hpp` line 11,
`inline constexpr bool kDoubleTapByDefault = false;` to `true`. It is read in three places, nothing else changes:
`src/mod/Mod.cpp` line 295 (`bool gTraversalGestures = mevr::game::traversal::le3::kDoubleTapByDefault;`, ME3 builds only:
`Link::le3DoubleTap`), `src/game/Le3Traversal.cpp` line 32 (`gRequests = kDoubleTapByDefault`: the staged requests the double A
goes through) and line 1662 (the same after a shutdown, for the next startup). The shared setting stays the player's off
(`[Traversal] commit = 0`: measure and cue only, as on ME2; `enabled = 0` stands the module down); `mevr traversal gestures off`
the session's. ME2's double A has no other switch, so ME3's is then ME2's. The startup line says which
(`traversal LE3: the double A at cover ready ...; the double A itself on|off by default`). With the flip, also in the same
landing: CHANGELOG (player-facing: "ME3: double-tap A at a low wall or ledge to vault or climb, as on ME2"), T33's state, the
ledger's "Traversal, vault" ME3 cell, notes/headset-checklist.md's line, and **the controller guide's line for the double A on
the sequels** (the owner's yes, 2026-11-27, section 9.8.6): today neither our menu nor the controller guide mentions it on any game
(ME2's included; the guide's A line is "Use, hold: sprint"), so the flip's landing adds one, on ME2 and ME3, e.g. "Double-tap A
at a low wall or ledge: vault or climb up" (`core/vr/MenuSettings` GuideTexts: a host change, so host and mod deploy together;
the look offline with `mevr-menu-preview`).


### 9.6 The recommendation (the owner's question)

1. **Recommended: the double A on by default on ME3, as on ME2, once the lane above (climb, step, cue, ladder hand-off)
   passes B3's run-through.** It is ME2's interaction unchanged (one press pattern, the same cue and step), so it adds no new
   design; without it a VR player stops at the prologue's first ledge (`Seq_Tutorials_Cover_and_Climbup`) and again on Mars and
   Menae. Cost: one lane (the step's ME3 adapter is most of it), then a sequel run.
2. On by default as it is now: a vault at 6 places; the 12 climb-ups stay closed. Not enough.
3. The game's own cover only at mantle and climb slots (A snaps there): against the no-snap rule for every game
   (research/23); not recommended.
4. A new trigger (walking into a slot vaults, like ME3's ladder walk-in): a new interaction, the owner's to choose (options
   first), and it would undo D2's reason for refusing the walk-in.

### 9.7 [verify]

- That each `bridge` really blocks the player (a script may move him past), and which `optional` vaults and climbs the player
  cannot walk round (ME2's barrier is optional by the graph); B3's run-through settles both.
- The cafeteria glass broken by shots clears its collision as the melee over cover does.
- How the player takes a jump down (walking off the edge), and the floor lock and comfort through a 2-4 m fall; the Mars
  landing's drop into the gatehouse.
- `FindJumpPoint` admitting a VR pawn at the six gap jumps (facing, distance), and the jump's flight in the headset.
- `CanPerformMantleSlow` and `CanPerformClimb` out of cover: from how far, with which facing and whether the native climb test
  reads the stick.
- `ForcePlayerIntoCover`'s forced draw and teleport in the headset; `Melee_from_Cover_Tutorial` and `Cover_Movement_Tutorial`
  not holding progress; Menae's `Controlled_Slide`.

### 9.8 The build (lane BETA7, 2026-11-27): ME3's double A at cover, an implementation guide

#### 9.8.1 Where each piece lives

| Piece | File | What it does |
|---|---|---|
| The rules (unit-tested, `tests/TraversalTests.cpp` `TestCoverMoves`) | `core/vr/Traversal` | `ChooseCoverMove(CoverAnswers)`: ME3's order (climb, then mantle; unknown is no); `CoverSlotKind(canMantle, canClimbUp)`; `PickSlot(pawn, candidates, reachM)`: the game's own FindCover slot within reach before the cover list's nearest; `DecideDoubleTap(DoubleTapFacts)`: a ladder first (`LadderByGrip` with `[Traversal] climb` other than `use`, `Ladder` with `use`), then `CoverMove`, then `Step`, else `Nothing`. `StepWalk`, `MayStepTo`, `StickToward`, `CuePoint`, `CueShows` unchanged (ME2's) |
| One-call writes (unit-tested, `TestOneCallWrites`, a faulting call's writes put back) | `game/OneCallWrites.hpp` (header-only) | `one_call::Writes` (up to 8 masked 32-bit words) and `Call(writes, thunk, context)`: set, call, put back in a `__finally`. ME2's `Le2Traversal.cpp` keeps its own copy of the same rule until it is touched |
| ME3's adapter | `game/Le3Traversal.cpp`, block "The double A at cover" (ME3 builds only) | the slot (`FindGameCover`, `RefreshList`, `PickOf`), the answers (`AskCover`, `AskCoverTest`, `AskMantleAction`), `UpdateCoverNear`, `CommitCover`, the step (`StartStep`, `TickStep`, `WriteStepStick` on `BioPlayerInput.PlayerInput`), `CoverCue`, `DoubleTapAtCover`, `CoverJson`; the end of every move logged (`End`) and its recovery (`Tick`) |
| The flip | `game/Le3Traversal.hpp` `kDoubleTapByDefault` | above |
| Comfort | `game/Traversal.cpp` `Stepping()` | on ME3 the step counts as walking for the vignette, as ME2's (`le3::Stepping()`) |
| Rows | `engine/ReflectCheck` `CheckTraversalSystem` (LE3) | `WorldInfo.CoverList`, `CoverLink.NextCoverLink`/`Slots` and the slot's `bCanMantle`, `bCanClimbUp`, `bEnabled`, `MantleTarget.Actor`/`SlotIdx`, `m_bCanMantleOutsideOfCover`, `RemappedJoyUp`/`Right`, `PlayerInput.RawJoyUp`/`Right`, `BioPlayerInput.MoveStick`/`MoveStickMag`/`PlayerInput`, `SFXGameModeDefault.MantleCover`/`ClimbCover`, `CanPerformClimb`, `CanPerformMantle`, `BioPawn.CanDoCustomAction`, `GetSlotLocation`/`Rotation`, `Actor.SetRotation`/`Rotation` |
| The run | `tools/le2-halcyon-run/me3-crossings.ps1` (+ `me3-crossings-common.ps1`, tested by `test-session.ps1`) | section 9.8.4 |

Why `BioPawn.CanDoCustomAction(31)` and not `CanPerformMantleSlow` with a mod-owned `MantleInfo`: `MantleInfo` (0x398 bytes)
holds three `CoverSlot` copies (`CPF_NeedCtorLink`: engine arrays), and `CanPerformMantleSlow` copies a slot into it out of cover;
a params block of ours would leak those arrays on every ask (10 a second near cover). `CanDoCustomAction(31)` runs the mantle
action's own `InternalCanDoCustomAction`, which asks `CanPerformMantleSlow` on the action's own `MyMantleInfo`: exactly what
`MantleCover`'s `StartCustomAction(31)` asks, nothing allocated by us (research/le3-traversal-adapter.md's rule). Why not
`CanDoCustomAction(33)` for the climb: `SFXCustomAction_PlayerMantleUp.InternalCanDoCustomAction` caches its `MovementPath`
(an ask that says yes and isn't followed by the climb would leave a path that a later `ClimbCover` anywhere takes); the climb is
asked by `CanPerformClimb` alone, as `TryCoverAction` does.

#### 9.8.2 What happens, tick by tick (ME3, the double A on)

1. Only while `Link::le3DoubleTap`, the staged guard (`Guard`: the requests on, no menu or scene, movement admitted, out of the
   game's cover, not storming, no action, no reload or zoom, every control released but A) and game mode 0, no move and no step:
   `UpdateCoverNear`.
2. Every 1 s the cover list (`WorldInfo.CoverList` -> `NextCoverLink`) is walked: links within 30 m, their slots that vault or
   climb (`bCanMantle`, `bCanClimbUp`) within 6 m, at most 256 (`RefreshList`). Every 0.1 s the game's own `FindCover(bWideCheck)`
   on the default mode (out of cover it looks along the controller's rotation, or the stick's push past 0.8, within
   `CoverAcquireParams.MaxDist`), its slot `LtToRtPct < 0.5 ? Lt : Rt` (the choice the game's mantle and climb actions make).
3. If that slot vaults or climbs, the game is asked (`AskCover`): `CanPerformClimb` with FindCover's `CovPosInfo` unchanged and
   ME2's one-call writes (`m_bCanMantleOutsideOfCover` set, `RemappedJoyUp` 1, `RemappedJoyRight` 0, and with `[Traversal]
   facing = head` the pawn's `Rotation.Yaw` the head's), then the mantle action's `CanDoCustomAction(31)`. `ChooseCoverMove`.
4. The slot the double A acts on (`PickSlot`, within `[Traversal] reachM` 1.5 m and 1.2 m up or down): FindCover's if it vaults or
   climbs, else the list's nearest. The step's reach (`MayStepTo` from the view's place and the head's yaw: `stepReachM` 1.5,
   `stepFacingDeg` 60). A ladder near (`FindLadderNode`, or with a grip setting the climb driver's discovery within 1.6 m).
5. Each change of the slot or the verdict, at most once a second: `traversal LE3: next to <slot> (<kind> over to <target>, the
   game's FindCover | the cover list): D m from the pawn; FindCover's slot <slot> (...): CanPerformClimb yes|no (alone yes|no),
   the mantle action's CanPerformMantleSlow yes|no, CanPerformMantle yes|no; ...; the game admits the <kind> from here | admits
   nothing from here; the step may begin | can't (<why>)`. "Alone" is the climb's test without ME2's writes, and
   `CanPerformMantle` is asked only for this line: the run's evidence for section 9.7's [verify].
6. A press is eligible (`PressInput::eligible`) where the game admits a move, the step may begin, a ladder is near, or a step walks.
   A double A (`[Traversal] doubleTapS`, `commit` on) asks fresh answers, then `DecideDoubleTap`:
   - `LadderByGrip`: `traversal LE3: double tap next to a ladder: [Traversal] climb = dip, so a grip on a rung climbs it
     (game/TraversalClimb); the double A leaves it`. With `climb = use`: `Request("ladder")` (`TryUseLadder`, the old way).
   - `CoverMove`: `CommitCover`: the guard again, the lifecycle's request (`vault` or `climb`), the pawn turned to the slot's
     direction (`SetRotation`, with `facing = head`; `traversal LE3: the pawn turned ...`), `MantleCover` or `ClimbCover` on the
     default mode, then `traversal LE3: double tap: MantleCover(<slot> -> <target>) began the game's custom action 31 (<action>)`
     or `... was called, but no custom action began (<phase>)`.
   - `Step`: `traversal LE3: double tap D m from <slot> (the pawn P m from it), the head A deg off its direction: the game doesn't
     admit the <kind> from here, so Shepard steps to it first ...`.
7. The step (`TickStep`): ends on a menu, a scene, not on foot, a move, no head-tracked view; every 0.05 s FindCover and the
   answers with the pawn's yaw the slot's; `StepWalk.Step` (the player's stick past 0.3, 1 s without getting nearer, 4 s); the
   stick toward the slot in the controller's yaw (`StickToward`, eased within 0.8 m) written after `BioPlayerInput.PlayerInput`
   into `RawJoyUp`/`Right`, `MoveStick` (X up, Y right), `MoveStickMag` and the controller's `RemappedJoyUp`/`Right`
   (journalled `Traversal.LE3.step ...`), only while fresh (0.25 s). At the game's yes: `traversal LE3: the step to <slot> ended
   after T s, W m walked, ...: the game admits the vault from here`, then `CommitCover(..., "the step's end")`.
8. The move: `traversal LE3: #N native action observed: <action>` at its start (as before), and now at its end
   `traversal LE3: #N <kind> (request <vault|climb>, custom action <id> <action>) ended|was interrupted after T s: the pawn went
   H m flat and rose R m; target <slot -> target>` and when walking again `traversal LE3: #N <kind> over: walking again T s after
   its end, the pawn at (x, y, z)`. The floor lock's hold and the base body through it as before (`FloorMoving`).
9. The cue (`CoverCue`, ME2's): the label `Vault` / `Climb up` (the admitted kind, else the slot's) over the cover's top between
   the slot and its target (one `world_trace::Along` per slot), shown where a double A would act (admitted, the step may begin,
   or it walks), within `cueRangeM`; each change logged (`traversal LE3: the cue over <slot> shows|hides: <why>`). Not near a
   ladder (the climb driver's "Use ladder" cue; with `climb = use` the old ladder cue). `plugin/TraversalCue` already draws both
   kinds (ME2's): no host change.

Console (ME3): `mevr traversal near` (the finder and the answers now, as JSON), `go` (what a double A would do, without
controllers), `slots` (the cover list's slots near Shepard); the status's `"cover"` block (`ready`, `stepReady`, `pick`, `found`,
`climb`, `mantle`, `admitted`, `stepOk`, `stepWhy`, `ladderNear`, `listSlots`, `stepping`, the counts, `last`). Off by default:
`mevr traversal requests on` and `mevr traversal gestures on` for a session.

#### 9.8.3 ME1 and ME2 unchanged (compiled code)

Every object of the LE1 and LE2 mods and hosts (build-trilogy, Release) compared section by section with the build of
`e5a45a53` (code, data and each relocation's target by name; debug sections and the COFF timestamp left out; the lane's
`beta7-objdiff.py`, in its scratchpad): ME1's mod 250 of 252 identical, ME2's 251 of 253, the hosts 157 of 160 and 154 of 157.
What differs: `Mod.obj` by its build date strings, the hosts' `Entry.obj` and `MainMenuSettings.obj` by the build's commit string,
and `core/vr/Traversal.cpp`'s object by the new functions only (24 sections added, none of the old ones changed: the rules ME1
and ME2 never call). `game/Le2Traversal`, `game/Traversal`, `game/Le3Traversal` (on LE1 and LE2), `engine/ReflectCheck`,
`TraversalClimb` and every user of the changed headers are identical. So ME2's vault is its own code, byte for byte; its unit
tests (`TestStepTo` and the rest of `tests/TraversalTests.cpp`) pass unchanged.

#### 9.8.4 The run: `tools/le2-halcyon-run/me3-crossings.ps1`

With an ME3 renderer-preview stretch open (`prep.ps1 -Game LE3 -RendererPreview`, `launch.ps1`, `load.ps1` with a career's save:
the console needs a player): `me3-crossings.ps1 -Holder <you> [-Levels ProEar,ProMar,KroGar] [-Only <n>] [-BackM 0.6] [-Tries 2]
[-Scanner <exe>] [-Snapshots] [-Ladders] [-NoOpen] [-WaitS 180]`; `-PlanOnly [-Out <folder>]` needs no game.

1. The scan of each mission (`conversation-scan <ME3 BioGame> nav-<level>.jsonl --game LE3 --nav-graph BioP_<level>` into the run
   folder; a private build of `tools/conversation-scan` in `%LOCALAPPDATA%\MEVR\scanner-me3-crossings` without `-Scanner`).
   `Get-Me3Places`: the `crossing` records with `move` vault or climbUp and `need` bridge or unpathed, one place per (level, move,
   the two regions), specs ordered middle first. On the installed game (2026-11-27, `-PlanOnly`): 18 places (climb up 12, vault
   6) and 7 required ladders, as section 9.3: Earth 0-3 (`BioD_ProEar_200` climb up, climb up, vault; `_400` climb up), Mars 4-8
   (`_210Parking`, `_310Cafeteria`, `_530Gondolas`, `_710Chase` twice: vaults), Menae 9-17 (`_500Gate`, `_600WalkA` four times,
   `_700WalkB` twice, `_800SouthCamp` twice: climbs up).
2. Per mission: `open BioP_<level>`, then `mevr state` every 3 s until game mode 0 (else its places are skipped as "never
   reached gameplay").
3. Per place and try: `mevr stream hold`, `mevr setloc` -BackM (0.6 m) before the spec's start, away from its end, 30 units over
   it; wait for the package's `mevr stream chunks` line `loaded=1 visible=1` (25 s), else touch each `BioTriggerStream` in turn
   (`mevr instances BioTriggerStream`, `mevr stream touch <n>`); `Steer-Face` toward the end; `mevr stream drop`; 2 s.
4. `mevr traversal near` noted, then the double A replayed (`stand:2,a:0.15,stand:0.1,a:0.15,stand:6`), `mevr traversal status`
   every 0.25 s for 10 s (`status-<n>.jsonl`), the log's `traversal LE3:`/`traversal climb:` lines since the try (`lines-<n>.txt`),
   Shepard's place after. `Test-Me3Crossed`: crossed when the game's action 31/32 (vault) or 33 (climb up) began (the status's
   `actionId`, or a line naming it) and Shepard ended nearer the spec's end than its start (a climb up also at least half its rise
   up). A failed try goes again at the place's next spec (`-Tries`).
5. `-Ladders`: each required ladder streamed in, found in `mevr traversal climb ladders` by its node's name, then `ladder.ps1
   -Ladder <n> -Modes dip -Grip hand`.
6. `results.md` (one row a place: crossed or why not), `results.json`, `places.json`, `console.txt`, `steer.txt`.

What the script can't know before it runs: whether `open BioP_ProEar` (and Mars', Menae's) reaches gameplay by itself (the
prologue opens on cinematics; a save inside each mission may be needed); how long a load and its streaming take; whether the
player's place streams a package in on ME3 as on ME2 (else the trigger touches); each slot's facing as the game reads it (the head
is replayed facing the spec's end, the controller's rotation set by `Steer-Face`); how far from the slot `FindCover` and the
natives admit (-BackM 0.6 is inside the step's reach; 0 is the slot marker itself); whether a script blocks a place the graph
calls a bridge; whether the place's enemies (Mars' and Menae's) are awake (god mode is not set by the script).

#### 9.8.5 What the game-run lane checks first, in order

1. The startup line: `traversal LE3: the double A at cover ready ..., the step to the slot ready; the double A itself off by
   default`, and `reflect:` all agree (the new rows).
2. `me3-crossings.ps1 -PlanOnly` (no game): 18 places.
3. One place by hand first: Earth's place 0 (the climb-up tutorial's ledge in `BioD_ProEar_200`) with `-Only 0 -Tries 1`;
   read its `next to` line: does `FindCover` find the slot from 0.6 m, does `CanPerformClimb` say yes with ME2's writes, and
   alone? If only "alone" is no, ME2's writes are what admits it (as on ME2); if both are no, look at the facing (the line's head
   angle) and try `-BackM 0`.
4. Earth's vault (place 2): the mantle action's answer; then the commit's line and the end line (action 31 ended, the pawn on the
   far side).
5. The step: a try from -BackM 1.2 (outside the game's own reach, inside the step's): `the step to ... ended ...: the game admits
   ...` then the move.
6. The whole run (`-Levels ProEar,ProMar,KroGar -Ladders -Snapshots`): `results.md`, 18 of 18 wanted; for each failure the
   `next to` line names which test said no.
7. The cue in a snapshot at one place (the `Vault`/`Climb up` label over the cover, `-Snapshots`).
8. Then the flip (above), and the headset (notes/headset-checklist.md).

#### 9.8.6 [verify] and the owner's questions

- [verify] in the game: FindCover's reach and facing out of cover; `CanPerformClimb` and the mantle action out of cover, with and
  without ME2's writes; the commit's turn of the pawn with the move (does ME3's action play along the pawn's facing, as ME2's);
  the step's stick reaching ME3's walk (`ComputeMovementStickAngle` reads what we write); `CanDoCustomAction(31)`'s side effect
  (it anchors the pawn on FindCover's slot marker when its anchor isn't valid, as the game's own A at cover does) harmless to the
  squad's pathing; the cost of the finder at 10 Hz (`tools/perf-probe.ps1` near cover).
- ME2 parity gap: ME3's staged guard wanted every control released but A (`AllowTraversalGesture`), so with the gun held by the
  right grip (`[Holsters] gripHolds`) or the support grip ME3's double A did nothing, where ME2's vaults (rule 8). **Answered
  2026-11-27, (a):** the grips are let through for the double A as ME2's (`src/mod/Mod.cpp` `AllowTraversalGesture`, ME3 builds
  only: both hands' `squeeze` not counted, and `TraversalHandFree`, ActionHandFree without the support grip's claim; triggers, the
  other buttons and the hands' claims, a grenade, the vent, the radio, a reload, still count). `me3-crossings.ps1 -GunHeld`
  crosses with the right grip held throughout.
- The controller guide's A line names the double A on the sequels ("Double-tap A at a low wall or ledge: vault or climb up"):
  **answered 2026-11-27, yes, with the flip** (the flip's landing above).

### 9.9 The run (lane BETA8, 2026-11-27, the fake headset)

What was run, in 9.8.5's order, and what it found. Every stretch: `prep.ps1 -Holder BETA8 -Game LE3 -RendererPreview -BuildDir
<worktree>\build-trilogy`, `launch.ps1`, `load.ps1 -Save <career>\Save_0031.pcsav` (the Normandy), the runs, `finish.ps1` (each
restore: `verification: 0 differences`). The places and their order are 9.8.4's (`-PlanOnly`: **18 places, climb up 12, vault 6, 7
required ladders**, as the census).

#### 9.9.1 Reaching the missions

- **`open BioP_ProEar` reaches gameplay only after the prologue's opening: about 8 minutes** (from Save 31: the intro movie, game
  mode 10; the cinematic, 8; the elevator talk, `BioD_ProEar_125Elevator` `Seq_ElevatorTalk_and_TrialTeleport`, 7; the committee,
  7 and 8, **two reply wheels**; then the attack and gameplay, mode 0, the pawn `SFXPawn_PlayerSoldier_1`). The wheels wait for a
  reply: `mevr convo pick 0` (`game/SequelConversationWorld`: the reply at a position, on the wheel's own
  `SelectConversationEntry`) answers them. `me3-crossings.ps1` now does it in its wait (`-WaitS` 600 by default) and logs each game
  mode; once in a mission, `-NoOpen` runs further places without the opening again.
- **`open BioP_ProMar` reaches gameplay in about 2 minutes** (movie 10, cinematic 8, movie 10, cinematic 8, then 0; no wheel).
- From the opening's gameplay `mevr setloc` and the triggers stream every Earth place and four of Mars' five. Mars' gondolas
  (`BioD_ProMar_530Gondolas`) never streamed by a trigger (the cable car's script streams them): **`mevr stream show <package> on`
  on the sequels** (new, ME1's test aid: the streaming level's `bShouldBeLoaded`/`bShouldBeVisible` written), which the script now
  tries after the triggers.
- **`open BioP_KroGar` (Menae) reaches gameplay in about 2 minutes, after a squad selection** (game mode 9 then the loadout, 10,
  7, 0). With no squad picked the shuttle's opening waited for ever: the screen's own `ExSelectParty(HenchId1, HenchId2)` before
  `FinalizeParty` (`mevr omni party list` prints the pool's ids and tags; `mevr omni party <id> <id>` picks; the script takes
  Liara and James first), then `mevr omni close` keeps the loadout. **After game mode 0 the opening ignores the player's move input
  for about 1.5 minutes** (`IsMoveInputIgnored`; the guard's `native movement ignored/dead/unknown`), then lets go by itself: the
  script now waits for the guard's word before its tries. Every place past `BioD_KroGar_500Gate` killed Shepard when put there
  (9.9.3): the fixture reaches only the first.
- **A death reloads the career's last autosave**, whatever world that is (Mars' after the first Menae death): `me3-crossings.ps1`
  now checks the world before each place and lists the rest as not reached.
- The script's `near` line (`mevr traversal near`, 2 s after the stream drop) says "scene/menu/focus/hand ownership denies
  traversal" on every try, while the tick's finder (the `next to` line) runs: the console's link isn't the tick's. Read the `next
  to` line, not `near`, for the verdicts.

#### 9.9.2 The two faults found, and the fixes (`game/Le3Traversal.cpp`, ME3 builds only)

1. **The step didn't walk Shepard on ME3's missions: 0.00 m in 32 writes.** On the missions Shepard is a combat pawn
   (`BioPawn.bCombatPawn`), and `BioPlayerController.PlayerWalking.PlayerMove` takes `PlayerMoveCombat` (a call trace:
   `ComputeMovementStickAngle` then `PlayerMoveCombat` every tick), whose acceleration is `PlayerInput.aForward * X +
   PlayerInput.aStrafe * Y` **of the pawn's axes**, normalised (the game's script, read with `conversation-scan --script`); the
   step wrote only what the explore walk reads (`RawJoyUp`/`Right`, `MoveStick`, `MoveStickMag`, `RemappedJoyUp`/`Right`). It
   now writes `aForward`/`aStrafe` too, the push toward the slot in the pawn's frame (`StepStick::pawnStick`); the speed stays
   `MoveMag`'s. ME2's walk reads no `aForward` (its only readers are the flying and photo modes): ME2's step is right as it is.
2. **With `CanPerformClimb` yes, `ClimbCover` began no action** ("was called, but no custom action began (requested)"). The
   climb's own admission out of cover, `SFXCustomAction_PlayerMantleUp.InternalCanDoCustomAction`, takes `FindCover`'s slot only
   while the pawn has **no valid anchor**; the mantle action's ask (`CanDoCustomAction(31)` -> `CanPerformMantleSlow`) calls
   `SetAnchor` on that slot's marker when the pawn hasn't one, so after our asks (every 0.1 s near cover) the climb never found
   its slot. Now the mantle ask puts the pawn's `Anchor` back as it was (`Engine.Pawn.SetAnchor`, journalled), and the climb's
   commit clears a valid anchor for its call (put back if no action began; logged `the pawn's anchor <node> cleared for the
   climb's admission`). This also answers 9.8.6's [verify] on the ask's side effect: there is none left.

New `ReflectCheck` rows: `Engine.PlayerInput` `aForward`, `aStrafe`, `Engine.Pawn.Anchor`, `Engine.Pawn.SetAnchor` (1343 of 1343
agree). The startup line says `the pawn's anchor kept by the asks and cleared for the climb`.

What the admission needs, measured (the `next to` lines): at the prologue's ledge (`CoverLink_0` slot 0) `CanPerformClimb` says no
at 0.60 m and yes at 0.15-0.33 m from the slot, only with ME2's one-call writes (alone: no, at every distance); the mantle
action admits Earth's vault from 0.60 m and from 1.20 m (`CanPerformMantle`, the cover-only test, says no out of cover: as
expected). So the climb needs the step from 0.6 m, the vault none.

#### 9.9.3 The places

`me3-crossings.ps1` (the fixes hot-reloaded), each place's first spec from 0.6 m unless said. Stretch folders under
`%LOCALAPPDATA%\MEVR\sessions\`: `20261127-213134-289-LE3-beta8` (first), `20261127-232403-020-LE3-beta8b` (second),
`20261128-011557-299-LE3-beta8c` (third, as shipped), `20261128-030304-644-LE3-halcyon` (fourth: the gun held on Mars and
Menae, the gondola), each run in `me3-crossings-<time>\` (`results.md`, `lines-<n>.txt`, `status-<n>.jsonl`).

| # | Mission | Package | Move | Result | Seen |
|---|---|---|---|---|---|
| 0 | Earth | `BioD_ProEar_200` (the climb-up tutorial's ledge) | climb up | **crossed** (also from 1.2 m, and with a pistol held) | step 0.21 m in 0.12 s (0.64 m in 0.25 s from 1.2 m), `ClimbCover` 33, 1.09 s, up 1.13 m |
| 1 | Earth | `BioD_ProEar_200` | climb up | **crossed** (also with a pistol held) | step 0.21 m, 33, up 1.13 m |
| 2 | Earth | `BioD_ProEar_200` (the vault) | vault | **crossed** (also from 1.2 m, and with a pistol held) | `MantleCover` 31 at once, 1.34 s, 3.9 m across |
| 3 | Earth | `BioD_ProEar_400` (the last stand) | climb up | **crossed** (also with a pistol held) | step 0.21 m, 33, up 1.13 m |
| 4 | Mars | `BioD_ProMar_210Parking` | vault | **crossed** both ways (also with a pistol held, fourth stretch) | from `CoverLink_122` slot 1: 31 at once; from the other side (`CoverLink_3` slot 1) `FindCover` finds nothing even with the pawn on the slot, and the second stretch didn't cross it; since 9.9.4's anchored ask the step's end vaults it (`the step's end (anchored on the slot): MantleCover(CoverLink_3 slot 1 -> CoverLink_122 slot 1) began the game's custom action 31`, third stretch, as shipped) |
| 5 | Mars | `BioD_ProMar_310Cafeteria` (the counter) | vault | **crossed** | 31 (the counter's glass not broken first: the run teleports past `Shoot_Glass_Hint`) |
| 6 | Mars | `BioD_ProMar_530Gondolas` | vault | **not admitted** (streamed by `mevr stream show`, third stretch) | both ways the step walks onto the slot (`CoverLink_21` slot 13, `CoverLink_39` slot 2: 0.00 m), `FindCover` finds nothing and the anchored ask (9.9.4) says no; the from-side is a region of 51 nodes all in this package, the cable car's own floor, and both cover links are switched by the car's Kismet as it docks (`Cablecar1_MainBase`'s `SeqAct_Toggle` names `CoverLink_21` and `CoverLink_39` among its 12 cover links: `conversation-scan --sequence BioD_ProMar_530Gondolas:Sequence`), a state the teleport skips. Fourth stretch, the toggle fired by hand first (`mevr instances Engine.SeqAct_Toggle 530Gondolas`, `mevr activate <n> 0`, its Turn On): from `CoverLink_21` slot 13 `FindCover` finds the slot and the mantle action admits the vault (the cue: "the game admits it from here"), but `MantleCover` begins no action (three tries: after the step, from 0.3 m, and with the pawn anchored on the slot's marker for the call, a change tried and taken out); from `CoverLink_39` slot 2 still nothing found. The snapshot shows why it may refuse: the car isn't there, an empty berth where the landing should be (the car docks by its matinee). **Not reached in the mission's state** **[verify in the mission, with the car docked]** |
| 7 | Mars | `BioD_ProMar_710Chase` | vault | **crossed** | 31 |
| 8 | Mars | `BioD_ProMar_710Chase` | vault | **crossed** | 31 |
| 9 | Menae | `BioD_KroGar_500Gate` | climb up | **crossed** (third stretch, as shipped) | the step's end: `the pawn's anchor PlayerStart_0 cleared for the climb's admission`, `ClimbCover(CoverLink_24 slot 0)` 33, 1.09 s, up 1.13 m |
| 10-13 | Menae | `BioD_KroGar_600WalkA` (4 places) | climb up | **not reached** | put there, Shepard died before the try (twice: the design level visible, its art level `BioA_KroGar_600WalkA` held hidden by the mission, `shouldShow=0`, and with it shown by `mevr stream show`); the death loads the last autosave, so the run's later tries were in another world (the script now stops a level's tries when its world is left) |
| 14-17 | Menae | `_700WalkB` (2), `_800SouthCamp` (2) | climb up | **not reached** | after the death above (no try in Menae's world) |

**Menae, all of it (2026-12-24, `-FromSaves`: each place from the mission save next to it, `mevr god on`, as shipped):** rows
10-17 crossed, eight climbs up (33, 1.08-1.12 s, up 1.13 m each), two of them (`_600WalkA`) and `_700WalkB`'s and `_800SouthCamp`'s
never reached before. **17 of the 18**; Mars' gondola (row 6) is the one left. Its two mission saves (ProMar 11, 12) put Shepard where
the car would be and he falls ("Critical Mission Failure"): a fault of the generated saves, not of the game or the mod. From save 10 (the station before it) with the package shown (`mevr stream
show BioD_ProMar_530Gondolas on`), the car docked by its own matinee (`mevr instances SFXGame.SeqAct_Interp Cablecar1_MainBase`,
`mevr activate 0 0`, 25 s) and its cover switched on (`Engine.SeqAct_Toggle Cablecar1_MainBase`, input 0), the car is there in the
picture, but from slot 13's place no slot is picked (`pick` null, 13 slots in the list) and no action begins. **Open**: the mission
played through the station's console (or a save whose Kismet state has the car docked), then `mevr traversal near` with free hands.
The package has the same kind of vaults at the far dock (into `BioD_ProMar_620Security`), so check the way off the car there too.

The cue in a snapshot (`2026-11-27_22-07-29-154-left.png`, Shepard 0.6 m before the prologue's ledge, the head pitched -15):
"Climb up" on the ledge's top edge, 0.47 m from the head (`the cue 'Climb up' shows over CoverLink_0 slot 0`).

**The gun held** (`-GunHeld`): with the replayed hands at the chest the right hand sat in the pistol's holster slot, where a held
grip is the holster's (`TraversalHandFree`: `RightHandInSlot()`), so three of Earth's four places refused the double A (no
`double tap` line). In play the gun hand is out in front: the script now draws the pistol (`mevr weapon pistol`, the holsters'
own draw) and replays the hands in view with the right grip held throughout: Earth 4 of 4.

**Ladders** (`-Ladders`, `ladder.ps1 -Grip hand -Modes dip`): Earth's 4.0 m (`SFXNav_LadderNode_7`, down) 4.02 m in 0.56 s,
0.45 s black; Mars' 8.5 m (`BioD_ProMar_240ExteriorWalk` `SFXNav_LadderNode_0`, down) 8.52 m in 0.62 s, 0.53 s black (9.5's
estimate was 1-1.5 s); Mars' 6.1 m (`_710Chase` `_0`, up) 6.57 m in 0.89 s, 0.78 s black. Earth's 6.2 m (`SFXNav_LadderNode_4`, up,
the shooting tutorial's) was refused by the game ("didn't start the climb": `TryUseLadder` false at the foot) **[verify: gated by
the tutorial's state, which a teleport skips]**; two of Mars' never streamed in. The script's ladder lookup had found none until a
regex fix (`Find-Me3LadderIndex`).

#### 9.9.4 The third fault: a vault the game's `FindCover` doesn't find (the anchored ask)

At Mars' parking (`CoverLink_3` slot 1) `FindCover(bWideCheck)` returned no slot even with the pawn standing on the slot after the
step, so neither the vault's ask nor its commit ever ran from that side, while the cover list (the finder's own, `kAnchorOnSlotM`)
named the slot and its vault. The game's own vault out of cover asks `CanPerformMantleSlow` on the pawn's **anchor** when it has a
valid one (`CoverSlotMarker(Anchor)`), so the finder now asks it that way when `FindCover` found nothing: a vault slot from the
cover list with the pawn within **0.35 m** of it is set as the pawn's anchor for the ask (`Engine.Pawn.SetAnchor(slot's
SlotMarker)`, through `ue3::runtime::Call`, journalled), the mantle action asked (`CanDoCustomAction(31)`), the anchor put back if it
says no and kept for the commit if yes (`NearCover::anchored`; the commit logs `double tap (anchored on the slot)` or `the step's end
(anchored on the slot)`; the `next to` line says `anchored on the slot`). It doesn't change a place `FindCover` finds (Earth's four,
Mars' others: the same lines as before), and it runs only on ME3 (`game/Le3Traversal.cpp`). New `ReflectCheck` row: the cover
slot's `SlotMarker` (`CoverLink.Slots.SlotMarker`).

The guard's reasons are now in the log when they change (at most once a second): `traversal LE3: the double A stands down: <why>`
and `... is admitted again` (the reasons in `Guard`'s order: the scene's own refusal, a control held or a hand busy, not on foot
with the game mode, native movement ignored or dead, cover or storm, not walking physics, an action or request pending, reload or
zoom). The mode names in that line are ME1's (mode 9 says "the galaxy map", 10 "a minigame"): on ME3 9 is a GUI screen and 10 a
movie, cosmetic.

**The flip as shipped** (`-AsShipped`: no console toggle; the build's `kDoubleTapByDefault = true` after a fresh start): the startup
line ends `the double A itself on by default`, and Mars' four admitted places crossed with nothing turned on (third stretch,
`20261128-011557-299-LE3-beta8c\me3-crossings-011716\`).

#### 9.9.5 The fourth fault: the action searches again at its start (2026-12-20, the owner in the headset)

The owner's first ME3 session on Earth (`LE3MEVR.log` 21:01-21:15): the cue said "Climb up" and the game's tests said yes, yet
three `ClimbCover`s at `BioD_ProEar_400` `CoverLink_7` slots 1-3 and six `MantleCover`s at `BioD_ProEar_200` `CoverLink_10` began
no action, each right after the commit turned the pawn to the slot (+15 to +33 degrees); the climbs at `CoverLink_0` and
`CoverLink_60` and the vaults at `CoverLink_5` and `CoverLink_4` began. The scripts (read with `conversation-scan --script
grep:StartingSlot --only SFXCharacterClass_Adept`, and `grep:CanPerformMantleSlow --only SFXGame`): neither move takes a slot.
`SFXCustomAction_PlayerMantleUp.InternalCanDoCustomAction` returns TRUE when its `MovementPath` is set, else (local, out of cover,
no valid anchor) calls `FindCover(TRUE)` again and takes `LtSlotIdx` or `RtSlotIdx` by `LtToRtPct < 0.5`, then
`StartingSlot.GetReachSpecTo(its MantleTarget)`; its `StopCustomAction` clears `StartingSlot` and the anchor, the base class's
`MovementPath`. `BioPawn.CanPerformMantleSlow` takes a valid anchor's slot, else the same second search through `SetAnchor`. After
the turn that search found nothing or the neighbouring slot.

**Fix** (`CommitCover`): the move is locked on the approved slot before the call. The climb: the action found among
`BioPawn.CustomActions` by class, its `MovementPath` set to the slot marker's `NavigationPoint.GetReachSpecTo(MantleTarget)` (the
game's own reach spec, what the action computes in cover) and `StartingSlot` to the marker (`LockClimbOn`); the vault: the pawn
anchored on the slot's marker. Both put back if no action began (a stale `MovementPath` would serve the next `ClimbCover`
anywhere). The earlier turned-back retry for the vault stays as a second chance. Where FindCover finds nothing, a climb-up slot of
the cover list under the pawn (0.35 m, enabled, with a reach spec) is admitted on the slot itself (`OnSlotMove`), as the vault
slot was by 9.9.4's anchored ask. The action's fields are in the class package (`SFXGameContent`), not in memory at the
reflection check, so they resolve by name on use; `Engine.NavigationPoint.GetReachSpecTo` has its rows. **[verify in the game]**:
`CoverLink_7` slots 1-3 climb from the double A and from the step; Earth's barrier vaults; Menae's climbs (9.9.3 rows 10-17).
Gotcha: `docs/knowledge/gotchas/second-search-loses-the-approved-slot.md`.

#### 9.9.6 A wider area: the ledge between slots (2026-12-21, the owner: "a wider area to do climbing")

The double A acted only within 1.5 m of a slot's point and with the head within 60 degrees of its direction. A cover link's slots
are often metres apart (their spacing on `CoverLink_7` not yet measured), so standing at the ledge between two climb slots, or anywhere past 1.5 m from
the nearest, found nothing although the game climbs from anywhere along that cover. Now (`vr::traversal::LedgeSpans`, both
sequels' adapters): each slot owns its stretch of the ledge, from halfway to one neighbour to halfway to the other, where the
neighbour allows the same move, is enabled, within 4 m (flat), within 0.6 m of its height and turned at most 45 degrees from it
(not round a corner); a skipped slot index (no move, disabled) breaks the ledge. `PickSlot` and the step (`MayStepAlong`) measure
to that stretch; the walk to the slot itself may be up to `reachM + alongLedgeM` (3 m). The step's facing limit is 75 degrees
(`stepFacingDeg`, was 60). The game's move still starts on the slot (9.9.5's lock), so nothing new is asked of the game: only the
walk is longer. Climbing geometry with no authored slot stays a question for the owner (a new system: ledge detection by traces
plus a move the game has no reach spec for). Tests: `TestStepTo`, `TestCoverMoves` (spans, corners, gaps, steps, disabled).
**[verify in the game]**: a double A at `CoverLink_7` between slots 1 and 2, about 1.4 m from either, walks to one and climbs.

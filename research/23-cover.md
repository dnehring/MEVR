# 23. Cover and crouch in VR (LE1; LE2 in section 7)

2026-10-22. Why Shepard snapped into cover against walls in VR first person (and the view dropped to
third person), how ME1 enters cover and crouches, how we turn the snapping off, and the physical
crouch that replaces it.

Sources, all read-only and local: `SFXGame.pcc` and `Engine.pcc` decompressed with the game's Oodle
DLL and read with the scratch UE3 bytecode disassembler ([20](20-melee-and-grenades.md) section 2);
`BIOGame.ini` and `BIOInput.ini` in `CookedPCConsole\Coalesced_INT.bin` ([19](19-body-holsters.md)
section 6); GhidraMCP on the LE1 project; the LExSDKv2 headers. RVAs for 2.0.0.48602, names recorded
in `tools/ghidra/symbols-le1.csv` (`_guess` = role inferred). Nothing extracted is kept or committed.

## 1. How the player enters cover

**There's no cover button.** A is `Console_Action` = `OnRelease StormOff | OnHold 0.3 StormOn | OnTap
0.3 TapAction`. `SFXGameModeDefault.TapAction` (bytecode) tries, in order: `TrySkipElevator`, `Used`
(use, talk, open, pick up), `TryFallOrClimb`, `TryEnterVehicle`, and last `TryExitCover`. So A only
*leaves* cover. Holding it is `StormOn` (sprint): only with the move stick pushed forward
(`RemappedJoyUp > 0`), and never in cover.

**Cover is taken by the pawn's native tick** (GhidraMCP):

- `ABioPawn::Tick_guess` (`0xAA0C20`) calls `TickCover_guess` (`0xAB0FC0`) first. For the player (and
  NPCs with `bTestNPCCover`) it counts `CoverTimer` (`+0x984`) up to `CoverPlayerInterval` (`+0x97C`,
  0.1 s in `BIOGame.ini`; NPCs `CoverNPCInterval`, 0.2 s), then:
  - out of cover: `TryAcquireCover_guess` (`0xAB1430`);
  - in cover: the trace again with the kept normal; `CoverType` updated, or, if it's gone, the script
    event `LeaveCover` (`0xAA48E0`).
- `TryAcquireCover_guess (this)`:
  1. `CoverTrace_guess` (`0xAA92F0`; this, `FVector* outNormal`, `BYTE* outType`, `BOOL keepNormal`): a
     pure query. Without move input (`Acceleration` about zero) there's no cover. Otherwise three line
     checks `CoverTestDistance` (80 units) ahead along the move, left and right of it (the cylinder's
     radius), each hitting a surface that faces back within the cover module's angle; then line checks
     stepping up the wall. If they reach the top still hitting: type 1 (standing, high cover); if one
     misses on the way up: type 2 (mid-level, low cover).
  2. The move's angle off the surface (`acos(dir2D · -normal)`) must be within `CoverTestAngle` (20
     degrees: "push the stick within this angle into cover to enter", says the ini).
  3. The camera's direction (a script event on the controller) must be within `CoverTestCameraAngle`
     (60 degrees) of it.
  4. Then: `CoverType` (`+0xA55`) = the type, `bInCover` (`+0xA40` bit `0x20`), the cover state
     (`0xAB2340`), **`ProcessEvent(PlayerAcquiredCover)`** with no parameters, and a tutorial/metrics
     notification `EnterCover`.
- `SFXPawn_Player.PlayerAcquiredCover` (bytecode): the default cover action and lean bias,
  `SFXModule_Cover.PlayerEnteredCover`, a 0.5 s `NotifyFinishedCoverAlign` timer,
  `ShrinkCollisionForCover`, the squad's `onPlayerEnterCover`, `SetAnimatedTransitionPending`, and
  `BioPlayerController.OnEnteredCover` → `GotoState('PlayerInCover')`. Its `BeginState` crouches the
  pawn in low cover (`CoverType == 2` → `ShouldCrouch(true)`).
- The camera: `SFXCameraSetup.GetCameraMode` picks `GetCoverCameraMode` while `IsInCover`; the cover
  modes hook the `CoverSlot` actor ([18](18-camera-and-hands.md)), and Halcyon's `FpStateForClass`
  (`head_aim.cpp`) leaves them third person. **That's the reported bug:** walking into a wall in VR
  pushes the stick into it, and the camera faces it, so the game snaps Shepard into cover and the view
  leaves first person.
- `IsInCover` (`0xA9C8E0`): for the player `CoverType != 0 && CoverAction != 13` (`CA_Aimback`); for NPCs
  `bInCover`.
- Scripts and Kismet: `BioSeqAct_UseCover`, `BioAI_*`, `BioBaseSquad` cover functions drive AI pawns
  only. Nothing else puts the player in cover.

**Leaving cover** (bytecode):
- `BioPlayerController.PlayerInCover.PlayerMove`: the stick pulled back for `CoverBreakTimeThreshold`
  (0.08 s) → `PushOffCover` (if the camera faces the slot) and `LeaveCover`; and **whenever the pawn is
  no longer `IsInCover`, `GotoState('PlayerWalking')`**, so the controller follows the pawn.
- `SFXGameModeDefault.TryExitCover` (A's tap): returns during an animated transition or with the
  scope up; else `PushOffCover` (`PlayerPushOffCover`: a short push away from the wall along
  `CoverNormal`) then `LeaveCover`.
- `BioPawn.LeaveCover` (event): if `bInCover`, `CoverType = 0`, `SetCoverAction(0)`, lean bias 0,
  `PlayerLeftCover`, `ClearCoverState`, and unless the controller is in `PlayerInAimBack`,
  `RestoreCollisionFromCover` and `ShouldCrouch(false)`.

## 2. Turning the snapping off

| Way | What it does | Verdict |
|-----|--------------|---------|
| Refuse `PlayerAcquiredCover` (a ProcessEvent pre-handler) | The native half (`CoverType`, `bInCover`, the cover state) is already written when the event fires: the pawn would be half in cover. And the host's hook only has post-handlers (a host change). | no |
| A game setting | None: `BIOGame.ini`, `BIOInput.ini` and the profile have no cover toggle. | none |
| Write `CoverTestCameraAngle` (or `CoverTestAngle`, `CoverTestDistance`, `CoverPlayerInterval`) on the player's pawn | Works without a hook, but writes config state on each new pawn and must be put back. | the fallback we didn't need |
| **Refuse the native acquisition test for the player's pawn** (a pre-hook on `0xAB1430`) | The game never enters cover and nothing is written; NPCs and the in-cover tick are untouched; A and sprint unchanged. | **chosen** |

The hook (`engine/cover_acquire`, mod side, hot-reloadable like `engine/bone_pose`) skips the test only
for the pawn `game/posture` names: the player's, in VR on foot, with `[Hands] noCover = 1`. To say when
an entry was refused, it runs the game's own trace (`0xAA92F0`, a pure query, called the same way the
test calls it) and the move-angle check; the camera check is left out. Logged once per change:
`posture: refused a cover entry: low (crouching) cover ahead, the move N degrees off its normal`.

**A cover Shepard is already in** (taken before the setting applied, or with the hook missing) is left
the A button's way: `SFXGameModeDefault.TryExitCover` through ProcessEvent, asked every 0.25 s while it
refuses (an animated transition, the scope); after 2 s `BioPawn.LeaveCover`, the game's own cover-lost
path (the controller then leaves `PlayerInCover` by itself). Nothing traps the player: the stick's pull
back and A still work as before.

## 3. How the player crouches

- **L3** is `Console_Crouch` = `SFXGameModeDefault.ToggleCrouch` (a toggle; keyboard: Left Ctrl). It
  returns while sprinting (`bStorming`) and in the lean cover actions (3, 4); else
  `Pawn.ShouldCrouch(!bIsCrouched)`.
- `BioPawn.ShouldCrouch(bool)`: `Pawn.ShouldCrouch` sets `bWantsToCrouch` (Pawn `+0x63C` bit `0x8`);
  crouching also resets the mount attempt and `m_oBehavior.SoftResetMovementAndAnimationState()`.
  The engine then crouches on its next move (`APawn::Crouch_guess`, `0x4A1BF0`, sets `bIsCrouched`,
  bit `0x10`; both virtual) and stands only where there's room (`UnCrouch_guess`, `0x4AEEE0`), with the
  `StartCrouch` / `EndCrouch` events lowering the eye height and the mesh.
- Other callers: `BioSeqAct_Crouch` (Kismet), low cover (above), `LeaveCover` and `OnExitedAimback`
  (stand), and **`PlayerWalking.PlayerMoveExplore`: with the weapon away, any move input stands Shepard
  up** (ME1 has no crouch-walking out of combat); `PlayerMoveCombat` allows it.
- Sprint keeps `bStormingWasCrouched`; ToggleCrouch refuses while sprinting.
- The camera: `SFXCameraSetup.GetCombatCamera` picks `CombatCrouchCam` / `CombatCrouchTightAim` while
  `bIsCrouched`, whose `HookOffset` is 45 units lower than the standing modes' (90 → 45,
  [18](18-camera-and-hands.md)). Exploration keeps `ExploreCam` (the `Camera` bone moves with the
  animation). Halcyon writes only the modes' `Offset`, so **in combat the game's crouch lowers the view
  about 45 units on top of Halcyon's lean** **[verify]**: the mod logs the view's height above Shepard
  0.75 s after each physical crouch or stand (`posture: ... the view is N units above Shepard's origin
  (was M: ±D)`).
- Crouching makes Shepard a smaller target and quieter (`m_fCrouchNoiseModifier` 0.5).

## 4. Physical crouch

The user's report: crouching for real lowers the view (Halcyon's lean: `[HEADCTRL] viewUU` up to −15
units at 50 units/m), but the game's crouch, the smaller target behind low cover, never engages.

**Measure** (`core/ik/Posture`, `game/posture`): the eyes' height as a fraction of the standing eye
height.
- With a floor (host v10, `core/xr/Floor`: STAGE or LOCAL_FLOOR): the head's height above it over the
  standing eye height learned the way the holsters learn it (`ik::body_slots::StandingHeight`: taken at
  a recenter, then a slow-rising maximum; reset for a new session).
- Without one: how far the head dropped below where it stood, in Halcyon's tracking space, over
  `[Holsters] eyeHeightM` (1.65 m). Halcyon's recenter re-origins that space at the head
  (`DoRecenter`), so the head stood at height 0 then; between recenters the reference is a slow-rising
  maximum too. The log names the source.

**Decide** (`ik::posture::CrouchDetector`, unit-tested): crouched once the fraction stays below
`crouchBelow` (0.75) for `crouchDwellS` (0.2 s); standing again once it stays above `standAbove` (0.85)
as long (hysteresis: hovering at one threshold, or between them, changes nothing).

**Act** (`ik::posture::CrouchArbiter`, unit-tested): `BioPawn.ShouldCrouch(true / false)` through
ProcessEvent, what L3's ToggleCrouch calls, **on changes of the physical posture only**:
- L3 (a toggle) and the game's own changes (explore movement, sprint, scripts) are kept until the next
  physical crouch or stand: the two never fight. A physical change that finds the game already there
  makes that posture "ours", so standing up releases a crouch L3 began while the player crouched.
- A change while sprinting waits until the sprint ends (ToggleCrouch refuses then too). A change the
  game doesn't take is asked 3 times, then dropped.
- Back from a menu, conversation or the Mako, a crouch of ours stands up if the player has; a crouch
  the game dropped meanwhile comes back if the player still crouches.
- A crouch of ours is released (Shepard stands) when `physicalCrouch` goes off, when VR has been gone
  for 2 s (no host view: headset asleep, VR off), and when the mod unloads.

**When:** VR on foot only: the host's head-tracked view, game mode 0 (not the Mako, conversations,
menus, cutscenes), the player a BioPawn. Halcyon's first-person toggle (K) isn't visible to the mod;
our deploy has first person on from launch.

**Settings** (`[Hands]` in `ASI\LE1MEVR.ini`, added to an existing file with their defaults):
`noCover = 1`, `physicalCrouch = 1`, `crouchBelow = 0.75`, `standAbove = 0.85`, `crouchDwellS = 0.2`.

## 5. Open questions

- **[verify]** The view in a combat crouch: the game's crouch camera (45 units lower) plus Halcyon's
  lean may put the eyes lower than the player's. If it feels like the floor jumps up, the fix is a
  view seam (the host keeping the standing hook height while the crouch is physical) or matching the
  crouch modes' `HookOffset` to the standing ones; both touch the view, so decide after the headset.
- **What the player loses with cover:** `SFXGame`'s script uses of the player's cover state are all
  gameplay: the camera, input (`BioPlayerInput.PostProcessInput`), movement, sprint, the wheels'
  move delay, aim snapping, and `BioPawnBehavior.ProxyTakeDamage`'s protected cone
  (`SFXGameConfig.bCoverProtectedCone`, true in `BIOGame.ini`). Read again 2026-11-05 (the script
  decompiled locally with Legendary Explorer's core, the difficulty table from `Coalesced_INT.bin`):
  for the player and the squad (classifications 5 and 6), **in cover and not leaning out**
  (`IsInCover() && !IsInCoverLeaning()`), a hit whose shot comes from the cover's far side (its direction
  against the wall's normal: `dot(shot, -CoverNormal) < -0.3`, within about 72 degrees of the normal)
  and from more than 300 units (3 m) away has its damage multiplied by `1 - CoverDamageReduction`. The
  difficulty handler's `CoverDamageReduction` (`SFXDifficultyHandler`, `Level<N>DifficultyData`) is 1.0
  on Casual and Normal and 0.9 from Veteran up: **no damage at all from the front on the two lower
  difficulties, a tenth of it above.** With `noCover` the player is never in cover, so a VR player has
  none of it (the squad keeps it). What still protects is the level's geometry: an enemy's shot is a
  trace from its muzzle toward a bone of the target (`BioAiController.GetAimLocation`: the target's
  `GetTargetZoneLocation`, native, its zones the appearance's `m_aTargetZone`; or the target's location
  plus a step-out offset when the native `GetStepOutRelativeLocationToTarget` gives one **[verify]**) plus a random error of the weapon's drift angle (doubled in a
  combat action state), so a wall between the muzzle and a lowered Shepard stops it. The physical crouch
  is the game's own `ShouldCrouch`, which lowers the skeleton and the collision as low cover's crouch
  does, and halves the noise Shepard makes (`BioPawn.m_fCrouchNoiseModifier` 0.5). Since 2026-11-05 VR cover gives the
  cut back with the head as the game's "leaning out" (section 6). Level scripts
  (tutorial hints) weren't searched: **refuted 2026-11-26**, ME2's and ME3's do wait for the player to take cover (section 9).
- **[verify]** Whether the explore-mode stand on move input feels wrong in VR (crouch, then step: the
  game stands Shepard; the physical posture acts again only on the next stand and crouch).

## 6. VR cover: the game's cover protection, taken with the body (2026-11-05)

The user asked whether crouching behind cover protects a VR player: with `noCover` it didn't, beyond the wall itself
stopping shots (section 5). Built the same day and measured in the game on the fake headset (section 6.2's last bullet).

### 6.1 What each game gives a player in cover

Read from each game's script (decompiled locally with Legendary Explorer's core) and its config (unpacked from the
game's coalesced file); the player's game data, none of it in the repository.

| | LE1 (`BioPawnBehavior.ProxyTakeDamage`) | LE2 (`SFXGame.ModifyDamage`) | LE3 (`SFXPawn_PlayerParty.ModifyDamage`) |
|---|---|---|---|
| Who | player, squad | player, squad | player's party |
| When | `IsInCover() && !IsInCoverLeaning()` | `IsInCover()`, not leaning | `IsInCover()`, not leaning, the slot not `bUnsafeCover` |
| Cone | the shot's direction (instigator to hit) against `-CoverNormal` below -0.3, more than 300 units | the same against the cover slot's rotation (`CurrentLink.GetSlotRotation`), unless the damage type `bIgnoresCoverDirection` | the same, unless the damage type `bIgnoresCoverDirection` |
| In the cone | damage x (1 - `CoverDamageReduction`): 1.0 on Casual and Normal (none), 0.9 above | zero | `Global_CoverMultiplier = -CoverDamageReduction` (1.0 on the two easiest levels, 0.9 above); a projectile is stopped |
| Otherwise in cover | whole | x `PlayerCoverDamageMultiplier` 0.75 | whole |
| Leaning out | whole | x `PlayerCoverLeanDamageMultiplier` 0.75 | whole |
| Out of cover | whole | whole | `Global_OutOfCoverMultiplier = NoCoverDamageBonus`: +0.4 from Normal up |

The cone is the same in all three: within about 72 degrees of the cover's normal, from beyond 3 m. LE2 also shortens the
shield regeneration's wait in cover (`PlayerCoverRegenTimerMultiplier` 1.5). The 2026-11-13
[LE2 script inspection](le2-movement-source.md) confirms an additional shield-delay timer decrement when
`bFastCoverRegen` is enabled and the pawn is in cover without leaning; this does not directly multiply recharge amount.
Runtime applicability/timing remain **[verify]**. That inspection also confirms LE2's damage-direction exception above.

### 6.2 The VR rule (all three games) and LE1's module

- **The rule** (`core/vr/VrCover`, unit-tested in `tests/VrCoverTests.cpp`): for one hit, trace from the headset's eyes
  toward the shooter's eyes; if a surface stands within `reachM` (1.2 m) of the eyes, the head is hidden behind cover from
  that shooter: in cover, not leaning. Traced from the eyes so the surface found is the player's own cover, not one near
  the shooter. The cover's facing for the game's cone is the surface's flattened normal, turned toward the player; a top
  or an overhang (normal steeper than 0.7) takes the shot's flattened direction; a shooter straight above gives none. The
  head is the game's "leaning out": raised over the cover to shoot, the eyes are in the open and the hit is whole.
- **LE1** (`game/VrCover`, mod side; `[Cover] protect`, `reachM`, `log` in `ASI\LE1MEVR.ini`, appended by the module):
  `engine/call_function` has answer handlers now (a call without parameters, script or native, skipped and its return
  value written, with the calling frame's Locals: `adapter::kFrame.locals`, 0x2C in LE1 and LE2, 0x30 in LE3). While
  `posture::RefusingCover()` (VR on foot with `noCover`) the module answers the damage call's `IsInCover` for the player's
  pawn: its frame gives the shot (`InstigatedBy`, `HitLocation`, `pDamageCausingActor`), `Actor.Trace` with actors (a
  pawn in the line is looked past, at most twice) finds the first surface, and when covered `IsInCover` answers true,
  `IsInCoverLeaning` false (that frame only) and `BioPawn.CoverNormal` holds the facing until the call returns (a post
  handler on `ProxyTakeDamage`, journalled; also put back each tick). The game's own code then applies its cone, distance
  and `CoverDamageReduction`. The shooter's eyes are its pawn's location plus `Pawn.EyeHeight`; with no instigator, the
  damage causer's location (the game's own fallback). Nothing changes outside the damage call: no cover state, camera or
  animation. Both natives have no opcode of their own (`NativeIndex` 0, flags `0x20401`) and `ProxyTakeDamage` is called
  from `BioActorBehavior.TakeDamage`'s script, so both calls pass through `UObject::CallFunction`.
- **Logs** `vr cover:` (a covered hit every 2 s at most, every judged hit with `log = 1`; the heartbeat's counts);
  snapshot `"mod"."vrCover"`. **Console** `mevr cover` (status), `mevr cover test` (every awake hostile judged now: the
  head hidden or not, by what, how far, and whether the game's cone would cut a hit on Shepard from it), `mevr cover pawns`
  (every awake pawn, nearest first, judged from its location) and `mevr cover hit <damage> <n>` (the game's own
  `BioActorBehavior.TakeDamage` on Shepard's behaviour from pawn n's place, without an instigator so no friendly-fire
  refusal, the damage object of pawn n's weapon or any live weapon's; Shepard's health and shields before and after, and
  what VR cover judged), `mevr cover on|off` (an A/B override until the mod reloads).
- **No menu row yet** (file only): it restores the game's own rule and is on by default.
- **The script hook goes in for it** (`Mod.cpp`): while posture refuses the game's cover the CallFunction hook is put in,
  controllers or not (it used to wait for hand aim, which the fake headset's untracked controllers never turn on).
- **Measured 2026-11-05** (fake headset, the VR career's save on UNC20, a Casual or Normal difficulty since the covered cut
  was whole; the squadmate frozen with the game's `DisableAi` and used as the shooter by `mevr cover hit 30 0`; Shepard
  moved with `mevr setloc`; `mevr cover probe` found the prefab module's walls): Shepard's eyes 0.70 m behind the module's
  far wall (`StaticMeshActor_76`, facing him), the squadmate 32.7 m away beyond the module: judged covered, the game's cone
  cuts it, and two hits of 30 left health 105 and shields 63 as they were. The same spot with `mevr cover off`: shields 63 to
  40.3 (the game's `PlayerDamageTaken` scales 30 to 22.7). 5.1 m from the wall: cover too far, 63 to 40.3. In the open, the
  squadmate 4.3 m away: exposed, 40.3 to 17.7. No `call function:` warning; posture refused no cover entry (the game's
  cover was never taken). Not measured: a hostile's own shot (the instigator branch: its controller's pawn and eye height),
  and the head raised over low cover (the fake headset's head is fixed at standing height) **[verify]** in combat.

### 6.3 LE2 and LE3

The same rule serves both; each needs its own hook into its damage code, and neither game's reflection layout is
measured yet (research/34: our layer stands down there), so neither is built. The plan:
- **LE2** (built and measured 2026-11-14: section 7; the second option was impossible, the shields take the hit inside
  the call): in `SFXGame.ModifyDamage`'s frame, answer `IsInCover` true and `IsInCoverLeaning` false for the player as
  LE1 does; its cone reads `TargetBP.CurrentLink.GetSlotRotation(TargetBP.CurrentSlotIdx)`, which has no link for a VR
  player, so either answer `GetSlotRotation` too (it has a parameter: the answer handler would need to consume it) or
  apply the cone ourselves and set the out parameter `Damage` after the call (a ProcessEvent or CallFunction post-handler
  that sees the parameters). Whether LE2's cover snapping is a problem in VR at all (it's a button there) **[verify]**.
- **LE3**: as LE2, plus the out-of-cover bonus (+40% from Normal up) must not hit a VR player who is behind cover:
  `Global_OutOfCoverMultiplier` is set in the `else` of `IsInCover()`, so answering it true also removes the bonus.

## 7. ME1's cover system on ME2 (2026-11-14, lane F)

The owner: "We have a cover system for me1 that we need to ensure transfers here", and later the same day "We won't snap
to cover for VR, it's not a realistic experience. It risks the same problems of our skeleton not matching our players
position in space." So all three of ME1's parts carry over with ME1's settings and defaults (`[Hands] noCover = 1`,
`physicalCrouch = 1`, `crouchBelow = 0.75`, `standAbove = 0.85`, `crouchDwellS = 0.2`; `[Cover] protect = 1`, `reachM =
1.2`, `log = 0`, all in `ASI\LE2MEVR.ini`). The spec was research/le2-vrik-audit.md "ME1's cover system on ME2". Same
modules as ME1 (`game/Posture`, `game/VrCover`, `core/vr/VrCover`, `core/ik/Posture`), with ME2's names where the game
forces them.

**How ME2 was read** (a weaker model can repeat it; the outputs are game code, kept in a scratch folder, never in git):
the script with `local-tools\le2-inspection-root\conversation-scan.exe "<ME2>\BioGame\CookedPCConsole" <out.txt> --game LE2
--script <Class.Function> --only SFXGame.pcc` (or `--script grep:<word>`; Engine's with `--only Engine.pcc`); the natives with
`tools\ghidra\decompile.ps1 -Game LE2 <rva|-Search name>`. RVAs are of `MassEffect2.exe` 2.0.0.48602 (PE timestamp
`0x60AEEFA5`).

### 7.1 No cover snapping

**ME2 has no automatic cover test for the player** (Ghidra, every native with "Cover" in its name, `-Search Cover`): the
only native that looks for the player's cover by itself is `ABioPlayerController::UpdateCover` (`0xACE2A0`, called from the
controller's tick `0xACD670` and from `execUpdateCover`). It calls FindPlayerCover's implementation (`0xB6E6C0`) and then
only ProcessEvents the HUD (the A prompt for cover, climb and mantle): it never sets `CurrentLink` or calls `AcquireCover`.
So engine/CoverAcquire (ME1's native test hook) stays LE1-only, and `posture::WantsCoverHook()` is false on ME2.

**ME2 takes cover only through one script function**, `BioPlayerController.TryAcquireCover` (an exec, no parameters, returns
bool): A's input alias runs it (an exec through ProcessEvent), and `BioPlayerController.CheckStormToCover` calls it from a
sprint (script, through CallFunction). Its body, in order: `FindPlayerCover(FoundCover, TRUE)` (or `FindPlayerCover(FoundCover)
|| FindPlayerCover(FoundCover, TRUE)` unless `CoverRespectsRotation`), and `return FALSE` if nothing was found; in exploration
`SetActionState(1)` and `return TRUE` (A next to cover draws the weapon); `CancelReload()`; `IsInAnimatedTransition()`,
`CanPerformEnterCover()`; then `AcquireCover(FoundCover)` (which calls `BioPawn.PlayerCoverAcquired`: `SetCovPosInfo`,
`CurrentLink.Claim`, `OnEnteredCover`, `GotoState('PlayerInCover')`). `FindPlayerCover` (`execFindPlayerCover` `0xB38800`:
`iNative 0`, flags `0x424401`, `native final`) has no other script caller.

**The block is one point** (`game/Posture`, `OnFindPlayerCover`): a CallFunction post-handler that sees the calling frame
(new in engine/call_function: `AddFramePostHandler`, the frame's Node and Locals after the call) makes FindPlayerCover's
answer false when its caller is `BioPlayerController.TryAcquireCover` and its context is the player's controller, while
posture refuses cover (VR on foot: game mode 0, the host's head-tracked view, not calibrating; `[Hands] noCover = 1`).
TryAcquireCover then returns FALSE at its first line: no snap, no reload cancelled, no explore-to-combat switch. What it
doesn't touch: the A button itself (use, and lane E's out-of-cover mantle: `CanPerformMantle`, `MantleCover`, `ClimbCover`,
`BioCustomAction_CoverMantle`, `TryClimbOrMantleCover`), any ProcessEvent call of FindPlayerCover (C++ through
`ue3::runtime::Call` never passes CallFunction), and UpdateCover's native call. Log `posture: refused a cover entry:
BioPlayerController.FindPlayerCover found cover for TryAcquireCover ...` (one press asks twice and counts once; a sprint against
cover asks every 0.3 s: logged at most every 2 s, the heartbeat counts the rest). The result write is journalled
(`Posture.findPlayerCover`).

**The HUD's "take cover" prompt** would offer what A no longer does. UpdateCover ProcessEvents
`MassEffectGuiManager.ShowCoverWidget` (or `HideCoverWidget`) on the GUI manager every tick (both are script events with
empty bodies; the GUI manager is `MassEffectGuiManager Transient.SFXEngine_0.SFXGameViewportClient_0.MassEffectGuiManager_0`).
A ProcessEvent post-handler on every `ShowCoverWidget` (`FindFunctionsNamed`: overrides included) calls the game's own
`HideCoverWidget` on the same object at once, under the same switch, before anything is drawn. The climb/mantle prompt
(`ShowClimbMantleWidget`, shown only in cover) is untouched, so lane E's cue is the only vault prompt. Logs `posture: the
HUD's cover prompt ... is hidden again` once, and the heartbeat's `posture: this period the HUD's cover prompt shown N times,
hidden again M times`.

**The sprint into cover:** `BioPlayerController.CheckStormToCover` (`if (bStorming && m_bEnableStormToCover)
TryAcquireCover()`, called from native code; `m_bEnableStormToCover` is on in ME2's config) goes through the same
TryAcquireCover, so the same block refuses it; the sprint itself (`bStorming`) is untouched.

Why not the other points: `TryAcquireCover` through ProcessEvent can't be skipped (the host's hook has post-handlers only);
its other calls (`IsInAnimatedTransition`, `CanPerformEnterCover`) come after `CancelReload` and the explore switch;
`AcquireCover` and `PlayerCoverAcquired` take a struct parameter (an answer handler skips only calls without parameters); a
native hook on FindPlayerCover's implementation would also blank the HUD's prompt and any C++ caller, lane E's route among
them.

A cover already taken (a script, or `[Hands] noCover = 0` before VR came on) is left as on ME1, with ME2's
`SFXGameModeDefault.TryExitCover(bool bForceExit)` called with `bForceExit = true` (without it, it leaves only with the move
stick pushed during a lean or peek), never while `BioPawn.IsInAnimatedTransition()` (a cover move under way); after 2 s
`BioPawn.LeaveCover` (which clears `CurrentLink` to None). ME2's IsInCover (`0xAA4CC0`): `CoverType (+0xAA2) != 0 &&
CurrentLink (+0x8AC) != None && CurrentSlotIdx (+0x9C0) >= 0`; IsInCoverLeaning (`0xAA4CF0`) adds `CoverAction (+0xAA3)` in
3..5.

Test tools: `mevr cover snap on|off|auto` (the snapping allowed, refused, or as the file says, until the mod reloads; it
applies from the next tick), `mevr cover acquire` (TryAcquireCover through ProcessEvent: what A does next to cover; its
answer, the refusals, Shepard before and after), `mevr cover where` (place, IsInCover, CoverType, CoverAction, CurrentLink,
CurrentSlotIdx, crouch, sprint, the storm-to-cover flag, prompts hidden), `mevr cover links [n]` (the nearest CoverLinks).
Recordings: `tools/make-walk-recording.py` plan segments `crouch` (the head and hands `--crouch-drop` m lower, default 0.6),
`a` (the right controller's A held: a tap with `a:0.15`) and `sprint` (A held, the left stick forward); replay with `-Inputs`
for the buttons.

### 7.2 Physical crouch

ME1's rules unchanged (`core/ik/Posture`'s detector and arbiter; research/23 section 4). The call is ME2's
`Engine.Pawn.ShouldCrouch(bool bCrouch)` (it only sets `bWantsToCrouch`): ME2 has no `BioPawn.ShouldCrouch` override (ME1's
also reset the mount attempt and the movement animation state); `BioPawn.SetShouldCrouch` is an event calling it;
`BioPawn.StartCrouch`/`EndCrouch` move the mesh by the height adjust as the engine crouches. **ME2 has no crouch button**
(no `SFXGameModeDefault.ToggleCrouch`), so nothing of the player's fights a physical crouch: the callers are the AI (cover,
firing), `PlayerInAimBack` (cover's aim-back), `BioSeqAct_Crouch` (Kismet) and, as on ME1,
`BioPlayerController.PlayerWalking.PlayerMoveCombatOrExplore`, which stands Shepard up on any move input out of combat. The
arbiter treats those as the game's own changes (kept until the next physical change). The sprint waits as on ME1
(`BioPlayerController.bStorming`). With no snap there is no cover crouch to fight either.

### 7.3 VR cover

ME2's rule (`SFXGame.ModifyDamage`, called from `SFXModule_Damage.SFXTakeDamage`; the player's module is
`SFXModule_DamagePlayer`), for `SFXPawn_Player` and `SFXPawn_Henchman`: `IsInCoverLeaning()` first (x
`PlayerCoverLeanDamageMultiplier`), else `IsInCover()`: if `!DamageType.default.bIgnoresCoverDirection && Normal(HitLocation -
InstigatedBy.Pawn.Location) Dot Vector(TargetBP.CurrentLink.GetSlotRotation(TargetBP.CurrentSlotIdx)) < -0.3` and `VSize(...)
> 300`, then `Damage = 0; Momentum = 0; return`; otherwise x `PlayerCoverDamageMultiplier`; out of cover, the
`SFXGameEffect_NonCoverDamageResistBonus` effect. **Everything after it in the same function, the shields and armour among
them** (`SFXInventoryManager.ProcessDamage` -> `SFXShield_Base.ApplyDamage`), runs inside ModifyDamage, so a Damage set after
the call would have reached the shields already: "apply the cone ourselves and set the out parameter after the call" can't
work. The cut must be the game's own `return` inside the call.

**The cone's facing.** A VR player has no `CurrentLink` (`LeaveCover` sets it to None, and with no snap it is never set),
and a call on None never reaches CallFunction (UE3's context opcode skips the call and zeroes the rotator: the cone would face
world +X). So for the one damage call:
1. `IsInCoverLeaning` (answer handler, caller ModifyDamage, context the player's pawn): the player's real cover is asked
   first through ProcessEvent (`IsInCover`); in the game's own cover nothing is answered (its rules). Else the VR rule judges
   the hit (`core/vr/VrCover`, the trace from the eyes, `reachM`), from the instigator's pawn (location plus EyeHeight); with
   no instigator nothing is answered (the game's cone has no shooter either). Covered: answered false (not leaning out).
2. `IsInCover` right after: answered true. Unless the damage type's default `bIgnoresCoverDirection` is set (read from its
   class default object; a damage class without one isn't answered), `BioPawn.CurrentLink` holds **CoverLink's class default
   object** (journalled, `VrCover.currentLink`): never in a level, and its `GetSlotRotation` (`0x490050`) returns its own
   Rotation for any slot of its empty Slots array (`SlotIdx < 0 || SlotIdx >= Slots.Num`).
3. `CoverLink.GetSlotRotation` (a frame post-handler, caller ModifyDamage, the same frame): its rotator replaced by the hiding
   surface's facing turned to point into the cover (yaw `atan2(-n.y, -n.x)`, pitch and roll 0: Vector() of it is ME1's
   `-CoverNormal`), journalled (`VrCover.slotRotation`), and `CurrentLink` put back to None at once.
4. ModifyDamage's post-handler and every tick put back anything still held.
The game's own code then applies its cone, its 300 units, zero or its in-cover multiplier, its `bIgnoresCoverDirection`
exception and its damage-calculation records. No cover state, camera or animation outside the call.

Test tools on ME2: `mevr cover [on|off | test | pawns | probe <yawDeg> [rangeM] | put <me|n> <x> <y> <z> | hit <damage> <n>]`.
`hit` is the player's damage module's own `SFXTakeDamage` (found on the module's class: `SFXModule_DamagePlayer`) with pawn
n's controller as the instigator (ME2's cone needs `InstigatedBy.Pawn`) and the pawn as the causer; a hostile's hit takes the
default damage type (`SFXDamageType_Default`), a friend's a loaded damage type whose defaults have `bDamagesFriends`,
`bHealthDamage` and not `bIgnoresCoverDirection` (ModifyDamage refuses a friend's hit otherwise), named in the answer. Health
is `SFXModule_Damage.CurrentHealth`, shields the sum of `SFXShield_Base.CurrentShields` over the pawn's inventory chain (as
SFXTakeDamage adds them). `put` is `Engine.Actor.SetLocation` (ME1's `mevr setloc`).

**Open, the owner's choice:** ME2 also shortens the wait before the shields recharge while in cover (`SFXShield_Base.Tick`:
with `bFastCoverRegen`, a pawn in cover and not leaning takes an extra decrement of the shield-delay timer,
`PlayerCoverRegenTimerMultiplier` 1.5). The VR rule answers only inside ModifyDamage, so a VR player hiding behind cover gets
the damage rule but not the faster recharge. Granting it would mean answering `IsInCover`/`IsInCoverLeaning` in
`SFXShield_Base.Tick` too, with a judgement that isn't per shot (from which shooter? the nearest hostile, or every awake one).
**Granted by the owner on 2026-11-16 ("Faster recharge behind cover, yes") and built: section 7.5.**

### 7.4 In the game (fake headset, 2026-11-14 23:12-23:20, Freedom's Progress, Save 4)

`tools/le2-halcyon-run` (`prep.ps1 -Holder me2-lane-f -BuildDir <worktree>\build-trilogy`, `launch.ps1`, `load.ps1`, the
console and replays below, `launch.ps1 -Stop`, `restore.ps1`: `verification: 0 differences`). `reflect: 357 of 357 checks
agree`, `posture: script functions found`, `vr cover: SFXGame.ModifyDamage's IsInCoverLeaning and IsInCover are answered
...`, `hooked UObject::CallFunction (7 handlers)` once posture was active. Each step, repeatable as written:

1. **Physical crouch:** `make-walk-recording.py crouch.mevrrec --plan stand:8,crouch:4,stand:8 --hands view`, `replay.ps1 -Path
   crouch.mevrrec -Wait`. No floor from the LE2 host yet, so the reference is the head's drop over `[Holsters] eyeHeightM`
   (1.65 m). At 8.2 s `posture: physical crouch: eyes 1.05 m = 0.64 of the standing 1.65 m, below 0.75 for 0.20 s` and `Shepard
   crouches (...): Engine.Pawn.ShouldCrouch(true)`; 0.75 s later `Shepard crouched yes` (`bIsCrouched`), the view 20 units lower
   against the pawn. At 12.2 s `physical stand ... above 0.85 for 0.20 s`, `ShouldCrouch(false)`, 0.76 s later `crouched no`.
2. **No snap, by the console:** `mevr cover links` (49 CoverLinks; CoverLink_28 7 m from the save's spot), `mevr cover put me
   -2295 20865 -11909` (next to its low crate). `mevr cover snap on`, `mevr cover acquire`: `TryAcquireCover returned TRUE`,
   after 2 s `in cover yes, CoverType 2, CoverAction 8, CurrentLink CoverLink_28, CurrentSlotIdx 1`, Shepard moved 0.93 m into the
   slot (-2295, 20865) -> (-2278, 20774), crouched (the game's own snap). `mevr cover snap off`: `Shepard is in low (crouching)
   cover (...): leaving it as A does`, out 0.03 s later, `CurrentLink None`. At the same spot `mevr cover acquire`:
   `TryAcquireCover returned FALSE (FindPlayerCover refused 1 times)`, Shepard at (-2295, 20865) before, after and 2 s later,
   `in cover no`.
3. **No snap, by A:** `make-walk-recording.py tapa.mevrrec --plan stand:3,a:0.15,stand:5`, `replay.ps1 -Inputs -Wait`: at 3 s
   `posture: refused a cover entry ...`, Shepard unmoved and out of cover. With `mevr cover snap on` the same replay put Shepard
   in CoverLink_28's slot 1 (the replayed A reaches the game's TryAcquireCover).
4. **The prompt:** near the crate with the snapping refused the heartbeat read `the HUD's cover prompt shown 142 times, hidden
   again 142 times` per 5 s; with `snap on` `shown 152 times, hidden again 0 times`. Looked at again with lane B3's HUD
   panel on main (23:52, the same spot): the panel's `-hud.png` shows the power bar, the reticle, the weapon panel and the
   squad's portraits, and **no cover prompt in either state**, snapping refused or allowed (the game's own `ShowCoverWidget`
   is an empty script event; whatever ME2 draws for it doesn't show at this spot on the fake headset). So the hide is
   proven by the calls, not by a picture: **[verify]** where lane E saw the prompt (CoverLink_10, the combat stance, the
   pad's glyphs) that it is gone with the snapping refused.
5. **The sprint:** `make-walk-recording.py sprint.mevrrec --plan stand:2,sprint:5,stand:3 --stick 1.0`, replayed with `-Inputs`
   from 1 m in front of the crate, the snapping refused: `sprinting yes` during it, Shepard ran into the crate and stopped there
   (0.97 m), `CheckStormToCover`'s TryAcquireCover refused every 0.3 s (5 refusals logged), never in cover.
6. **VR cover:** Jacob put beyond the crate (`mevr cover put 1 -2290 20200 -11909`: he stood at (-2290, 20303, -12109) when
   hit), Shepard at (-2290, 20800). The head lowered 0.9 m (`hide.mevrrec`: `--plan stand:2,crouch:60 --crouch-drop 0.9`):
   `mevr cover pawns`: `SFXPawn_Jacob_1 at 4.7 m: covered by StaticMeshCollectionActor_1364 0.35 m from the eyes, facing (0.15,
   0.99); the game's cone cuts it to nothing`. The squad is friendly, so `hit` took `SFXDamageType_CheatKill` (the first
   loaded damage type with `bDamagesFriends`, `bHealthDamage` and not `bIgnoresCoverDirection`).
   - covered, `protect` on: two hits of 30, health 257.5 and shields 257.5 unchanged; `judged 1, covered 1, the cone cut 1,
     the cover's facing given 1` each;
   - covered, `mevr cover off`: shields 257.5 -> 233.3 -> 209.0 (the game scales 30 to 24.2);
   - the head raised (replay stopped), `protect` on: `cover too far (StaticMeshCollectionActor_1364 1.70 m from the eyes)`,
     shields 257.5 -> 233.3 -> 209.0;
   - Miranda in the open, 4.5 m, `protect` on: `exposed`, shields 257.5 -> 233.3.
   Afterwards `CurrentLink None`: the link held for the cone was put back. The first build's log said `the cone cut 0` for the
   covered hits although the game cut them: ME2's `HitLocation` is an out parameter and the frame's own copy of it isn't the
   hit, so the log's cone now takes the player's place (fixed and measured again: `the cone cut 1`).

Not measured: a hostile's own shot (the instigator is then its AI controller; the friend rule doesn't apply), damage types
with `bIgnoresCoverDirection` (they take the in-cover three quarters, no link held), a shot from within 3 m.

**LE1 unchanged** (the same run script on LE1, `tools/fake-headset-session.ps1 -Tag lanef-le1`, the players' build of this
branch, the owner's career where it loads, 2026-11-14 23:28): `hooked ABioPawn::TryAcquireCover`, `vr cover: the damage
call's IsInCover and IsInCoverLeaning are answered ...`; the crouch replay `SFXGame.BioPawn.ShouldCrouch(true)` at 0.64 of the
standing height and `(false)` at 1.00, as before; `mevr cover hit 30 0` from a pawn 3.3 m away in the open: `exposed`,
shields 63.0 -> 39.5 -> 15.9 (protect on), then 15.9 -> 0 and health 141 -> 135 -> 116.4 (off): ME1's own damage path as
section 6.2 measured it (the covered case wasn't set up again: LE1's code paths are the same lines, moved).

### 7.5 The shields' faster recharge behind cover (2026-11-16, lane GR)

The owner, 2026-11-16 (docs/trilogy-plan.md open question 2): "Faster recharge behind cover, yes."

**Which games have the rule.** Only ME2. Read from each game's script (the scanners of section 7 and research/le3-traversal-adapter.md;
the outputs stay in a scratch folder):
- **ME2:** `SFXShield_Base.Tick(DeltaSeconds)`: `if (bFastCoverRegen && ShieldRegenTimer > 0 && BioPawn(Owner) != None &&
  !BioPawn(Owner).IsInCoverLeaning() && BioPawn(Owner).IsInCover()) ShieldRegenTimer -= (PlayerCoverRegenTimerMultiplier - 1) *
  DeltaSeconds;` then the ordinary `ShieldRegenTimer -= DeltaSeconds`; the recharge starts once the timer is 0. With the config's
  1.5 the wait in cover is two thirds of the delay (a 3 s delay: 2 s). `SFXShield_Base.ApplyDamage` sets the timer to
  `GetShieldRegenDelay()` on every hit, and `SFXModule_DamageParty.Regen` (the health's regeneration) waits while any shield's
  timer runs, so the health's wait shortens with it. `bFastCoverRegen` is the only reference to the flag in the package.
- **ME3:** `SFXShield_Base.Tick` counts its timer down with no cover question; the delay comes from the difficulty handler
  (`SFXShield_Player.GetShieldRegenDelay`, `PartialShieldRegenDelay`). No script function about shields or health regeneration
  calls `IsInCover`. No rule to grant.
- **ME1:** the shield's regeneration is native (`BioShield.Regenerate`, `UBioShield::execRegenerate` RVA `0xBA4F40` calls a virtual),
  and no script function that names regeneration calls `IsInCover` (34 script functions call it: AI, cover moves, the damage
  call, the HUD). The native body wasn't read; ME1 is not known to have such a rule. Nothing built.

**How "in cover" is judged outside a shot: against every awake hostile** (`core/vr/VrCover` `ShelterCount`, `Shelter`, unit-tested
in `tests/VrCoverTests.cpp` `TestShelter`). Each awake hostile within 40 m (the nearest 16) is judged as a shot from it would be
(section 6.2's `Judge`: the line from the headset's eyes to its eyes): the player is behind cover when the head is hidden from every
one of them, and by a surface within `[Cover] reachM` of the eyes from at least one. A hostile behind a far wall (`cover too far`)
neither grants nor denies it; one with a line to the head (or straight overhead) denies it; with no hostile judged there is
nothing to shelter from and the game's rule stays as for a player out of cover. Why this and not the nearest hostile alone:
- it is the damage rule's spirit: the damage rule asks "hidden from the one who shoots"; outside a shot every hostile might
  shoot, so the head must be hidden from each, and the faster recharge is what a hit from any of them would also respect;
- the nearest alone is wrong both ways: a nearest hostile in another room (behind a far wall) refuses a player crouched behind a
  crate in front of the real fight, and a nearest hostile hidden by the crate grants it while a second one sees the head;
- it is cheap: one trace per hostile, at most 16 traces every 0.25 s (the verdict is cached that long), and only while the
  shields' wait runs (the game asks only then: `bFastCoverRegen` and `ShieldRegenTimer > 0`), on the player's shield only.
What a player feels beyond the recharge: nothing; no cover state, camera or animation changes, as for the damage rule.

**Built** (`game/VrCover`, ME2's block; no host change): the same two answer handlers as the damage call's, for the frame of
`SFXShield_Base.Tick`: `IsInCoverLeaning` answers false and `IsInCover` true for the player's pawn while VR cover applies (`posture`
refusing the game's cover: VR on foot, `[Hands] noCover = 1`), `[Cover] protect = 1` and the new `[Cover] recharge = 1` (on by
default: the owner's yes; appended with the `[Cover]` block in a new file only), the game's own cover not taken (then its own
answers stand), and the player is behind cover by the rule above. The game's own code then takes its own extra decrement: no
timer or shield is written by us. The answers are read (not written) per call; nothing is held between ticks.
- **Logs:** `vr cover: SFXShield_Base.Tick's IsInCoverLeaning and IsInCover are answered ...` at the start; `vr cover: while the
  shields wait: <verdict> (N hostiles judged: ...)` when the verdict changes (at most every 2 s); `vr cover: the shields' wait
  before recharging: X s after a hit that set Y s, Z s of it behind cover (the game's fast regen in cover on)` after each wait,
  measured from the game's own `ShieldRegenTimer` (`core/vr/VrCover` `RegenWait`, unit-tested `TestRegenWait`); the heartbeat's
  `vr cover: the shields' recharge: ...`. Snapshot `"mod"."vrCover"."recharge"` (ME1 and ME3: `{"applies": false}`).
- **Console:** `mevr cover regen` (the player's shield, its timer, `bFastCoverRegen`, the shields, and the shelter judged now
  hostile by hostile); `mevr cover regen as <n>` judges against pawn n of `mevr cover pawns` instead of the hostiles (a fixture
  without hostiles: Save 4's squad), `as off`; `mevr cover recharge on|off` (an A/B until the mod reloads).
- **ReflectCheck rows** (ME2): `SFXShield_Base.ShieldRegenTimer`, `bFastCoverRegen`, `SFXShield_Base.Tick`.

**In the game** (fake headset, 2026-11-16 20:00-20:06, Freedom's Progress, Save 4, session `20261116-195519-020-LE2-gr-me2`,
restored `verification: 0 differences`): the player's shield is `SFXShield_Energy_Player_0`, its `bFastCoverRegen` **on**, the regen
delay after a hit **5.00 s**. The places of section 7.4 (Shepard with `mevr cover put me -2290 20480 -11909`, Jacob put at
`(-2290, 20200)`, standing on the lower ground at -12109, `mevr cover regen as <Jacob>`): each hit was `mevr cover hit 30 <Jacob>`
with `mevr cover off` for the hit (else the cone cuts it to nothing and no wait starts: case D) and `on` again 0.5 s later.

| case | the shelter | the wait before recharging |
|---|---|---|
| A: behind the crate, `recharge` on | `behind cover (1 hostile judged ... 1 hidden by cover)`, the crate 1.22 m from the eyes | **3.51 s**, 3.00 s of it behind cover |
| A again | the same | **3.67 s**, 2.67 s of it behind cover |
| B: the same place, `mevr cover recharge off` | (not asked) | **5.02 s** |
| C: Shepard 3.2 m back (`-2290 20800`), recharge on | `hidden only by things far away` (the crate 3.93 m from the eyes) | **5.02 s** |
| C': Jacob in the open, recharge on | `in the open to a hostile` | **5.50 s** |
| no hostile at all | `no awake hostile` | 5.01 s |
| D: protect on, behind the crate | (the damage call) | the cone cut the hit to nothing (shields 257.5 unchanged): no wait started |

The game's own rule is a 1.5x countdown while in cover: 0.5 s unsheltered (the toggle's gap) plus 4.5 s / 1.5 = 3.50 s, as measured
(A 3.51 s); the second A had the shelter answered later in the wait (2.67 s of it). **For this run `[Cover] reachM` was 1.5** (the
file's 1.2 put back after): on ME2's current main a replayed crouch no longer lowers the eyes (floor lock pins the eye at the live
STAGE height, 1.7526 m, `floor lock: ... correction +102.261, final eye 1.7526 m` while the replay's head was 0.9 m down), so the
head stayed at standing height and the crate's nearest point on the line to Jacob was 1.22-1.28 m away. That is a test-tool gap
(replays don't stand in for the STAGE floor query), not the rule's: the lane that owns floor lock was told (closed 2026-11-19:
replays drive the floor sample, research/le2-vrik.md "The replay STAGE-eye gap"). Not measured: a
hostile's own shots, several hostiles, a headset.

### 7.6 "Almost magnetic": what the owner's run shows (2026-11-18, lane CV2)

The owner, from the headset (ME2, Freedom's Progress from Save 4, the run 20:34-20:51 of 2026-11-18, `LE2MEVR.log` of commit
237aeb1b): "It has this behavior where almost like clicks and moves Shepard to be behind cover, where it's almost magnetic, and
so it's a really strange experience in VR. That needs to be completely disabled."

**The game's cover was never entered for the player** (each point is a `grep` on the run's log):
- posture asks the game's own `BioPawn.IsInCover` every tick (through ProcessEvent, which no answer handler of VR cover sees) and
  would log `posture: Shepard is in ... cover ...: leaving it as A does`: no such line in the run;
- `TryAcquireCover` (A's binding, a sprint into cover) found cover twice, both refused (`posture: refused a cover entry ...
  Shepard stays at (-10372, 4971, -13609)`, 20:50:37, and the press 1 s later), and found nothing 5 times; the HUD's take-cover
  prompt was shown and hidden again 14,819 times (UpdateCover's every tick near cover);
- the sprint never ran (`sprint: ... 0 presses`), and the camera's modes were only `SFXCameraMode_Explore`, `_Combat` and
  `_Interpolate` (no cover camera);
- the one `BioCustomAction_CoverMantle.StartCustomAction` (20:41:12) was a squadmate's (the traversal's handler logs every pawn's;
  the floor under Shepard didn't move and no double A or commit of ours preceded it).

So the pull is not ME2's cover. What did move the drawn body near low cover in this run is the physical crouch: each crouch behind
a barrier (20:46:18 to 20:49:28, the eyes at 0.82-0.91 of the standing 1.85 m; the calibrated threshold is 0.92) made Shepard
crouch (`Engine.Pawn.ShouldCrouch(true)`), and late in each crouch arm IK's anchor fell to third person (`arm IK: body anchor: third
person (tracking origin at Shepard's animated head), view 76 units from Shepard's animated head bone`), which stops the body sliding
under the view (`torso: third person: the hips turn ... body shift 0.0 units`): the drawn body jumps 0.5-0.76 m to where the game's
crouched pawn is, against the barrier. At 20:49:10 the game stood Shepard up while the player stayed down (`posture: Shepard's crouch
changed without us`), and the anchor stayed third person for 17 s. The owner turned the physical crouch off in our menu at 20:50:16
(`main menu: [Hands] physicalCrouch = 0`). The crouch, its threshold and the anchor are lane M2W's: section 8 (the lean
guard, the crouch that follows the player). **The anchor is fixed since lane ANC** (2026-11-18, every game): with the floor lock
the view's height is the player's own, so only the horizontal distance to the animated head decides first or third person
(research/29 "The crouch that went third person"). **The owner's question:** was the pull felt while crouching behind a barrier, or while walking up
to one standing?

**Built, so the next run names whatever it is: the cover watch** (game/Posture, ME2, while the snapping is refused): `posture: cover
watch: the player's controller <state> -> <state> (...)` whenever the controller's state changes (`PlayerWalking`, `PlayerInCover`,
`PlayerExitingCover`, `PlayerInAimBack`...), `posture: cover watch: the pawn's cover fields are set (...)` when `CoverType` or
`CurrentLink` becomes set, and `posture: cover watch: Shepard carried N m in S s with the move stick at rest (...)` when the pawn moves
more than 0.25 m within 0.25 s with the move stick's raw axes at rest and no traversal of ours; each line with Shepard's place,
`CoverType`, `CoverAction`, `CurrentLink` and its slot; the heartbeat counts them (`posture: cover watch this period: ...`). The
refusals themselves are unchanged: every entry of ME2's into cover goes through `TryAcquireCover` (section 7.1), and a cover taken by
a script is left at once (`TryExitCover(true)`, then `LeaveCover`).

### 7.7 VR cover in the owner's firefights, and the level look (2026-11-18, lane CV2)

The owner: "We need to make sure the fire fights are solid, and the cover system needs to follow Shepard as best we can." In the run
the owner crouched behind barriers (20:46-20:48, the eyes 1.0-1.3 m over the floor against 1.85 m standing), yet `vr cover: 164 hits
judged since the start: 0 in cover (0 cut by the game's cone), 153 in the open, 11 with cover too far, 0 from overhead ...; last:
SFXPawn_AssaultDrone_8 at 15.9 m: exposed`. The shields' rule, the same judge per hostile, found the head hidden by cover within
1.2 m twice (`vr cover: while the shields wait: behind cover (3 hostiles judged: 2 hidden by cover within 1.20 m, ...)`, 20:44:13
and 20:47:20). The log had no per-hit detail (only covered hits were logged), so why each hit was open is read from the geometry:
- **the shooters:** the fights in `BioD_ProFre_300Drones` were drones (`SFXPawn_AssaultDrone`, `SFXPawn_RocketDrone`), which hover
  over the barriers, besides LOKI mechs at 13-26 m; the judge is the line from the drawn eyes to the shooter's eyes (`Location +
  EyeHeight`);
- **the eyes:** the drawn eyes (`view_anchor::Current().headWorld`): floor lock puts them at the pawn's floor plus the player's live
  height, and body scale (1.095 here) draws the player 0.16 m taller than Shepard, so they are not Shepard's head;
- a drone 2 m above the eyes 15 m away is 6.7 cm above them at a barrier 0.5 m ahead: with the eyes 5 cm under the barrier's top
  the line still clears it; and eyes at 1.3 m are over most of ME2's low cover (the spaceport crate's top is 0.75 m over the floor,
  section 7.4's trace).

**The game's own rule doesn't ask the shooter's height:** ME2's cone is `Normal(HitLocation - InstigatedBy.Pawn.Location) Dot
Vector(slot rotation) < -0.3` with the slot's rotation flat, so Shepard in low cover is protected from a drone above it (the cosine
of its elevation, 0.99 at 7 degrees). The eye line asks more than the game does.

**Built: the level look** (`core/vr/VrCover` `Level`, `Choose`, `ParseRule`; unit-tested, `tests/VrCoverTests.cpp`
`TestLevelLook`; the sequels' `game/VrCover`): besides the eye line, a line from the eyes toward the shooter, flat, `reachM` long
(`[Cover] levelDropM` below the eyes, 0 by default): a surface on it covers the head from that shooter whatever its height, and
gives the cone its facing as before. `[Cover] judge = either` (the default on ME2 and ME3: covered by either), `line` (the eye line
only, as before), `level` (the level look only); `mevr cover judge line|level|either|auto` until the mod reloads. ME1 keeps the eye
line, its code unchanged (the LE1 mod's `.text` identical before and after). The eyes must still be under the cover's top: a head
over it is in the open, the game's "leaning out". Both looks also judge the shields' faster recharge (section 7.5) and `mevr cover
pawns`.

**Per-hit detail** (the sequels): every judged hit gets a line, an open one at most once a second, a covered one every 2 s as
before (`[Cover] log = 1`: all): `vr cover: a hit from <shooter> at D m: <verdict> | the eyes H m over the floor, the shooter's eyes
Z m from theirs (A deg); the eye line met <surface> X m out, Y m from the eyes' height (<its verdict>); the flat line met ...`. The
heartbeat says how many were covered by the level look alone (`... in cover (N by the level look alone, ...)`). So the next firefight
says which test each hit failed and by how much.

**ME3** (`game/Le3Cover.inc`): the same judge (`JudgeHit` is shared), then a real cover slot within reach must qualify; the level look
and the detail apply there too. Not seen in a fight yet (research/le3-combat-fixtures.md).

**[verify] in the game:** a hit from a shooter above a barrier with the head ducked behind it (`mevr cover pawns` names both looks per
pawn; `mevr cover put <n> x y z` stands a squadmate on a crate, `mevr cover hit 30 <n>` the shot), and the owner's firefight.

### 7.8 Crouched, Shepard's crouched head judges (2026-11-19, lane CCV; every game)

**The question and the answer.** Lane SMOKE (main 299c84a4; `tools/le2-halcyon-run/smoke-owner-save.ps1`, `tools/session-judge.py`)
read the owner's 2026-11-18 ME2 log: 0 of 164 hits covered. Their natural crouch lowered the eyes only to 1.52 m (`posture: physical
crouch: eyes 1.52 m = 0.82 of the standing 1.85 m`), Freedom's Progress's low walls top out about 1 m over the floor (`CoverLink_15
slot 3's cover top at z -13101 (the slot at z -13140, the pawn at z -13109)`), so the eye line passed over them and the rule judged
them exposed, correctly by its definition then. A seated player never lowers the eyes at all: the floor lock draws them at the
standing reference (research/58), and they crouch with L3. Asked "Should crouching behind a low wall count as cover even when your
real eyes stay above it?" (recommended: yes, judge from Shepard's crouched head while he is crouched), the owner answered: "Yes I
think so, for seated players this should of course be necessary."

**The rule** (`core/vr/VrCover` `JudgingEyes`, unit-tested in `tests/VrCoverTests.cpp` `TestJudgingEyes`: standing unchanged,
crouched lowered at the real view's horizontal place, never above the real eyes, an unread or insane height, the seated case):
while the GAME has Shepard crouched (`Engine.Pawn.bIsCrouched`, whatever crouched him: the physical crouch, L3 (ME1's own
`ToggleCrouch`, the sequels' `[Hands] crouchClick`), a seated player's L3, the game's own crouch), the eye point every look traces
from is his crouched head's height over his floor (`Location.z - CylinderComponent.CollisionHeight`), at the real view's horizontal
place, and never higher than the real eyes (a player kneeling lower than Shepard's crouch keeps their own eyes). Standing, the real
eyes judge as before. A crouched height under 0.2 m or over 2.0 m, or a floor that can't be read, leaves the real eyes. The same
eye point feeds every look: the eye line, the sequels' flat line (section 7.7, `[Cover] judge`), ME2's shields' shelter (section
7.5, `vr::cover::Shelter`) and the console's `test`, `pawns` and `probe`. One rule for the three games (the shared `JudgeHit`; ME3's
`game/Le3Cover.inc` calls it).

**Which height: measured, the head bone** (`game/VrCover` `ReadCrouch`; ME2, the owner's calibration, `mevr cover eyes`, over
Shepard's floor):

| | standing | crouched by L3 | in the game's own low cover (CoverLink_28, `mevr cover snap on` + `acquire`) |
|---|---|---|---|
| `CollisionHeight` | 88 | 55 (`CrouchHeight`) | 55 |
| `Location + EyeHeight` | 1.68 m (EyeHeight 80) | **1.68 m** (EyeHeight 113: 80 + the crouch's 33, never lowered) | 1.68 m |
| `Location + BaseEyeHeight` (the engine's crouched eye) | 1.68 m (80) | 0.99 m (44 = `FMin(0.8 * 55, 55 - 10)`) | 0.99 m |
| Shepard's animated head bone (unscaled) | 1.50 m | **0.88 m** | 0.93-0.95 m |

`EyeHeight` is dishonest (the engine adds the crouch's height adjust to it and ME2 never eases it back: crouched or not, the eyes stay
at 1.68 m). The engine's crouched eye (`BaseEyeHeight`) is 11 cm above the head bone, as standing it is 18 cm above: the eyes. The
low cover measured by `mevr cover top` (a flat trace every 2 cm, the highest surface within reach): CoverLink_28's crate at the
spaceport 0.96-0.98 m, the courtyard barrier the owner fought at (StaticMeshActor_7, by CoverLink_41) 0.94-0.96 m, the spaceport's
vault wall (CoverLink_9/10) 0.70-0.72 m. In the game's own low cover the pose holds the head bone at 0.93-0.95 m, just under the
crate's top: **the head bone is what ME2's low cover is built to hide; the eyes peek over it** (0.99 m against tops of 0.94-0.98 m).
So the rule takes **Shepard's animated head bone** (`arm_ik::AnimatedHeadComponent` through the mesh's `LocalToWorld`: the animation's
head before our writes, unscaled, the game's Shepard at the size the cover is built for; the player's body scale doesn't lift it),
else (arm IK posing nothing within half a second: no tracked controllers) the engine's crouched eye height, `CollisionHeight +
BaseEyeHeight`, 11 cm higher and stricter. A wall lower than the crouched head (the 0.71 m vault walls) still counts as open: the
game's own cover protects a crouched Shepard there by its slot alone, which VR cover doesn't read (ME3's adapter does).

**Logs and tools.** Each hit's line names the eyes that judged: `vr cover: a hit from <shooter> at D m: <verdict> ... | judged from
Shepard's crouched head 0.88 m over the floor (his head bone; the real eyes 0.99 m higher)` (or `(the game's crouched eye height, his
head bone unread; ...)`) or `| judged from the real eyes 1.87 m over the floor`, with `, Shepard crouched but his crouched head
unread` when neither could be read (`tools/session-judge.py`'s `vr-cover-crouched-head-unread`); ME1's covered-hit line gets the same
tail, and `mevr cover hit`'s answer too. The heartbeat adds `; N judged from Shepard's crouched head (M of them in cover)` (the
judge's VR cover ratio repeats it). `mevr cover eyes` prints every height above and which the rule takes; `mevr cover top <yawDeg>
[rangeM]` measures a wall's top; `mevr cover probe <yawDeg> [rangeM] [heightM]` traces at any height over the floor; `mevr cover
crouch on|off` is the A/B until the mod reloads (off: the real eyes always, the rule before 2026-11-19). Snapshot `"mod"."vrCover"`
has `crouchedEyes`, `crouchedCovered`, `crouchedUnread`, `crouchOverride`.

**What changes on ME1.** The same rule, in ME1's compiled code: while ME1 has Shepard crouched (L3's `ToggleCrouch`, the physical
crouch, the game's own: low cover entries are refused by `noCover`), a hit is judged from his crouched head, so a VR player crouched
by L3 behind ME1's crates counts as in cover where their standing eyes saw over; standing, nothing changes. ME1's covered-hit line
gets the eyes' tail and its heartbeat the crouched count; ME1 still has no level look (its eye line only). ME1's own heights are not
measured yet (`mevr cover eyes` there) **[verify]**.

**In the game** (ME2, the fake headset at the owner's calibration: standing 1.869 m, crouched 1.558 m; stretch
`%LOCALAPPDATA%\MEVR\sessions\20261119-090930-917-LE2-ccv`; `tools/le2-halcyon-run/crouched-cover.ps1`, the shooter a squadmate put
beyond the wall by `mevr cover put`, each hit `mevr cover hit 30 <n>`, the game's own `SFXModule_DamagePlayer.SFXTakeDamage`; no
`god`):

| where (folder) | standing | crouched by L3 | L3, `mevr cover crouch off` | the owner's natural crouch (head 0.35 m down, 1.52 m: the physical crouch) |
|---|---|---|---|---|
| Save 4, behind CoverLink_28's crate, Miranda 5.7 m beyond (`crouched-cover-crate28b-092554`) | real eyes 1.87 m, cover too far (the wall 4.34 m out), shields 257.5 -> 233.3 -> 209.0 | head 0.88 m, covered by the crate 0.73 m out, the game's cone cuts both, shields 257.5 unchanged | real eyes, cover too far, 257.5 -> 233.3 -> 209.0 | Shepard crouched by the game, head 0.88 m, covered, shields unchanged |
| the owner's autosave, the courtyard barrier, Jacob 4.2 m beyond (`crouched-cover-courtyard2-092936`) | real eyes, exposed, 257.5 -> 233.3 -> 209.0 | head 0.88 m, covered by StaticMeshActor_7 0.68 m out (by the level look), unchanged | real eyes, exposed, 257.5 -> 233.3 -> 209.0 | covered, unchanged |
| the same spot, LightMech_0 41 m away (`crouched-cover-mech-093154`) | cover too far (a wall 21.5 m out), 257.5 -> 209.0 | covered by the barrier 0.82 m out (the level look), unchanged | | |

The shields' shelter (`mevr cover regen as <Jacob>`, crouched behind the barrier): `behind cover (... judged from Shepard's crouched
head 0.88 m ...)`; with `crouch off`, `in the open to a hostile`. The engine's crouched eye (0.99 m, the first build of this lane)
missed the 0.94-0.98 m tops: from it the probe found nothing at the spaceport and passed over the courtyard barrier. Not measured:
a hostile's own shot in a fight (the drones; the squad killed them before Shepard reached the courtyard in SMOKE's run), seated
calibration (the floor lock draws a seated player's eyes at the standing reference, so it is the L3 case), ME1 and ME3 in the game.

## 8. The crouch in the owner's ME2 session (2026-11-18, lane M2W)

The owner, ME2 in the headset (MEVR 0.3.2, 237aeb1b; `LE2MEVR.log` 20:35-20:51, copied to scratch): "When my hand touches an NPC
or companion, I go into a kind of crouch"; "the button click to crouch doesn't seem to be functioning in game, because left click
now triggers the minimap locator"; and "We need to make sure the fire fights are solid, and the cover system needs to follow
Shepard as best we can."

### 8.1 A lean is not a crouch

- **What crouched him.** The physical crouch, from the calibration's threshold: `posture: standing eye height 1.85 m ...;
  Shepard crouches below 1.69 m and stands above 1.74 m (between your calibrated heights)` and, reaching toward a squadmate,
  `posture: physical crouch: eyes 1.69 m = 0.91 of the standing 1.86 m, below 0.92 for 0.20 s` (20:37:12, again 20:37:19 at
  1.68 m). The calibration (one file for the trilogy since 2026-11-18, `%LOCALAPPDATA%\MEVR\calibration.ini`) has the owner's
  crouch at 1.56 m for 1.87 m standing: 31 cm down (his other headsets' sections 26-28 cm). `vr::calibration::CrouchFromHeights`
  puts the threshold half way down (`crouchAt` 0.5), 15.5 cm, then caps it at 0.92 of standing; so 15 cm under "stand tall", and the
  owner's ordinary stance in the session was 1.77-1.82 m (the floor lock's STAGE eye every second): 8-13 cm of margin. ME1 reads the
  same file with the same rule, so ME1 crouches on the same lean. Uncalibrated (`[Hands] crouchBelow` 0.75) it is 46 cm.
- **What he saw.** Shepard in the game's crouch under a view at 1.69 m (the floor lock keeps the eyes at the real head): arm IK
  left first person (`arm IK: body anchor: third person ... view 75 units from Shepard's animated head bone`, 20:37:12.7), and
  ME2 stood him up again 2 s later when he walked (8.2).
- **The torso's own "crouching with you"** (`[Hands] crouchBody`, research/29 "The eyes inside the body"): 3-4 cm at the reach
  (the head 4 cm too high), and 14-17 cm three times within a second of a full-speed run (20:37:01.9, 20:37:02.9, 20:39:21.8) with
  the eyes at 1.84 m: while running, the gap the torso measures is the run pose's, not a crouch. Not this lane's rule; told in the
  report. Fixed by lane ANC (2026-11-18): the body goes down no deeper than the player's own head (research/29 "A run never
  lowers the body").
- **Built, on by default since the owner's yes** (2026-11-18, question 20, every game; `core/ik/Posture`, unit-tested in
  `tests/PostureOwnershipTests.cpp`):
  - `[Hands] crouchMinDropM` (0.25 by default; 0 = off): `ik::posture::WithMinimumDrop` moves the crouch threshold down until the
    eyes must be that far under the live standing height, never below the calibrated crouch + 3 cm (so it still crouches), the
    stand keeping its hysteresis gap. The owner's numbers at 0.25: the crouch at 1.61 m (0.866), the stand at 1.66 m; the leans at
    1.68-1.69 m don't crouch, their calibrated 1.56 m does.
  - `[Hands] crouchLeanRatio` (1.0 by default; 0 = off): `ik::posture::LeanGuard` keeps where the head stood (horizontally, in the
    room) while the eyes were in the standing band (at or above `standAbove`) and calls a drop a lean while the head has moved at
    least that many times as far horizontally as down; the detector's crouch dwell then starts over (it gets the threshold, not
    past it). Standing up is never held back. A reach (0.30 m forward for 0.09 m down) is a lean at 1.0, a squat (0.05 m forward,
    0.40 m down) is not. Log `posture: a lean, not a crouch: ...`. The anchor follows the standing band, so with the uncalibrated
    0.85 a lean is measured from where the head crossed 0.85, not from where it stood.
  - Both in the startup line (`posture: standing eye height ...`) and the settings line.

### 8.2 The crouch follows you (`[Hands] crouchFollow`, on: the owner's instruction)

- **What stood him up.** `posture: Shepard's crouch changed without us (L3, sprinting or a script): now standing` at 20:49:10.998
  with the player crouched at 1.06 m (0.57; crouched at 20:48:46, standing again for real at 20:49:28): the game's own stand, 18 s
  against his posture. The lines around it: the pistol holstered at 20:49:03.4 (`movement: walking mode ExploreCrouched
  (exploring) ...; CombatCrouched held 17.2 s, top speed 130 u/s`), then `walking mode ExploreRun ... ExploreCrouched held 7.6 s,
  top speed 0 u/s` at the stand and the pawn at 98 u/s 40 ms later (a slow push: no response window opened). The same at 20:37:14
  (`ExploreCrouched held 2.0 s, top speed 0` then the walk). So **ME2 stands a crouched Shepard up to walk with the weapon away**:
  its explore set has no crouched walk (ExploreCrouched's top speed 0), its combat set has (CombatCrouched 130 u/s). Which
  function does it is [verify] (`PlayerMoveCombatOrExplore` exploring, or the crouched explore speed 0 asking for a stand).
- **The rule** (`ik::posture::CrouchArbiter`, `ArbiterInput::follow` and friends): a change the game makes without us that goes
  against the player's real posture (the detector's state) is put back (`ArbiterStep::restoring`, a pending put-back) once the
  game takes it (not sprinting) and its passing reason is over (`canRestore`: the pawn under 30 u/s, no vault or climb
  (`traversal::Moving`), not in cover, and 0.15 s since the change); a change the crouch button made is kept as ME1 keeps L3
  (ME1: the game's change within 0.5 s after a left stick click through L3's gate, `gamepad::CrouchClickToggle` on the raw
  clicks, read before the crouch tick; a click seen in the 0.15 s after the change, which the host may have passed a frame
  sooner, cancels the put-back as the button's; the sequels: the mod's own L3, `CrouchArbiter::Pressed`); the game undoing a put-back again within 1.5 s twice in a row with no passing reason seen
  (`explained`: moving, sprinting, a vault) wins until the next physical crouch or stand (`ArbiterStep::insisted`: a script, a rule
  of the game's). `[Hands] crouchFollow = 0` is the old rule (every change of the game's kept until the next physical change).
- **Logs** (`game/Posture`): `posture: the game stood Shepard up while you are crouched (walking, 98 u/s): he crouches again once
  he stands still ([Hands] crouchFollow)`, `posture: putting back the crouch waits (...)`, the put-back's `crouch request accepted
  (putting back the crouch the game changed (...): your posture)`, `posture: the game stood Shepard up again soon after we put him
  back (...): it wins here ...`, `posture: Shepard's crouch changed by L3: ...`; the heartbeat counts put-backs and insists.
- **On ME2 that means:** crouched with the weapon away, a walk stands him (the game's rule), and he crouches again as soon as he
  stops; with a weapon drawn he crouch-walks (the game's CombatCrouched). [verify] in a fight on ME2 and on ME1 (where a crouched
  walk is the game's in both modes, so a put-back should be rare).

### 8.3 L3 crouches on the sequels (`[Hands] crouchClick`, on: the owner's)

- **The game's L3 there**: ME2's `BIOInput.ini` binds `XboxTypeS_LeftThumbstick` and `XboxTypeS_RightThumbstick` both to
  `Console_ShowMap` (`OnTap 0.3 ShowAreaMap | OnHold 0.3 TurnObjectiveRadarDisplayOn | OnRelease TurnObjectiveRadarDisplayOff`);
  ME3's `Coalesced.bin` (decoded with Legendary Explorer's `CoalescedConverter.DecompileGame3ToMemory`, a scratch program; the
  game data not kept) binds both to `Console_NavAssistanceOrCoverTurn` (`Exclusive TryCoverTurn | Exclusive ActivatePOI |
  OnRelease DeactivatePOI | ShowAreaMap`). ME1's L3 is `Console_Crouch` (`ToggleCrouch`), section 3. So on the sequels the owner's
  L3 opened the map and the objective radar; no game crouches on it.
- **Built** (ME1's semantics, the right stick click's pattern from 2026-11-17): in VR on foot on ME2 and ME3 the mod toggles the
  crouch itself (`game/Posture` `TickCrouchClick`: `Engine.Pawn.ShouldCrouch(!bWantsToCrouch)`, refused while sprinting as ME1's
  ToggleCrouch refuses; ME3's native admission inside `ShouldCrouch`), each press through L3's own gate
  (`gamepad::CrouchClickToggle` over `GateClick`: the both-sticks tap and hold never toggle, a quick click counts at its release, a
  held one at 100 ms), kept until the next physical crouch or stand (`CrouchArbiter::Pressed`). Not while the power wheel or the
  squad menu has the left hand. The mod tells the host it owns the click (`gamepad::kFlagModCrouchClick`, bit 28; no HostServices
  change) and the sequels' host keeps that press from the game (`Options::keepCrouchClick`, host-only, set by
  `plugin/HalcyonSequelBridge`; `Latches::leftClickKept`, decided when the press goes down, so no gate pulse after a kept tap).
  LE1's host leaves it off: ME1's L3 still reaches its game. The area map stays on the omni-tool's Map entry. Logs `posture: L3
  (the crouch button, as ME1's): crouch request accepted ...`, `halcyon bridge: first left stick click kept from the game ...`.
  Tests: `TestCrouchClick` (tests/PowerWheelTests.cpp). [verify] in the game: `tools/le2-halcyon-run/posture-walk.ps1 -Phases l3`
  (no `ShowAreaMap` in the call trace, the crouch toggling).

## 9. Level scripts that wait for the game's cover (2026-11-26; ME2 and ME3)

**The bug.** The owner, starting a new ME2 career in VR: Lazarus Station's cover tutorial says to take cover and nothing
moves on. Section 5's open question ("none should wait for the player to take cover") was wrong. `[Hands] noCover = 0` for ME2
did not help either: in that run A went to "uses the selected object first" every time (the gaze selection had a door), and
TryAcquireCover was never reached. The scripts need the player to be in cover, not A to snap.

**What waits (census of the installed games, `conversation-scan --class-census "IsInCover|InCover"` and `--sequence`):**

| Game | Check | Kind | Where it blocks or matters |
|---|---|---|---|
| ME2 | `SFXGameContent.SFXSeqAct_IsInCover` (class in `BioD_ProCer_100RezRoom`) | script: `Activated` asks `BioPawn(Target).IsInCover()` (or the controller's pawn), output 0 "In Cover", 1 "Not In Cover" | `LS7_Cover_Tutorial_A`: after the door, a 0.01 s `SeqAct_Delay` loop on `SFXSeqAct_IsInCover_1` until "In Cover", then the canister explodes and the room goes on |
| ME2 | `SFXGame.SFXSeqAct_IsPawnInCover` | native (below) | `biod_ProCer_110hallway` `LS15_VaultTutorial`, `BioD_ProCer_120Observe` `LS25_CoverTutorial` (both loop until "Yes"), the explosive-crate prefab (`Crate_Explosive01_Prefab`, a voice line only), and 50 more levels |
| ME3 | `SFXGameContentLiveKismet.SFXSeqCond_IsInCover` | script: each pawn of its list, `IsInCover()` | `BioD_ProMar_*`, `BioD_Gth00*`, `BioD_Kro002_875Reaper`, `BioD_Cat002_600KLFight` |
| ME3 | `SFXGame.SFXSeqAct_IsPawnInCover` | native | `BioD_ProEar_200`, `BioD_ProEar_400` (the Earth prologue), `BioD_Cat002_400Stalingrad` |

**The native check** (Ghidra, both projects; the class found from its registration's name string, its constructor's vtable
diffed against `SequenceAction`'s: slot 128 is the only override, `Activated`): LE2 `0xBC1D00` (vtable `0x13CE898`), LE3
`0xC2E150` (vtable `0x14EB8D8`), the same logic. It takes `oTargetActor` (+0xF8) as a pawn, else as a controller's pawn; for
each `Targets` entry that is a `CoverLink` it compares the pawn's `CurrentLink` with it and fires output 0 ("Yes") on a match,
else output 1 ("No"). It never asks `IsInCover`. A VR player never has a `CurrentLink`, so it always says No.

**The fix** (`game/ScriptedCover`, rule `core/vr/ScriptedCover`, unit-tested in `tests/ScriptedCoverTests.cpp`; hook
`engine/KismetCoverCheck`): while the game's cover is refused (`posture::RefusingCover()`: VR on foot with noCover), a script's
question about the player is answered from the body. The player is in cover at a slot when standing within `[Cover]
scriptedReachM` (1.0 m, flat; within 1 m of its height) of the slot's place (`CoverLink.GetSlotLocation`), no more than 0.35 m
past it toward the cover (`GetSlotRotation`'s yaw faces into it), and, at low cover (`CoverType` 2, CT_MidLevel), crouched
(`Pawn.bIsCrouched`: the physical crouch, L3, a seated player's L3). High cover (1) takes a standing player.
- **Where "the player" is** (2026-11-27, the owner: "use my eyes position so it feels more VR native"): Shepard's pawn moved by
  the head's real displacement in the room since the recenter, flat (`view_anchor::Current()`'s `headWorld` minus
  `engine::OriginWorld` of the same frame), capped at 0.75 m like the drawn body's slide (`[Hands] bodyMoveMaxM`'s default), so
  a real step or a lean toward the cover counts and a player standing still is judged at the pawn. `[Cover] scriptedFrom =
  body` judges the pawn alone. Not the eyes' world place: ME2's first-person view stands 0.35 m ahead of the pawn's centre
  (measured on Lazarus: pawn (-812, -33651), eyes (-831, -33681), the head over its recenter point), so a pawn at a slot would
  have had its eyes past it. The step is noted every mod tick and used for 0.5 s: a script asked between readable views (half
  of the Lazarus tutorial's questions in the first try fell back to the pawn).
  Measured on the fake headset (Save_0001, the pawn put 1.3 m behind `CoverLink_15` slot 0, low cover): head over the pawn
  "too far" at 1.31 m; the head alone 0.5 m ahead "standing at low cover (crouch behind it)" at 0.81 m, the log naming "your
  real step of 0.50 m"; with L3 then (the replay's head move carries no drop for the physical crouch) the tutorial's
  `SFXSeqAct_IsInCover` heard yes at 0.81 m, where the pawn alone stood 1.31 m off; back over the pawn "too far" again.
- The scripted checks: an `engine/call_function` answer handler on `BioPawn.IsInCover` (after VR cover's, which answers only
  inside the damage code and the shield tick) says true for the player when the caller is a `SequenceOp` subclass's
  `Activated` and the body is in cover at any slot within 4 m (the world's `WorldInfo.CoverList`, re-read every 0.5 s while
  asked).
- The native check: a post-hook on its `Activated`; when the game said No for the player's pawn and the body is in cover at
  a slot of one of its `Targets`' links, output 0's `bHasImpulse` is set and output 1's cleared (journalled).
- `[Cover] scripted = 0`: the game's own answers. `mevr cover scripted [on|off|auto | test]` (`test`: the verdict now, the
  nearest slot, crouched or not). Logs `scripted cover:` (each change of what a check is told, with the slot and why; the
  heartbeat's counts).

**[verify] in the game:** the Lazarus tutorials (LS7, LS15, LS25) from a new career; ME3's Earth prologue; whether a script
that asks "in cover" goes on to need more of the game's cover (a lean, a cover action, `CurrentLink`: ME3's
`SFXSeqCond_IsInCover` adds the pawn's `CurrentLink` to an "Occupied Cover" list, empty for a VR player). Since 2026-11-27 the
Lazarus tutorials have run on the fake headset from the owner's career with a real step and squat (section 10.3).

**The tutorials are skipped since 2026-11-29** (the owner's report at LS25, `BioD_ProCer_120Observe`: "it wants me to take cover
and then move into a position ... doesn't really make sense ... disable this part of the tutorial"; the log had 1077 native
asks in a minute, all `too far from the cover; CoverLink_21 slot 0 at 1.65-1.97 m`). LS25's sequence (`conversation-scan
--sequence "BioD_ProCer_120Observe:LS25"`) waits on one op only: `SFXSeqAct_IsPawnInCover_0` over 19 cover links, looped by a
`SeqAct_Delay` until Yes; Yes plays "Stay in cover while you take out those mechs", cancels the hint and sets the level state
27 (the mech waves); the hints about moving along the cover gate nothing. So `[Cover] scriptedTutorials = skip` (default) answers
a question whose op path holds "tutorial" yes at once, both routes; other scripts (the 50 more levels' native checks, ME3's
combat checks) stay judged from the body. **[verify]**: LS25 skipped in a run (the owner was in the game at the time).

## 10. The crouch at cover on ME2 and ME3, end to end (2026-11-27, lane CRCH1)

The owner, 2026-11-27, ME2's Lazarus prologue in a new career: "I can't automatically have the game register me crouched as
crouching against cover. So right now, I'm against an area and it says press A to get to cover, and so it means I cannot proceed
through the game", then "can you fix this properly? I assume this will be a problem for both ME2 and ME3", and later "Continue to
work on the crouching behavior". Section 9 answered the level scripts; this section is the crouch that feeds them, checked by script
on both sequels, and the bugs found on the way (two of the shared posture core, which the owner's own log shows, and one of ME3's).

### 10.1 The test tool: why a replayed head drop "didn't reach the crouch"

Section 9's runs crouched by L3 because their recordings carried no drop at all: `tools/make-walk-recording.py` took one head part
per segment (`crouch`, `step`, `lean` or `reach`, the first that matched), so a step toward a slot and a squat there could not be
one segment, and the runs played `step` alone. Nothing in the mod was wrong there. The tool now:
- **adds the head's parts up**, and two take numbers: `crouch@M` squats M metres instead of `--crouch-drop`, `step@R@F` steps R
  right and F ahead instead of `--step-right`/`--step-forward`. `stand:2,step@0@0.5:2,step@0@0.5+crouch@0.45:6 --ease 0.5` is a real
  step toward a slot and a squat there; `stand:2,step@0@0.5+crouch@0.45:6 --ease 1.0` does both at once (a knee bend with a step).
  Single-part plans make the same frames as before.
- **A trap to keep in mind:** the posture's standing reference (`ik::body_slots::StandingHeight`) only rises (a slow maximum), so a
  recording whose floor sample stands lower than the live one (section 9's `--stand-eye 1.65` against the null driver's 1.7526 m)
  keeps the live 1.75 m as standing, and every replayed drop is 10 cm shallower than written. Replay at the owner's 1.869 m
  (`tools/owner-calibration.ps1`; `prep.ps1 -CalibrationKey owner` puts his controller type in before the launch) or at 1.7526 m.

### 10.2 Two bugs of the shared core (every game; on ME1 only the posture objects change)

**A crouch the stick's pushes lost.** The owner's run of 2026-11-26 (the installed `LE2MEVR.log`, 22:16:08-22:16:12 and
22:18:54-22:18:57, MEVR 0.4.1+6cee8af678): physically crouched at the tutorial's crate (`posture: physical crouch: eyes 1.49 m =
0.79 of the standing 1.89 m`), then short pushes of the stick toward it with the weapon away. ME2 stood Shepard up at each push
(`walking mode ExploreRun ... speed 0 u/s`: its explore set has no crouched walk; ME1's `PlayerMoveExplore` does the same), the
follow rule (section 8.2) saw no walk at that tick (`no walk, sprint or vault seen: a script or a rule of the game's`), put the
crouch back 0.3 s later while the stick was still out, the next push stood him again, and two such stands within 1.5 s of a
put-back counted as the game insisting: `posture: the game stood Shepard up again soon after we put him back ... it wins here`.
From then on the crouch stopped following him, so the tutorial saw a standing Shepard at low cover. **Fix:**
`ik::posture::FollowGateFor` (core, unit-tested in `tests/PostureOwnershipTests.cpp`, which replays the owner's five pushes through
the old gate and the new): the move stick pushed (the game's raw axes, `Engine.PlayerInput.RawJoyUp`/`RawJoyRight`, any pad) within
`kStickReasonSeconds` (0.35 s) is a passing reason, never an insist, and a put-back waits until the stick has rested
`kStickRestSeconds` (0.25 s), the pawn is under `kStillSpeed` (30 u/s), not vaulting or in cover, and `kButtonGraceSeconds` (0.15 s)
after the game's change. `game/Posture` reads the stick every tick on every game (the field refs moved out of ME2's cover watch).
The log says it: `posture: the game stood Shepard up while you are crouched (the move stick pushed: the game stands him up to
walk): he crouches again once he stands still and the stick is let go ([Hands] crouchFollow)`.

**A knee bend with a step was a lean.** Toward a crate the head goes about as far forward as down. The lean guard (section 8.1)
anchors where the head last stood in the standing band and calls a drop a lean while the head moved at least `crouchLeanRatio`
(1.0) times as far horizontally: 0.5 m ahead with 0.45 m down stayed a lean all the way down at the owner's calibration, and
Shepard never crouched. **Fix:** `ik::posture::LeanDepthLimit` (core, unit-tested): a lean is never deeper than the player's own
crouch, the calibrated crouched eye less `kCrouchedReachMeters` (0.03 m), at most `kLeanMaxDropMeters` (0.40 m; uncalibrated the
crouch is 0.44 m down, deeper than any lean, so the guard never holds there). The owner's numbers: standing 1.87 m, crouched 1.56
m, so a drop of 0.28 m or more is a crouch however far the head went; his reach (0.18 m down) and lean (0.17 m) stay leans (and
never reach `crouchMinDropM`'s 0.25 m anyway). The startup line names it: `... is a lean ([Hands] crouchLeanRatio), down to 0.28 m
under standing (deeper is a crouch)`.

**ME1:** both rules are shared and ME1's crouch is the same code, so ME1's posture objects change (`core/ik/Posture.cpp.obj` and
`game/Posture.cpp.obj` of `MEVR-LE1-mod`); every other object of ME1's mod under `src/` compiles as on main 1a718bf2 (code and data
sections compared, debug sections and timestamps aside: 72 the same). In the game: section 10.5.

### 10.3 ME2 on the fake headset (2026-11-27 11:39-11:57, the owner's Lazarus career)

Stretch `%LOCALAPPDATA%\MEVR\sessions\20261127-113919-838-LE2-crch1-me2` (`prep.ps1 -Holder CRCH1 -CalibrationKey owner -BuildDir
<worktree>\build-trilogy`, `launch.ps1`, `load.ps1 -Save John_32_Vanguard_261126_4c6fa39\Save_0001.pcsav`: the owner's save at the
first cover tutorial, loaded, never written; restore `verification: 0 differences`, the three games' ASI folders the same SHA-256 as
before). The checks are the new `tools/le2-halcyon-run/cover-crouch.ps1`: Shepard put `-BackM` behind a slot the scripts ask
about, facing into the cover (`mevr cover put me`, the controller's yaw by `Steer-Face -NoCheck`), the replays at the owner's height:

| phase | what was played | what the log said | |
|---|---|---|---|
| `step` (LS7, CoverLink_15 slot 0, low) | 1.3 m behind: a 0.5 m step, then a 0.45 m squat | `scripted cover: SFXSeqAct_IsInCover asks ...: no (standing at low cover (crouch behind it); ... 0.99 m; ... your real step of 0.32 m)`, then `posture: physical crouch: eyes 1.42 m = 0.76 of the standing 1.87 m`, `crouch request accepted`, and 30 ms later `... yes (in cover; CoverLink_15 slot 0 at 0.80 m; ... your real step of 0.50 m)`; 49 yes, then the tutorial stopped asking (it went on) | pass |
| `together` | the same step and squat at once (eased over 1 s) | `posture: a lean, not a crouch: eyes 1.61 m ... 0.07 m forward for 0.07 m down`, then at 1.49 m `posture: physical crouch` (the lean's depth limit) | pass |
| `pushes` (the weapon away: `mevr omni holster`) | crouched 2.6 m behind, five 0.2 s pushes at half stick, then still | five times `the game stood Shepard up while you are crouched (the move stick pushed ...)`, each followed 0.35-0.4 s later by `crouch request accepted (putting back the crouch ...)`; no `it wins here`; crouched at the end. With the pistol drawn (the save's own state) ME2 walks crouched (`CombatCrouched`) and never stood him | pass |
| `l3` | 0.8 m behind, standing: L3, then L3 again | `posture: L3 (the crouch button, as ME1's): crouch request accepted`, `scripted cover: now in cover`; the second `stand request accepted`, `standing at low cover` | pass |
| `native` LS15 (`biod_ProCer_110hallway`, CoverLink_0 slot 2) | `mevr instances SFXGame.SFXSeqAct_IsPawnInCover LS15_VaultTutorial`, `mevr activate <n> 0` (the op's own input: its Delay loop then keeps asking), the step and squat | `scripted cover: biod_ProCer_110hallway...LS15_VaultTutorial.SFXSeqAct_IsPawnInCover_0 asks ...: no` (175 times), then `yes (in cover; CoverLink_0 slot 2 at 0.80 m; ... your real step of 0.50 m)`, and the check stopped asking (its Yes path ran) | pass |
| `native` LS25 (`BioD_ProCer_120Observe`, CoverLink_67 slot 2) | the same with `LS25_CoverTutorial` | `... LS25_CoverTutorial.SFXSeqAct_IsPawnInCover_0 asks ...: yes (in cover; CoverLink_67 slot 2 at 0.80 m; ...)` | pass |
| `seated` (LS15's link) | `[Debug] playPosition = seated` (new, development builds only: stands in for the calibration's play position without writing the player's `calibration.ini`), a real squat, L3, L3 | `calibration: position seated (physical crouch off, L3 available)`; the squat crouched nothing; L3 `crouch request accepted` and LS15's check `yes`; the second L3 stood him | pass |

Both Lazarus sublevels are streamed in from the first tutorial's save (`mevr instances` finds both checks there), so the native
tutorials are reachable by script: put Shepard by a link of the op's `Targets` (`mevr instances Engine.CoverLink
120Observe.TheWorld.PersistentLevel.CoverLink_` lists them with their places; the names repeat across sublevels, so read the slot
list of `mevr cover scripted test` only near the link) and fire the op itself. What the tutorials do after their Yes (LS15's vault
hint, LS25's line and its level state 27) was not followed further.

**VR cover and the shields, Save 4** (`crouched-cover.ps1 -At -2290,20840,-11909`, `...\crouched-cover-crch1-115243`), as on
2026-11-19: standing behind CoverLink_28's crate `cover too far`, shields 257.5 -> 233.3 -> 209.0; crouched by L3 `judged from
Shepard's crouched head 0.87 m ... covered by StaticMeshCollectionActor_1364 0.73 m from the eyes`, unchanged; `mevr cover crouch
off` open again; the owner's natural crouch (0.35 m down) covered. The shields' wait crouched by L3 behind the crate (`mevr cover
regen as 1`, one hit with `mevr cover off`): `the shields' wait before recharging: 3.36 s after a hit that set 5.00 s, 3.36 s of it
behind cover`. **The cover watch** over the whole stretch: 13 `Shepard carried ... with the move stick at rest` lines, each one our
own `mevr cover put` or a load (matched by time), no controller state change and no cover field set: nothing of the game's moved
Shepard toward cover.

### 10.4 ME3 on the fake headset (2026-11-27 11:59-12:14, the combat fixture)

Stretch `...\sessions\20261127-115854-731-LE3-crch1-me3` (`-Game LE3 -RendererPreview`, Save 31, then `me3-combat.ps1`: BioP_SPDish,
Cerberus troopers, god on; restore `verification: 0 differences`). ME3's runner has no owner calibration (`-CalibrationKey` is
ME2's), so the thresholds are the typical 0.75/0.85 of 1.75 m and the squats 0.55 m. ME3's console: `mevr qa place x y z yaw`
places Shepard (`mevr cover put` is ME2's), and multi-line answers are read whole from `%LOCALAPPDATA%\MEVR\console.result`.
- **No snap:** `mevr cover acquire wide` -> `TryAcquireCover(wide, test only) returned FALSE (FindCover refused 1 times ...)` and
  `posture: refused a cover entry: SFXGameModeDefault.FindCover found cover ...`. Pass.
- **The take-cover prompt:** no `posture: the HUD's cover prompt ... is hidden again` line and no heartbeat count in the whole
  stretch, though Shepard stood by CoverLink_124 and CoverLink_219 for minutes: ME3's `SFXGUIInteraction.ShowCoverWidget` never
  came through ProcessEvent there. Either ME3 shows no prompt next to that cover or shows it by a route the handler doesn't see
  (research/le3-combat-fixtures.md step 6): **[verify]** with a `-hud.png` snapshot next to cover.
- **The physical crouch:** a step and a squat at once -> `posture: physical crouch: eyes 1.21 m = 0.69 of the standing 1.75 m`
  (the game was already crouched by an earlier L3), then `physical stand ... stand request accepted`. Crouched pushes with the
  weapon away (`mevr weapon away`): ME3 walks crouched (`CombatCrouched`, 64 u/s) and never stood him, so nothing to follow. Pass.
- **L3:** `posture: L3 (the crouch button, as ME1's): crouch request accepted`; `mevr cover scripted test` at CoverLink_124 slot 0
  (low): `now in cover ... crouched yes`. Pass.
- **A third bug, ME3's own:** crouched out of cover ME3 lowers the cylinder (88 -> 55 units) but its animation stands: `mevr cover
  eyes` named the crouched head bone **1.47 m** over the floor (ME2's 0.88 m), so VR cover's crouched rule (section 7.8) judged an
  L3 or a seated player at nearly standing height, and every low wall (ME3's tops 0.96-0.98 m as ME2's, `mevr cover top -90`) left
  them in the open. ME3's own low-cover pose (`mevr cover snap on`, a replayed A at CoverLink_124: `in cover yes, CoverType 2`)
  holds the head bone at **0.80 m**. **Fix:** `engine::adapter::kCrouchedHeadOutOfCoverUnits` (ME3 80 units; ME1 and ME2 0, their
  objects unchanged), taken by `game/VrCover` `ReadCrouch` when the head bone shows no crouch (above the engine's crouched eye,
  `CollisionHeight + BaseEyeHeight`). After: `vr cover eyes: judged from Shepard's crouched head 0.80 m over the floor (his head in
  the game's own low cover: his head bone stands, this game crouches only in cover ...)`; `mevr cover probe -90 1.2 0.80` meets the
  wall 0.39 m out, `... 1.47` meets nothing.
- **Hits in the fight** (god off for 8-10 s twice): 14 real hits judged one by one, `vr cover: a hit from SFXPawn_Trooper_0 at 1.1
  m: exposed | judged from Shepard's crouched head 0.80 m ...` and the turret's and troopers' beyond: all in the open, rightly (the
  troopers close to melee range under god and carried the pawn 1.7 m off the wall). **Not seen: a covered hit on ME3** (it needs a
  shooter held beyond a low wall: a quieter fixture, `mevr spawnarch <n> x y z yaw noai` as in research/86 section 10.10.1).
- **Not reached: the Earth prologue's checks** (`BioD_ProEar_200`, `_400`: native `SFXSeqAct_IsPawnInCover`). `open BioP_ProEar`
  from Save 31 loads the prologue's start (game mode 10, the intro) with none of its cover checks loaded (`mevr instances
  SFXGame.SFXSeqAct_IsPawnInCover`: 0 instances); the runner can't stream its sublevels (no `mevr stream` on ME3, never
  `streamlevelin`), and `conversation-scan --sequence` reads no ME3 sequences. ME3's native hook (0xC2E150) answers with the same
  module and rule as ME2's, which ran above; the fixture it needs is a career at the prologue's escape.

### 10.5 ME1 on the fake headset (2026-11-27 12:17-12:21)

`tools/fake-headset-session.ps1 -Tag crch1-me1 -BuildDir build-trilogy -CalibrationKey owner` with a run script of the same
replays (session `%LOCALAPPDATA%\MEVR\sessions\2026-11-27_12-17-35-crch1-me1`, `crch1-me1\summary.txt`; the run lock held, the ASI
folder backed up and put back hash for hash): at the owner's calibration (`Shepard crouches below 1.61 m and stands above 1.65 m
(between your calibrated heights)`) a 0.45 m squat `physical crouch: eyes 1.43 m = 0.76 ... SFXGame.BioPawn.ShouldCrouch(true)`
and the stand, as before; the step and squat together `a lean, not a crouch: eyes 1.61 m ... 0.08 m forward for 0.07 m down`,
then at 1.48 m the crouch; with the weapon away (`mevr omni holster`) five crouched pushes: ME1 stands him up at each push as ME2
does (`walking mode ExploreRun (holstered) ... ExploreCrouched held 0.3 s`), each time `(the move stick pushed: the game stands him
up to walk)` and the put-back 0.35-0.4 s later, no insist, crouched at the end; L3 is ME1's own toggle, `Shepard's crouch changed
by L3: now crouching; kept until the next physical crouch or stand`, and back. So the stick's fix matters on ME1 too, and the rest
of ME1's crouch behaves as before.

### 10.6 The hitbox: what follows the player now, and the options (the owner's question, 2026-11-27; options only)

The owner: "How does our hitbox look when I'm crouching or physically strafing?", then "I would be interested if it could use my
eyes position so it feels more VR native. I imagine we'd want this change on all 3 games". Nothing below is built or set as a
default: the owner chooses.

**What follows what today** (every game):

| | follows the stick | follows the player's head |
|---|---|---|
| the game's pawn: its collision cylinder (movement against walls, triggers), its `Location` (what the AI aims at, `Pawn.GetTargetLocation`-style points; the cone of the game's cover rule) | yes | no |
| its height (`bIsCrouched`: the cylinder 88 -> 55 units, the smaller target the game's AI and hit code see) | (L3) | yes: the physical crouch (sections 4, 8, 10.2) |
| the view, the hands, arm IK | | yes |
| the drawn body | | yes, slid under the view up to `[Hands] bodyMoveMaxM` (0.75 m), lowered with a squat (`crouchBody`) |
| VR cover's judgement of a hit (section 6.2, 7.7, 7.8) and the shields' shelter (7.5) | | yes: traced from the drawn eyes (the crouched head while crouched) |
| the level scripts' "in cover?" (section 9) | | yes: the pawn moved by the real step, capped at 0.75 m |

So a real crouch is already the game's crouch (the smaller target and the cover rules), and a real lean or step moves everything
the player sees and VR cover's judgement, but not the point the enemies shoot at and not the shape the game's own hit code tests:
whether a shot that the game aimed at the pawn's place reaches the drawn body is the game's question, answered at the pawn. Which
shape the shots test, the cylinder or the skeletal mesh's physics bodies (which our bone writes move with the drawn body), is
**[verify]** (answered offline in 10.8: the physics bodies, on all three games): a shot along a line that passes the drawn head 0.5 m beside the pawn would say (`mevr cover hit` is the game's own
`SFXTakeDamage` and skips the hit test; a real enemy's shot with `mevr calltrace` on the projectile's touch would show it).

**Option A: shots dodge with the head (damage only).** At the damage call VR cover already answers (ME1 `ProxyTakeDamage`, ME2
and ME3 `ModifyDamage`), a hit whose line from the shooter's muzzle (or eyes) to the pawn passes clear of a capsule around the
player's real body (the drawn eyes down to the floor, about 0.25 m radius, the drawn body's place) is answered as a miss, the way
VR cover answers a covered hit: the game's own code then drops it (through the same answers, so the game's cone and its 3 m: a
shot from nearer than 3 m always lands, as a covered one does today). One shared rule in `core/vr/VrCover` (`JudgeHit`'s family), the
seams that exist. What it costs: small (one more test per hit, no movement, no collision, triggers untouched, the stick, floor lock
and body follow untouched). What it does not do: it only takes hits away (a head leaned out past the pawn's cylinder is shot
only where the game aims anyway), and it makes fights easier by dodging, which is the VR way (the game's AI never aims at the real
head). Area damage and explosions keep the game's rule (no line to test).

**Option B: the pawn follows the real steps (room-scale).** Research/29 "Room-scale: the design" (2026-11-04, not built): each
tick the pawn moves by the drawn body's slide past 0.30 m with the engine's own sweep (`Engine.Actor.Move`: walls stop it), and
the view keeps still by an offset in the camera update. Then everything follows the eyes: the AI's aim, the game's hit shapes,
the game's cover cone, triggers (a real step into a trigger fires it, as walking there does), the level scripts (section 9's step
trick becomes unnecessary). What it costs: the largest change. Walls stop the pawn but not the head (the view goes into the wall:
a push-back or a fade is needed), slopes and stairs block a sideways sweep, the stick and the steps add up, the floor lock and
body follow re-anchor, held views (conversations, wrist screens, the galaxy map) and native moves (ME2's vault, ME3's roll and
cover) must pause it, and touches fire while the player only leans. Each game needs its own checks in the game.

**Option C: only the hit shapes follow (no movement).** Leave the pawn's movement collider where it is and put the shapes the
shots test where the drawn body is: if the game's shots test the mesh's physics bodies, this is already true up to 0.75 m (our
bone writes move them; then only the AI's aim point lags); if they test the cylinder, it means a second shape for hits only (the
cylinder can't move without moving the movement collision with it). It depends on the [verify] above and on per-game hit code.

**Recommendation (for the owner):** first the [verify] (which shape the shots test, one shot at a drawn head beside the pawn on each game), then A
for all three games (one shared rule, small, reversible by a setting), and B as the later step when room-scale itself is wanted
(it is the only option that also moves the AI's aim, the triggers and the game's cover cone).

### 10.7 What is left, and the owner's questions

- **ME3:** a covered hit from a shooter beyond a low wall (a quiet fixture: `mevr spawnarch ... noai` beyond CoverLink_124);
  the Earth prologue's native checks (a career at the escape: no save on the machine); the owner's calibration on ME3's runner.
- **ME2:** what LS15 and LS25 do after their Yes (followed only to the check); the owner's "almost magnetic" pull (not reproduced:
  the cover watch saw nothing of the game's in this stretch).
- **The headset** (notes/headset-checklist.md): the crouch at the Lazarus crate with a real step, the stick's pushes crouched, L3
  and seated L3, on ME2 and ME3.
- **Questions only the owner answers:** (1) the hitbox options above, revised in 10.8.4 with what the shots test (since lane
  BETA4: the hitbox already is the drawn body for bullets on all three games; recommendation: build nothing for bullets after
  10.8.5's check); (2) a crouched walk with the weapon away: ME1 and ME2 stand
  Shepard up to walk (the game's rule; the crouch comes back once still), and L3's crouch is not put back after such a walk (as on
  ME1): keep, or put L3's back too, or let ME2 walk crouched with the weapon away; (3) the lean's depth limit (10.2) is a bug fix of
  an approved default: confirm it (a drop to the calibrated crouch is a crouch, however far the head went).

### 10.8 Which shape the shots test, on all three games (lane BETA4, 2026-11-27; offline, no game run)

The answer to 10.6's **[verify]**, read from the installed packages' class defaults and the three exes' native code (no game run;
the in-game check that confirms it is 10.8.5). **In short: an enemy's bullet never tests the collision cylinder on any of the
three games. It tests the skeletal mesh's physics bodies, which sit at the bones our bone writes set, so the hitbox already is the
drawn body (its slide up to 0.75 m, the squat, the lean); and on ME2 and ME3 the enemy also aims at the drawn chest.** What stays
at the pawn is the cylinder's world: swept-box checks (ME1's grenades and line powers, any projectile or shotgun trace with a size),
area damage, the game's cover cone, and (on ME1) possibly the enemy's aim point.

#### 10.8.1 How it was read (repeatable, no game)

- **Class defaults:** the scanner's `--class-dump` with the new `--with-defaults` (it keeps the default objects, so a component
  template's archetype chain can be followed to its class default). Into a private folder (game data):
  `conversation-scan <game>\ME<n>\BioGame\CookedPCConsole <new.txt> --game LE<n> --class-dump CylinderComponent --only SFXGame.pcc`,
  the same for `SkeletalMeshComponent`, `BioPawn`, `SFXPawn_Player`, `PrimitiveComponent`, `RB_BodySetup` (`--only Engine.pcc
  --with-defaults` for the engine's class defaults). Script with `--script grep:<word> --only SFXGame.pcc` (game code: private).
- **Native code:** `tools\ghidra\decompile.ps1 [-Game LE2|LE3] <rva>` on the three projects. The vtable slots were read from the
  spliced exes' `.rdata` (a 64-bit pointer to `USkeletalMeshComponent::UpdateBounds`, then the neighbouring slots), and the line
  check's slot from `AActor::execTraceComponent` (the one native that calls a single component's line check).

#### 10.8.2 The facts, per game

**The pawn's two collision shapes (class defaults, the same shape on all three games):**

| Object (package) | ME1 | ME2 | ME3 |
|---|---|---|---|
| `Default__CylinderComponent` (Engine) | `BlockZeroExtent`, `BlockNonZeroExtent` true | same | same |
| `Default__Pawn.CollisionCylinder` (Engine) | `CollideActors`, `BlockActors` true, r 34 h 78 | same | same |
| `Default__BioPawn.CollisionCylinder` (SFXGame) | **`BlockZeroExtent = false`**, r 30 h 88 | **false**, r 33 h 88 | **false**, r 30 h 88 |
| `Default__BioPawn.BioPawnSkeletalMeshComponent` (SFXGame) | **`CollideActors`, `BlockZeroExtent` true**; `BlockNonZeroExtent` never set (false); `RBChannel` Pawn | same | same |
| its physics asset | from the appearance at run time | `PHY_HMM_HVYa` in `Default__SFXPawn_Player` (the appearance may change it) | from the appearance |
| `Default__SkeletalMeshComponent` (Engine) | `LineCheckBoundsScale` (1,1,1); the bounds-only line check not set | same | same |
| `Default__RB_BodySetup` (Engine) | `bBlockZeroExtent`, `bBlockNonZeroExtent`, `bConsiderForBounds` true | same | same |
| `Default__Projectile.CollisionCylinder` (Engine) | r 0 h 0 (a zero-size move) | same | same |
| projectiles with a size (SFXGame) | `BioGrenadeProjectile` r 5 h 1, `BioLinePowerProjectile` r 10 h 10 | none in SFXGame | none in SFXGame |
| `BioPawn.AimNodes` (SFXGame) | `FAKE_Cover, Head, LeftShoulder, RightShoulder, Chest2, Root, LeftKnee, RightKnee` | the same with `Chest1` | as ME1 |

So a **zero-extent line check** (a bullet) passes the cylinder and can only stop on the mesh; a **swept box** (an extent) stops on
the cylinder and never on the mesh.

**The enemy's shot:**

- **ME1:** `ABioWeaponRanged` fires each pellet through its vtable slot +0x918 (`0xC62D40`, called from the shot at `0xC589F0`),
  which calls `UWorld::SingleLineCheck` (`0x409000`) with a **zero extent** and the flags `0x10220BF` (UE3's `TRACE_ProjTargets` and
  `TRACE_ComplexCollision`, plus `0x1000000`, ME1's own bit: [verify] its meaning), then checks again from the hit when the shot passes
  through. The aim: `BioAiController.GetAdjustedAimFor` turns toward `GetAimLocation` plus a random error; `GetAimLocation` takes
  the target's `m_oBehavior.GetTargetZoneLocation()` (native, behaviour vtable +0x398; the appearance's
  `GetTargetZoneLocation(nIndex, SkeletalMeshComponent, out vLocation)` takes the mesh, so a point on the skeleton: **[verify] which
  bone and whether it reads the posed bones**), or, for a target in the game's cover, the step-out point from its `Location`.
- **ME2:** script `SFXWeapon.InstantFire` → `Weapon.InstantFire` (the engine's: start at `GetWeaponStartTraceLocation`, toward
  `GetAdjustedAim`) → `SFXWeapon.CalcWeaponFire` → the native `SFXGame.CalcWeaponFire` (`0xB34A70` → `0xB6C6C0`), which calls
  `UWorld::MultiLineCheck` (`0x5800A0`) with a **zero-vector extent** (a global; the script's optional `Extent` is not passed on) and
  flags `0x228BF` (`TRACE_ProjTargets`, `TRACE_Material`, `TRACE_ComplexCollision`). The aim: `BioAiController.GetAdjustedAimFor`
  → `SFXAI_Core.GetAimLocation` → `GetEnemyLocationByIndex(i)` (`0xB51350` → `0xB17C80`): the perception's stored place for that
  enemy (the entry's first vector; the second with LT 1). **The perception update (`ABioAiController::execUpdateEnemyInfo` →
  `0xB27E00`) stores `BioPawn.GetAimNodeLocation(4)` (`0xAA2530`): aim node 4, `Chest1`, the bone's world place from
  `GetBoneMatrix`**, falling back to the pawn's place only when the node isn't found (and a cover slot's view point for a target
  in the game's cover). LT 2 reads the same node live.
- **ME3:** `SFXWeapon.InstantFire` (its own: the start and aim as ME2's) → `CalcWeaponFire` → `CalcWeaponFire_Native(Start, End,
  List, PenetrationMax, Extent)` (`0xB75F50`) → the weapon's vtable +0x7E0; the function there (`0xC5FF20`, by the vtable read: its
  start was guessed, **[verify]**) makes its `UWorld::MultiLineCheck` with flags `0x228BF` and **the script's extent: zero** for every
  weapon but the shotguns' latent fire (`SFXWeapon_Shotgun_Base.PollLatentFire` passes `TraceExtent`, zero in SFXGame's class
  default; other packages' shotgun classes **[verify]**). The aim: `SFXAI_Core.GetAimLocation` → `GetEnemyLocationByIndex(i, 1)`
  (`0xB72410` → `0xB08500`, the same three cases as ME2's: stored places, LT 2 live through `GetAimNodeLocation(4)`, `Chest2`,
  `0xA8C330`, which reads `GetBoneMatrix`) plus `DirectAimOffset` on Z; that ME3's perception stores aim node 4 as ME2's does is
  **[verify]** (its writers, `0xB0B340`/`0xB0F670`/`0xB12D70`, call the same node read; not followed further).

**The line check against the player's mesh (the same native function on all three games, 3,887 bytes):**
`USkeletalMeshComponent::LineCheck` (LE1 `0x5ADAC0`, vtable +0x3A8; LE2 `0x7B0370`, LE3 `0x7AB990`, +0x398): no mesh, no hit; if the
component's bounds-only flag is set (LE1 `+0x438` bit 30, LE2 `+0x440`, LE3 `+0x43C`: `bEnableLineCheckWithBounds`, off by
default) a box at its `Bounds` scaled by `LineCheckBoundsScale`; a mesh with per-polygon collision bones may test their triangles
(also posed by `GetBoneMatrix`); else **the physics asset's line check** (LE1 `0x63CFA0`, LE2 `0x67A350`, LE3 `0x67D100`): every body
whose `bBlockZeroExtent` (a line) or `bBlockNonZeroExtent` (a box) is set, **at its bone's `GetBoneMatrix`** (`SpaceBases` times the
component's `LocalToWorld`: LE1 `0x583540`, LE2 `0x78C350`, LE3 `0x787FB0`); a bone whose matrix has a zero determinant (scaled to
nothing) is skipped; the hit names the body's bone (the game's head shots).

**What the world asks first:** `UWorld::MultiLineCheck` asks the world's collision hash (`World+0x188`, vtable +0x20), UE3's
primitive octree, which takes a zero-extent check only to components with `BlockZeroExtent` and a box only to `BlockNonZeroExtent`
(UE3's rule: **[verify]** in these exes, the octree's own function wasn't read). Its entry is the component's bounds:
`UPrimitiveComponent::UpdateTransform` (LE1 `0x25CEE0`) calls `UpdateBounds` (vtable +0x368) and then takes the component out of the
hash and puts it back, so the hash holds the bounds just computed: the physics bodies' box at the posed bones (`UPhysicsAsset::CalcAABB`,
`0x638E20`, with `bConsiderAllBodiesForBounds`, which `game/ArmIk` sets on the driven body on every game) and `engine/BodyBounds`'
padding (every game; R29 in the ledger). The skeletal mesh's tick runs `UpdateSkelPose` (our bone writes are its post-hook,
`engine/BonePose`) and then that transform update, so the bounds and the bodies are the drawn pose.

#### 10.8.3 What follows the drawn body today, and what doesn't

| | ME1 | ME2 | ME3 |
|---|---|---|---|
| a bullet's hit test | **the drawn body** (physics bodies at the posed bones) | **the drawn body** | **the drawn body** (shotgun traces with a `TraceExtent`: the cylinder) |
| the hash's bounds that gate it | the drawn body, padded | the drawn body, padded | the drawn body, padded |
| where the enemy aims | a target zone on the skeleton, **[verify]**; the step-out point beside the pawn for a target in the game's cover (refused in VR) | **the drawn chest** (`Chest1`) at the last perception update (its interval: **[verify]**), plus the inaccuracy cone | **the drawn chest** (`Chest2`) + `DirectAimOffset`, **[verify]** the stored node |
| a real step or lean (the slide, `[Hands] bodyMoveMaxM` 0.75 m) | the bodies move with it | the bodies and the aim point move | the bodies and the aim point move |
| beyond the slide's 0.75 m | the eyes leave the body: shots hit the body where it stops | same | same |
| a real squat (`crouchBody`) | the bodies go down with the head | same | same |
| L3 crouched while standing (`crouchBodyUp`) | the bodies stand with the head; the game's crouched cylinder only for boxes | same | same |
| the head body | stays (the first-person head hide is the head mesh's OwnerNoSee and three facial bones, not the head bone) | same | same |
| swept boxes (grenades r 5, line powers r 10, sized projectiles and shotgun traces), area damage (from the pawn's place, **[verify]** per game), the game's cover cone, the enemy's line of sight before it fires (**[verify]**) | the pawn | the pawn | the pawn |

So the owner's wish ("use my eyes position") is already the rule for bullets on all three games, as far as the body slides, and the
sequels' enemies even aim at the drawn chest. What a real lean doesn't move is everything that asks the pawn: the cylinder (boxes,
movement, triggers), area damage, the game's cover cone and (on ME1, until verified) the aim point. A lean past the cover's edge with
the pawn behind it is judged by VR cover from the eyes (section 6.2) at the damage call, whatever shape was hit.

#### 10.8.4 The options, revised with these facts (nothing built)

- **Nothing (keep as is): the hitbox is the drawn body already.** Cost none. What remains different from "the eyes": the slide's
  0.75 m cap, the perception's lag on the sequels' aim, ME1's aim point [verify], and the pawn's cases above.
- **Option A, revised (a dodge at the damage call):** for bullets it is now redundant (a bullet that misses the drawn body is
  already a miss), so it would only cover the cylinder's cases: a swept-box hit or a projectile whose line from the shooter passes clear
  of the drawn body counted as a miss through the damage call's answers (VR cover's seam). Small, one shared rule; but it makes ME1's
  grenades and the shotguns' boxes easier to dodge than the game made them, and area damage has no line to test (it keeps the game's
  rule). Worth it only if the in-game check finds the boxes matter.
- **Option C (only the hit shapes follow): done by the game's own data** for bullets: nothing to build. Its remainder, moving the
  cylinder's box test, has no movement-free way (the cylinder is the movement collision) and isn't needed for bullets.
- **Option B (room-scale: the pawn follows the real steps):** the only one that also moves the enemy's line of sight, the area damage,
  the cover cone, triggers and ME1's aim point. Unchanged from 10.6: the largest, for when room-scale is wanted.
- **A small new option, D (if the in-game check shows ME1's aim stays at the pawn):** ME1's `GetAimLocation` answered with the
  drawn chest for the player (a post-handler on `BioAiController.GetAimLocation` writing the out vector: the shared core's "aim point
  of the VR player" plus ME1's adapter). Small; it gives ME1 what ME2 and ME3 already do.

**Recommendation:** run the check below on each game first; if it confirms, tell the owner the hitbox already follows them (within the
slide's 0.75 m) on all three games and build nothing for bullets; take D on ME1 only if its aim stays at the pawn; keep A for later
and only for the swept-box cases if they show in play; B stays the room-scale step.

#### 10.8.5 The in-game check, one per game (for BETA3 or a later lane; ~5 minutes each)

The same on each game, a hit-rate A/B: the drawn body over the pawn, then slid 0.6 m sideways by a real step (the head replayed 0.6 m
to the right, the pawn still). If the shots test the drawn body and the enemy aims at it, both halves take hits at the same rate; if
the enemy aims at the pawn, the stepped half takes almost none (the bullets pass the cylinder); if the shots tested the cylinder,
the stepped half would still take every hit.

1. A fixture with one enemy shooting at the player from 8-15 m, the player in the open, `god` off for the measured stretch (a
   restore point first): ME1 Eden Prime's geth (`tools/fake-headset-session.ps1`, a validation save from `tools/save-dictionary.py`,
   or `spawnpawn` + `mevr setloc` as in research/86 section 10.10.1); ME2 Save 4's LOKI mechs at Freedom's Progress
   (`tools/le2-halcyon-run/load.ps1`); ME3 `tools/le2-halcyon-run/me3-combat.ps1`'s troopers (BioP_SPDish). Weapons drawn
   (`[Hands]` as shipped), `[Cover] log = 1` in the run's settings (every judged hit logged), `mevr cover off` so VR cover cuts nothing.
2. A replay with tracked hands and the step: `python tools/make-walk-recording.py <new>.mevrrec --plan stand:20,step@0.6@0:20 --ease
   0.5 --hands chest` (+ `--stand-eye` with the calibration's height on ME2), `tools/replay.ps1 -Path <it> -Inputs -Loop` (the
   stick stays still: the pawn doesn't move). `mevr cover eyes` and a snapshot in each half (`tools/snapshot.ps1 -Delay 25`): the
   snapshot's `mod.torso` names the slide (`bodyMoveM` about 0.6), so the drawn body is beside the pawn.
3. Count the `vr cover: a hit from` lines per half (`HitDetail` names the shooter and the distance) and the health/shield drop
   (`mevr qa status` on the sequels); `mevr calltrace 20 instantfire calcweaponfire takedamage` once in each half counts the shots fired.
4. Record per game: shots fired, hits taken in each half, and the verdict (drawn body / pawn). On ME1 a drop in the stepped half means
   its aim point is the pawn (option D); on a sequel a drop means its perception doesn't store aim node 4 there.

A quicker first look on ME2 alone (BETA3 offered one shot): the same with the stepped half only and 30 s of fire; any hit means the
shots don't fly at the cylinder.

**Lane BETA6 (2026-11-27): not measured; the fixture is the open problem.** The counting method that needs no death: `god` on
(the game skips only the damage's reduction, the player's `TakeDamage` still comes), `mevr calltrace <s> takedamage instantfire
fireammunition processinstanthit` over the replay `make-walk-recording.py --plan stand:15,step@0.6@0:15 --ease 0.5 --hands chest
--pitch 0 --stand-eye <owner>`, hits per half = `TakeDamage on SFXPawn_Player*` lines, shots = the enemy weapon's fire lines
(scratch script `beta6-hitbox-le2.ps1`, described here because it isn't in the repository: the halves split by the log's own clock
from the first traced line). What failed is the shooter: Save 4's drone factory (`mevr activate` of `Drone_Combat_A`'s
`SFXSeqAct_AIFactory_0`) made an assault drone in `200Vorcha` that, moved 10 m before Shepard (`mevr setloc`), never fired (no fire
or damage line in 44 s; its encounter isn't running at the spaceport); Lazarus's sabotaged mechs (the LS65 fixture, then LS87's
fight in `250ControlRoom` after LS85) ran `CanFireAt`, `GetFireTargetLocation`, `GetFireInterval` and `PendingFire` on their
`SFXWeapon_LightPistol` but no `InstantFire`, `FireAmmunition` or `TakeDamage` on Shepard came in 34 s. The next lane needs an
encounter that fires at the player in the open: Freedom's Progress's `200Vorcha` fight entered on foot (its own trigger), or ME3's
`me3-combat.ps1` troopers (BioP_SPDish, they fire). ME1 was not run (its option D waits for its A/B).

**The script: `tools/le2-halcyon-run/hitbox-ab.ps1`** (lane BETA8, 2026-11-27; the pure parts in `hitbox-ab-common.ps1`, tested
offline in `test-session.ps1`). With a fight around Shepard and `god` on (the script never toggles it): `hitbox-ab.ps1 -Holder
<you> -Game LE2|LE3 [-Rounds 2] [-HalfS 15] [-StepM 0.6] [-StandEye <m>]`, ME1 with `-Game LE1 -Out <folder>` inside a
fake-headset session (ME1's guns fire natively: its shot is `BioPawn.OnWeaponFired` by default, `-FireFunctions` names another). Per round it replays tracked hands at
the chest, the head standing then stepped `-StepM` right (`make-walk-recording.py --plan stand:H,step@S@0:H --ease 0.5 --hands
chest --pitch 0`; the next round step first, so a drifting fight favours neither half), restarts `mevr calltrace` every 5 s (600
lines a trace never cap a busy fight), splits the halves by the log's clock from the replay's `test loop: replaying` line (the step
half without its 0.5 s ease), and counts per half: shots (the first of `-FireFunctions` entered from anything but itself; ME3's
`FireAmmunition` is entered twice a shot, `InstantFire` once, as `ProcessInstantHit_Internal`), hits on the player (his pawn's
`TakeDamage` entered from anything but a `TakeDamage`: once a hit), hits on others, a snapshot per half (`mod.torso.result.bodySlideM`).
VR cover is off for the run (`mevr cover off`, back on after). Verdict: `drawn body` when the stepped half's hits a shot are at least
half the standing half's, `pawn` under a fifth, else undecided. Results in the stretch's `hitbox-ab-<time>\` (`results.md`,
`calls.txt`).

**ME3 (lane BETA8, 2026-11-27, BioP_SPDish by `me3-combat.ps1`, god on, troopers, a centurion and a turret at 1-15 m):**

| Round | Half | Body slid (snapshot) | Shots (`InstantFire`) | Hits on Shepard | Hits on others | Hits a shot |
|---|---|---|---|---|---|---|
| 0 | stand | 0.45 m | 22 | 23 | 0 | 1.05 |
| 0 | step | 0.00 m | 41 | 34 | 8 | 0.83 |
| 1 | step | 0.74 m | 44 | 37 | 9 | 0.84 |
| 1 | stand | 0.45 m | 34 | 33 | 2 | 0.97 |

Standing 56 hits of 56 shots, stepped 71 of 85: **0.84 of the standing rate, verdict "drawn body"** (stretch
`20261127-232403-020-LE3-beta8b\hitbox-ab-234843`). The halves weren't the clean "body on the pawn, then 0.6 m off it" the method
assumes: the troopers' hits pushed the pawn under the standing head (0.45 m in both standing halves) and in round 0 the step
brought the head back over it (0.00 m). What the rows show is the stronger claim: **with the drawn body up to 0.74 m from the pawn,
0.84-1.05 of the shots still hit Shepard**, which a shot aimed at the pawn (the cylinder's centre) could not do against a body 0.45-
0.74 m beside it, nor a test on the cylinder (radius 0.30 m) against a shot aimed at the drawn chest. So on ME3 the enemies aim at
the drawn body and their bullets test it, as 10.8.2 read from the code. The stepped halves' few misses (8-9 hit something else) fit
the perception's lag on the stored chest (10.8.3). Nothing to build on ME3. A trooper at 0.9-1.3 m may have struck in melee; its
strike would count as a hit too, but the hits per shot near 1 (23 hits for 22 shots at most) say nearly every hit was a shot.

**Lane BETA9 (2026-11-28): ME2 measured; the drawn body is what the shots hit.** Stretch
`%LOCALAPPDATA%\MEVR\sessions\20261128-003944-664-LE2-beta9b`. The fixture: the test career's `VR_31_Soldier_141126_336072f\
AutoSave.pcsav` (Freedom's Progress, the courtyard before the drones' door), `smoke-owner-save.ps1 -Phases door,stairs` (through
`SFXDoor_11`, down the first flight): on the landing two assault drones and a rocket drone fire at Shepard in the open at 23-24 m.
**The console's `god` does nothing on ME2** (a cheat-manager command; the shipped game has none): the first A/B's Shepard died on
the landing (game mode 7, the death screen) while the log showed the hits, so `mevr god on` (new: the engine's own
`Controller.bGodMode`) keeps him alive and every hit still reaches `BioPawn.TakeDamage` (VR cover's own `a hit from` lines stop
with it: count the calls). The assault drones die within 10-20 s to the squad, so instead of alternating halves in one fight each
run is one condition for the whole engagement, from a fresh load each time (the lane's scratch `beta9-hitrun.ps1`: load, `mevr god
on`, door and stairs, then a replay `stand:60` or `stand:0.5,step@0.6@0:60 --ease 1.5 --hands chest --pitch 0 --stand-eye 1.869`
held throughout, `mevr calltrace 25 takedamage instantfire projectilefire`, a snapshot at 4 s). The drones' guns are
`SFXWeapon_AssaultRifle_10/11/12` (they live in `BioD_ProFre_300Drones`, where the drone factories spawn them; Miranda's is
`BioH_Vixen_00`'s `SFXWeapon_AutoPistol_1`), so a drone's shot is `SFXWeapon.InstantFire on SFXWeapon_AssaultRifle_1x`:

| run | condition | the drawn body (snapshot `mod.torso`) | `TakeDamage` on Shepard | drone rifle shots | rockets | calls per shot |
|---|---|---|---|---|---|---|
| 1 | stand | feet (0, 0.09) m from the anchor: over the pawn | 57 | 21 | 3 | 2.7 |
| 2 | step 0.6 m right | pivot 0.6, feet 0.557 m right: beside the pawn | 165 | 73 | 3 | 2.3 |
| 3 | stand | over the pawn | 60 | 26 | 3 | 2.3 |
| 4 | step 0.6 m right | feet 0.557 m right | 159 | 80 | 0 | 2.0 |

**Verdict: the drawn body.** With the drawn body 0.56 m beside the pawn (beyond the cylinder's 0.33 m radius, so a bullet at the
drawn chest passes the cylinder, `BlockZeroExtent = false`) the drones' shots kept hitting at about the same rate (2.0-2.3 calls a
shot against 2.3-2.7 standing; the `TakeDamage` calls are not one a bullet: the rockets and the damage modules add calls), never
near zero: the drones aim at the drawn chest (aim node 4) and the bullets test the posed bodies, as section 10.8 read offline.
**So nothing is built for bullets on ME2** (the owner's 2026-11-27 decision). An earlier alternating A/B in one fight (5 s halves)
gave 63 calls for 54 drone shots standing and 30 for 24 stepped, the same rate, but its replay's phase against the log's clock
was uncertain; the single-condition runs replace it. ME1's and ME3's A/Bs are lane BETA8's.

**ME1 (lane BETA8, 2026-11-28, the fake headset; sessions `%LOCALAPPDATA%\MEVR\sessions\2026-11-28_03-23-23-beta8-hitbox` and
`..._03-27-42-beta8-hitbox-snipers`):** UNC20 by `tools/mako-start.ps1`, out of the Mako with god on and four mercenaries spawned in a
row ahead (`tools/power-arena.ps1 -Here -NoPowers -Row -Count 4`), then `hitbox-ab.ps1 -Game LE1 -Rounds 2 -HalfS 15`. ME1's guns
fire natively: the probe trace (`mevr calltrace 6 fire damage hit`) showed `BioWeaponRanged.FireOn`/`TickFire`/`FireOff` and
`BioPawn.OnWeaponFired` per shot and `Engine.Pawn.TakeDamage on SFXPawn_Player` per hit, so the shot count is `OnWeaponFired`
(`-FireFunctions OnWeaponFired`), **every pawn's shot, the squad's too** (the "hits on others" are mostly the squad's on the
mercenaries): it compares the halves' busyness, not the enemies' accuracy. The level had only rocket soldiers, snipers and an
adept of the mercenary types loaded (`mevr instances BioPawnChallengeScaledType Mercenary`); no rifleman.

| Run | Round | Half | Body slid | `OnWeaponFired` (all pawns) | Hits on Shepard | Hits on others |
|---|---|---|---|---|---|---|
| rocket soldiers, 12 m | 0 | stand | 0.14 m | 64 | 25 | 43 |
| | 0 | step | 0.61 m | 63 | 17 | 50 |
| | 1 | step | 0.65 m | 58 | 19 | 43 |
| | 1 | stand | 0.14 m | 62 | 18 | 48 |
| snipers, 15 m | 0 | stand | 0.14 m | 93 | 5 | 88 |
| | 0 | step | 0.63 m | 25 | 2 | 23 |
| | 1 | step | 0.65 m | 21 | 4 | 17 |
| | 1 | stand | 0.14 m | 22 | 2 | 20 |

Rocket soldiers: standing 43 hits, stepped 36 (0.84 of it; 0.30 hits a shot against 0.34, 0.87 of it). Snipers: standing 7,
stepped 6 (the squad killed three of the four during round 0, so few shots: the count is too small alone, but it doesn't drop
when stepped). **ME1's stepped halves don't come out nearly untouched**, with the drawn body 0.61-0.65 m from the pawn: the
failure option D was for (enemies aiming at the pawn while their shots test the drawn body, so a step aside dodges everything)
isn't there, so **option D is not built** (the owner's condition, 2026-11-27). What the counts can't say: where ME1's enemies aim.
A rocket's splash hits whichever of the pawn and the drawn body it was aimed at, and the snipers' few shots can't separate "aimed
at the drawn body, testing it" from "aimed at the pawn, testing its cylinder"; either way the player isn't spared by stepping,
which is what mattered. A rifleman's fight (Eden Prime's geth, which no save on the machine reaches quickly) would answer the
aim question if it is ever wanted.

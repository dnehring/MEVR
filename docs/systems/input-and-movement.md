<!-- SPDX-License-Identifier: MIT -->
# Input and movement

The controllers as the game's pad, cover, crouch, sprint, ME2's vault, walking and comfort. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Motion controllers as Xbox pad 0

- Motion controllers reach the game as Xbox pad 0 (`game/GamepadBridge`, XInput hooks; Halcyon's host consumes the same flags).
  On foot in VR with `[PowerWheel] on = 1`, X is reserved for the hand power wheel, including taps before it opens;
  it is neither game X nor a legacy RB source. Other game modes keep X. Mapping
  is in `game/GamepadMapping` (unit-tested). The bindings are ours only (`core/xr/Input`, on Halcyon's session; it
  has no action set): Touch, Index, HP Reverb G2 (`XR_EXT_hp_mixed_reality_controller`, enabled by Halcyon's
  instance only when the runtime lists it, `[MEVR]`), WMR (`microsoft/motion_controller`: trackpad click = A, no B),
  Vive wands (trackpad = stick, no A/B) and `khr/simple_controller` (no grip, no sticks). A limited profile logs
  `halcyon bridge: controller profile ...: <what's missing>`. Nothing depends on a menu or system button.

## No cover snapping, physical crouch, VR cover, scripted cover, sprint

- No cover snapping, physical crouch (LE1, VR on foot; `game/Posture` + `core/ik/Posture`, research/23,
  `[Hands] noCover`, `physicalCrouch`, `crouchBelow`/`standAbove`/`crouchDwellS`): ME1 takes cover by
  itself (BioPawn's native test, no button; A only leaves it). `engine/cover_acquire` pre-hooks that
  test (`0xAB1430`, mod side) and skips it for the player's pawn; a cover already taken is left with
  `TryExitCover`. A real crouch below 0.75 of the standing eye height (hysteresis 0.85, 0.2 s) is
  `BioPawn.ShouldCrouch` (ProcessEvent), on physical changes only: L3 still toggles in between.
  **The crouch follows you** (`[Hands] crouchFollow = 1`, every game; the owner, 2026-11-18; research/23 section 8.2): a change the
  game makes against your real posture (not L3's) is put back once its reason is over (ME2 stands a crouched Shepard up to walk
  with the weapon away: he crouches again when he stops), unless the game undoes it again within 1.5 s twice (`ik::posture::
  CrouchArbiter`'s `restoring`/`insisted`; log `posture: the game stood Shepard up while you are crouched (...)`); a push of the move
  stick is a passing reason, never an insist (`ik::posture::FollowGateFor`, research/23 section 10.2: ME1 and ME2 stand him up at
  the push, before he moves), and a drop to the calibrated crouch is never a lean (`LeanDepthLimit`). ME2's crouch at cover by
  script: `tools/le2-halcyon-run/cover-crouch.ps1`. **L3 crouches on
  the sequels** (`[Hands] crouchClick = 1`, section 8.3): the mod toggles `Engine.Pawn.ShouldCrouch` and the host keeps that L3
  from the game (`kFlagModCrouchClick`, host-only `keepCrouchClick`; their L3 is the map's). On by default since the owner's yes
  (question 20, 2026-11-18), every game: `[Hands] crouchMinDropM` 0.25 (the calibrated threshold sat 15 cm under standing: a
  reach crouched the owner) and `crouchLeanRatio` 1.0 (a drop that took the head forward at least as far is a lean).
  **VR cover** (research/23 section 6, 2026-11-05; `core/vr/VrCover` for all three games, `game/VrCover` LE1; `[Cover]
  protect`, `reachM` 1.2): the game's cover cut (LE1 `ProxyTakeDamage`'s cone: all of a hit from the cover's front beyond
  3 m on Casual and Normal, 90% above) for a VR player whose head is hidden from the shooter by a surface within reachM of
  the eyes (traced from the eyes): inside that damage call only, `engine/call_function`'s answer handlers (a call without
  parameters answered, with the calling frame's Locals) say `IsInCover` true and `IsInCoverLeaning` false for the player
  and `BioPawn.CoverNormal` holds the surface's facing until the call returns; the game's own code does the rest. The head
  raised over the cover is the game's "leaning out". Logs `vr cover:`; snapshot `"mod"."vrCover"`; `mevr cover [on|off | test | pawns | hit <damage> <n>]` (`hit`: the game's
  own `BioActorBehavior.TakeDamage` on Shepard from pawn n's place with a weapon's damage object, health and shields before and after;
  `probe <yawDeg>` finds a surface). Measured on the fake headset: covered, no damage; exposed or off, full damage.
  **ME2 has all three** (research/23 section 7, 2026-11-14, ME1's keys and defaults): no snapping is one CallFunction frame
  post-handler (`BioPlayerController.FindPlayerCover`'s answer inside `TryAcquireCover` made false for the player: A and the
  sprint into cover never snap, A's use and lane E's out-of-cover mantle untouched; `MassEffectGuiManager.ShowCoverWidget` followed
  by its `HideCoverWidget`); the crouch is `Engine.Pawn.ShouldCrouch`; VR cover answers `SFXGame.ModifyDamage`'s
  `IsInCoverLeaning`/`IsInCover` and gives its cone's `CoverLink.GetSlotRotation` the surface's facing (`BioPawn.CurrentLink`
  holds CoverLink's class default object for that call). `mevr cover snap on|off|auto | acquire | where | links | put`.
  **The owner's "almost magnetic" cover (2026-11-18, research/23 section 7.6):** the run's log had no cover entry of the game's
  (IsInCover never true, A at cover refused); `posture: cover watch:` (ME2) names the controller's state changes, cover fields set
  and the pawn carried with the stick at rest. **VR cover's level look** (section 7.7, the sequels): the games' cone ignores the
  shooter's height, so a surface on the flat line from the eyes toward the shooter covers too (`[Cover] judge = either`, `line` the
  eye line alone; ME1 unchanged); every hit's detail logged (`vr cover: a hit from ... | judged from the real eyes H m over the
  floor ...`). **Crouched, Shepard's crouched head judges** (section 7.8, the owner's yes 2026-11-19, every game, ME1 too): while
  the game has Shepard crouched (L3, the physical crouch, a seated player's L3) every look traces from his crouched head over his
  floor (`vr::cover::JudgingEyes`: his animated head bone, 0.88 m on ME2, which ME2's low cover, 0.94-0.98 m, is built to hide;
  the engine's crouched eye, 0.99 m, peeks over; `EyeHeight` never lowers; ME3 crouches its animation only in cover, so there its
  low-cover pose's head, 0.80 m, `engine::adapter::kCrouchedHeadOutOfCoverUnits`), never above the real eyes; each hit's line names the
  eyes; `mevr cover eyes`, `top <yaw>`, `crouch on|off`; check `tools/le2-halcyon-run/crouched-cover.ps1`. **ME3
  too since 2026-11-17** (lane FP3, research/trilogy-first-person.md): `[Hands] noCover` refuses `SFXGameModeDefault.FindCover`
  inside `TryAcquireCover`, and VR cover's real-slot rule (`game/Le3Cover.inc`) follows it, each answer logged; neither seen
  in a fight yet (research/le3-combat-fixtures.md's first check). **ME2's shorter wait before the shields recharge in cover** (the owner, 2026-11-16; research/23
  section 7.5; only ME2 has the rule): `SFXShield_Base.Tick`'s same two questions answered while the head is hidden from every
  awake hostile within 40 m, by cover within reachM from at least one (`vr::cover::Shelter`; `[Cover] recharge = 1`; `mevr cover
  regen [as <n>] | recharge on|off`; log `vr cover: the shields' wait before recharging: ...`).
  **Level scripts that wait for the game's cover** (research/23 section 9, 2026-11-26; gotchas/script-waits-for-refused-game-state):
  ME2's Lazarus tutorials (and ME3's checks of the kind) loop until the player is in the game's cover, which VR refuses;
  `game/ScriptedCover` (rule `core/vr/ScriptedCover`) answers them from the body while `posture::RefusingCover()`: within
  `[Cover] scriptedReachM` (1.0 m) of one of the asked cover's slots, not past it, crouched at low cover, measured from the pawn
  moved by the head's real step since the recenter (at most 0.75 m; `scriptedFrom = eyes`, the owner 2026-11-27: real steps and
  leans count; `body` the pawn alone; never the eyes' world place, which sits 0.35 m ahead of ME2's pawn). The scripted checks
  (`SFXSeqAct_IsInCover`, `SFXSeqCond_IsInCover`) through an answer handler on `BioPawn.IsInCover` inside a SequenceOp's
  `Activated`; the native `SFXSeqAct_IsPawnInCover` (LE2 0xBC1D00, LE3 0xC2E150) through a post-hook on its Activated
  (`engine/KismetCoverCheck`). **A tutorial's question is answered at once with whichever answer moves it on**
  (`[Cover] scriptedTutorials = skip`, the default; the owner 2026-11-29, LS25's "take cover, then move along it" makes no sense in
  VR; since 2026-11-30 `vr::scripted_cover::TutorialAnswers`: yes first, the other answer when the op asks again within 3 s, since
  LS7's "leave cover" check goes on only on "Not In Cover" and held the owner on yes): the asking op's path names a
  tutorial sequence (`vr::scripted_cover::IsTutorialCheck`: LS7_Cover_Tutorial_A, LS15_VaultTutorial, LS25_CoverTutorial); the
  script route finds its op through the calling frame's Object (`engine::call_function::AnswerCallerObject`); `body` judges
  them from the body as every other script. `[Cover] scripted = 0` off; `mevr cover scripted [on|off|auto|test]`; logs
  `scripted cover:`.
  **One sprint for the trilogy** (the owner, 2026-11-16, "Unified sprint"; `game/Sprint`): the binding's `OnHold StormOn` reaches
  StormOn through ProcessEvent (a timer), so a CallFunction skip never saw it (the game's own sprint ran on ME1 from 2026-11-06 to
  11-16); now StormOn runs and its intent `BioPlayerController.bWantsToStorm` is withdrawn right after (both hooks' post-handlers),
  and the faster run raises GroundSpeed and CombatGroundSpeed by the game's sprint speed over `Pawn.GetMaxSpeed`. Logs `sprint:`.

## ME2's vault and the step to it

**ME2's vault** (lane E, research/le2-traversal.md; `game/Traversal`, rules `core/vr/Traversal`, host `plugin/TraversalCue`,
HostServices v40 `setTraversal`; `[Traversal]` in `ASI\LE2MEVR.ini`): no cover snap in VR, so a double A standing at an
obstacle the game can vault (within 0.39 m of the slot, facing within 45 degrees) calls ME2's own `MantleCover`
after its own `CanPerformMantle` admitted it with `m_bCanMantleOutsideOfCover` and the stick's push set for that one call
(journalled, put back in a `__finally`); since 2026-11-18 (a barrier Freedom's Progress requires couldn't be crossed,
research/le2-traversal.md "The vault Freedom's Progress requires") also with the head's facing for the call and the pawn turned
to the slot at the commit (`facing = head`), and with the weapon away as if drawn (`holstered = 1`; nothing drawn). **The step
to the vault** (the owner's "C", 2026-11-19; research/le2-traversal.md "The step to the vault"; `vr::traversal::StepWalk`): a
double A within `stepReachM` (1.5 m) of a slot from the view, the head within `stepFacingDeg` (75 since 2026-12-21, 60 before) of
its direction, where the game doesn't admit it yet, walks Shepard there. **A slot is reached along its ledge** (2026-12-21, the
owner: "a wider area to do climbing"; ME2 and ME3, `vr::traversal::LedgeSpans`): a cover link's slots are points, often metres apart,
so each slot owns the stretch from halfway to one neighbour to halfway to the other, where that
neighbour allows the same move, is enabled, within 4 m, within 0.6 m of its height and turned at most 45 degrees from it; the slot
pick and the step measure to that stretch, and the walk to the slot itself may be up to 1.5 m longer than the reach
(`StepSettings::alongLedgeM`). The game's own move still starts on the slot. The step walks with the game's own walk (the mod's stick written into `BioPlayerInput.PlayerInput`'s
result), asks `CanPerformMantle` each 0.05 s with the slot's facing and vaults at the first yes (the owner's barrier: admitted at
the pawn 0.32-0.36 m, the view 0.27 m); the player's stick past 0.3, 1 s without getting nearer or 4 s end it; comfort's vignette
counts it as walking; `stepTo = 0` off. **The cue is on by default** (`cue = 1`): it shows exactly where a double A would act
(logged with why at each change). ME2's camera stays level and smooth through it; `view = level` and `mask = vignette | blink`
are options, off by default. Fixture: Save 4's spaceport, `tools/le2-halcyon-run/vault.ps1`; the owner's barrier
(`CoverLink_5` slot 1) through `smoke-owner-save.ps1`'s barrier phase and `mevr traversal place CoverLink_5 1 1.2`;
`mevr traversal slots | near | place | go | pause | trace ...`; logs `traversal:`, `traversal cue:`.
**ME3's double A** (lanes BETA7 and BETA8, research/81 sections 9.8 and 9.9; `game/Le3Traversal.cpp`, the shared rules
`vr::traversal::ChooseCoverMove`/`PickSlot`/`DecideDoubleTap`; **on by default since 2026-11-28**, `kDoubleTapByDefault`, after the
crossing run, the owner's condition of 2026-11-27): the slot is FindCover's (else the cover list's), the game asked in ME3's order
(`CanPerformClimb` with ME2's one-call writes, then the mantle action's `CanDoCustomAction(31)`), the commit `ClimbCover` 33 or
`MantleCover` 31, ME2's step and cue; on ME3's missions Shepard is a combat pawn, so the step also writes `PlayerInput.aForward`/
`aStrafe` in the pawn's frame (`PlayerMoveCombat`'s direction); the mantle's ask puts the pawn's anchor back and the climb's commit
clears a valid one (the climb finds its slot only unanchored); where FindCover finds nothing at a vault slot of the cover list, the
pawn is anchored on the slot's marker for the ask. The turn to the slot at the commit can lose a vault the game admitted as the
pawn stood (Earth's tutorial barrier, `BioD_ProEar_200` `CoverLink_10` slots 1-2, 2026-12-20: six `MantleCover`s each began nothing
right after a +15 degree turn): the mantle action is asked again after the turn and a no turns the pawn back for the call (log
`the mantle action refused the vault at <slot> with the pawn turned ...`); a vault that still begins nothing logs the mantle
action's answer and the pawn's custom action at once (`MantleCover began nothing at <slot>: ...`). **Both moves are locked on the
approved slot at the commit** (2026-12-20, after the owner's "it had a marker for climb" at `BioD_ProEar_400` `CoverLink_7`: three
`ClimbCover`s began nothing right after `CanPerformClimb` said yes): each action's own admission runs the game's `FindCover` again
at its start and takes the slot left or right of the point it finds, which after the turn can be nothing or the slot next door
(gotchas/second-search-loses-the-approved-slot). The climb's action (`SFXCustomAction_PlayerMantleUp`) is given that slot's path,
its `MovementPath` set to `NavigationPoint.GetReachSpecTo(the slot's MantleTarget)` and its `StartingSlot` to the slot's marker,
which its admission accepts at once; the vault's admission (`CanPerformMantleSlow`) takes a valid anchor's slot before it
searches, so the pawn is anchored on the approved slot's marker. Both are put back if no action began (log `the climb at <slot>
locked on the slot's own path ...` or `not locked on the slot (<why>)`; status `climbLocks`, `climbLocksPutBack`). Where FindCover
finds nothing, a climb-up slot of the cover list under the pawn (within 0.35 m, enabled) is admitted by its own reach spec, as the
vault slot is by the anchored ask (`OnSlotMove`; the `next to` line says `its own reach spec to its target climbs`). Works with the gun held; next to a ladder the grip climbs it. The controller
guide names it on ME2 and ME3. `mevr traversal gestures off` for a session; `[Traversal] commit = 0` the setting's. Run:
`tools/le2-halcyon-run/me3-crossings.ps1` (18 places, 17 crossed by 2026-12-24; `-FromSaves`, `-GunHeld`, `-AsShipped`, `-Ladders`); logs `traversal LE3:`.

## Weapon drawn, like exploring; walking

- LE1 weapon drawn, like exploring ([research/38](../../research/38-combat-stance.md), `game/CombatStance`, rules in
  `core/vr/CombatStance`; `[Hands]` in `ASI\LE1MEVR.ini`, on by default except `exploreStance`; our menu's Controls > Weapon drawn): VR on
  foot, first person. `exploreStance` (A, mod; **off by default until the headset confirms the redesign**; no menu row since
  2026-11-04, the owner: file-only until then): drawn and
  standing (not crouched, in cover or scoped), the player's AnimTree `CombatMode` node composes from its NonCombat child:
  `engine/bone_pose`'s pre-stage writes the two child weights around UpdateSkelPose and puts them back, so the tree still
  ticks as combat and every notify fires; it acts only once the node's `NodeTickTag` showed the tree ticks before the
  hook (`stance: [verify]`). **The arms keep the combat pose** (2026-10-25 redesign: the explore animations also drive
  `Prop01`, the gun's bone, and `LHIK`, the foregrip, so the gun sat differently in the hand and the foregrip wandered):
  each upper arm and everything below it (hands, fingers, `Prop01`, `LHIK`; never `Camera`/`God`) is put back, after the
  explore compose and before arm IK, at the combat pose's place relative to its parent (`core/ik/PoseGraft`), learned per
  skeleton and weapon type from calls composed as combat (the first standing draw of each type shows the combat pose until
  it holds still, about 0.15 s); AnimatedHands' left hand is the combat one on the gun. No learned pose: no explore
  compose. `constantEye` (B,
  host): a `[MEVR]` seam in Halcyon's `FpOwnAndWrite`, `MevrBridge::ConstantFpEye`: every standing mode's Offset = its
  own HookOffset minus the explore eye; crouch modes keep Halcyon's, except while the player is physically crouched
  (the mod's `gamepad::kFlagPhysicalCrouch`, 2026-11-04): then only the real head lowers the view (`[Hands] crouchDrop = 1`:
  the old double drop; research/38 "the physical crouch keeps the eye"). `exploreRamp` (C): the combat speed ramp set to the
  explore one (restored). **`linearWalk = 1`** (C, default; research/38 "Linear walking", 2026-11-12, a player: the game's
  acceleration felt like the third-person game's): in VR on foot every speed ramp (`m_fMaxDesSpd{,Tac}{Accel,Decel}Rate`) reaches
  the stick within `linearWalkS` (0.1 s; the game's 0.67 s each way exploring) and `Pawn.AccelRate` takes a 600 u/s run from a
  standstill in the same time (`vr::combat_stance::WantedRamp`, unit-tested; never slower than the game's; each value put back if
  still ours); log `movement: walking follows the stick`, and `movement: response:` (the speed 0-0.8 s after each stick push or
  let-go, the pawn's turn meanwhile, the ticks the game's start/stop/skid steps played and the fraction the push set) measures
  it. **`linearStick = 1`** (2026-11-13, research/38 "The start step and the speed from the push"; the owner: half a push should
  walk, the VR convention): the speed in proportion to the push, `PlayerTick`'s post sets `BioPawn.SetDesiredSpeed(MoveMag /
  linearFullAt)` (0.9; MoveMag = |`PlayerInput.RawJoyUp`, `RawJoyRight`|, the push past the game's dead zone) after the game's
  `PlayerMoveExplore`/`PlayerMoveCombat` (a CallFunction post notes which ran; the walk toggle, crouch, cover, ignored input and
  the sprint stay the game's); **`startStopAnims = 0`**: `BioPawnBehavior.m_bEnableStartAnim`/`StopAnim`/`SkidAnim` cleared in VR on
  foot, put back if still ours (the start step held Shepard 0.15-0.19 s after every push, the stop step slid him and rebounded);
  on ME2 and ME3 the explore tree's `BioAnimNodeLocomotionStart`/`-Stop` nodes' root motion requests are answered with RMM_Ignore
  too (`UpdateStartSteps`; ME2 since lane M2W, its turned starts had come 0.3 s late: research/38 "ME2's late start").
  Measured: a run within 0.1 s of the push, the stop at once; half a push 167 u/s (1.7 m/s; the game's 75), 0.68 267, 0.8 333.
  `mevr findplayer [pawn|behavior|controller]` puts the player's object at
  `mevr props 0` / `setprop 0` (find, which names every object, ran past the console's 10 s). `drawRate = 6` (D, 1..10; the animation still plays, so every notify fires): the WeaponEquip node's Draw/Holster sequences play faster (their Rate
  while playing). Logs `stance:`, `constant eye:`, `movement:`, `draw:`; snapshot `"stance"`.

## Comfort

- LE1 comfort ([research/31](../../research/31-comfort.md), HostServices v17; the menu's Comfort page, `[Comfort]` in
  `ASI\LE1MEVR.ini`): `turn = game` (default, the menu's Smooth) keeps the game's own turn (per-camera-mode
  `SFXCameraInput`, logged; its rate can't be set, so the menu has no turn speed: user, 2026-10-23); with `snap`
  (`snapDeg` 30/45/60 per flick, re-armed near the centre, 0.25 s apart) or the file-only `smooth` (`turnSpeed`
  deg/s, linear) the mod turns the player itself on foot (`game/Comfort`, rules in `core/vr/Comfort`,
  unit-tested). The game then sees no right-stick X from the controllers (`gamepad::kFlagModTurns`;
  a real pad's still turns). The yaw goes into ControlRotation in the **mod's tick, before arm IK**, the pawn
  turns with it when it faces the controller's way (combat; `Actor.SetRotation` via ProcessEvent), and
  `view_anchor::NoteTurn` maps the view as the next camera update shows it: no frame with the arms or shoulders
  posed for the old heading (body follow's state is in tracking space: no re-anchor). Not in the Mako, wheels,
  squad menu, scope, cover, menus. The vignette (`vignette`, `vignetteStrength`, `vignetteWhen = turn|move`): the
  mod sends a target each tick (`setVignette`), the host fades it over 0.15 s and draws a head-locked quad in a
  VIEW space of its own (`plugin/Vignette`, first of our quads in `HalcyonOverlays`; nothing while unwanted; not
  in `xr_session`'s loop). `walk = hand` (`kFlagHandWalk`): the host turns the controllers' left stick to the
  left controller's flat yaw before Halcyon's `moveFollowsHead` turn (`WalkTowardHand` in `HalcyonBridge`). The menu's Walk
  toward offers Where I look and Left hand only (Body, `moveFollowsHead` off, brought back Halcyon's "look left, move right"
  bug: removed 2026-11-04, the owner; also gone: Advanced's Look speed, head rotation not 1:1, `MELEVR.ini` only). Logs
  `comfort:`, `vignette:`, `halcyon bridge: the mod turns ...`; snapshots `"comfort"` and a `vignette` layer.

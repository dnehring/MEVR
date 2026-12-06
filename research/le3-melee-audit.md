<!-- SPDX-License-Identifier: MIT -->
# ME3 melee: shared interaction, native action adapter

Source audit, 2026-11-15, baseline `7a3a1158`. Companion to the [ME3 plan](../docs/le3-port-implementation-plan.md).
No ME3 melee action was executed. Native function declarations below are investigation leads, not verified calls.
The follow-up installed-package audit below establishes six base class mappings and script-level routing;
live admission, mounted override coverage and headset presentation remain unverified.

**Since 2026-11-17 (lane MEL)** ME3's adapter runs under the trilogy's one melee path (research/20 "The trilogy's one path";
docs/trilogy-parity-ledger.md Forks 12): `ik::melee::Gestures` with its `Staged` rules (what this audit built: neutral priming,
the heavy chamber) and `game/Melee`'s one dispatcher, with this audit's admission and dispatch as ME3's adapter. `Throwables`'
`Strike` named below moved to `game/Melee`. Still opt-in; its checks: research/le3-combat-fixtures.md "Melee on the first combat
save".

## What exists and what is new

ME1 already has physical swing recognition in `src/core/ik/Throwing.{hpp,cpp}` (`SwingDetector`, `RouteMelee`) and
game dispatch in `src/game/Throwables.cpp` (`Strike`). Its hand history, deliberate-stroke detection, cooldown,
enemy observation and post-strike damage observation are useful. The production adapter is LE1-only. Its armed
`TryMelee` and unarmed pistol-whip/fist behavior must not be relabeled as ME3 heavy melee.

ME3 needs explicit light/heavy intent, native action and class mapping, plus presentation through action motion.
A single “omni-blade” animation is not a correct class-independent implementation. There is no reason to duplicate
controller sampling, the IK solver, haptics, gesture history or native damage simulation to add this capability.

## Native evidence

Paths in this table are under `external/LExSDKv2/Src/LESDK/LE3/`. Line references describe the inspected SDK snapshot.
This initial table records SDK declarations. The later installed-package section records the separate script/default-data inspection.

| Evidence | What it establishes | What it does not establish |
| --- | --- | --- |
| `SFXGame_classes.hpp:31105`, `SFXGameModeDefault.TryMelee()` and `TryHeavyMelee()` | Light and heavy requests have separate native entry points. Both return void. | A ProcessEvent return cannot prove admission, impact, damage or action completion. |
| `SFXGameContent_classes.hpp:1103–1209`, pistol/rifle light-melee action families | Native light attacks have multiple chained action classes. | The legal timing for the next stroke or the exact weapon/class routing. |
| `SFXGame_classes.hpp:36824`, heavy-melee base | Native heavy action owns passive-power and impact behavior, with omni-weapon plot identity. | A universal class-to-animation or effect table. |
| `SFXGameContent_classes.hpp:1895`, `AdeptPunch` | At least one concrete class-heavy specialization exists. | Complete mappings for Soldier, Adept, Engineer, Infiltrator, Sentinel and Vanguard. Inventory installed class/DLC packages before publishing that table. |
| `SFXGameContent_classes.hpp:912–963`, cover-grab, cover-melee and mantle-melee actions | Contextual synchronized actions exist separately from ordinary strikes. | That a physical swing should start a cover grab, snap into cover, or bypass destination checks. |
| `SFXGame_classes.hpp:36382`, melee passive fields; `:27140`, weapon melee modifiers | Damage/force/radius/cone and equipment effects are native concerns. | Permission for VR to write damage or treat hand speed as an extra damage multiplier. |
| `SFXGame_classes.hpp:36882`, player-melee movement/presentation fields | Melee can involve synchronization and authored movement, not only a hand animation. | Safe VR camera/body behavior without observing the complete action. |
| `SFXGame_classes.hpp:31160`, Atlas game mode | A non-Shepard actor has separate melee handling. | That Shepard's light/heavy requests work in the Atlas. |

## Installed base-package follow-up

Read-only inspection, 2026-11-15. Reused the existing LegendaryExplorerCore conversation scanner and the private
LE3 retarget from the traversal survey. No game, closed mod binary, save or package was modified. Raw exports,
properties and decompiled scripts remain ignored in the engine worktree's `local-tools/le3-melee-audit/`.

The traversal scanner's private build has SHA-256
`90460f06f91061c44f229eedac0d4770862c80ec727be49bd21da3cb92aab3bb`. Its legacy CLI selector is `--game LE2`,
but its inspected `InspectionContext.Game` maps that selector to **MEGame.LE3** and rejects a package of another
game. It requires the Legendary Explorer **Nightly** assemblies recorded at build time; the separate stable local
assemblies produced a method-version failure and were not used for successful inspection.

The existing class dumper excludes class defaults, so the initial six nondefault character-class inspections did
not establish the mapping. A new ignored private copy changed only that selection to `e.IsDefaultObject`, built
against the same Nightly assemblies, and inspected one exact class/package at a time. This private diagnostic has
SHA-256 `f730ea1def12533edfc4c74843589d6ae34dae5fb7d5ab5e20373d7ae0b2a766`. No second inspection framework was created.
Each of the following class-default queries returned exactly one result.

### Six declared class mappings

Each source is base `CookedPCConsole/SFXCharacterClass_<Class>.pcc`, export
`SFXGameContent.Default__SFXCharacterClass_<Class>`, property `CustomActionClasses` at the zero-based index shown.
The inspected base folder is `C:/Program Files (x86)/Steam/steamapps/common/Mass Effect Legendary Edition/Game/ME3/BioGame/CookedPCConsole`.
The action names below all have the `SFXGameContent.SFXCustomAction_` prefix. These are authored class defaults;
the adapter must observe the live pawn's class/action instance rather than hardcode this table as runtime authority.

| Class | Index 58, class heavy | Index 73, storm route | Relevant distinct contextual mapping |
| --- | --- | --- | --- |
| Adept | `AdeptPunch` | `AdeptPunch` | Index 62: `AdeptSyncCoverGrab` |
| Engineer | `EngineerPunch` | `EngineerPunch` | Index 62: `SyncCoverGrab` |
| Infiltrator | `InfiltratorPunch` | `InfiltratorPunch` | Index 61: `InfiltratorCloakPunch`; index 62: `SyncCoverGrab` |
| Sentinel | `SentinelPunch` | `SentinelPunch` | Index 62: `SyncCoverGrab` |
| Soldier | `SoldierPunch` | `SoldierPunch` | Index 62: `SyncCoverGrab` |
| Vanguard | `VanguardPunch` | `VanguardStormPunch` | Index 62: `AdeptSyncCoverGrab` |

All six declare `RifleMeleeOne` at index 75 and `PistolMeleeOne` at index 78. Index 61's presence for Infiltrator
does not establish when the cloaked route is selected; do not bypass ordinary class admission to invoke it.

Package SHA-256 receipts:

| Base package | SHA-256 |
| --- | --- |
| `SFXGame.pcc` | `1d8f7acb6f28e78030982c9f2d935cddec16877272aba314ce1c21dff5ed2d18` |
| `SFXCharacterClass_Adept.pcc` | `67d91f10d3b0251409f6c2138c03ba557db34ec119724fc02f2007475edd800a` |
| `SFXCharacterClass_Engineer.pcc` | `758386ee09145e66824c3550a644f99f1d67b2d2db994055578f45746c4ab742` |
| `SFXCharacterClass_Infiltrator.pcc` | `4277409b4cd674762cdc64a23043547dd2178784e52f74d48981fb9c469afaea` |
| `SFXCharacterClass_Sentinel.pcc` | `98837f24d988f1c7b0860d06203052abb036d4927010ab2adf49940ce2194bde` |
| `SFXCharacterClass_Soldier.pcc` | `28cf6107da226dcd160818f903cd359c6030b0e55073deb704c4a9f37a1c7430` |
| `SFXCharacterClass_Vanguard.pcc` | `f9092974fefa4ef46fa6286d775a63d6e8fa241a78932c0e539c21f092357a56` |

### Admission and lifecycle implications

The following are findings from exact script exports, not copied implementations or runtime results:

| Inspected export | Finding and implementation consequence |
| --- | --- |
| `SFXGameModeDefault.TryMelee`, `TryHeavyMelee` in base `SFXGame.pcc` | Both are contextual requests, not unconditional light/heavy actions. They reject ignored movement input and require a weapon and non-zoomed state for their normal paths. Ordinary light routing distinguishes pistol/SMG from other weapons. Cover state and storming can select synchronized cover or sprinting actions instead of the ordinary strike. The VR dispatcher must preflight these contexts and require separate intentional contextual input. Unarmed success is not established. |
| Same two exports | The scripts cancel weapon reload before all later custom-action admission is known. A rejected or inappropriate swing request can therefore still interrupt reload. Reject gestures while the hand owns a clip/support/menu and revalidate immediately before dispatch. Never call these functions as harmless eligibility probes. The heavy entry also reads pawn cover state before its later pawn-presence branch: require a live compatible pawn before calling. |
| `BioPlayerController.StartCustomActionWithSyncPartner` in base `SFXGame.pcc` | Resolves the requested action instance and asks it for the victim before delegating the action request. Hand proximity is not the native targeting rule. Preserve native victim selection unless a separately verified aim/target adapter supports changing it. |
| `BioPawn.CanDoCustomAction`, `StartCustomAction` in base `SFXGame.pcc` | Admission depends on an available declared action, its instantiated eligibility and current-action override rules. The latter returns a boolean, unlike the outer `Try*` calls, but a start result still does not establish impact or completion. Observe actual action identity and lifecycle rather than calling these lower-level functions to bypass normal input routing. |
| `SFXCustomAction_PlayerHeavyMeleeBase.StartCustomAction`, `MeleeImpact`, `StopCustomAction` in base `SFXGame.pcc` | Heavy actions use the pawn's melee-passive power, native target/area effects, animation registration and temporary effects on affected actors. Impact can break stealth; stop removes the action's temporary effects and animation registration. Preserve that cleanup on cancellation. Do not directly invoke impact, replay damage, or abandon a native action because the VR gesture ended. |
| `SFXGameContent.SFXCustomAction_RifleMeleeOne.RifleMeleeSecondary`, `NoHeavyMelee`, `HeavyMelee`, `DoRifleMeleeTwo`, `StopCustomAction` in `SFXCharacterClass_Adept.pcc` | The secondary route arms a roughly 0.2-second heavy timer; its alternate callback cancels the active timer and requests the next light action. Heavy/next-light callbacks depend on a living sync partner, and stop clears the timer. Repeated `TryMelee` calls are not yet proven equivalent to native combo input. Inspect the remaining input/timeline binding before choosing a gesture-to-combo protocol; do not copy the 0.2-second timer into a second VR damage system. |
| `SFXGameContent.Default__SFXCustomAction_RifleMeleeOne` in `SFXCharacterClass_Adept.pcc` | Declares separate ordinary/impact timelines and `SFXCameraMode_Melee`, plus action override and camera transition data. This reinforces separate admission, impact and recovery observations. Native camera presentation must be reconciled with tracked head orientation; seeing the weapon animation alone is insufficient. |

### Scope still open

The installed DLC tree had no same-name `SFXGame.pcc` or `SFXCharacterClass_*.pcc` replacements and no `.sfar`
archives in this inventory. This is **not** a complete mounted export/config override audit: differently named DLC
packages, merged configuration and the live character's supplied arrays may still affect routing. No conclusion
about every campaign or DLC checkpoint follows from these seven base packages.

`BioPawn.LoadCharacterClassData` was inspected but does not establish how character-class defaults are copied into
the live pawn's action arrays. That assignment, class-specific animation/effect differences, Infiltrator cloak
selection, input/timeline combo binding, victim search and procedural-sync collision/admission remain targeted
follow-ups. Executable-native internals and runtime action observation are still pending. This closes the missing
**base CDO mapping** evidence, not six-class gameplay or VR acceptance.

Do not invoke impact callbacks directly. Ask the native game to start a legal action, then observe its outcome.
Record current mode, player/weapon/class identity, native action identity, target, actual damage, action end and
recovery. A miss is a legitimate result; log it separately from rejected admission or broken dispatch.

## Proposed interaction contract

Keep three layers:

1. **Shared intent:** extend the existing swing detector/routing with `Light` and `Heavy` intent, a unique stroke ID,
   owning hand, scene generation and readiness state. The semantic melee action is configurable; it is not tied to
   a new hardcoded controller button. Preserve LE1's current behavior while adding explicit per-game capabilities.
2. **Native adapter:** ask whether this actor/context supports that request, resolve the active game-mode function
   and issue one request on the game thread. Track the native action through admission, active motion, recovery and
   interruption. Native gameplay owns targets, collisions, combos, damage, class effects, equipment bonuses and cooldown.
3. **Presentation:** show the correct native/class-specific effect and provide acknowledgement haptics. Reuse tracked
   hand/body presentation; coordinate authored root motion with the shared traversal/comfort policy. Effects never
   become the authority for impact or damage.

**Initial gesture proposal:** a deliberate ordinary stroke requests light melee; heavy melee requires an explicit
arming hold/modifier, a readiness haptic, then a deliberate stroke. A faster light swing alone must not become a heavy
attack. First prove both native actions through the existing command channel, then prove light gesture dispatch,
then add heavy arming. Keep an assisted semantic button/hold path for limited reach and testing.

The final physical binding must be tested against the existing control matrix before becoming a default: right hand
aim/fire, left-hand powers, support grip, reload object, squad menu/placement, radio gesture, omni-tool and native
interrupts already compete for controls. Use the same hand-ownership rules as these systems. No gesture can steal a
hand while it supports a gun, manipulates a clip or owns a menu. Require neutral release after ownership changes;
clear arming and stroke history on tracking discontinuity, load, death, stun, cinematic entry or actor replacement.

One admitted stroke may issue **one** request. A native combo window can admit a subsequent deliberate stroke;
remaining inside the reach volume or maintaining hand velocity must not repeatedly trigger attacks. The readiness
indicator reflects native eligibility, not merely an arbitrary VR timer.

## Class and context work

Use the six base defaults above as the starting inventory, then verify the effective mounted/live action families. Record native request routing,
required weapon/stance, movement distance, action interruption and visual attachment for each. Preserve native biotic,
tech or omni-weapon effects as applicable; do not infer unobserved animation/effect behavior from a class name or the historical design table.
An engineer's or adept's action is not “complete” because a generic blade appears near the controller.

Cover grabs, takedowns and mantle melee require native contextual admission and their own intentional gesture or
assisted action. They must not arise from an ordinary swing near cover. Retain the user's no-cover-snap policy;
mandatory traversal and a legal synchronized action are separate from automatic cover acquisition.

During an admitted lunge or synchronized action, keep head orientation tracked and avoid copying native camera roll,
shake or forced look into the headset. Preserve collision, destination and scripted completion. Measure when normal
IK/weapon ownership can resume without snapping the body. A stable-screen/fade option may be necessary for authored
movement, but must be checked through both eyes and in a real headset before being called comfortable.

Authored seated dialogue/shuttle states reject melee and traversal. Ordinary physically seated play remains supported
through reach calibration; it is not a reason to disable combat in normal gameplay. Atlas/mounted actors are separate
capabilities and initially refuse unsupported Shepard gestures.

## Implementation and acceptance order

| Step | Deliverable | Required proof |
| --- | --- | --- |
| M-A | Read-only action/class/weapon/context observer and native signature checks | Agrees with normal game input in a real hostile fixture; scene changes invalidate observations. |
| M-B | Light and heavy native request adapters behind a diagnostic capability | Correct action starts once; a miss, rejected request and completed hit are distinguishable. No direct impact/damage call. |
| M-C | Shared light intent and native combo/recovery observation | One stroke/one request, legal chained strikes, no duplicate damage from long strokes or low frame rate. |
| M-D | Explicit heavy arming and class effects | All six legal class fixtures, armed/unarmed conditions where native behavior allows them, denied actions and cancellation. |
| M-E | Contextual actions and comfort | Cover/mantle cases, blocked approaches, interruption and collision; stable tracked orientation and clean return to ordinary IK/input. |
| M-F | Trilogy regression and headset acceptance | LE1 melee unchanged; unsupported LE2 capabilities remain explicit; no gesture conflicts on Quest 3 through Virtual Desktop in standing or seated play. |

Use a real hostile checkpoint for native health/shield/armor effects. A shooting range can prove weapon alignment and
replay timing, but it cannot substitute for hostile admission, AI, synchronized actions or story behavior. Acquire
legal class saves; changing only a class string is not a validated six-class fixture generator.

Offline tests should cover observable invariants: deliberate arming, one request per stroke, rearm after release,
ownership changes, tracking loss, scene-generation rejection and denied native admission. Native tests add actual
effects, bonuses, difficulty, action completion and save/reload. Headset tests add reach, accidental gestures, motion
comfort, effect placement and hand/body alignment. Keep those three evidence categories separate.

## Staged ordinary request adapter (2026-11-15)

`src/core/ik/Melee.{hpp,cpp}` now wraps the existing `throwing::SwingDetector`; it does not replace its motion
history or turn hand velocity into damage. Fast ordinary strokes remain light. Heavy uses a semantic modifier,
requires release after interruption/startup and after each heavy strike, and shares a cooldown across hands.
One update can produce at most one request even if both hands swing. Ownership, tracking and scene interruption
discard motion history and require neutral controls again. This contract is exercised by `tests/MeleeTests.cpp`.

`src/game/Melee.{hpp,cpp}` supplies an LE3-only native adapter. Both enable switches default off. It re-reads
the local controller, compatible pawn, world and current mode, and requires a fresh host ownership callback
at dispatch. It rejects authored seating, nondefault modes, ignored movement, death, disabled combat input,
cover/peek/storm contexts, current actions, reload, zoom and weapon equip/put-away states. These are conservative
preconditions, not a promise that the native action can start. They prevent calling the contextual `Try*` functions
as probes that could cancel reload or select a cover grab. LE1 `Throwables` behavior is unchanged.

The adapter calls the native default mode's normal light/heavy request, without writing an action number, target,
damage or native animation state. It resolves the default mode through `BioPlayerController.GetGameModeDefault`,
whose inspected base script reads the native manager's mode array. After dispatch it observes the pawn's
`GetCurrentCustomAction(out pAction)` and the live action object's family and pawn owner. **Dispatched**, **requested
family observed**, **different family observed**, **no start observed within the admission window**, and **action
left current slot** are distinct outcomes. The bounded window is diagnostic bookkeeping, not a native cooldown or
proof of refusal. Polling can miss a short action. Leaving the current slot does not establish completion rather
than cancellation; no impact, damage or successful-hit haptic is claimed. World/actor/mode/generation changes
discard observation without stopping the game's action. No module or engine gate was enabled by this increment.

The ME3 action index is **`BioPawn.CurrentCustomAction`, an int**; LE2's controller byte is incompatible. `CustomActions`
also belongs to the pawn in LE3. The code checks reflected field kind and width before enabling its diagnostic
adapter. Base installed routing selects ordinary rifle/pistol light actions 75/78 and class heavy 58, but these
numbers are findings, not runtime dispatch instructions: mounted live class defaults stay authoritative.

### Coordinator integration and remaining gates

- Add `src/core/ik/Melee.cpp` to the existing core source set, `src/game/Melee.cpp` to the shared game source set,
  and `tests/MeleeTests.cpp` plus `RunMeleeTests()` to the existing offline test target/entry point.
- Call `game::melee::TryStartup`, `Tick(freshLink)` and `Shutdown` from the existing lifecycle. Keep `enabled` and
  `gestures` explicitly staged; first expose `Request(Light|Heavy, hand, freshLink)` through the existing diagnostic
  command dispatcher. A successful startup means reflection availability, not native melee acceptance.
- Supply controller motion relative to the tracked head, calibrated body forward and monotonic sample time using
  the existing LE1 sampling pattern. Supply focus, all current host menus, authored scene restriction, scene
  generation and per-hand ownership (powers, squad, support, reload object, holster/draw, firing). `neutral` means
  competing controls released. `allowRequest(hand)` must read ownership **at call time**, including same-tick menu
  changes. Do not populate it with a cached permissive boolean. Do not map the heavy modifier to a default chord
  until the control/ownership matrix and physical input have been checked.
- Extend LE3 ReflectCheck using the pinned SDK: `BioPawn.CurrentCustomAction` int; `CoverType/CoverAction` bytes;
  `bStorming` bool; `BioCustomAction.m_oPawn`, `Pawn.Weapon`, `PlayerController.PlayerInput` and `Actor.WorldInfo`
  object fields. Check the two action-family classes and native mode/input/weapon classes. Named parameters:
  `GetCurrentCustomAction.pAction` object out at 0 and bool return at 8 (parameter size 12);
  `GetGameModeDefault` object return (8); `Object.GetStateName` name return (8); no-argument bool queries
  `Pawn.IsDead`, `PlayerController.IsMoveInputIgnored`, `BioPlayerController.IsReloading/IsZoomed`,
  `BioPlayerInput.IsCombatEnabled` (4); `TryMelee/TryHeavyMelee` no parameters (0).
- Native fixture work remains: mode/owner and action queries agree with ordinary input; rejected reload/zoom/cover
  requests cause no side effects; legal light/heavy starts are observed once; exact impact, damage, recovery and
  cancellation callbacks are instrumented. No native run occurred for this increment. Six-class effects, combos,
  contextual attacks, interrupted animation ownership and headset comfort remain open. The initial conservative
  adapter refuses any active custom action, so it does **not** yet implement native combo windows.

Offline verification: strict syntax checks for changed modules/tests under LE1, LE2 and LE3; isolated executable
running the new intent tests and existing traversal suite; an ignored SDK-only static-assert check confirms the
named parameter widths/offsets listed above. The traversal suite additionally checks authored-seat
entry on the second tap and menu/seat interruption between taps. These are policy and compilation evidence only.


### Normal runtime wiring checkpoint (2026-11-15)

The native adapter now starts only in the normal module hook path. Its tick runs
after competing power, squad, radio, holster and support-grip ownership updates;
its final callback rechecks the current host menu, Omni rail and guided calibration
state. Requests in engine-probe or diagnostic-host mode are rejected at the Mod
entry point. Scene identity includes world, controller, pawn, native mode, shared
squad generation, eligibility and XR focus, so interruption clears gesture history.
The adapter still performs its separate native movement/combat/action/weapon checks.

Both `mevr melee requests on` and `mevr melee gestures on` are explicit session-only
opt-ins. The latter binds **light strokes only**, using the shared ME1 swing detector,
head-relative corrected controller poses, body yaw and the controllers' sample time.
Repeated pose samples do not create velocity. Trigger, grip, face-button and stick-click
ownership blocks these strokes until release. There is no velocity-based conversion
to heavy melee and no conflicting new heavy button chord. `mevr melee light [left/right]`
and `mevr melee heavy [left/right]` are explicit assisted diagnostics through a fresh
link; foreground desktop focus and released/unclaimed controls are required.
A dedicated heavy modifier and intentional contextual/holstered routes remain open.

`mod/GameplayActions.hpp` is the coordinator's ConsoleRequest routing seam. The
snapshot's `melee` string reports the observed native-adapter status, separate from
command dispatch. Strict syntax checks cover LE1/LE2/LE3; the shared core regression
suite covers intent, ownership interruption and action lifecycle. No new game run or
headset acceptance is claimed by this wiring checkpoint.

### Opt-in physical heavy intent checkpoint (2026-11-15)

The previous checkpoint's missing physical heavy binding now has an **offline-tested
candidate**, extending `core/ik/Melee` and its existing ME1 `SwingDetector`. It does not
add another pad mapper, native damage hook, or class-specific impact implementation.
`mod/Mod.cpp` still builds poses from the shared corrected controller/head samples and
body yaw, after the existing power, squad, support and reload ownership updates.

The binding deliberately uses **no new button chord**. Source audit found right-grip
squeezes already route through `plugin/PadMerge` and `game/Holsters` to weapon/RB
ownership, while left grip/trigger, face buttons and stick clicks already have squad,
power, menu and traversal uses. Those mappings and the existing all-controls-released
melee gate remain unchanged.

Enable all three session-only switches in normal module context:

```text
mevr melee requests on
mevr melee gestures on
mevr melee heavy-gestures on
```

`heavy-gestures` defaults off and cannot bypass either of the first two gates. With
it off, the existing light stroke path is unchanged. Explicit `mevr melee heavy
[left/right]` remains a separately guarded diagnostic, not a physical acceptance test.

The candidate physical interaction is:

1. Release competing controls and briefly rest the right hand outside the ready zone.
   Starting with the hand already held in the zone cannot arm it.
2. Bring the right controller into the box **in front of the right shoulder**: 18–42 cm
   right of the head in body yaw, 12–34 cm forward, and 22 cm below to 2 cm above eye
   height. Hold for 350 ms, below 0.25 m/s with at most 3.5 cm drift from the hold anchor.
   Raising the hand into this zone cannot itself produce a light strike.
3. A 45 ms readiness pulse marks armed intent. Within 1.25 s, strike forward within
   45 degrees of body forward. The existing swing speed/travel thresholds and shared
   cooldown still apply. The stroke history starts after the readiness cue.
4. One deliberate stroke makes at most one `TryHeavyMelee` request. A simultaneous
   ordinary light stroke from the other hand cannot take its shared request slot.
   To rearm, leave the box, rest with controls released, then enter and hold again.

These are provisional comfort/reach bounds, not native collision data or an established
VR standard. They are head-relative metres, so no standing-height assumption blocks
physically seated play. The shoulder holster's default zone is behind the eye; the new
box is forward. Actual slot/hand claims continue to take precedence. This candidate
does **not** enable holstered/unarmed attacks: the native adapter still requires a
supported drawn, ready weapon. Future grip-to-hold weapon modes must explicitly resolve
the all-controls-released requirement before claiming this binding works with them.

Arming clears on ownership loss, pressed trigger/grip/face/stick-click controls,
tracking loss or discontinuity, expired timeout, settings toggle, scene/actor/weapon
replacement, recenter and XR-session replacement. Native cover, storm, ignored movement,
death, reload, zoom, pending admission and existing custom actions remain refusals.
The right hand must return to a stationary released pose outside the box after a
consumed or cancelled intent; an expired heavy attempt cannot silently become a late
light attack. Other ordinary light swings remain available outside this ready zone.

The native adapter now includes the current weapon object in its context identity.
`ActionGeneration` also includes the host's recenter/session counters and availability,
without using floor height, floor-validity, per-frame sequence or a physical seated
setting as reset triggers. Status adds `heavy chamber release/idle/holding/armed`.
The readiness pulse means **armed intent only**. The existing separate native action
observation still determines whether dispatch became an action; no code calls the
impact path, edits a class, grants a power, or assigns the heavy-action array.

Validation: existing melee intent and traversal tests pass, with additional permanent
tests for startup-in-zone refusal, timed dwell at 31/72/90 Hz, one cue/one stroke,
timeout without light fallback, mandatory rearm, simultaneous-hand arbitration,
ordinary light strokes, sideways refusal, body-yaw geometry, repeated pose samples,
invalid data and ownership/context/tracking interruptions. `game/Melee.cpp` and the
scoped `mod/Mod.cpp` wiring pass `/W4 /WX` syntax checks for LE1, LE2 and LE3. No game
or VR session was launched for this checkpoint.

Remaining acceptance: physical comfort and false-positive rates around aiming/reload/
weapon handling, fresh native admission/denial/recovery, and all six legal class fixtures
including their real effects. Cover/storm contextual attacks, Atlas and holstered
melee remain separate unimplemented intentional bindings. Class defaults and installed
script evidence above do not substitute for those runtime checks.

## The instant strike (2026-12-03)

**The owner, 2026-12-03:** the heavy melee from the fist "does like the type of cinematic animation and then they get struck. I
think we actually just need to do an instant strike so that it feels like it's actually coming from our arm." The biotic
classes (Adept, Vanguard) show the biotic hand look; the others show the omni-blade.

### What the installed scripts say (base `SFXGame.pcc`, read with `tools/conversation-scan --game LE3 --script grep:...`)

Paraphrased from the exports; the decompiled text stays in scratch.

1. `SFXCustomAction_PlayerHeavyMeleeBase.StartCustomAction` registers the action's anim set, runs its parents' start (the
   procedural move toward the sync partner: the lunge), finds the pawn's `SFXPowerCustomAction_MeleePassivePower`, collects the
   targets (the sync partner when the power allows one target, else every actor in `HeavyMeleeImpactRadius` within
   `HeavyMeleeConeAngle` of the pawn's facing) and sets the omni-weapon plot bool.
2. `...PlayerHeavyMeleeBase.MeleeImpact` (no parameters) breaks stealth and deals the hit: `DoAreaExplosionForActor` on the sync
   partner, or `AreaExplosion` from the pawn's location in its facing's cone, with the power's `HeavyMeleeDamage`,
   `HeavyMeleeForce`, the action's damage type and its impact callback. The timeline normally calls it mid-swing.
3. `...PlayerHeavyMeleeBase.StopCustomAction` removes the temporary effects from the affected actors, then the parents'
   stops: `SFXCustomAction_ProceduralSync` (the sync partner, the precise destination and rotation reset) and
   `SFXCustomAction_ProceduralMoveBase` (the body stance stopped, root motion back to default, `StopMovement`), and
   `BioCustomAction` (move and look input given back, the reticle, collision, `bStartedCustomAction` off).
4. `SFXSeqAct_InterruptCustomAction.Activated` (the game's own Kismet interrupt) sets `BioPawn.bHACKStopCustomActionInstantly`,
   calls the native `BioPawn.InterruptCustomAction`, and clears the flag: the game's way to end a pawn's action at once.

### The strike as built (`game/Melee`, ME3 adapter, `DispatchFist` then `InstantStrike`)

1. `BioPlayerController.StartCustomActionWithSyncPartner(58)` as before (the class's heavy melee; refused: nothing more).
2. The current action (`BioPawn.GetCurrentCustomAction`) must be a `SFXCustomAction_PlayerHeavyMeleeBase`; its class name says
   the look (Adept or Vanguard in it: biotic; else the omni-blade).
3. Its `MeleeImpact`, resolved on the action's own class (`ue3::UnambiguousMethod`: a class's override wins), called once.
4. `bHACKStopCustomActionInstantly` set, `InterruptCustomAction` on the pawn, the flag cleared (two journalled bool writes).
5. The current action asked again: none means ended at once. The status line says which of the three happened.
   `[Throwables] meleeInstant = 0` skips 2-5 (the game's own action plays).

The damage is still the game's (the class's melee passive power, its ranks and bonuses, difficulty); the hit is still in the
pawn's facing cone or on the game's chosen partner, not along the hand (the hand only decides when). One request per stroke
and the shared cooldown (`meleeCooldownS`) are unchanged.

**The gun's melee too (the owner, 2026-12-03).** With a weapon drawn, `DispatchWeapon` still calls
`SFXGameModeDefault.TryMelee` (or `TryHeavyMelee` for a heavy intent); with `meleeInstant` it then runs steps 2-5 on the started
action, the light family being `SFXCustomAction_PlayerMeleeBase` (the pistol's and rifle's actions 75/78, which declare
`MeleeImpact()` with no parameters, like the heavy base: `GetMeleeImpactParameters` from the melee passive power). Ending the
action at once drops the native combo, so every stroke is the chain's first strike. **[verify]** that `TryMelee` starts the
action within its own call, and that the light `MeleeImpact` deals damage when called before the timeline's impact.

**The catch-up (2026-12-03).** `TryMelee` returns void, so the action may start after the call returns. Then `DispatchWeapon`
arms a pending strike (`gPending`: intent, hand, whether an enemy was in reach, the time) instead of striking, and `Strike` leaves
the haptic to it. Each tick's `Observe` (inside the 0.35 s admission window) strikes on the frame the requested family shows:
`InstantStrike`, then the thump if the impact was dealt with an enemy in reach. Log `melee: instant strike caught <n> ms after
the request: ...`. A different family, no start in the window, a failed query or a context change drop it: `melee: instant
strike dropped: <why>` (the game's own swing then plays, no haptic). How often the catch-up is used, and its lateness, are in
the log of a run.

**The haptic.** `Strike` (every game) pulses the striking hand once per dispatched strike. When the instant strike dealt its
impact in that call (`gLandedNow`) and an enemy was in reach, the pulse is the hit's thump (`HitThump`: full `hapticAmplitude`,
80 Hz, 70 ms) at the moment of the stroke; otherwise the start's tick as before (`StrikeTick`: 0.45, 140 Hz, 30 ms).

### The hand's look

`game/Melee` publishes the right hand each tick (`power_vfx::SetMeleeHand`) while the right fist is made with the weapon away in
ordinary play: a glow eased in at about 6 per second, out at 4, and a flare for 0.4 s after an instant strike. `game/PowerVfx`
sends it as the right hand's `vfx::HandEvent` (`side = 1`, `look` Biotic or OmniBlade; the drawn right arm's wrist and elbow,
the hand's axes from the right grip). The host keeps one event per side (`plugin/Vfx`), so the left's Biotics glow and the right's
look draw together. The omni-blade (`core/vr/VfxDash` `EvaluateOmniBlade`, unit-tested in `TestOmniBlade`): a flat blade of
points standing 3 cm off the back of the forearm, from 6 cm behind the wrist to about 0.4 m ahead along the forearm, curving
up toward the point, scan lines running out along it, hot needles on its edge and back, motes off the edge, the omni-tool's
glow at its root, sparks off the tip at the strike, a light on the room; its own orange palette (frame palette 4, `kPalettes` 5).

### The omni-blade's sounds (2026-12-03)

Found offline in the installed packages (`tools/conversation-scan --game LE3 --class-dump WwiseEvent --only <package>`, output in
scratch): each omni-blade class package (`SFXCharacterClass_Soldier`, `_Engineer`, `_Infiltrator`, `_Sentinel`) carries its own
heavy-melee bank `Wwise_Power_<Sol|Eng|Inf|Sen>_Heavy_Melee` with a player swing (`Play_pwr_sold_heavy_melee`,
`Play_pwr_engineer_flameswipe`, `Play_pwr_infiltrator_heavy_melee`, `Play_pwr_sent_heavy_melee`), a non-player `_np` twin and the
impacts; every one also carries the Soldier bank's `Play_pwr_sold_over_cover`. The omni-tool's arming
`Wwise_VFX_Tech.Play_vfx_techpowers_omni_arm` is in the Soldier's package only; its end `Wwise_VFX_Tech.Play_vfx_omni_tool_end`
in `SFXGame` (always loaded). No looping omni-blade hum was found among these.

`game/Melee` (`FindBladeSounds`, once per pawn and level) walks the loaded `WwiseAudio.WwiseEvent` objects by those rules (the
class tag from the pawn's class word's first three letters; `_np` and `over_cover` excluded) and plays them through
`Engine.Actor.PlaySound` on the pawn at the right grip's world place (`bNotReplicated`): the arming as the right fist closes with
the omni-blade look, the class's swing at an instant strike that dealt its impact (the cut animation would have sounded it), the
end as the fist opens. `[Throwables] meleeBladeSound` (1). Log `melee: the omni-blade's sounds for <pawn>: arm ..., swing ...,
end ...` ("not loaded" for one a class lacks: the Engineer, Infiltrator and Sentinel have no arming sound unless something else
loaded it). **[verify]** that `PlaySound` with a Wwise event sounds on ME3 at the given place, and whether `MeleeImpact` already
plays the impact sound (else the class's `Play_impact_...` is the next to add).

### Still to see in the game

- The impact deals damage and the interrupt leaves no action current (`mevr weapon away`, `mevr melee punch` near a trooper on the
  combat fixture; the `instant strike` log line and the trooper's health).
- No body pose, camera or movement left behind by the interrupt (an eye snapshot right after).
- Each class's override of `MeleeImpact` (the Vanguard's and Adept's biotic punches) runs its own effects.
- The gun's melee: `mevr weapon pistol` (or a rifle), `mevr melee light` near a trooper; the `instant strike: ... (the weapon's
  light melee)` line, the trooper's health, no lunge.
- The thump on a hit in the headset (notes/headset-checklist.md).
- The look in a headset (notes/headset-checklist.md).

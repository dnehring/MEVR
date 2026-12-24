<!-- SPDX-License-Identifier: MIT -->
# ME3's mounted guns in VR: what they are in the game, first person at the gun, its grips, the vignette

2026-11-25, lane T35 (trilogy plan T35, [research/90](90-sequel-vehicles-and-mounted-weapons.md) item 1 and 2). The first run of a
mounted gun under the mod: how to reach one by script, what game mode, pawn, camera, crosshair, controls and on-foot systems do
there, what was broken and fixed, and a prototype (off by default) of aiming the gun with the right hand. Read research/90 for
the census of every gun; this note is the implementation guide for the next lane.

## 1. Reaching a gun by script (no save needed)

No save on this machine reaches a level with a mounted gun. Rannoch's N7 mission (`BioP_GthN7a`, Geth Fighter Squadrons) holds
a static gun pair (`BioD_GthN7a_310Turret`) and a moving one (`BioD_GthN7a_450Shuttle2`) in one map, and its streaming levels can
be loaded by hand. The whole recipe is a script:

```powershell
$h = '<you>'
tools\le2-halcyon-run\prep.ps1   -Holder $h -Game LE3 -RendererPreview
tools\le2-halcyon-run\launch.ps1 -Holder $h -Game LE3 -RendererPreview
tools\le2-halcyon-run\load.ps1   -Holder $h -Game LE3 -RendererPreview -Save <Documents>\BioWare\Mass Effect Legendary Edition\Save\ME3\John_12_Vanguard_021024_46e6e39\Save_0031.pcsav
tools\le2-halcyon-run\mounted-gun.ps1 -Holder $h -Gun static            # or -Gun shuttle -NoOpen for the second gun
# ... checks ...
tools\le2-halcyon-run\launch.ps1  -Holder $h -Game LE3 -RendererPreview -Stop
tools\le2-halcyon-run\restore.ps1 -Holder $h -Game LE3 -RendererPreview
```

What `mounted-gun.ps1` does, step by step (each a console line; `tools\console.ps1` runs any of them by hand):

1. `open BioP_GthN7a`; wait for game mode 9 (the squad selection); `mevr omni party` (the screen's own `FinalizeParty`);
   `mevr omni close` (the weapon loadout's B).
2. The shuttle briefing is a conversation with wheels (ME3's game mode 7): `mevr convo pick <0..5>` every 3 s until game mode 0
   (about 90 s). Then `god`.
3. `mevr mountgun stream <package>` for `BioA_GthN7a_300`, `BioA_GthN7a_310`, `BioD_GthN7a_300Tower`, `BioD_GthN7a_310Turret`
   (static) or `BioA_GthN7A_800Shuttle`, `BioD_GthN7a_400Shuttle`, `BioD_GthN7a_450Shuttle2` (shuttle). It writes the
   `Engine.LevelStreaming`'s own `bShouldBeLoaded` and `bShouldBeVisible` (journalled), what a level's `SeqAct_LevelStreaming`
   does; the engine streams the chunk in within 15 s. ME3's levels stream by `LevelStreamingKismet` (BioP_GthN7a has one
   `BioTriggerStream`, the start), so there is no volume to touch. Loading 450Shuttle2 unloads 310Turret (its own Kismet).
4. `mevr mountgun list`: every gun placed in a level, with place, facing, `bHidden`, `bAllowedToLeave`, driver and `Base`.
5. `mevr mountgun place <n>`: Shepard 1.2 m behind the gun and 0.5 m up (`Actor.SetLocation`).
6. Shuttle only: `mevr instances Engine.SeqAct_Interp ShuttleCirclingSequence` and `mevr activate <n> 0` play the circling matinee
   (`SeqAct_Interp_1`) so the base moves.
7. `mevr mountgun enter <n>`: the gun's own `SFXVehicle_MountedGun.Used(Shepard)`, the player's use: custom action 13
   (`SFXCustomAction_EnterMountedGun`), then `DriverEnter`. (`drive <n>` is `TryToDrive`, straight in, no animation.)
8. It records `mevr state`, `mevr mountgun status`, `mevr reticles` and a snapshot of both eyes.

With `-NoEnter` the script stops after step 5 and prints `mevr mountgun near` (the walk-up grab's fixture, section 12).
Other console verbs: `mevr mountgun near` (unmanned guns near and their grips in tracking space), `grab on|off|auto` (the walk-up
grab this session), `exit` (`DriverLeave(true)`, forced even where the gun locks the player in), `aim <yawDeg>
[pitchDeg] | aim off` (a stand-in for the hand: the gun's facing turned by these, from the camera), `fire <s>` (`Controller.bFire`
held), `hand on|off|auto`, `vignette on|off|auto` (the settings for this session). Code: `src/game/MountedGun.cpp`.

## 2. What a mounted gun is in the game (measured 2026-11-25, session `20261125-071844-962-LE3-mountgun`)

| Fact | Value |
|---|---|
| Game mode | **1** (`SFXGameModeVehicle`), entered by `Used` within 1 s |
| The controller's pawn | the gun, `SFXGameContent.SFXVehicle_MountedGun_Content`; Shepard is its `Driver`, based on the gun's `Socket_Synch` |
| Camera | `SFXCameraMode_Vehicle` (the tower gun): **third person, about 1.5 m behind Shepard's back**; `SFXCameraMode_MountedGunTightAim` on the shuttle gun |
| Renderer | Halcyon's ME3 renders it in stereo, mode 2 (life-size, each eye's frustum), the HUD on the body-locked panel. Its view is **not a "world view"** for the mod (`me2_xr.cpp MevrPublishView`: game mode 0 only), so `host_view.valid` is false and every on-foot module's view anchor is empty |
| The gun's aim | its script `Tick` points `oSkelControlGun` and `oSkelControlShield` (`SkelControlLookAt.TargetLocation`) at the camera plus `Controller.Rotation`'s forward x 100000; `ProcessViewRotation` clamps the yaw (`YawClamp`) |
| A shot | `InstantFire` -> `Pawn.GetWeaponStartTraceLocation` on the gun -> `SFXWeapon.GetAdjustedAim` -> `Pawn.GetAdjustedAimFor` -> `BioPlayerController.GetAdjustedAimFor` (the mod's hand-aim post-handler sees it); weapon `SFXWeapon_Heavy_MountedGun`, 50 rounds, auto |
| Crosshair | the reticle movie `SFXSFHandler_Reticle` with `SFXGUI_WeaponReticleSimpleAlpha`: a small `( )` at the HUD's centre |
| Leaving | the left stick pulled back (the PC's "S", the prompt "Press (S) to exit turret"): `SFXVehicle_MountedGun.Tick` -> `DriverLeave` -> custom action `SFXCustomAction_ExitMountedGun`; sideways past 0.8 is `TryRoll` (both only with `bAllowedToLeave`; the shuttle gun has it false) |
| Base | tower gun: `StaticMeshCollectionActor` (static); shuttle gun: `SFXStuntActor_14`, hard-attached, 30-82 u/s (0.3-0.8 m/s) and under 1 deg/s of yaw while the circling matinee ran (forced by us, not the script's own possession; the real ride may be faster) |

The controllers in game mode 1 (a replay with inputs and `mevr calltrace` over the game modes' functions):

| Controller | Pad | What the gun did |
|---|---|---|
| Right trigger | RT | fires (`Pawn.StartFire` from the gun's Tick, `StopFire` on release) |
| Left trigger | LB (the mod's squad route: "everywhere else the game's own LB") | `SFXGameModeVehicle.EnterWeaponWheel`: nothing opens, the mode stays 1. **The gun's zoom (pad LT, `bWantsToZoom`) is unreachable** |
| Right grip | RB (holsters: "the grip is RB, not on foot") | `SFXGameModeVehicle.EnterPowerWheel`: nothing opens |
| X | X | `SFXGameModeVehicle.TryReload`: the gun reloads |
| Left grip, A, B, R3, L3 | | nothing traced |
| Left stick back / sideways | | leaves the gun / rolls off (above) |
| Right stick | | turns the view and the gun (the game's own aim) |

## 3. What stands down, and what was broken

Every on-foot system stood down by the game mode, logged once on entry: holsters (`not on foot (game mode 1)`; the right grip
becomes RB), throwables, vent, posture (`no player pawn`), support grip, power wheel, movement, arm IK (idle), sprint, interact,
gun hand, the squad's own menus. No leak into Shepard's on-foot input path was seen. Side notes: some module reads
`SFXGame.BioPawn` fields on the controller's pawn and our reflection refuses them on the gun (`reflect: field
SFXGame.BioPawn.m_eGetUpState refused on ... SFXVehicle_MountedGun_Content`, four fields, once each: harmless); Halcyon's
`engine_probe.cpp` `SafeReadPtr`/`ClassNameOf` take five guarded first-chance access violations when the pawn becomes the gun
(handled, its mech probe).

**Broken: no aim mark at all.** The host asked the mod to hide the game's crosshair in every HUD gameplay mode
(`IsHudGameplayMode`, vehicle and Atlas included), while the hand reticle draws on foot only on ME3
(`HalcyonLe3Bridge::OverlayReticleMode` returned -1 off foot). Measured: `mevr reticles` in mode 1 said `VR suppression
request=true`, the movie's `_root._alpha=0`; no ring, no crosshair (snapshot `2026-11-25_07-25-45-370`). The audit's finding 1
(docs/knowledge/audits/me3/vehicles.md) holds for the mounted gun.

**The fix (host, shared by both sequels):** `plugin/SequelOverlays.cpp` hides the crosshair in a seat (`Mode::Vehicle`,
`Mode::Atlas`) only while the hand reticle was actually drawn this frame (`sequel_weapon_layers::Layers`' new `ringShown`);
on foot and in the wheels as before. `HalcyonLe3Bridge::OverlayReticleMode` now returns the vehicle mode (1) in a gun, so
`plugin/HandReticle`'s vehicle rule (ME1's Mako's: the ring only on a ray the mod publishes) can show the ring there. Measured
after: suppression `false`, `_alpha=100`, the game's `( )` visible over Shepard's shoulder in both eyes (snapshot
`2026-11-25_07-43-20-486`, its `-hud.png`). ME2's Hammerhead (mode 4) and ME3's Atlas (mode 2) take the same rule: their
crosshair is no longer hidden with no ring in its place (not run). ME1: `HalcyonOverlays`, untouched.

## 4. The prototype: the right hand aims the gun (OFF by default)

`[MountedGun] handAim = 1` (file-only; or `mevr mountgun hand on`). Rules in `core/vr/GunSeat` (unit-tested,
`tests/GunSeatTests.cpp`), the ME3 adapter in `game/MountedGun` (ME3 only, inside `MEVR_GAME_LE3`):

1. Who aims (`gun_seat::Decide`): the hand only when seated, the setting on, a fresh seat view, our menu closed, the right
   controller tracked and a tracking frame; otherwise the game (the view) as today.
2. The tracking frame: `view_anchor::SeatView()` (new, ME3 only): the host's latest view on the gun's camera, as `Current()`
   maps it, though the renderer doesn't call the vehicle's view a world view.
3. The aim point: the controller's aim ray in the world, traced with `Engine.Actor.Trace` on the gun (actors on; a hit on the
   driver, Shepard, is passed through once), else 200 m out (`aimRangeM`).
4. The shots: `game/HandAim`'s `GetAdjustedAimFor` handler asks `mounted_gun::ShotRotation`: the direction from where
   `SFXWeapon.CalcWeaponFire` really starts the trace (the camera moved along its forward onto the plane through the gun,
   `gun_seat::ProjectedStart`) toward the aim point.
5. The gun model: a ProcessEvent post-handler of `SFXVehicle_MountedGun.Tick` writes both look-at controls' `TargetLocation`
   (journalled `MountedGun.lookAtTarget`) after the script did. **The camera (`ControlRotation`) stays the game's**: the world
   never swings with the hand; the right stick still turns the view.
6. The ring: `hand_aim::AimRay()` publishes the gun's ray; the host draws the ring in mode 1 and hides the crosshair (section 3).

Measured on the fake headset: the console's test aim (`aim 35 8`) turned the gun and its shield 35 degrees right while the view
stayed (snapshot `2026-11-25_07-28-43-937`), 18 of 18 shots redirected (`mounted gun: shot 1 ... game pitch -660 yaw -16329 ->
pitch 1639 yaw -9408, toward ... 22.2 m out`); a replayed right controller 20 degrees right and 5 up with the trigger
(`make-walk-recording.py --plan 'stand+aim@20@5:4,stand+aim@20@5+rt:1.5,stand+aim@20@5:4'`): the ring at the hand's point, the
crosshair hidden, the gun turned to it, 12 shots redirected (snapshot `2026-11-25_07-43-55-667`); at the replay's end the game
aimed again and the crosshair came back (`[MEVR-CROSSHAIR] restore ... alpha 100`).

## 5. The vignette on a moving base (OFF by default)

`[MountedGun] vignette = 1` (and the comfort vignette, `[Comfort] vignette`, on): the gun's speed and yaw rate from its positions
(a hard-attached gun's `Velocity` is 0; `gun_seat::VelocityFrom`, a step over 0.25 s is never speed) through ME1's
`vr::comfort::VehicleMotion` with `[MountedGun] moveSpeed` (150 u/s) and `turnRate` (20 deg/s), the Mako's; `game/Comfort` takes
it as the Mako's motion, with the seat's view standing in for the world view. Measured with the thresholds lowered (10 u/s): the
mod wanted the vignette at 60% in 446 of 446 ticks while the shuttle moved. **The ME3 renderer drew no vignette at all**, on foot
either (the mod wanted 60% for 218 ticks of a replayed walk; no `vignette` swapchain was ever made): fixed by the next lane, a
mod-side bug in `game/Le3Traversal` (section 9). At the game's real speeds the
shuttle we forced (under 1 m/s, under 1 deg/s) would not reach the Mako's thresholds.

## 6. For the owner (research/90 questions 1 and 3), with what was measured

**The owner's answer (2026-11-25):** "For the mounted guns, I would expect these to be first person experiences where we are
physically operating the turrets." So questions 1 and 2 are settled as (b) and (c), for every mounted gun, the two moving
ones included: the player's eyes at the gun, the authored seated/standing Shepard never shown (rule 33), and the gun turned by
the player's hands on its grips, not by the stick or a ray. The hand-ray prototype stays a fallback setting. Open details
(which hand fires, dismount, reload, the left trigger) are the building lane's proposals, shown to the owner before any
default.

1. **The view.** The game shows the gun in third person, 1.5 m behind Shepard's back (snapshots above): in VR the player
   floats behind his own body, looking past his shoulder. Options: (a) keep it (works today, as the game made it); (b) first
   person at the gun: the eyes at Shepard's head, his authored seated pose hidden as the rule "no authored Shepard in first
   person" asks (research/76), the hands on the grips; (c) the cinema screen for the two rail rides only. Recommendation: (b)
   for the static guns, the camera taken from the gun's own `Socket_Synch` plus the eye height, a lane of its own.
2. **The aim.** (a) The game's (the right stick turns the view and the gun; the game's crosshair, now visible); (b) the right
   hand's ray (the prototype: the gun follows the hand, the view stays, shots land at the ring; measured working); (c) both
   grips held, the gun swinging with them (needs (1b) first: the grips must be where the hands are). Recommendation: (b) on by
   default once the owner has tried it in the headset, (c) later with first person.
3. **The left trigger.** On the gun the controller's LT is the squad's LB, so the gun's zoom (pad LT) is unreachable. Whether
   to give the gun's zoom to the left trigger in mode 1 is a mapping choice (not changed).
4. **Moving guns.** The shuttle ride we could force is slow; the vignette rule is built and off; whether a rail ride goes to the
   cinema screen waits for one played with its own script (the chase in `BioD_Gth002_300Chase`, not reached yet).

## 7. The owner's direction, built (lane T35FP, 2026-11-25)

"For the mounted guns, I would expect these to be first person experiences where we are physically operating the turrets."
Built and on by default (the owner's yes is the direction itself; the barrel-from-the-grips rule checked at the tower gun: +0.3 deg, the game's own aim +0.3): first person at the gun, the gun swung by the hands on its
grips, the trigger of a holding hand fires. Section 8 is the implementation guide, section 9 the ME3 vignette fix, section 10
the details still the owner's to choose. Session `20261125-083720-272-LE3-mountgun-fp`.

## 8. First person at the gun, the gun swung by its grips (ON by default)

### 8.1 Files and settings

| Piece | Where |
|---|---|
| Rules (game-independent, unit-tested) | `src/core/vr/GunGrips.hpp/.cpp`, `tests/GunGripsTests.cpp` (`RunGunGripsTests`); who aims: `core/vr/GunSeat`'s new `Aimer::Grips` (`AimInputs::grips`, checked right after `NotSeated`) |
| ME3 adapter | `src/game/MountedGun.cpp` (`PlaceSeat`, `StepSettle`, `OnUpdateCamera`, `StepGrips`, `SetBodyHidden`, `KickedTarget`, `FirstPersonJson`); `mounted_gun::Link` grew `floor` and `haptic` (filled in `src/mod/Mod.cpp`) |
| Reflection rows | `engine/ReflectCheck.cpp` `CheckLe3MountedGun`: `YawClamp`, `MaxPitchAngle`, `Pawn.CylinderComponent`, `CylinderComponent.CollisionHeight`, `SkeletalMeshComponent.Animations`, `AnimTree.SkelControlLists`, `SkelControlBase.NextControl`, `Actor.AllComponents`, `PrimitiveComponent.HiddenGame`, `PrimitiveComponent.SetHidden`, `Camera.UpdateCamera` |
| Settings (`[MountedGun]`) | `firstPerson` 1, `grips` 1, `hideBody` 1, `grabRadiusM` 0.14, `slewDegS` 240, `eitherHandFires` 1, `kickDeg` 0.8, `haptics` 1; the older `handAim` 0 (the ray, used only with `grips = 0`), `vignette` 0, `aimRangeM`, `moveSpeed`, `turnRate` |
| Console | `mevr mountgun fp on|off|auto`, `grips on|off|auto`, `seat` (take the seat again), `swing <yawDeg> [pitchDeg]` (the aim as if the hands had swung it), `bones` (the gun mesh's bones and sockets); `status` has a `firstPerson` block |
| Replays | `tools/make-walk-recording.py` `rat@X@Y@Z` (new) and `lat@X@Y@Z` put the hands at tracking-space points: the `firstPerson.handlesTracking` of `mevr mountgun status` |

### 8.2 What happens, step by step

1. **Seated** (game mode 1, the pawn an `SFXVehicle_MountedGun`; the Geth chase gun `SFXVehicle_GethMountedGun_Content` is
   one): the seat goes to `Settling`.
2. **Settling** (`StepSettle`): the enter animation (custom action 13) moves Shepard's hands onto the grips; the seat is taken
   once his `LeftWrist`/`RightWrist` stay within 1 unit a tick for 0.25 s, at least 1.2 s after entering, or after 3 s.
3. **The pivot**: the bone `oSkelControlGun` turns, found in the gun mesh's AnimTree (`SkelControlLists`, the entry whose
   `ControlHead` chain holds the control; its `BoneName`). Every gun seen: bones `God Root RootMini Shield Gun Camera`, sockets
   `Socket_Synch Socket_LHand Socket_RHand Socket_Gun Cooldown`; the control turns `Gun` (bone 4).
4. **The grips**: the gun's own `Socket_LHand`/`Socket_RHand` (world: the socket's bone pose from `SpaceBases`, its relative
   offset, `LocalToWorld`); else Shepard's wrists moved 6 cm along the forearm into the palm; else defaults (60 cm behind the
   pivot, 22 cm each side, 12 cm down). The barrel's yaw at that moment is the line from the grips' midpoint through the pivot
   (the game's look-at target was stale after the chase's possession); the pitch the look-at's. Each grip is kept in the gun's
   aim frame about the pivot (`gg::ToLocal`): on the Rannoch tower and shuttle guns (-33, +-10.8, +9.5) units.
5. **The gunner's eyes**: 35 cm behind the grips' midpoint along the gun's centre facing (`Actor.Rotation.Yaw`, the centre of
   the game's own `YawClamp`), facing it; the gun's aim is reset to that facing (`Grips::Seed(0, 0)`), so the grips stand in
   front of the player whatever the game's camera aimed at (the shuttle's tight-aim camera had the barrel 95-100 degrees off,
   into the cabin). Shepard's authored head is only compared (8 cm off on the shuttle when settled; 20.8 m away right after the
   chase's possession: never trusted).
6. **The floor**: Shepard's cylinder (`Location.Z - CollisionHeight`) when he stands within 1.2 m of the eyes and the grips are
   0.8-1.8 m over it (the tower gun: 1.38 m); else the grips less 1.38 m. **The eye height** is the headset's own (the floor
   sample, `HostServices::floor`), 1.65 m without one.
7. **The camera** (`gg::PlaceSeat`): placed so the renderer's head (its head look `lookYaw` and lean offsets, from
   `host_view::Latest()`) lands at the eyes, the eye height over the floor, facing the gun; kept in the pivot's yaw frame
   (`gg::Seat`). Each `Camera.UpdateCamera` (ProcessEvent post-handler) writes `CameraCache.POV` from it with pitch and roll 0
   (`gg::SeatCamera`; journalled `MountedGun.povLocation`/`povRotation`). The renderer adds the head on top; a moving base carries
   the pivot, so the view rides it. A recenter (the floor sample's `recenters`) takes the seat again.
8. **Shepard hidden**: every `MeshComponent` in his `AllComponents` not already hidden, through `PrimitiveComponent.SetHidden`
   (4 meshes on the tower gun), shown again on leaving, `fp off`, a hot reload or the mod's shutdown.
9. **The grips each tick** (`StepGrips` -> `gg::Grips::Step`): the controllers' grip poses mapped into the world through
   `view_anchor::SeatView()` (the camera written above); a grip squeeze (0.6 on, 0.4 off, the pad's latch) within 0.14 m of a
   grip takes it (a squeeze held while arriving doesn't); held grips turn the gun rigidly about the pivot: a hand's azimuth
   around the yaw axis (the `Shield` bone since section 12's step 7; the pivot before) is the yaw, its elevation the pitch, with the grip's side (behind the pivot a raised hand lowers the muzzle);
   both hands averaged; clamped to `YawClamp` (0: all round) and `MaxPitchAngle` (else 35 up and down); slewed at 240 deg/s with
   a 0.04 s smoothing. Let go: the gun stays where it points. Tracking lost (or the view's frame for a moment): 0.5 s grace.
10. **The aim**: from the pivot along the barrel (`gg::Forward`), traced (`Engine.Actor.Trace` on the gun, Shepard passed
    through once); the gun model through the existing `SFXVehicle_MountedGun.Tick` post-handler (`oSkelControlGun` and
    `oSkelControlShield`'s `TargetLocation`, the muzzle tipped up by `kickDeg` per shot, fading in about 0.1 s); the shots through
    `game/hand_aim`'s `GetAdjustedAimFor` (`mounted_gun::ShotRotation`: from the camera's start projected onto the gun's plane toward
    the aim point); the ring on the barrel's ray (`AimRay`), which hides the game's crosshair (section 3).
11. **Fire**: a holding hand's trigger (0.6/0.4) holds `Controller.bFire` (journalled), so the left trigger fires too; the pad's
    own RT still reaches the game. A pulse in the holding hands per shot, a tick at a grip, a click on the grab.

### 8.3 Measured on the fake headset (2026-11-25)

| Check | Result |
|---|---|
| The tower gun (`BioD_GthN7a_310Turret`, `SFXVehicle_MountedGun_Content_1`) | the seat taken 1.2 s after entering; eyes 1.75 m (the fake headset's STAGE) over the floor; both eyes at the gun behind its shield, Shepard hidden, the game's `( )` crosshair until a ray exists (snapshot `2026-11-25_08-43-31-132`) |
| Grips replayed (`grips2.mevrrec`: hands at `handlesTracking`, squeezed, moved 10 cm left, lowered 6 cm, the LEFT trigger, let go) | both grips taken once, the gun at yaw +21.5 and pitch +9.7 (hands left: the muzzle right; hands down: the muzzle up; with the final code +15.5/+9.6, snapshot `2026-11-25_09-05-24-376`), 13 shots `aimed by the grips (the barrel)` from the left trigger alone, let go: the gun stayed at +21.5/+9.7 (snapshot `2026-11-25_08-47-36-736`: the gun turned, the ring where it points, the ammo 50 to 24) |
| Hands moved 15 cm right with the grips (`grips.mevrrec`) | the gun at yaw -28.3, the view unturned (snapshot `2026-11-25_08-44-31-747`) |
| A view frame missing for one tick (a hitch) | both grips had been let go and taken again 18 ms later; since then the view's loss is the grace (8.2 step 9) |
| The shuttle gun (`BioD_GthN7a_450Shuttle2`, base `SFXStuntActor_14`, the circling matinee forced) | the view at the cabin's door behind the gun facing out (snapshot `2026-11-25_08-52-02-478`); grips swung -16.9, 13 shots, the vignette with `[MountedGun] vignette 1` and the thresholds lowered: 888 frames of 10 s |
| Hot reload while seated | Shepard shown, the seat taken again 3 s later, hidden again |
| Leaving (`mevr mountgun exit`) | `the view is the game's gun camera again`, Shepard's 4 meshes shown |

### 8.4 Reaching the Priority: Rannoch chase (`BioP_Gth002`)

`open BioP_Gth002` (game mode 9), `mevr omni party`, `mevr omni close`, the briefing's wheels picked until game mode 0 (as
`mounted-gun.ps1`), `god`; `mevr mountgun stream BioA_Gth002_300` and `BioD_Gth002_300Chase` (the gun `SFXVehicle_GethMountedGun_Content_1`
appears, hidden, on `InterpActor_1`); `mevr instances Engine.SeqAct_Interp Gth002_300Chase` and `mevr activate <n> 0` on
`Matinee_Chase.SeqAct_Interp_2` (the chase), then `mevr instances Engine.SeqAct_Possess Gth002_300` and `mevr activate <n> 0` on
`Matinee_Chase.Posses_Turret.SeqAct_Possess_0`: game mode 1 on the Geth gun, the base at 1478 u/s (15 m/s), turning 6.7 deg/s,
first person taken (`mevr mountgun status`, 08:55). About 20 s later the chase ended (`the player left ...`), the game's
`GameOver` panel came up (the chase lost: nobody fired) and the chunk unloaded; a second try from that state was refused by the
squad screen. The chase is the script's own matinee, not our replay: the possession by its own Kismet action.

### 8.5 Known limits

- The grips and the seat are in the pivot's yaw frame: a base's pitch and roll (the shuttle banking) turn the real gun mesh and
  its grips a little away from the computed grips; the camera stays level (comfort).
- The pad's right trigger fires whether or not a hand holds a grip (the game's own RT); option C in section 10.
- The ring is drawn on the barrel's ray; the game's crosshair returns while no ray is published (no tracked controller).

## 9. The comfort vignette on ME3 (fixed, every ME3 vignette)

The cause: `game/Le3Traversal.cpp` sent `setVignette(0)` on every tick it didn't own the vignette, after `game/Comfort` had sent
its 60% in the same tick; the host's `plugin/Vignette` saw 0 nearly every frame (`vignette: shown in 1 frames of the last 41.5 s,
peak 7%`). Now the traversal sends its mask only while its own mask runs and a single 0 when it ends (ME2's `Le2Traversal` rule).
Measured: a replayed walk with `[Comfort] vignette = 1`, `vignetteWhen = move`: the vignette layer in the snapshot
(`2026-11-25_08-40-14-462-vignette.png`), the edges darkened. The host now logs `vignette: the mod first asked for it (N%)` and,
every 10 s at most, `vignette: N% wanted but not drawn: world frame .., menu .., field of view .., session .., context ..`.
ME2's and ME1's compiled code paths for the vignette are unchanged (the edit is in ME3's traversal; the host's lines are logs).

## 10. For the owner: the details of operating the guns

The direction is built as above. These are the lane's proposals; nothing beyond the direction is on by default.

- **A. Hands on the grips.** Nothing of Shepard is drawn at the gun (`hideBody`). Options: (1) as now; (2) Shepard's arms only,
  posed by arm IK onto the grips and the controllers (ME1's seated Mako drive, `arm_ik::DriveSeated` with the seat's grips), the
  rest of him hidden: needs `hand_targets` to map controllers through `view_anchor::SeatView()` and a way to hide all but the
  arms; (3) the whole body with arm IK (the torso then plays the authored pose: against the rule). **Recommendation: (2)**, a
  lane of its own.
- **B. Which hand fires.** Either hand holding a grip (now, `eitherHandFires = 1`), or only the right (`0`).
  **Recommendation: either.**
- **C. The pad's RT.** Still the game's (fires with no grip held). Keep, or keep the right trigger from the game while a gun is
  manned in first person so only a holding hand fires. **Recommendation: keep it from the game** (a host pad flag; not built).
- **D. Reload.** X (the game's) as now; later a gesture (the left hand slapping the gun's top). **Recommendation: X for now.**
- **E. Dismount.** The left stick pulled back (the game's) as now; or a grip-and-pull on a lever. **Recommendation: the stick.**
- **F. The left trigger** while no grip is held: the game's LB (nothing on a gun). The gun's zoom (pad LT) stays unreachable;
  with physical aim a zoom is a lens question, not a trigger. **Recommendation: leave it.**
- **G. The vignette on moving guns** (`[MountedGun] vignette`): off; the chase runs at 15 m/s (well past the Mako's 150 u/s).
  **Recommendation: on for the two rail rides**, after a headset try.

## 12. The owner's second direction: walk up and grip (2026-11-25)

After section 8 landed the owner asked for something more VR-native: "where we walk up to the turret and grip it with both
hands and can immediately use it, less on the bespoke first person mode." So the gun is no longer a mode the player is moved
into: on foot the player walks to an unmanned gun, closes both hands on its grips (the gun's own `Socket_LHand`/`Socket_RHand`),
and the gun is theirs at once, the view staying where the player's head is (no seat placed 35 cm behind the grips, no settle
wait: the hands are already on the grips). The game's own man-the-gun route is called underneath (game mode 1 stays the game's
logic). Section 8's seat placement stays only where the player didn't walk up: a gun entered with A from further away, and the
two moving guns the script possesses. Letting go of both grips leaves the gun (where the game allows it, `bAllowedToLeave`),
the player on foot where they stand: the building lane's reading of the direction, to be confirmed by the owner.

Built by lane T35GRIP (2026-11-25), on by default; session `20261125-110155-199-LE3-walkup-grip` (its `logs\LE3MEVR.log`, the
`walkup-a/b/c-*` folders: console, plan, recordings).

### 12.1 Files and settings

| Piece | Where |
|---|---|
| Rules (game-independent, unit-tested) | `src/core/vr/GunGrips.hpp/.cpp`: `WalkUp` (the grab on foot), `Grips::Adopt` (the hands held from where they are), `LeaveTimer` (let go to leave), `CameraForEye` and `HoldSeat` (the view held), `HandBack` (the view handed back on foot), `Input::yawCentre` (the true yaw axis); tests `tests/GunGripsTests.cpp` (`WalkUpAndAdopt`, `OrbitingPivot`, `LeaveRules`, `HoldView`, `HandBackRules`) |
| ME3 adapter | `src/game/MountedGun.cpp`: `FindNear`, `GripsOf`, `StepWalkUp`, `Man`, `BeginWalkUpSeat`, `CheckWalkUpEyes`, `StartHandBack`, `StepHandBack`, `OnUpdateCamera` (now also writes the walk-up hold off the gun's mode), `StepGrips` (adoption, the leave timer, the yaw centre), `Near` |
| Reflection rows | `engine/ReflectCheck.cpp` `CheckLe3MountedGun`: `Engine.Actor.Rotation`, `Engine.Actor.SetRotation` (`NewRotation`) |
| Settings (`[MountedGun]`) | `grabToMan` 1 (needs `firstPerson` and `grips`), `releaseLeaves` 1, `releaseLeaveS` 0.5, `grabRoute` `drive` (or `use`); `grabRadiusM` (0.14) is the grab's reach as before |
| Console | `mevr mountgun near` (the unmanned guns within 8 m, their grips in the world and in the on-foot view's tracking space: `tracking X@Y@Z`, what `make-walk-recording.py`'s `lat@`/`rat@` take), `grab on\|off\|auto`; `bones` now prints each bone's world place; `status` has a `walkUp` block |
| Fixture | `tools/le2-halcyon-run/mounted-gun.ps1 -Gun static -NoEnter`: Shepard on foot 1.2 m behind the tower gun, then `mevr mountgun near` |

### 12.2 What happens, step by step

1. **On foot** (game mode 0, the player's own pawn, `view_anchor::Current()` a head-tracked frame not held by a wrist screen,
   controllers active, our menu closed, `grabToMan`, `firstPerson` and `grips` on): every 2 s the level's guns are listed
   (`Guns()`, cached); each tick the nearest one with no `Vehicle.Driver`, not `bHidden`, within 4 m flat and 2.5 m in height of the
   pawn is "near" (logged once: `mounted gun: walking up to ...`), its grips the gun mesh's `Socket_LHand`/`Socket_RHand` in the
   world (`SocketWorld`).
2. **The grab** (`gg::WalkUp`): each hand's grip pose mapped into the world through the on-foot frame; a squeeze (0.6 on, 0.4
   off) that rises within `grabRadiusM` of a grip closes the hand on it (a squeeze already held while arriving doesn't; the other
   hand's grip is taken); a closed hand carried more than `max(0.30, 2 x grabRadiusM)` off it, or opened, lets go. A tick when a
   hand comes within reach, a click on the close. Both grips closed: `man`, once.
3. **The view frozen** (`Man`): the eyes on foot `E0 = frame.headWorld` (the floor lock's corrected height, `centreZ`), the
   renderer's head offsets of that sample (`host_view` `offsetForward/Right/Up`) and the game camera's rotation give the camera
   that shows the same eyes without the floor lock's correction (the vehicle's view gets none: `floorWorld` is game mode 0 only):
   `gg::CameraForEye(E0, yaw, pitch, offsets)`; kept in the gun actor's yaw frame (`gg::HoldSeat`), written into
   `CameraCache.POV` from that tick on (`OnUpdateCamera`, journalled `MountedGun.povLocation`/`povRotation`). Measured: the game's
   camera was 32.3 cm off the held one at the grab, all of it the floor lock's correction (+32.3).
4. **The grips** in the gun's aim frame about the pivot (the `Gun` bone): the barrel's yaw from the grips' midpoint through the
   pivot, the pitch from `oSkelControlGun`'s target (as `PlaceSeat`); the gun's aim seeded as it stands (`Seed(yaw - facing,
   pitch)`), so nothing moves. Shepard's meshes hidden (`hideBody`).
5. **Manned through the game's own route**: `grabRoute = drive` calls `SFXVehicle_MountedGun.TryToDrive(Shepard)`. A call trace
   of A's route (`Used`) showed it ends there: `Used` -> `SFXCustomAction_EnterMountedGun` (one animation) -> at its end
   `BodyStanceAnimEndNotification` -> `SFXVehicle_MountedGun.TryToDrive` -> `Vehicle.TryToDrive` -> `CanEnterVehicle` ->
   `DriverEnter`. So `drive` is A's route without the enter animation (never seen in first person): manned 0.01-0.03 s after the
   grab; `use` (the whole route) took 0.86 s, the view held and Shepard hidden meanwhile, the gun not yet turnable. No mode 1
   within 3 s: the grab is given up and the view is the player's again.
6. **In the gun** (`BeginWalkUpSeat`): the seat is the held view (`walkUp`, `anchorActor`: kept about the gun actor's place, not
   the pivot bone, which the shield's turn carries); no settle, no placement; the first grip step adopts both hands on the grips
   they closed on (`Grips::Adopt`: their hold starts where they are, no squeeze edge). A recenter doesn't move a walk-up seat.
   `CheckWalkUpEyes` logs the eyes the gun's view (`view_anchor::SeatView()`) shows against where the on-foot frame put the same
   head, 0.5 s and 2 s in.
7. **The yaw axis**: ME3's guns yaw about the `Shield` bone (`oSkelControlShield`'s); the `Gun` bone orbits it 10.7 cm out (`mevr
   mountgun bones` at swing 0 and 40: `Shield` stayed at 8683.1 10614.4, `Gun` went from 8683.1 10603.7 to 8690.0 10606.2, 10.7
   cm from it both times, 40 degrees round). The hands' azimuth is now measured about `Shield` (`gg::Input::yawCentre`, found as
   the pivot is, through `oSkelControlShield`), their elevation about `Gun` (the pitch axis), the handles' world places from `Gun`.
   Section 8's seat takes it too.
8. **Let go to leave** (`gg::LeaveTimer`, walk-up seats only): both hands off the grips for `releaseLeaveS` calls the gun's own
   `DriverLeave(false)` (its `SFXCustomAction_ExitMountedGun`, as the stick's) where `bAllowedToLeave`; a gun that keeps the player
   is only let go (`mounted gun: both hands off the grips: the gun stays manned (this gun keeps the player ...)`), as with
   `releaseLeaves = 0`.
9. **The hand-back** (`gg::HandBack`, when a walk-up seat ends, whatever ended it): the last camera written at the gun is held
   (and Shepard hidden) until game mode 0 with Shepard as the pawn and him still for 0.25 s (the exit animation, about 0.9 s; at
   most 2.5 s); then Shepard is moved by the flat difference between the held camera and the game's own on-foot camera (read in
   `OnUpdateCamera` before our write) with `Actor.SetLocation`, the controller's `Rotation` yaw and the pawn (`Actor.SetRotation`)
   turned by the yaw's difference, up to 3 tries 0.15 s apart; once the game's camera is within 3 cm and 1.5 degrees the hold is
   let go at once (no ease); else eased over 0.35 s onto the game's camera; never longer than 5 s. No grab for 1.5 s after.

### 12.3 Measured on the fake headset (2026-11-25, the Rannoch N7 tower gun)

The replay (`walkup-*\grab.mevrrec`, `make-walk-recording.py --hands view --plan`): stand 3 s; both hands at the grips' tracking
points from `mevr mountgun near` 5 s; squeezed (`lgrip+grip`) 7 s; moved 10 cm left 6 s; the LEFT trigger 3 s; let go at the
grips 8 s; stand 6 s. Shepard placed with `mevr mountgun place 1`, faced to the gun (`Steer-Face -90 -NoCheck`). Three runs: a
(`grabRoute use`, before the yaw axis fix), b (`drive`, set in the file), c (the shipped defaults).

| Check | Result |
|---|---|
| The grab | both grips closed on the squeeze at them; manned 0.86 s after (a, `Used`), 0.03 s (b), 0.01 s (c); `walked up: 2 of 2 hands hold the grips ... 0.0 cm from its grip` |
| The view at the grab and in the gun | the mod's own measure 0.0 cm at 0.5 s and 2 s (all runs). The eye images: phase correlation of the top 40% of `-left-world.png` (sky and structures, no gun or hands) between consecutive snapshots: **0 px, 0 px** shift at standing -> at the grips -> manned -> swung -> left -> on foot after, every run (mean difference 2.2-2.5 grey levels across the grab, 4.4-4.8 where the replay's hands enter or leave the picture). Snapshots a `2026-11-25_11-08-26-313` (at the grips) and `11-08-33-375` (manned), b `11-16-28-118`/`11-16-35-177`, c `11-18-52-715`/`11-18-59-780`: the same framing; on foot Shepard's arms and rifle drawn, manned nothing of him, the gun's grips in front |
| The swing | 10 cm of both hands to the left: the muzzle right, +25.5 degrees about the moving `Gun` bone with the gun aimed 18.8 degrees down (a), +20.4 with the yaw axis and the gun level (b, c; the unit test's same geometry: 20.5 about the axis, 21.5 about the orbiting bone); snapshot c `11-19-05-832` |
| Fire | the left trigger on a grip: 92 ticks of fire, the shots `aimed by the grips (the barrel)` (c: toward `StaticMeshCollectionActor_1383` 39.7 m out) |
| Let go | `both hands off the grips 0.5 s: leaving ... DriverLeave(false) (called 1, returned 1)`, game mode 0 at once |
| The hand-back | Shepard moved 30.0 cm (a), 25.4 (b), 25.3 (c) and turned 0.1-0.2 degrees, one try; `the game's own camera stands where the view was: 0.94-0.95 s after the exit (0.1 cm from the held view)`; Shepard shown again; snapshots a `11-08-48-499`, c `11-19-14-904` (on foot, his arms back, the gun left where it pointed) |
| Section 8's seat (A from `mevr mountgun enter 1`) | unchanged: `first person at ... (the enter animation settled)`, the yaw bone named in the bones line |

### 12.4 For the owner

- **Let go to leave** (`releaseLeaves`, on): our reading of "less on the bespoke first person mode". The alternative is the
  game's stick-back exit only (`releaseLeaves = 0`), letting go then leaves the gun where it points.
- **`grabRoute = drive`** (on): the gun's own `TryToDrive`, A's last step; the enter animation is skipped (never seen). `use` runs
  A's whole route (0.86 s before the gun turns).
- **Hands and body on the gun** (section 10's option A): on foot Shepard's arms are drawn under the controllers (arm IK on the
  player's pawn); manned, the controller's pawn is the gun and Shepard its driver, placed by `DriverEnter` at the gun's
  `Socket_Synch` in the authored pose, so arm IK (which drives the player's pawn) stands down and his body can't simply stay drawn
  under the player: it is hidden. Arms on the grips need arm IK driving the driver's mesh with the seat's frame (option A2).
- **The exit animation** (about 0.9 s) still runs between the let-go and the hand-back; the view is held through it and Shepard
  hidden. Skipping it (`DriverLeave(true)`, forced) would also skip the game's `bAllowedToLeave` check: not done.
- **A grab with a gun drawn**: the right grip holds the drawn weapon (holsters' `gripHolds`); the grab needs a fresh squeeze at the
  grip, so the weapon is let go first (it goes back after `releaseGrace`). Not seen in the game.
- Not run: a gun that refuses (`CanEnterVehicle` false: the 3 s give-up), the moving guns walked up to (they are script-possessed),
  a recenter while manned by a grab, the headset.

## 13. The owner's third direction: the body never leaves (2026-11-25)

After section 12 the owner answered: "We need to show our body and make sure it's a consistent experience where it behaves as
if my skeleton never left. This is vital to make it feel realistic. Letting go with both hands would trigger the turret to
'shut down'." So: (1) the player's tracked body (arm IK to the controllers, body follow, the legs, body scale, floor lock:
everything it does on foot) stays drawn and behaves exactly as on foot while a gun is manned, the hands on the grips being the
controllers' hands; nothing of the driver's authored pose, enter or exit animation is ever seen (rule 33, research/76). (2) Letting
go of both grips shuts the turret down: the gun is released and the player is simply on foot, with no exit animation and no
held view between (section 12.4's 0.9 s goes). `releaseLeaves = 1` is the owner's yes. Section 10's option A and section 12.4's
"hands and body" open point are settled by this.

Built by lane T35BODY (2026-11-25), on by default (`[MountedGun] body = 1`); session `20261125-123908-576-LE3-gun-body` (its
`gun-body-a..e-*` folders: console, plan, recordings, the body trace and its judgement).

### 13.1 The approach, and why (what the game does, read from its script)

Two ways were weighed: (a) never possess the gun (keep the human pawn as the controller's pawn and drive the gun ourselves), (b)
possess as the game does and pose the driver. (b) was chosen, because:

- Levels possess the player onto guns by their own Kismet (`SeqAct_Possess` on Earth's barricade, Omega's siege, Thessia's bridge,
  the Rannoch chase; research/90 section 1): those enter game mode 1 whatever the grab does, so (a) would still need (b) there.
- The gun's game logic is its possession: `SFXVehicle_MountedGun.Tick` returns at once with no `Controller` (no look-at, no fire),
  its weapon's shots credit `Instigator.Controller` (kills, XP), the HUD shows its ammo and heat only in the vehicle mode, the
  hint system's `EnterTurret`/`ExitTurret`, the `CAMGDamageReduction` effect `DriverEnter` puts on the player. (a) would rebuild all
  of it, and the on-foot interaction modules (holsters, grenades, powers, the squad's LB) would wake at the gun.
- What possession does to Shepard is small and undoable (the game's script, `conversation-scan --script`, game data in
  `scratch/t35body/`): `SFXVehicle_MountedGun.DriverEnter` hides his weapon, sets the hint and the damage effect, calls
  `Vehicle.DriverEnter` (`Pawn.StartDriving` -> `Vehicle.AttachDriver`: collision off, hard attach, `PHYS_None`, **no SetLocation**
  for a visible driver), then `SetBase(Self, , Mesh, 'Socket_Synch')`, registers `DriverAnimInfo.AnimSet` and sets his AnimTree's
  `AnimNodeBlend` named **'Driving'** to 1 (the authored gunner pose). Measured: `TryToDrive` (the walk-up's route) left Shepard
  **0.0 cm** from where he stood; `Socket_Synch` is on the gun's `Shield` bone (the yaw bone: it would carry him round as the gun
  swings).
- Every exit goes through `Vehicle.DriverLeave` -> `SFXVehicle_MountedGun.PlaceExitingDriver`, which `SetBase(None)`s him, shows his
  weapon and **starts custom action 14 (`SFXCustomAction_ExitMountedGun`)**: a body stance with root motion. That is the 0.9 s exit
  animation of section 12; measured, its first frame carried Shepard 1.75 m (run a). The game's own exits (`SFXGameModeVehicle.
  ExitVehicle`, the stick pulled back in the gun's `Tick`, `TryRoll`) all call `DriverLeave(TRUE)` after their own
  `bAllowedToLeave` check; `DriverLeave(false)` only adds `GameInfo.CanLeaveVehicle`.

### 13.2 Files and settings

| Piece | Where |
|---|---|
| Rules (unit-tested) | `src/core/vr/GunGrips.hpp/.cpp`: `DecideBody` (`BodyInput`, `BodySettings`, `BodyWhy`, `Describe`), `ShutDownHandBack` and `HandBackSettings::matchWaitS`; tests `tests/GunGripsTests.cpp` `BodyRules`, `ShutDownHandBackRules` |
| The body pipeline's seam (ME3 only) | `game/ViewAnchor`: `SetGunBody(on, floor, frame)`, `GunBody()`, `BodyFrame()`, `BodyHeld()`, `BodyFloorReference()`; on ME1/ME2 they are inline `Current()`, `Held()`, `FloorReference()`, false (their compiled code unchanged) |
| Body pipeline call sites | `game/ArmIk.cpp` (`PlayerBody()` takes `mounted_gun::BodyPawn()` when the controller's pawn isn't a BioPawn; `OnFoot()`; the bounds pad; `viewHeightIsPlayers`; the tracking-space identity kept; `seatOrMove` includes the gun body; `BodyHeld`/`BodyFloorReference`/`BodyFrame` where `Held`/`FloorReference`/`Current` were), `game/HandTargets.cpp`, `game/BodyScale.cpp`, `game/HandsTrace.cpp` |
| ME3 adapter | `game/MountedGun.cpp`: `StepBody`, `HoldDriving`/`RestoreDriving`/`FindNamedBlends`, `Rebase`, `GunFloor`, `OnPlaceExitingDriver` (a CallFunction post-handler), the shut-down in `StepGrips`, the grab's pose in `Man()`, `BodyPawn()`, `mevr mountgun body on\|off\|auto`, `bodytrace <s> [label]`; status block `"body"` |
| Reflection rows | `engine/ReflectCheck.cpp` `CheckLe3MountedGun`: `AnimNodeBlendBase.Children` (element, `Anim`), `AnimNode.NodeName`, `AnimNodeBlend.Child2Weight`/`Child2WeightTarget`/`SetBlendTarget`, `Actor.BaseSkelComponent`/`BaseBoneName`/`SetBase`, `SFXVehicle_MountedGun.PlaceExitingDriver`, `BioPawn.TerminateCurrentCustomAction`, `BioPawn.CurrentCustomAction` (1236 of 1236 agree) |
| Settings (`[MountedGun]`) | `body` 1; `bodyApartM` 1.0 (a driver further from the eyes isn't posed: hidden as before); `bodyRebase` 1; `drivingPose` 0 (1 keeps the game's 'Driving' blend); `hideBody` 1 now only where the body isn't posed (`body = 0`, too far) |
| The check | `tools/le2-halcyon-run/mounted-gun-body.ps1 -Holder <you> [-Gun 1] [-Pitch -45] [-Tag x]` after `mounted-gun.ps1 -Gun static -NoEnter`; judged by `tools/gun-body-trace.py <csv>` |

### 13.3 What happens, step by step

1. **The grab** (section 12's `Man`): after `TryToDrive` returns (DriverEnter ran inside it), with `body` on and the gun's driver
   the player's pawn: `Rebase` (`Actor.SetBase(gun)`: based on the gun actor, not its `Shield` bone; he stays where he is),
   `HoldDriving` (every `AnimNodeBlend` named `Driving` in his AnimTree found once through `AnimNodeBlendBase.Children`, and
   `SetBlendTarget(0, 0)` whenever its target or weight is above 0), then `view_anchor::SetGunBody(true, GunFloor(..), frame)`
   with the on-foot frame of the grab for this one tick: arm IK, later in the same mod tick, poses him already (without it the
   next frame drew the animation's arms, 58-65 cm off the hands, run a/b).
2. **Each tick while manned** (`StepBody`): `gg::DecideBody` from the setting, the seat (game mode 1, the gun the pawn), the view at
   the gun (`gFp`), the driver (a BioPawn with a mesh), the seat's view frame (`view_anchor::SeatView`, fresh), the driver's flat
   distance from the eyes (`bodyApartM`). Posed: `Rebase` once a seat, `HoldDriving`, `SetGunBody(true, GunFloor(driver))`.
   `GunFloor` is the last on-foot host view with the floor locked, `pawnFloorZ` the driver's own cylinder floor.
3. **The body pipeline** (game/ArmIk on the driver): `PlayerBody()` = the driver; `OnFoot()` true; the targets in `BodyFrame()` (the
   seat's view: the view written at the gun plus the live head) with the view's anchor (`seatOrMove`) and the player's height;
   the body scale kept at the on-foot factor (`BodyHeld`, as a held view); the scale's pivot on `BodyFloorReference()`; the culling
   pad from the view's offsets; the body follow's tracking-space identity kept, so nothing re-anchors at the grab or the exit.
   Fingers, hand contact, the legs and the feet are the on-foot ones. His weapon is hidden by the game's DriverEnter, so the right
   hand is the empty hand (its wrist 7.7 cm from the rifle-holding one) until the exit shows the weapon again.
4. **The shut-down** (`StepGrips`, the `LeaveTimer`'s Leave: both hands off `releaseLeaveS` on a gun with `bAllowedToLeave`):
   `DriverLeave(true)`, the game's own forced exit (as `ExitVehicle` and the stick), the permission checked first by the timer;
   inside it `OnPlaceExitingDriver` (CallFunction post-handler on `SFXVehicle_MountedGun.PlaceExitingDriver`) ends custom action
   14 as it starts with `BioPawn.TerminateCurrentCustomAction` (any exit while the body is posed: the stick's too); Shepard is set
   back where he stood before the call (he wasn't moved: 0.0 cm) and faced as before; one thump in both hands (0.09 s, 0.8). A gun
   that keeps the player (`bAllowedToLeave` 0: the moving guns) is only let go.
5. **The hand-back** (after any first-person seat with the body kept): the held view is written until ME3's camera, blending from
   the gun's third-person camera to the on-foot one, stands under it (`ShutDownHandBack`: no settle wait, `matchWaitS` 1.5 s
   before anything is placed: placing by a mid-blend camera had moved Shepard 1.4 m, run b); the body stays posed in the held
   view's frame meanwhile. Then the view is the game's again, unmoved.

### 13.4 Measured on the fake headset (2026-11-25, the Rannoch N7 tower gun)

`mounted-gun-body.ps1`: Shepard placed 1.2 m behind the gun, faced to it; a replay with tracked hands (`make-walk-recording.py
--hands view --plan`): stand 4 s, the hands at the grips' tracking points from `mevr mountgun near` 5 s, squeezed 7 s, carried 10 cm
left 6 s, the left trigger 3 s, let go 8 s, stand 7 s; `mevr mountgun bodytrace 44` throughout. Runs a-c were the iterations
(the fixes above), d and e the final code (e with the head pitched -45 degrees).

| Check | Result (runs d, e) |
|---|---|
| The body across the grab (each of 8 bones' one-tick move less the eyes') | **0.08 cm** (d), **0.02 cm** (e); before the fixes 65 cm (one tick of the animation's arms) |
| The body across the shut-down | **1.06 cm** (d), **1.03 cm** (e); before the fixes 177 cm (the exit's root motion), then 52 cm for 3 ticks (a fresh first-person decision) |
| Within 3 ticks of either | at most 8.4 cm, the right wrist only: the hand switching between the rifle's hold and the empty hand as the game hides and shows the weapon |
| Tick to tick while manned | median 0.05 cm, p95 0.39 cm (on foot before: 0.05 / 0.12); larger ticks only where the replay steps the hands |
| The 'Driving' blend while manned | weight 0.00 in 508 of 508 ticks (DriverEnter had it at 1.00) |
| Drawn wrists to the controllers' grips | on foot 7.0 / 7.0 cm; manned 9.6 / 4.5 cm (left/right, median; the empty hand's wrist sits differently from the rifle hold) |
| Drawn wrists to the gun's handles while manned | 18.5 / 9.8 cm (median; the swing turns the gun so the handles follow the hands' azimuth, not their radius) |
| The eyes | moved 0.0 cm across the grab and the shut-down; the walk-up's own check 0.0 cm at 0.5 s and 2 s |
| The shut-down | `the exit's animation (custom action 14) ended as it started`; `the engine had put Shepard 0.0 cm away`; the hand-back `the game's own camera stands where the view was: 0.84 s after the exit (0.3 cm from the held view), 0 placements` |
| Snapshots | manned, level head: Shepard's arms on the gun's rear grips (`2026-11-25_12-58-41-421`); after the shut-down: on foot, the rifle back in his hand, the gun left swung, the same framing (`12-59-01-611`); manned, looking down: arms, hands on the grips, his chest, no head in view (`13-00-59-884`) |
| A from afar (section 8's seat, `mevr mountgun enter 1`) | posed (`driverFromEyesM` 0.03: the enter animation brings him to `Socket_Synch`), the seat placed at once with the body kept (no settle wait); snapshot looking down `13-02-14-610`; the forced exit ended custom action 14, the hand-back placed him 38 cm under the held view after the 1.5 s wait |

### 13.5 Not covered, for the owner

- **A from afar still plays the game's enter animation on foot** (answered, section 14: A now mans the gun where the player stands within `useReachM`, else it is refused; `useFromAfar = 1` keeps this) (custom action 13 walks Shepard to the gun in mode 0, the body
  pipeline on top of it) before the seat; and its seat is 35 cm behind the grips while the driver stands at `Socket_Synch`, so its
  shut-down moves him 38 cm under the view after 1.5 s. Making A man the gun the walk-up way (`TryToDrive` where the player stands)
  is a small change but a new behaviour of A: the owner's call.
- **The script-possessed moving guns** (Rannoch chase, N7 shuttle): not run with the body. Their driver can be far from the seat
  (20.8 m right after the chase's possession, section 8): beyond `bodyApartM` he is hidden as before; near, the same mechanism poses
  him. Their locked-in rule only lets go.
- **The cue** (confirmed by the owner, section 14): one thump in both hands at the shut-down; the gun is left where it points (no settling animation).
- **The right hand's rifle** (accepted by the owner, section 14): the game hides the drawn weapon at DriverEnter and shows it at the exit; the right hand goes from the
  rifle's hold to the empty hand and back (7.7 cm of the wrist). Holstering it at the grab would be another owner choice.
- Not run: a recenter while manned with the body, a physical crouch at the gun, the headset.

**Answered by the owner (2026-11-25), section 14:** A never walks Shepard in VR (within reach it mans the gun where he stands,
further it is refused); the hands close on the handles as on the Mako's controls; the rifle hidden while manned is accepted; one
thump at the shut-down is confirmed.

## 14. The owner's answers: hands on the handles, walk up manually (2026-11-25)

The owner answered section 13.5's questions the same day:

1. **"Hands behave like the Mako's controls."** While a hand holds a handle, Shepard's drawn hand is closed on that handle (the
   fist on the grip's axis) and the gun follows the hands. Before this, the drawn wrists sat 18.5 / 9.8 cm from the handles
   (section 13.4): the hands were the controllers' and the swing followed only their azimuth.
2. **"Walk up manually."** The game's A on a gun (`Used` -> custom action 13, which walks Shepard to it) must never walk Shepard in
   VR on foot: within the walk-up's reach A mans it where he stands, further away it is refused.
3. **The rifle hidden while manned** (the game's DriverEnter hides it; the right hand goes from the rifle's hold to the empty hand
   and back): accepted. **One thump at the shut-down**: confirmed. Nothing changed for either.

Built by lane T35HANDS (2026-11-25), on by default; session `20261125-145741-892-LE3-hands` (its `gun-body-hd/he-*`, `gun-use-u1/u2-*`,
`hold-*` and `probe-*` folders: console, plans, recordings, the body traces and their judgements; `logs\LE3MEVR.log`).

### 14.1 Files and settings

| Piece | Where |
|---|---|
| The held-handle mechanism, shared (game-independent, unit-tested) | `src/core/ik/HandleHold.hpp/.cpp` (`ik::handle_hold`): `FistInHand` (0.8 of the way from the wrist to the middle knuckle, 0.35 of that palmward: the Mako's constants, moved here), `WristForFist` (the wrist that puts that fist's middle on a point), `HandBoneOnAxis` (the drawn hand turned the least way onto a handle's axis: the Mako's `AlignGripToAxis` sequence expressed on the hand bone), `Mix` (the place straight, the turn by `Slerp`), `Blend` (the ease on and off, smoothstep of a linear clock); tests `tests/GunGripsTests.cpp` `HandleHoldRules` (the Mako's world-space sequence and the shared one agree to 1e-6 rad over 81 hands, trims, component turns and axes) |
| Its users | `game/ArmIk.cpp`: `DriveSeated` (the Mako's held controls) and the on-foot `fistOnGrip` now call `FistInHand`/`WristForFist` (the same arithmetic as before, ME1's Mako and fists unchanged in behaviour); on ME3 the on-foot arm path, after each arm's own goal, mixes it toward the handle by `mounted_gun::HeldHandle(role)` (`#if MEVR_GAME_LE3`), and the fingers' fill closes the held hand (squeeze 1, the index at least 0.5 curled, touching), eased by the same weight |
| The A rule (unit-tested) | `src/core/vr/GunGrips.hpp/.cpp` `DecideUse` (`UseInput`, `UseSettings`, `UseStep`, `Describe`); tests `UseRules` |
| ME3 adapter | `game/MountedGun.cpp`: `StepHands` (each hand's held handle and its weight, after this tick's grips), `HeldHandle`, `HandleAxisWorld`, `SocketFrame` (a socket's place and turn), `OnUsedScript` (a CallFunction post-handler on `SFXVehicle_MountedGun.Used`: the game's A), `OnUsed` (a ProcessEvent post-handler on the same: native callers, the console), `HandleUse`, `StepUseRequest` (A's manning on the next on-foot tick, `Man(.., byA = true)`: TryToDrive) |
| The frozen gun (a fix to section 13) | `game/PoseCovers.cpp` (`#if MEVR_GAME_LE3`): the look-at covers are the player's body's, never a mounted gun's (14.2 step 5) |
| Settings (`[MountedGun]`) | `handsOnHandles` 1; `handleBlendS` 0.25; `handleAxis` x (the grip socket's x axis: the gun's down; `y`, `z`, `none`); `useFromAfar` 0 (1: the game's walk-to-gun, section 8's seat after it); `useReachM` 0.9 |
| Console | `mevr mountgun use [n]` (the gun's `Used` as A calls it, through the A rule), `enter [n]` (the game's route, never refused: tests), `place [n] [metres]` (refused while the controller's pawn is a gun), `handles on\|off\|auto`, `handleaxis x\|y\|z\|none\|auto`, `afar on\|off\|auto`, `sockets [n]` (each socket's bone, place and axes in the gun's frame, the driver's hands as drawn, how long ago the gun mesh was drawn); `status` has `handles` and `use` blocks |
| The trace | `mevr mountgun bodytrace` rows grew `lsock/rsock` (the grip sockets as drawn), `lfist/rfist` (each drawn fist's middle), `lweight/rweight`; `tools/gun-body-trace.py` adds `fistToSocketHeldCm`, `fistToHandleHeldCm`, `wristToSocketHeldCm`, `glideTickResidualCm`, `heldTicks` |
| The checks | `tools/le2-halcyon-run/mounted-gun-body.ps1 -Holder <you> -BehindM 0.9 [-Pitch -45]` (new `-BehindM`; 1.2 as before), `tools/le2-halcyon-run/mounted-gun-use.ps1 -Holder <you> [-FarM 3] [-NearM 0.9]` (new) |

### 14.2 What happens, step by step

1. **Which hand holds which handle** (`StepHands`, after the tick's grips, every tick): manned in first person with the body posed,
   the hand's `gGripOut.holds[side]` and the handle where this tick's turn puts it (`gGripOut.handleWorld`); on foot, a walk-up
   hand closed on a grip before the other (`gWalk.walk.Closed()`) and the live socket; between the grab and the seat's first grip
   step (the adoption) the hand keeps what it had. The handle's axis is the grip socket's `handleAxis` axis in the world
   (`SocketFrame`: the bone's turn, the socket's relative turn, the mesh's).
2. **The weight** (`ik::handle_hold::Blend`, `handleBlendS` both ways): 0 to 1 while held, back to 0 after; smoothstep of a linear
   clock, so no tick moves the hand more than 1.5 x dt / 0.25 s of the way (a 14 cm gap, the grab's reach, at 90 Hz: 0.93 cm a
   tick); a reversal half way goes back from where it is. **Why a blend, and why the same time both ways:** the grab closes a hand
   that may be up to `grabRadiusM` (14 cm) off its handle and turned any way; snapping it on would be the one visible jump the
   section 13 rule forbids. At the release the hands ease back to the controllers while `releaseLeaveS` (0.5 s) counts, so the
   shut-down finds them already on the controllers: the body's move across the shut-down stays the section 13 one. After the
   release the last handle place is kept for the ease (the gun stays where it points).
3. **The hand on the handle** (game/ArmIk, on the on-foot path that poses the gun's driver): after the arm's own goal (the
   controller's wrist and hand, the fist on the controller's grip), `HandBoneOnAxis` turns the drawn hand onto the handle's axis (the
   thumb side along it, the least turn) and `WristForFist` puts the fist's middle on the handle; `Mix` takes the arm's goal there by
   the weight; the arm-length reach scale goes to 1 by the weight (the Mako's held controls are never reach-scaled). The controller a
   few centimetres off doesn't move the drawn hand: it stays on its handle, the elbow takes the difference (arm IK's stretch limit,
   1.25 of the arm, still applies).
4. **The fingers**: the held hand's grip at 1 and its index at least half curled and touching, eased by the weight; the trigger
   still curls the index further (the left trigger fires).
5. **The gun follows the hands** (unchanged law, now visible): the swing is section 8's rigid turn (the hands' azimuth about the
   `Shield` bone is the yaw, their elevation about the `Gun` bone the pitch, both hands averaged). **The drawn gun had not turned at
   all while manned with the body kept** (section 13's runs: the gun model sat at its centre while the mod logged yaw +20): the
   player's look-at covers (`game/PoseCovers`, research/76 Phase 1: the player's tree's `SkelControlLookAt`s held at strength 0
   through `UpdateSkelPose`) took `player::Pawn(controller)`, which is the gun while manned, and froze the gun's own
   `oSkelControlGun`/`oSkelControlShield`. Measured: the grip sockets (on the `Gun` bone, bone 4) stayed put through a 20 degree
   swing while held and jumped to the swung place at the shut-down; `mevr mountgun body off` let the gun turn at once. Now the covers
   take the gun's posed driver (`mounted_gun::BodyPawn()`) when the controller's pawn isn't a BioPawn.
6. **A on a gun** (`HandleUse`): the game's A is `BioPlayerController.TryUse` -> `ActivateUseModule` -> `SFXVehicle_MountedGun.Used`
   **from script** (`mevr calltrace`: a CallFunction, so the ProcessEvent post-handler alone never saw it; section 12's "event Used <-
   native code" was the grab's own `grabRoute = use` call). Both hooks decide once per call (50 ms per gun). `gg::DecideUse`: the
   mod's own calls, a desktop or held view, `useFromAfar 1`, the walk-up off (`grabToMan`, `firstPerson`, `grips`), a manned gun or
   one without grip sockets keep the game's route. Otherwise the walk `Used` just started (custom action 13,
   `SFXCustomAction_EnterMountedGun`) is ended before any tick (`BioPawn.TerminateCurrentCustomAction`; its `StopCustomAction` clears
   the end notification that would call `TryToDrive`), Shepard not moved; then the nearer grip's flat distance from the eyes against
   `useReachM`: within it, the next on-foot tick mans the gun the walk-up way (`Man(.., byA)`: the view held where the head is,
   `TryToDrive`, the body posed, no hand on a grip yet: the hands take the grips when they reach them, the shut-down waits for a
   first hold); beyond it, the refusal buzz (`ik::body_slots::Refused`: 0.12 s at 0.3 in the right hand) and `mounted gun: A from N m:
   walk up to it`. Kismet-possessed guns (`SeqAct_Possess`) never pass through `Used`: untouched.

### 14.3 Measured on the fake headset (2026-11-25, the Rannoch N7 tower gun)

**The handle's axis.** `mevr mountgun sockets` on the tower gun: `Socket_LHand`/`Socket_RHand` on the `Gun` bone at (-33.0, -/+10.8,
+9.5) units in the gun's aim frame about the `Gun` pivot; the socket's x axis is the gun's down, y its back, z its right. The game's
gunner (entered with `mevr mountgun enter`, the body off) holds the right grip with the fingers forward and the thumb side up
(+0.07 -0.02 +1.00 in the gun's frame): upright handles, so `handleAxis = x`. Looking down at the gun (snapshot
`2026-11-25_15-24-46-604`, crops of it and of `15-25-00-679`): the two handles are the lower ends of the arms that hang from the
back of the gun, and the fists close round them, thumbs up. With `z` the hands sit across the handles.

**The fixture's reach.** `mounted-gun-body.ps1` as before (`-BehindM 1.2`) puts the grips 0.95 m ahead of the eyes: further than
Shepard's stretched arm (1.25 x 55 cm from the shoulder); with the hands on the handles the left wrist stopped 7.6 cm short ("out of
reach" in arm IK's log). A player would step closer: the measures below are at `-BehindM 0.9` (the grips 0.6-0.7 m ahead).

| Check | Result (runs hd level head, he head pitched -45; hold-h4x) |
|---|---|
| Drawn fists to the drawn grip sockets while held | median **0.0 cm**, p95 0.41-0.46, max 0.70 (left and right; 1366-1399 ticks each), through the swing and with the controllers 4-5 cm off the handles (hold-h4x: median 0.0, p95 0.01, max 0.50) |
| Drawn fists to the handles computed for this tick | 0.0 cm (the writer's goal reached exactly) |
| Drawn wrists to the handles | 5.5 / 4.5 cm (left/right, median): the wrist behind a fist on the handle (section 13: 18.5 / 9.8) |
| The body across the grab (one tick, less the eyes) | **0.04-0.05 cm**; across the shut-down 0.15-0.21 cm (section 13: 0.02-0.08, 1.03-1.06) |
| The glide on and off (every tick with a weight between 0 and 1) | median 0.43-0.45 cm, p95 0.79-0.92 cm a tick; the one larger value (7.6 cm, right wrist) is the rifle hidden at DriverEnter, section 13.4's known 7.7 cm |
| The eyes | 0.0 cm across the grab and the shut-down; the walk-up's check 0.0 cm at 0.5 s and 2 s |
| The 'Driving' blend while manned | 0.00 in every tick |
| The gun turning | the sockets follow the swing while held (they stood still before the PoseCovers fix: hold-h1/h2off/h3); snapshot `2026-11-25_15-35-44-690` (manned, firing, head down: the gun swung, both fists on the handles) |
| A from afar, the console's `use` (2.3 m to the grips) | `mounted gun: A from 2.3 m: walk up to it ... (custom action 13) ended as it started`; Shepard at the same place before and after (8683 10907 1743), game mode 0 (gun-use-u1, u2) |
| A from afar, the replay's A button (1.0 m: placed 1.6 m behind the gun) | the same refusal through the script route; not moved, mode 0. From 2.0 m behind the game's use selection didn't offer the gun (nothing called) |
| A within reach (0.26-0.27 m: placed 0.9 m behind), both routes | `A within 0.90 m ...: manned where the player stands, the walk-up's way (the game's walk, custom action 13, ended as it started)`, `manned through its TryToDrive`, mode 1 0.00 s after; the eyes 0.0 cm at 0.5 s and 2 s; then the hands reached the grips and closed on them (fists 0.0 cm median, max 0.5-0.6) and the let-go shut it down (gun-use-u2) |
| `mevr mountgun afar on` (`useFromAfar = 1`), the replay's A from 1.0 m | `A on ...: the game's own route ([MountedGun] useFromAfar 1)`, manned 0.81 s later through the enter action, section 8's seat with the body kept |

### 14.4 For the owner, and what is not verified

- **`useReachM` 0.9 m** (flat, the eyes to the nearer grip): a comfortable reach with a small lean, plus the grab's 14 cm. The
  walk-up fixture's old place (grips 0.95-1.0 m ahead) is just beyond it, so A there is refused while both grips can still be
  grabbed (the grab is by the hands, not by this distance). 1.0 would admit it.
- **`handleAxis = x`** is read from the tower gun's sockets and its authored gunner; the Rannoch shuttle gun and the Geth chase gun
  share the bones and sockets (section 8.2 step 3) but their axes were not looked at.
- **The ease** (`handleBlendS` 0.25 s both ways) is a choice: a shorter one is snappier, a longer one floats. The Mako's controls
  snap (their grab is at the handle); here the grab can be 14 cm off.
- **A beyond the game's own use range** does nothing (the game offers nothing to use); within it and beyond `useReachM` the refusal
  is a buzz and a log line only: no on-screen hint yet.
- Not run: the moving guns with the hands (their hands follow the same code), a hand let go by tracking loss (the 0.5 s grace keeps
  it on the handle), the headset.

## 15. The moving guns keep the player (2026-11-25)

The owner, the same evening: "For moving shuttle scenes we would expect to not be able to leave. So we don't need to grip, the
gun will stop engaging but we can't physically move in those cases." So on the guns the level puts the player on while they
ride something (research/90 section 2: the Priority: Rannoch chase's Geth gun on `InterpActor_1`, the N7 shuttle gun on
`SFXStuntActor_14`), letting go of the grips is not a way off:

- **Letting go idles the gun.** The hands open, the gun stops firing (`Controller.bFire` is held only by a holding hand's
  trigger, section 8.2 step 11) and stays where it points; the player stays on it. No shut-down, no thump, no exit: the leave
  timer answers `LockedIn` once per let-go (log `mounted gun: both hands off the grips: the gun stays manned and idles, no fire,
  held where it points (this gun keeps the player: ...)`). Gripping again takes it up at once.
- **Nothing moves the player off it.** The game's own exits (the left stick pulled back, `TryRoll` sideways, `ExitVehicle`) run
  only with `bAllowedToLeave`, which both moving guns have false; the level takes the player off (`Unpossess_Turret`). Head
  tracking stays (the seat's view plus the live head, section 8.2 step 7), as for every authored seated scene.

### 15.1 The rule (`vr::gun_grips::KeepsPlayer`, unit-tested: `tests/GunGripsTests.cpp` `KeepRules`)

A gun keeps the player when any of these holds (`gg::Keep`): `bAllowedToLeave` is 0 (`NotAllowed`: both moving guns, Earth's
barricade); it is hard-attached (`Actor.bHardAttach`) to a `Base` that isn't `bStatic` (`MovingBase`: a shuttle, a matinee's
actor, even standing still at the let-go); or its base was measured moving over 30 u/s while manned (`MovingBase`). Until
section 15 only the first counted; the other two keep a moving gun whose level left `bAllowedToLeave` set from being shut down
in mid-ride. `game/MountedGun`'s `KeepOf` reads them (ReflectCheck rows `Engine.Actor.bHardAttach`, `bStatic` in
`CheckLe3MountedGun`) and feeds the leave timer `allowed = Free`. `the player mans ...` names the answer; `mevr mountgun status`
has `"keeps"`.

### 15.2 Not verified

- Both moving guns have `bAllowedToLeave` false in the data (research/90), so they were locked in before this rule as well; the
  hard-attach and measured-motion branches are exercised by the unit test only.
- The rides themselves with the hands and the body: Rannoch's chase run 2026-12-24 (section 17). The headset: not run.

## 16. Drift (2026-11-25, an early test)

The owner: other VR mods' stationary turrets drift. Drift is a change with nothing moving that should move it: the gun's aim,
the view or the body creeping off while the hands are still, or the gun not coming back to the same aim when the hands come
back to the same place. Measured at the Rannoch N7 tower gun on the fake headset with replayed hands; **none found**.

### 16.1 Why the design shouldn't drift (read from the code)

- **The aim is absolute from the grab, not integrated.** Each hold keeps the gun's yaw and pitch and the hand's azimuth and
  elevation at the grab (`gg::Grips::Step`, `Hold::yaw0`/`azimuth0`/`pitch0`/`elevation0`); each tick the wanted aim is that
  plus the hand's angle since, so a hand back where it was wants the aim it had. Nothing accumulates (the unwrapping step only
  keeps a hand carried past half round turning the same way).
- **The hands are mapped through a frame that doesn't turn with the gun.** The walk-up seat is kept about the gun actor's place,
  not the turning pivot or `Socket_Synch` (section 12, `anchorActor`); the yaw is measured about the `Shield` bone (the yaw
  axis), so turning the gun doesn't move the point the hands are measured around. A frame carried by the turning part would
  feed the gun's turn back into the hands' angle: the usual cause of a turret that turns by itself.
- **The game's own aim doesn't take over.** The gun's `Tick` post-handler writes its look-at controls from the grips every tick,
  held or not (section 8.2 step 10), so the game's camera and `Controller.Rotation` never steer it.

### 16.2 The check

`tools/le2-halcyon-run/mounted-gun-drift.ps1 -Holder <you> [-HoldS 90] [-HeadCycles 2] [-SweepS 60] [-Regrabs 3] [-IdleS 5]`
after `mounted-gun.ps1 -Gun static -NoEnter`: a replay walks the hands to the grips and closes them (the walk-up grab, Shepard
0.9 m behind), holds them still for HoldS; HeadCycles of the head alone (hands still) looking 60 degrees left, 60 right, 40 down,
leaning 15 cm ahead and 10 cm right, level, 5 s each; a sweep of both hands 30 cm end to end at 0.25 Hz for SweepS; still 20 s;
each hand let go and taken again in turn, Regrabs times; still 20 s; both let go and IdleS with the hands away. `mevr mountgun
bodytrace` (now up to 600 s; new columns `gunYaw gunPitch targetYaw targetPitch held gunX gunY gunZ gunActorYaw`) writes every
tick, `tools/gun-drift.py` judges it: each still phase's change from its first to its last second, each against the first hold,
the head phase's largest change, the sweep's turning points (where the hands stand still for a moment: at its centre the hands
cross at ~14 degrees a second of the gun, and a tick's timing is half a degree), each regrab, and the idle. The plan's new parts
are `make-walk-recording.py`'s `sweep` segments and `look@YAW@PITCH[@RIGHT@UP@AHEAD]` (the head alone).

### 16.3 Measured (2026-11-25, session `20261125-182837-927-LE3-halcyon`, runs d2-d4)

| Check | Result |
|---|---|
| Hands still 86 s (d2) | the aim 0.0000 degrees of range (yaw and pitch), the eyes in the gun's frame 0.000 cm, the drawn fists on the drawn grips 0.00 cm all through, the body against the eyes 0.25-0.32 cm (the idle breathing) |
| 15 sweeps, 30 cm, 34.5 degrees each way (d2) | at the 15 right and 15 left turning points (the hands within 0.06 cm of the first's place) the aim within 0.04 / 0.06 degrees of the first, the last 0.011 / -0.008; the hands' wanted aim within 0.06 / 0.10 |
| Still after the sweep, after 6 regrabs (d2) | the aim, the eyes, the fists and the controllers to the handles 0.000 against the first hold |
| Each regrab, one hand at a time (d2) | the aim +0.000 degrees, the controller to its handle +0.000 cm |
| The head alone, 2 cycles (d3) | the aim at most 0.005 degrees off the first hold, the drawn grips' bearing 0.02, the fists 0.01 cm, the controllers to their handles 0.001 cm; the eyes follow the head (the lean 15 cm, back to 0.000 cm) |
| Both hands off 64 s, `releaseLeaves 0` (d4: as a moving gun that keeps the player idles) | the gun stayed manned, the aim and the drawn grips' bearing 0.0000 degrees of range |

The body after a lean comes back to the head over about 5 s (the pelvis 4-8 cm off just after a lean, 0.01 cm 20 s later):
body follow's own return (research/29), not the gun's.

### 16.4 Not covered

- Real controllers: tracking noise jitters the aim (an absolute mapping passes it through, nothing accumulates); a player who
  shuffles in the room takes the gun along, as hands on a real gun would. Only the headset shows how either feels.
- A recenter while manned retakes the seat (section 8.2 step 7): a jump by design, not a creep; not measured here.
- The moving guns' drift (a base that turns and banks, section 8.5): not measured; the hands held on one in section 17.

## 17. The rides with the hands (2026-12-24, fake headset)

Reached with the game's own test jumps, no playing up to them: `tools/le2-halcyon-run/me3-jumps.ps1 -Holder <you> -Start
BioP_Gth002:7 -Jumps chase -Gun -Trace -WatchS 40` (the console's `ce chase` after the mission save 7). The hands are a replay
that goes to the grips where `mevr mountgun status` says they are.

### 17.1 Measured

| What | Rannoch's chase (moving: median 1460 units/s, 95% under 2450) | The N7 mission's shuttle gun (standing still in this run) |
|---|---|---|
| Manned by the level's script, first person, the body the player's | yes, about 27 s | yes |
| Both hands take the grips | yes, mid-ride (2 grabs) | yes (2 grabs) |
| Held | 364 ticks, about 12 s, to the ride's end | 423 ticks, about 14 s |
| The trigger on a grip | 121 ticks | 180 ticks |
| The gun turns with the hands | yaw -50.7 to 0 degrees | the hands were still |
| Let go | not reached: the ride ended first | the gun stays manned and idles (it keeps the player) |
| The end | Legion's scene on the 3D screen 0.14 s after the exit | the run went on to another mission |

The shuttle gun was entered by the script's `mounted-gun.ps1 -Gun shuttle`, out of the scene that leads to it: nothing flew and
there was nothing to shoot at. That ride as its own script plays it is still open (section 11).

### 17.2 Fixed: the end of a ride into a scene

The chase ends in a conversation 1.9 km away. The hand-back after a gun (section 13) held the camera at the gun until Shepard
stood on foot again, which a scene never lets him do: it timed out after 4.9 s, and until then the view
stayed at the gun's place while the scene played elsewhere. `vr::gun_grips::HandBack` now ends at once when a conversation, a cinematic or a movie runs (`HandBackInput::scene`,
`HandBackOutput::toScene`; unit-tested). Log: `hand-back after leaving ...: a scene's camera took over (let go at once)`.

### 17.3 Not a bug: "the grips trail the hands on a ride"

The first runs never grabbed: the replayed hands went to `handlesTracking` and missed by 40-70 cm. It looked like a frame of lag
between the seat's view and the gun. It was the report: the status and the body trace are written before the tick's grip step,
so they gave the grips' place of the tick before: at this speed and about 30 ticks a second, half a metre back. Two rides, with the seat's view
taken from the gun's place of the same tick and without, were alike, and in both the gun's sockets stood still in the camera's
frame, so the view and the gun already move together. That change was taken out again. `HandleNow` (MountedGun.cpp) now computes
the reported grips where the gun stands: 2.0-4.6 cm from the drawn sockets all through the ride (before: median 47 cm, up to 133).

### 17.4 The game's radial blur at an explosion

At the missile's explosion (about 18 s into the chase) the game blurs the whole view outwards from a point, the same in both eyes,
hands and gun included. It is `Engine.RadialBlurComponent`, not the motion blur `plugin/MotionBlurGuard` takes out. The
engine's switch is the SystemSettings key `AllowRadialBlur` (all three exes have it): the same ride after `scale set
AllowRadialBlur False` showed the same explosion sharp (the mean fine detail of the picture 1.3 blurred, 2.2 sharp; one
explosion each way). A player or a test sets it with `[SystemSettings] AllowRadialBlur = False` (game/SystemSettings passes any
key on). **The default is the owner's**: docs/trilogy-plan.md "Open owner questions".

## 11. Not done, and how to check

- The Rannoch N7 shuttle ride as its own script plays it (`TurretPossessionControl`, the shuttle's camera actors); the
  Priority: Rannoch chase was reached and ridden in first person (section 8.4) but not through to its end, and the
  barrel-from-the-grips rule (section 8.2 step 4) came after that ride: not yet seen on the Geth gun.
- The other static guns (research/90's table); the AI's use of a gun the player left.
- The headset: the ring's place and the prototype's feel (notes/headset-checklist.md).
- Hands on the grips: done by section 13 (the body never leaves) and section 14 (the fists on the handles, A never walks Shepard); the moving guns keep the player (section 15); their bodies and hands are still section 13.5's.
- The walk-up grab (section 12) in the headset; a refused grab, a recenter while manned by a grab.
- The banking base: the seat and the grips are kept in the gun's yaw frame about its pivot; a shuttle's pitch and roll move the
  drawn grips a little off the computed ones (section 8.5).

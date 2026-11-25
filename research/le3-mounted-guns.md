<!-- SPDX-License-Identifier: MIT -->
# ME3's mounted guns in VR: what they are in the game, the safe fallback, the hand-aim prototype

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

Other console verbs: `mevr mountgun exit` (`DriverLeave(true)`, forced even where the gun locks the player in), `aim <yawDeg>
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
mod wanted the vignette at 60% in 446 of 446 ticks while the shuttle moved. **The ME3 renderer draws no vignette at all**, on foot
either (the mod wanted 60% for 218 ticks of a replayed walk; no `vignette` swapchain was ever made): a separate, older defect
of the comfort vignette on ME3 (plugin/Vignette through `SequelOverlays`), for the comfort lane. At the game's real speeds the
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

## 7. Not done, and how to check

- The two rail rides as the script plays them (`SeqAct_Possess` / `TurretPossessionControl`, the shuttle's own camera actors);
  Priority: Rannoch's chase (`BioP_Gth002`, `BioD_Gth002_300Chase`) not reached.
- The other static guns (research/90's table); the AI's use of a gun the player left.
- The headset: the ring's place and the prototype's feel (notes/headset-checklist.md).
- ME3's vignette drawing (section 5).

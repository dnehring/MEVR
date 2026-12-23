<!-- SPDX-License-Identifier: MIT -->
# The Mako

Aiming, driving and riding in the cockpit. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## The Mako's aim

- LE1 Mako ([research/44](../../research/44-mako.md), `game/Mako`; `[Mako]` in `ASI\LE1MEVR.ini`): game mode 1 with a
  `BioVehicleBase` pawn, the right controller's aim ray (or the pistol calibration's line) traced in the world (`Actor.Trace`,
  `aimRangeM` 200) is the aim point: shots through HandAim's `GetAdjustedAimFor` handler (direction from the start the
  `BioVehicleWheeled.GetWeaponStartTraceLocation` post-handler saw), the turret model through the game's own
  `BioVehicleBehaviorBase.SetDesiredTurretAimPoint` (ProcessEvent) at three seams (`turretSeam` bits: the mod's tick, a
  `BioVehicleWheeled.Tick` post-handler, a bone_pose pre-stage rewriting `BioSkelControl_TurretConstrained.DesiredBoneRotation`
  before UpdateSkelPose, journalled `BonePose.makoTurret`); the heartbeat's held/changed counts say which seam the game
  overrides [verify]. The hand reticle shows in mode 1 on a valid mod ray (host, `HalcyonOverlays`); `core/vr/Comfort`'s
  `VehicleMotion` (speed, yaw rate with the 65536 wrap) drives the vignette in the Mako (`vignetteWhen` applies). Halcyon's
  `makoHeadAim = 0` stays. **Riding in the cockpit the head aims** (the owner, 2026-11-18: the hands drive; `[Mako] headAim`):
  the same ray, from the eyes along the gaze, so shots, turret, aiming screen and reticle follow it, unless the **auto-turret
  switch** (the stick base's toggle nearest the pilot, its lever `Joystick_Switch` split off by `detach_controls.py`, flipped by
  a fingertip: `core/vr/CockpitPanel` `Toggle`, `game/CockpitPanel`; `[Mako] autoTurret` its start) gives the turret to the
  gunner; its painted glow turns blue while on (the base's `TurretLamp` element swapped to `Joystick_TurretLamp_On_MIC`, the
  packager's variant from `detached/joystick-base-TurretLamp-on.png`). `mevr cockpit switch [on|off|toggle]`; research/47 "Head
  aim and the auto-turret switch". Logs `mako:`; snapshot `"mod"."mako"`.

## The Mako's controls

- LE1 Mako controls, stage 1 ([research/46](../../research/46-mako-controls.md), HostServices v23 `setMakoControls`; `core/vr/MakoControls`, `game/MakoControls`;
  `[Mako] controls`): a grabbed throttle lever (left, springs back to neutral when let go: `leverReturns = 1`, the user 2026-11-04; X jump, Y boost) and a stick (right, springs back, trigger machine gun, A cannon,
  thumbstick turret) at the seat, drawn as two flat quads; the values overwrite `Vehicle.Throttle`/`Steering` in a `BioVehicleBase.SetInputs` post-handler.
  **In the cockpit the left thumbstick never drives** (the owner, 2026-12-21; `mako_controls::PadDriveTaken`): the pad's drive is
  taken from the moment the player sits down, not only after the first grab, so the Mako idles until the lever is grabbed. Before,
  a player who never grabbed drove on the game's camera-relative steering, its axes turned by the centre screen's camera (the right
  stick's pan, `followCamera`): a player's report of the left stick "completely backwards" round corners. The chase view
  (`[Cockpit] enabled = 0`) keeps the game's own thumbstick driving until a grab. Riding, the lever and stick are on whatever
  `[Mako] controls` says (it chooses for the chase view only). **Nothing acts off the controls** (the owner, 2026-12-21): while the
  pad's drive is taken, the right trigger is the machine gun's only on the stick and a squeeze away from them is neither the
  cannon's RB nor the boost's LB (`game/GamepadMapping`, host code, on top of the X, Y and A rules of 2026-11-03); with the head
  aiming and the right hand off the stick, the turret holds where it was and neither the reticle nor the aiming screen shows
  (`game/Mako`, `Why::HeadOffStick`).
  **The stick tilts** (2026-11-03, research/47 "The stick tilts"): the hand's travel from the grab as a tilt; left/right steer; while the jump jets (`bJumpJetsOn`)
  fire, the tilt tips the Mako's rigid body (forward/back `thrusterPitchDeg` 20, left/right `thrusterRollDeg` 15, since 2026-11-04; the
  jets push along its up, so it drifts that way: a full tilt gains 15.5 m/s forward or 11-13 m/s sideways per burst, measured; the
  sideways tilt doesn't steer then, or the driven track turns the Mako 90 degrees; the booster is the game's own; each burst logged
  with the speed it gained, research/47 "Flying on the jets"); their fuel is partly given back while they fire
  (`thrusterBurnScale` 0.4: 2.5x as long; LE1's jets have 0.7 s); `stickTwist = 1` is stage 1's twist. The tilt steers up to `tiltSteerMax` (0.5), the twist adds to it and alone spins the Mako on the spot at
  zero throttle, and the cockpit's grip model turns with it about its tilted axis (`Output::twistShownDeg`, 2026-11-05) (`spinRateDeg`; the body's turn axes measured: research/47 "Which way the body turns"); the jump is only the lever's X. `mevr vehicle jets <s>`
  fires them for tests, `mevr vehicle angvel [body] X Y Z` measures the body's turn.
  **Reaching the Mako without a save** (research/47 "Reaching the Mako"): `tools/mako-start.ps1` (`open BIOA_UNC20`, then `mevr vehicle party`:
  the squad screen's own `FinalizeParty`, after which the level's rover drop makes the Mako the pawn, game mode 1). Never `mevr vehicle enter`
  before the drop. The controls haven't been grabbed in the game yet (the fake headset's controllers aren't tracked).

## The cockpit

- LE1 cockpit, in progress ([research/47](../../research/47-cockpit-in-game.md); `game/CockpitProbe`, `mevr cockpit ...`, `mevr vehicle ...`, inert until called): `tools/cockpit`
  splits, decimates (`game_ready.py`: the packager prefers `concept/assets/game-ready/` made from the current models, `--raw` skips it) and packages our models
  (`concept/`, gitignored except `assets/game-ready/` and the packager's source models, in git on Git LFS since 2026-11-03: MIT, generated on the owner's paid Tripo plan, `NOTICE.md`; the whole procedure is the `tripo-game-ready` skill; `hull_assemble.py` builds the hull: a clean shell modelled to the messy
  Tripo template's shape and the side panes' frame, open framed windows, the roof on the panes' caps, swept profiles from
  `hull_shapes.py` and a baked texture of its own, the Tripo parts placed in it and made game-ready, packaged as four `Hull_*`
  meshes on the hull's origin, [research/48](../../research/48-hull-assembly.md)) with the Legendary Explorer nightly in `mod-manager/`; the package goes in `CookedPCConsole` with
  a `PCConsoleTOC.bin` entry (undo in `%LOCALAPPDATA%/MEVR/cockpit-install/UNDO.txt`). A scene capture nests inside the eye's render command: `RenderLevers` hooks `0x742C80` and
  `0x773D30` so it takes no eye index and its final post pass binds its own target. Set `bUpdateMatrices` false or `SetView` is overwritten by the actor's transform.
  `TextureRenderTarget2D.Create` takes only formats 2, 3 and 9. **Riding in the Mako** (`mevr cockpit ride`,
  research/47 "Riding in the Mako"): a `Camera.UpdateCamera` post-handler keeps the game's chase POV for the console's screen, puts the parts in the
  vehicle's full frame and moves `CameraCache.POV` to the cockpit's eye (minus the head's offset when the ride began: the seat), the Mako's
  components `bOwnerNoSee`. `tools/make-drive-recording.py` drives the Mako by replay on the fake headset. An enum value with a numeric suffix goes in a package as the name and
  the suffix plus one (`TEXTUREGROUP_Environment`, 1025), or the game reads past the enum's end (`LODGroup 27`: one mip resident, the model one colour). The parts are placed by writing `Location`/`Rotation` and flushing.
  **In the Mako by itself** (`[Cockpit]`, research/47 "The cockpit by itself"): entering runs `ASI\cockpit\cockpit.txt` (`tools/cockpit/place.py
  --script`), leaving parks it. **`[Game] pauseUnfocused = 0`** (`game/FocusPause`, the default since 2026-11-05) undoes ME1's freeze while the window has no focus
  (`bPlayersOnly`; it also refused the Mako's exit); the pad reaches the game only with focus, the cockpit's controls without.
  **Shepard in the seat** (`[Cockpit] seated`, research/47 "Shepard in the seat"): the script's `seat` line; the driver (hidden by the game
  at the vehicle's origin) is shown eyes-only (`bOnlyOwnerSee`, owned by the vehicle), its head's meshes hidden, lit by the vehicle's light
  environment (its own drew it black), its hips put on the H-point each camera update (slid back until the head bone is 0.10 m behind
  the eye); `arm_ik::DriveSeated` poses the legs (two-bone IK, `ik::FindLegChain`, a knee pole) and the hands (controllers; a held
  control's hand closed on the handle's axis, `seat ... axes` from `place.py`'s measure of the models, the fist's middle on the grip:
  research/47 "The hands on the handles"). With the cockpit up the controls grab at the models (`cockpit_probe::ControlSeat`) and
  stage 1's flat lever and dial are hidden.
  **The repair button and the extraction lever** (research/48 section 27; `tools/cockpit/panel_controls.py`, `game/CockpitPanel`,
  rules in `core/vr/CockpitPanel`, unit-tested): the script's `panel` line (place.py from the manifest's `panels`); a fingertip
  pushes the button on the right desk shelf, held 2 s it calls `SFXGameModeVehicle.RepairVehicle`; a grip pulls the overhead handle
  down (5 cm of the hand's travel along the cabin's down swing it its 10 degrees, as its arrows point; it took a push up until
  2026-11-05), held at the end it calls `LeaveWorld` (the game's own functions on the game thread, never the pad); the ring's nine lamps
  show the hull's health (`Light_*_MIC` swapped onto `Repair_Base`'s elements). While a hand works them (or the right hand is at the
  handle) the gunner keeps the turret, at once (`mako_gunner::Hands::busy`; the user: "the aim should remain in auto mode").
  Pressed while the repair can't run (the vehicle's `VehicleRepair` power: `IsRequiredResourceAvailable`, `m_fCooldownRemaining`)
  the plate's squares are solid red with no omni-gel and flash red every 1.2 s while it cools down; no hold, no call. **The
  repair is also the left thumbstick's click while the left hand holds the throttle lever** (the user, 2026-11-05: the button
  was too far away), cockpit or not, at once (`cp::ThrottleClick`; a refusal shows on the squares 2.4 s, two buzzes; L3 is
  unbound in the vehicle mode); `mevr cockpit panel throttle`. Shepard's
  hand closes on the held handle's bar as it swings (`CurrentSeat`'s held control) and points its index at the cap it presses.
  `mevr cockpit panel [repair|extract|ask]`; log `cockpit panel:`; snapshot `"cockpitProbe"."panel"`.
  **Hazard lights** (research/47 "Hazard lights", 2026-11-04; `[Cockpit] hazard`, `hazardBelow` 0.30, `hazardPeriodS`, `hazardWash`):
  with the hull's health (the vehicle behavior's `GetHealthAndShieldsScaled`) low, every cockpit element showing a package instance
  (not glass or screens) gets ours over `ProcBuildingSimpleMaterial` with a red render target as `LightTexture` and a beacon's
  `LightmapBrightness` each tick (rules `core/vr/CockpitHazard`, unit-tested); own materials back when repaired. `mevr cockpit hazard
  [on|off|auto|health <f>]`; log `cockpit hazard:`.
  **The cannon over the cabin** (research/47, 2026-11-04; `[Cockpit] showTurret`): the cockpit's eye sits under the Mako's turret
  (`place.py`'s ride `0 1.0 0.25`; at 0.8 it was inside it), the turret's five meshes (hung on `Turret_Mount_*`) stay in view while
  riding, and the shots start at the firing gun's `GetMuzzleLoc` (`Mako.cpp`'s start-trace handler; the game's start was the camera's,
  in front of the face). `mevr vehicle guns` and `fire [cannon|mg] [s]` measure it.
  **The gunner** (research/47 "The gunner", 2026-11-04; `core/vr/MakoGunner`, `game/MakoGunner`; `[Mako] gunner*`): riding, a
  squadmate aims the turret at the nearest visible hostile (the driver's `IsHostile`, `FastTrace` from the muzzle, dormant pawns
  skipped) and fires the machine gun in bursts and the cannon at heavy targets or crowds (`gunnerCrowd` 3 within
  `gunnerCrowdRadiusM` 6); the stick's thumbstick or the free right hand aiming (finger on the trigger, ray out the front) takes it
  at once, back after `gunnerHandbackS` 3. `mevr gunner [wake <n>]`; log `mako gunner:`; snapshot `"mod"."makoGunner"`.

## The Hammerhead's gun-camera zoom

ME2's Hammerhead (Firewalker's `BioD_N7DriveBy`, the cockpit MEVR Setup installs) takes the Mako V2's zoom (the owner,
2026-12-16): driving stays see-through; the right stick's click steps a magnified picture along the cannon's aim over the whole
windshield, 30, 12, 5 degrees, then off (ME1's `ZoomTick` fields), with a red reticle over its centre. Since v057 (2026-12-21,
the owner: "more vertical height for the fake window" and the Mako V2's "digital view effect") it is a screen taller than the
windshield with the V2's blue film, faint scanlines, corner brackets, a `FWD OPTIC` label and the field's readout (`FOV 30°`).
Since v058 (2026-12-21, the owner: the Mako "did blend the interior and digital view so it felt like an extension", and the
teammates seated in front must stay visible) the cabin stays in front of the screen and the screen lights the cabin: only the
bare shell lies behind the picture, a dark bezel with a header strip holds it, and its blue light spills onto the roof, the dash
and the walls round it, rising and falling with the zoom as the V2's cabin light does.

- **The surface is the package's** (v057, `tools/hammerhead/scope`: `dotnet run --project tools/hammerhead/scope -c Release --
  <v055 mission> <v057 mission>`, then `--verify`; v056's windshield-only rows came from the tool at 204a8a0e). The screen is a
  planar camera picture in the driver's eye's tangent space (u from y/x over ±61°, v from z/x from −32° to +26° at the centre,
  aspect 3.255; v056: −25° to +19.5°, 4.417) laid on a surface the cook builds from every cockpit part at the eye: the distance
  to the nearest triangle in each direction, the lowest surface under those no steeper than 3 units a degree, smoothed, then
  moved toward the eye until it is 3 units in front of everything it covers (139 units out at the centre, 56 at the top
  under the roof's edge, 110 at the bottom over the dash). So it covers the windshield's strut and the overhead display (v056's
  dark band is gone) and reads as one curved screen. 20 `HH56Scope` rows (v056's names, so the mod finds them as before), each
  three elements: the picture (`HH56Scope`, the cockpit's unlit `HH43EmissiveTexturedMaterial`, its `Texture` the mod's), the
  film 0.3 units nearer (`HH57Film`) and the scanlines 0.45 nearer, one every half degree at the centre, 42% of it dark
  (`HH57Scan`); the film, the scanlines and the frame are instances of the cockpit's unlit translucent
  `HH43TerrainCollisionMaterial`, the colour's alpha its opacity (the film V2_Vision_MIC's blue at 0.14: at the V2's 0.53, and
  at 0.30, it buried the picture on the fake headset). `HH56Reticle` a red cross 1.4° wide in front of the screen wherever it
  lies; `HH57Frame` the four brackets and `FWD OPTIC` (5×7 pixel glyphs, 0.24° a pixel) and one `HH57Field` per step
  (meshes `HH57_Field30`, `12`, `05`), cyan (`HH57Glow`), the labels 40° out each side so they sit in the view looking ahead.
  v058's cook sorts the drawn parts: the shell (the surface above is built from it), the fittings that hang in the cabin (the
  overhead display, `HH50_header0`: the screen moves behind it, 3 units behind its back over its outline grown two cells, 506
  cells, 94 of them held 3 units in front of the shell) and the seated driver and controls under the screen
  (`MEVR_HH35_HHChunk028`-`040`, the boots at the pedals and the hands: shell for the screen, never lit). `HH58Bezel` (mesh
  `HH58_Bezel`): a housing 1.4° wide at the sides with a 3° header strip along the top, near black (`HH58Bezel`, 0.96), and a
  thin grey-blue lip at its inner edge (`HH58Lip`). `HH58Spill`: the light on the cabin, every drawn front face within 9° of the
  screen's edge (not the seated driver's) that the eye sees (a depth map of the drawn parts), split where it crosses bands, in
  12 bands of 0.75° each with its own material (`HH58Spill00`-`11`, the film's blue, opacity 0.29 at the edge falling straight
  to 0 at 9°), lifted 0.25 units toward the eye, in the face's own winding (the cabin's meshes carry both; a back face is culled
  as its face is): 72,692 triangles, one part per band. Only the faces the eye sees: the first cook, both windings and every
  hidden layer, made 3 million; the seated driver lit made blue sawtooth bands over the boots and gloves.
  All hidden in the package; the host's cockpit code (`UpdateHammerheadCockpit`) never touches them.
- **The picture is the mod's** (`game/HammerheadScope`, ME2 only; rules `core/vr/HammerheadScope`, unit-tested): with the
  cabin drawn, R3 steps the field; a scene capture of its own (`game/SceneCaptureRig`, 1536×472 on v057, 1536×348 on v056, no
  post-process chain as every sequel capture) stands 350 units ahead of the eye along the controller's rotation (the cannon's
  aim) and renders into the rows' material; the rows sweep in from the top over 0.42 s, the reticle, the frame and the field's
  readout once whole, and out over 0.3 s, the capture parked when none show. v058: the bezel stands from the press until the
  picture is back in, and the spill shows at its package opacity times the sweep's eased progress (quantized to 1/32, a
  `SetVectorParameterValue` on each band's material only when that changes; hidden at 0, the package's values back when
  hidden). Another pawn, the cockpit hidden or a level change drops it.
- `[Hammerhead] scope = 0` turns it off. `mevr hhscope [status|on|off|auto|anyview [off]|zoom 30|12|5|off|auto|lens <units>]`
  (`anyview`: run without the host's cockpit drawn, a test of the capture from the chase view); log `hammerhead scope:`.
- **In the game** (fake headset, 2026-12-16, `BioP_N7DriveBy` by console): the rows found on the vehicle, the material showing
  the capture (1536×348), 30 then 5 degrees with all 20 rows and the reticle, `zoom off` back to see-through with the capture
  parked. Then from the driver's seat (a second run, the cockpit on through `prep.ps1 -HammerheadCockpit`: a run reads its
  own ini, gotchas/sequel-run-ignores-settings-ini): the picture fills the windshield under the top display with the reticle
  over its centre, 30 and 5 degrees each magnifying the ground ahead the see-through view shows (no controllers: the aim
  straight ahead, the vehicle nose-down), the vehicle's roll kept. Seen: the windshield's centre strut darkens a band down
  the middle of the picture (v056). v057 the same way (2026-12-21, snapshots `2026-12-21_11-59-24-664` at 30°,
  `11-59-57-874` at 5°): the screen from about 26° above the eye's level down over the dash (in the left eye's image 805 rows
  of 1449, v056's 505), the strut covered, `FWD OPTIC` and `FOV 30°` then `FOV 5°` across its top, the scanlines faint, the
  whole cross in front, alike in both eyes; `zoom off` hides it all and parks the capture. Left for the headset: the R3 press,
  the picture against where shots land, whether the film's blue and the scanlines read as a display without dimming it.
  v058 (2026-12-21, snapshots `14-17-27-993` at 30°, `14-17-41-090` at 5°): the bezel and its header strip round the screen,
  the overhead display in front of the picture, the blue light on the roof liner, the side walls and the floor fading out,
  the boots, the gloves and the controls unlit; `zoom off` hides the bezel and the light (`bezel off glow 0.00`). Left for the
  headset: whether the light reads as the screen's and the bezel as a housing.
- **Setup:** `assets/hammerhead/Scope.delta` makes v056 of v055 and `Screen.delta` v058 of v056 (v057 was never released)
  (`tools/hammerhead/build-patch.py --scope-only`, `--screen-only`), after `Firewalker.delta` on a stock mission, or from an
  installed v055 or 0.5.6's v056 (no stock backup needed; checked on a fake game, 2026-12-16 and 2026-12-21:
  `tools/hammerhead/test-setup.py --cockpit-mission --scoped-mission --game-toc`).

## ME3's Atlas

Piloting an Atlas is ME3's game mode 2, the pawn an `SFXPawn_Atlas`, the view in its cockpit (research/135 section 4). The owner,
2026-12-22, after Titanfall 2: "the arms are emulating our movement". `game/AtlasArms` (ME3 only) over `core/ik/MechArms` (pure
math, `tests/MechArmsTests.cpp`); `[Atlas]` in settings.ini:

- **The cannon** (`handAim` 1): the right hand's ray, traced into the world (`aimRangeM` 200), is the aim point. The shots go there
  through HandAim's `GetAdjustedAimFor` handler (from where `SFXWeapon.CalcWeaponFire` starts its trace), the hand reticle sits on it
  (the host shows it in mode 2 too: `HalcyonLe3Bridge` `OverlayReticleMode`, `HandReticle`) and the game's low crosshair hides with
  it. The barrel stays within `coneDeg` 80 of straight ahead. The right stick still turns the machine; it has no pitch.
- **The arms** (`arms` 1): both drawn, the cannon on the right hand and the claw on the left, closed by the left grip. Each machine
  hand is seen where the player's own is, `handScale` 2.2 times as far from the seat (for a 0.60 m arm; the calibrated arm length
  scales it), as far as the arm reaches; beside the cockpit it stays outside the hull. The seat is the head's place at boarding, so
  leaning looks round the arms. They trail the hands by `lagS` 0.08 s: the machine's weight.
- **How they are drawn:** the game hides the whole machine while Shepard drives it, and hits, bases Shepard and hooks the camera on
  that mesh, so it is left hidden and whole. A carrier's mesh component (`SkeletalMeshActorSpawnable`) with the same mesh and
  materials hangs on the pawn; after the engine's pose it takes the machine's bones, both arms posed and every other bone folded to
  a point. **Never give it a `ParentAnimComponent`:** the engine then draws the parent's bones and ignores its own (the first run:
  posed 30,000 times, nothing seen). Its bounds are padded (`body_bounds::Other::AtlasArms`). The machine's own cannon arm is posed
  too, for the muzzle flash and the tracer.
- **The swing** (`swing` 1): a real stroke of the left hand (the player's own melee speed and travel from the calibration) starts
  the game's smash (`BioPawn.StartCustomAction` 133), once a second at most; a slow push doesn't. B smashes as before.
- **The rocket** (left trigger): until 2026-12-23 it could not be fired from the controllers at all: on foot the left trigger is
  LB (`[Controls] leftTrigger = lb`), and the Atlas has its rocket on LT (`SFXGameModeAtlas.TightAim`). Piloting, `AdjustPad`
  gives LT back. The game aims it level ahead when the trigger is pulled; until it leaves the machine the power's
  `m_vLocationToAimAt` / `m_oTargetToAimAt` are the hand's (`StepRocket`; somebody under the ray is the one it seeks).
- Sticks and getting out (Y) are the game's.
- `mevr atlas [status | arms | aim | swing on|off|auto | lag <s> | scale <x> | melee | bones | copy | whole on|off]`; log `atlas:`;
  snapshot `"mod"."atlas"`. Check: `tools/le2-halcyon-run/atlas-use.ps1 -BoardOnly`, then `atlas-arms.ps1`, on the save
  `BioP_OmgJck` 1600 (skill `mission-saves`).

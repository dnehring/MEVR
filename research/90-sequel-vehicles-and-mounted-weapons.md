<!-- SPDX-License-Identifier: MIT -->
# 90. Every vehicle, mech, mounted gun and special weapon Shepard uses in ME2 and ME3

2026-11-25. An audit of the sequels' content for every stretch where the player drives, pilots, mans or fires something
other than Shepard's own guns and powers on foot, so lanes can build a first-person experience for each. It is a census of
the **installed game files** (base and every DLC folder), not of anyone's memory of the games, and no game was run.

The existing system audits ([docs/knowledge/audits/me2/vehicles.md](../docs/knowledge/audits/me2/vehicles.md),
[me3/vehicles.md](../docs/knowledge/audits/me3/vehicles.md)) rate ME1's Mako contracts on the sequels; this note lists the
**places** those systems would run in. The work item is [T35 in the trilogy plan](../docs/trilogy-plan.md).

## How it was found (repeatable)

A new scanner mode, `--class-census <regex>` (`tools/conversation-scan/ClassCensus.cs`), writes one JSON line per package
entry (export or import) whose class, or for a class object its own name, matches the regex, with the package, its DLC
folder, the object's path and archetype. Build the scanner privately (skill `game-data-census`), then:

```powershell
conversation-scan "<Game>\ME2\BioGame" scratch\veh\le2.jsonl --class-census "vehicle|hover|turret|atlas|mech|mount|gunship|cannon|possess|pilot|laser|seat|mako|triton|missile" --game LE2 --threads 8
conversation-scan "<Game>\ME3\BioGame" scratch\veh\le3.jsonl --class-census "<same regex>" --game LE3 --threads 8
```

ME2: 6,543 packages in 24 s; ME3: 7,946 packages. Then `--class-dump <Class> --only <package>` on the hits (a mounted gun's
`Base`, `bAllowedToLeave`; a `SeqAct_Possess`'s targets) and `--script grep:<text> --only SFXGame.pcc` for the game's own
rules. The outputs are game data and stay in `scratch\`. `DLC_METR_Patch01` copies of a package are the patch's and are not
listed separately below.

Every mission name below is the package's own prefix plus our identification; names marked **[verify]** are an educated
guess from the package's contents and should be confirmed by loading the level.

## Summary

| # | Game | What | Levels | Player control in the data | Game mode | Priority |
|---|---|---|---|---|---|---|
| 1 | ME3 | **Mounted guns** (static) | 9 levels in 7 missions | possessed or used, often locked in | 1 (`SFXGameModeVehicle`) | first: one experience, most places |
| 2 | ME3 | **Mounted guns on a moving base** | Priority: Rannoch chase; Rannoch N7 shuttle | locked in, on rails | 1 | with 1 |
| 3 | ME3 | **The Atlas mech** | Cerberus HQ, Grissom Academy, the Citadel hub [verify] | an empty Atlas the player enters | 2 (`SFXGameModeAtlas`) | second |
| 4 | ME3 | **The Leviathan diving/surface Atlas** | Leviathan DLC, Despoina (3 levels) | forced into it by the script | 2 | with 3 |
| 5 | ME3 | **Rannoch's targeting laser** | Priority: Rannoch (tower, Reaper fight) | a hand-held designator | 0 | third (small, very VR) |
| 6 | ME2 | **The Hammerhead** | Firewalker (6 levels), Overlord (3 levels) | possessed hover vehicle | 4 | the owner's own later pass (rule 13) |
| 7 | ME2 | **Shadow Broker's taxi chase** | LotSB, `BioD_Exp1Lvl2_100Carchase` | a possessed hover taxi, a fail branch | 4 | after 6 (shares its vehicle class) |
| 8 | ME2 | **Arrival's LOKI mech control** | Arrival, `BioD_Arvlvl3_210` | possesses a LOKI mech | 0 [verify] | small |
| 9 | ME2 | **Tuchanka's shooting minigame** | `BioD_KroHub_106DefenceGame` | possesses a pawn, own HUD | [verify] | small |
| 10 | ME3 | Heavy weapon pickups | ~15 levels | a heavy weapon carried | 0 | a prop pass, not a vehicle |
| - | ME3 | The Mako in London | `BioD_End001_600MakoTrench` | **none: scripted set piece** | - | no player experience |

**The Mako in ME3 is not a player turret.** The only ME3 Mako script, `SFXSeqAct_MakoTurretController` (a level action that
yaws a turret base and gun toward a target), runs in `BioD_End001_600MakoTrench`'s `Mako2` sequence beside matinees named
`Mako_Animations` and `Mako_vs_Harvester`, dummy weapon fire and a wheel controller, with no `SeqAct_Possess` in the level:
the Mako fights a Harvester as scenery. Its only other use is inside the Omega DLC's `Nyreen_Sacrifice` cinematic
(`BioD_Omg004_600Market`). The ride-on turrets the player does man are items 2's two moving mounted guns.

## ME3

### 1. Mounted guns (static)

What the game does (from `SFXGame.pcc`, read with `--script grep:MountedGun`): `SFXVehicle_MountedGun` is a `Vehicle`, so
manning one puts the player in **`SFXGameModeVehicle`, ME3's game mode 1** (the ME3 vehicle audit had found no use of mode 1:
this is it). The gun has its own camera `SFXCameraMode_MountedGunTightAim`, a reload custom action
(`SFXCustomAction_MountedGunReload`), and enter/exit actions (`SFXCustomAction_EnterMountedGun`, `ExitMountedGun`). Exit is
`SFXGameModeVehicle.ExitVehicle` and a roll off the gun is `TryRoll` with the left stick past 0.8 sideways; both only when the
gun's `bAllowedToLeave` is set. The AI mans the same guns (`SFXAICmd_EnterMountedGun`, `SFXAICmd_Base_MountedGunner`) when
a level allows it (`SFXSeqAct_SetMountedGunAIUsable`). Placed guns are `SFXVehicle_MountedGun_Content`.

| Mission | Level | Gun(s) | Script around it |
|---|---|---|---|
| Priority: Thessia [verify] | `BioD_Cat002_100Intro` | 1 (tag `TurretB`) | `SEQ_BridgeCombat_Spawner.Barrier_Damage.Mortar_Attack` possesses the player (a mortar hit takes the player off the gun [verify]) |
| Priority: Earth | `BioD_End001_450Barricade` | 1, `bAllowedToLeave = false` | `Turret_Defense.3SEC_Turret_Guy_Shot` possesses the player onto it after its gunner is shot |
| Jacob's mission (`CerJcb`, Gellix [verify]) | `BioD_CerJcb_400Roof` | 1 (`Tower_Guns.AAGun2`) | AI-usable toggled; `BackToTheBase` |
| same | `BioD_CerJcb_410Approach` | streamed from 400 | the game's only `SFXSeqAct_PossessTurret` (`Main_Sequence.Turret`) |
| Rannoch: Geth Fighter Squadrons [verify] | `BioD_GthN7a_310Turret` | 2 | `TowerDefendedConversation`; `_340Lower`, `_350Upper` take AA guns away from the AI |
| `KroGar` (Tuchanka [verify]) | `BioD_KroGar_550Barricade` | 1 | `BioD_KroGar_500Gate`'s `Brute_Reveal` sets it AI-usable |
| Omega DLC | `BioD_Omg02A_900Siege` | 1 | `E04_ObjUpdate` possesses the player |
| N7 on a multiplayer map [verify] | `BioD_MPDish_200SP` | the class and its camera are loaded, no placed `_Content` | [verify] whether a gun is spawned |

**In the game (2026-11-25):** [research/le3-mounted-guns.md](le3-mounted-guns.md): the Rannoch N7 guns reached by script
(`tools/le2-halcyon-run/mounted-gun.ps1`), game mode 1 confirmed, the gun's third-person camera, the controls traced, the
crosshair fix and a hand-aim prototype (off).

### 2. Mounted guns on a moving base

Both guns are hard-attached (`bHardAttach = true`) to something that moves, and lock the player in (`bAllowedToLeave = false`).

| Mission | Level | Base | Script |
|---|---|---|---|
| Priority: Rannoch (`Gth002`) | `BioD_Gth002_300Chase` | `InterpActor_1` (moved by a matinee); the class is `SFXVehicle_GethMountedGun_Content`, weapon `SFXWeapon_Heavy_Geth02MountedGun` | `Matinee_Chase.Posses_Turret`, then `Unpossess_Turret` |
| Rannoch: Geth Fighter Squadrons [verify] | `BioD_GthN7a_450Shuttle2` | `SFXStuntActor_14` (a shuttle) with two `CameraActor`s attached | `ShuttleCirclingSequence` (two references) with `TurretPossessionControl`; the prefab `BioSeq_GthN7a.TurretCameraPossession` |

These are the "turret on the back of a vehicle" experiences: a seat moving on rails with the gun swinging around the player.
They need the comfort rules ME1's Mako has (the vignette for the base's motion, `vr::comfort::VehicleMotion`) and a horizon.

### 3. The Atlas mech, entered by the player

An Atlas is `SFXPawn_Atlas` (game mode 2, `SFXGameModeAtlas`, camera `SFXCameraMode_Atlas`, HUD `SFXGUI_AtlasHUD`, weapon
`SFXWeapon_Heavy_Atlas`, the player's smoke shot `SFXCustomAction_AtlasPlayerSmokeShot`, melee `AtlasMelee`/`HeavyMelee`,
`AtlasClimbUp/Down`, `AtlasMantle`, `AtlasDriverEnter/Exit`, the cockpit's open/close actions; event `SFXSeqEvt_AtlasEntered`).
Enemy Atlases are in 27 packages; **the player's** are the levels with an `AtlasUnmanned` archetype placed, or that ask
`SFXSeqCond_IsPlayerInAtlas`:

| Mission | Level | What the data shows |
|---|---|---|
| Priority: Cerberus Headquarters (`Cat004`) | `BioD_Cat004_125HangarBay` | an `AtlasUnmanned`; `SEQ_Hangar_Combat` waves 1-4, wave 1 asks `IsPlayerInAtlas` twice, the final wave spawns Atlases left and right |
| Grissom Academy (`OmgJck`, Jack's mission) [verify] | `BioD_OmgJck_600DockBay` | an `AtlasUnmanned`; `IsPlayerInAtlas` in `Autosaves`; `SFXSeqAct_BreakAtlasCockpit` (the cockpit broken so it can't be entered); `_610DockCombat` has enemy Atlases |
| Citadel hub [verify] | `BioD_CitHub_JokerMech` | an `AtlasUnmanned`, an `AssaultTrooperPilot`, `SeqAct_Possess` on the player: may be a scene rather than play; load it to see |

`SFXSeqAct_BreakAtlasCockpitImproved` in the Omega DLC (`BioD_Omg004_400MechSci`, `Combat`) suggests an emptied enemy Atlas
could otherwise be boarded: whether the player can take any enemy Atlas after killing its pilot is **[verify]** in a fight.
The Citadel DLC's Atlases (`SFXPawn_Atlas_Citadel` in `BioD_Cit003_600MechEvent`, `SFXPawn_Atlas_Citadel2` in the combat
simulator `BioD_CitSim_*`) are enemies (no unmanned archetype, no player check).

### 4. Leviathan: the surface Atlas and the diving Atlas

`SFXPawn_DivingAtlas` with its own HUD (`SFXGUI_DivingAtlasHUD`), the player's rocket power `SFXPowerCustomAction_TritonRocket_Player`,
Triton melee actions and diving climb/mantle actions (DLC_EXP_Pack001):

| Level | Script |
|---|---|
| `BioD_Lev004_100Surface` | `SurfaceAtlas_Unmanned`; `Atlas_Settings.SFXSeqEvt_AtlasEntered`; `3_Survivor_Camp_Combat` with `Brute_Attack_and_Shuttle_Crash` (`SFXSeqAct_PickShuttleTargetVolume`, `SFXStuntActor_AimingShuttle`: the shuttle's fire); `6_Wrapup_Conversation.Dive_Prep_Conversation.SFXSeqAct_ForceEnterAtlas` |
| `BioD_Lev004_200Underwater` | `DivingAtlas_UnderWater`; `SFXSeqAct_ToggleUnderwaterAtlas`, `SetDiveAtlasHUDParams`, `ToggleAtlasFireWeapon` (the gun off for the walk on the sea floor), `SEQ_Post_Dive` `ForceEnterAtlas` and `ToggleExitAtlas` |
| `BioD_Lev004_280Leviathan` | `SEQ_Final_conversation.SFXSeqAct_ForceEnterAtlas` |

The dive is a slow walk in a suit, not combat: a seated-cockpit or "inside the suit" treatment with the head free.

### 5. Rannoch's targeting laser

`SFXWeapon_Heavy_Geth02LaserTarget`, equipped by `SFXSeqAct_SetupGeth02LaserWeapon` in `BioD_Gth002_210Tower`
(`Reaper_PaintTarget.Equip_GethLaser`) and `BioD_Gth002_310OnFoot` (`Seq_BossFight_Initialization`), switched off by
`SFXSeqAct_SetGeth02LaserWeaponDisabled`; the level hears `SFXSeqEvt_Geth02LaserTargetPainted` and `...TargetFired` (16
packages), and `_320ReaperDeath` follows. The player holds a beam on a target until the fleet fires: in VR a designator held
in the hand and aimed by it (ME1's rule: the hand aims), a natural fit for the gun-in-hand code. **Built 2026-12-23**: the
script, the fixes and the checks are [research/136](136-me3-reaper-laser.md).

### 10. Heavy weapons carried in levels (not vehicles)

ME3's heavy weapons come with the level (the class is in the level's package), and are picked up and carried two-handed:
Cain `BioD_End001_200AAGun`; Titan missile launcher `BioD_Cat002_250Courtyard`, `_485HillPath`, `BioD_End001_770Harvester`,
`BioD_KroN7b_600BombFinal`, `BioD_Lev004_100Surface`, `BioD_Omg02A_450Processing`, the Citadel DLC's `BioD_Cit001_310JamesArrive`;
missile launcher `BioD_Kro001_400SecondFlr`, `_500ThirdFlr`, `BioD_KroGar_560BarricadeAmb`, `BioD_Gth001_560Gethries`,
`BioD_Omg004_510GozuBench`; rocket launcher `BioD_Gth001_560Gethries`. Which of these are the player's pickups and which an
enemy's loadout is **[verify]** (no pickup class was found by name; they are probably placed weapon actors). ME2 has a heavy
weapon slot on every mission (`SFXHeavyWeapon_*`), which is a weapon system, not a sequence. Both belong to a "heavy weapon as
a two-handed prop" pass with the gun-in-hand work ([research/89](89-gun-in-either-hand.md)), not to the vehicle lanes.

### Also seen, not vehicle experiences

- `BioD_End002_NP_TIM`: `SEQ_Illusive_Man_Conflict_Iteration2.SeqAct_Possess`: the Illusive Man's control of Shepard. A
  scripted hand action (T54/T55), not a weapon experience.
- `BioD_Nor_203bGalaxyMapObjs`: `BioSeqAct_OrbitalGame`, `SFXGameModeOrbital`: the galaxy map's Normandy (the galaxy work).

## ME2

### 6. The Hammerhead

`SFXVehicleHover` (`SFXVehicleHover_Content`, physics `SFXVehicleSimHover`), driven in `SFXGameModeVehicle`, **ME2's game
mode 4**; camera `SFXCameraMode_Vehicle_DLC`; its gun `SFXHeavyWeapon_VehicleMissileLauncher` firing `SFXProjectile_VehicleMissile`;
resource pickups by `SFXSeqAct_TransferVehicleResources` and the `SFXSeqEvt_VehicleMiningSuccess/Failure` events. Shepard
enters and leaves by `SeqAct_Possess`. Levels importing the vehicle game mode or the vehicle:

| DLC | Levels |
|---|---|
| Firewalker (`DLC_UNC_Hammer01`) | `BioP_N7HamTut` (the tutorial), `BioD_N7DriveBy`, `BioD_N7Geth1`, `BioD_N7Shipwreck`, `BioP_N7Mmnt8` (+ `BioD_N7Mmnt8_100`, `_200`), `BioP_N7Ruins` (+ `BioD_N7Ruins`, `_100`, `_200Interior`; geth `SFXPawn_AllianceTurret`s in `BioA_N7Ruins_Turrets`). The pack's missions are Rosalie Lost, Geth Incursion, Volcano Station, Prothean Site and Hammerhead's other site; which package is which mission is **[verify]** except `N7Geth1` |
| Overlord (`DLC_UNC_Pack01`) | `BioD_Unc1Explore` (the drive across the planet between stations), `BioD_Unc1Base2_00Narrative`, `BioD_Unc1Base3_100Entrance`; `SFXPawn_AllianceTurret` (hostile turrets) in Explore and Base2 |

The Hammerhead stays the owner's later pass (trilogy plan rule 13: the Mako's controls and cockpit, not its physics writes).
Halcyon's `VehicleHeadMode` is pinned to 1 (free look) until then. The ME2 audit's "What to do" (look at it as it is first) is
the first step; this table is the list of levels for that look.

### 7. Lair of the Shadow Broker: the taxi chase

See [LE2 Skycar chase research](../docs/le2-skycar-research.md) for the fitted cockpit, steering adapter, passenger verification and remaining controls.

`BioD_Exp1Lvl2_100Carchase` (DLC_EXP_Part01) holds a vehicle class of its own, `SFXVehicleHover_TaxiCab`
(`biochar_exp_part01_taxicab`), its camera `SFXVehicleHover_CameraMode`, the vehicle game mode, and `SeqAct_Possess` at the
start, in `Spectre_Car.End_Mission` and in `Spectre_Car.Fail.RePossess`; 281 matinees with 84 move tracks, 36
`SFXSeqAct_ApplyImpulse`, 31 touch events, `SFXSeqAct_ToggleReticleDisplay` and `SFXSeqAct_ClearPlayerInputs`. So the player
is put in a hover taxi with a fail branch: **whether the player steers, or only rides while the script flies it, is
[verify]** (load a save at the chase, watch the input). Either way it is a seated ride at speed: a car interior around the
player, the vignette, a fixed horizon, Liara driving beside them; and if the player steers, the Hammerhead's controls
adapted to a car.

### 8. Arrival: the LOKI mech

`BioD_Arvlvl3_210` (DLC_EXP_Part02): `MechControlSection.PossessMech` possesses the player into a `SFXPawn_LightMech` (a LOKI).
What the player does with it (walk, fire, how long) is **[verify]**. A body swap, not a seat: a mech's view at its height with
its gun as the hand's.

### 9. Tuchanka's shooting minigame

`BioD_KroHub_106DefenceGame`: `Shooter_Minigame`, started by a use (`SeqEvent_Used`), stores the squad and restores it after,
possesses the player into a pawn (`SeqAct_Possess`, commented "Possess Pawn" and "Return"), targets are `SFXPawn_GethRocketDrone`s
fired at by `SFXSeqAct_FireWeaponAt`, its own score HUD (`BioSeqAct_DUISet*`), and a leave event (the menu's Leave already
knows it: research/28 "Leave"). Which pawn and gun the player gets is **[verify]**.

### Also seen, not vehicle experiences

- `BioD_Nor_CR3`: `Possess` into Joker for the Collector attack on the Normandy (a different, unarmed pawn).
- `BioD_ProNor` (and the Genesis DLC's copy): the male/female Shepard selection's possess.
- Enemy gunships (`SFXPawn_Gunship`, `SFXPawn_GunshipTurret` in `BioD_OmgGrA_203Wave3`, `BioD_TwrMwA_301HangarBFight`),
  `SFXPawn_Targetable_Gunship` (Overlord's boss, `BioD_Unc1Base4_310BossFight`; the human Reaper fight, `BioD_EndGm2_430ReaperCombat`),
  mechs: fought on foot, no player control.

## What the lanes share

One experience per kind, each a shared core with per-game adapters (the trilogy rule), built on ME1's Mako work
([research/44](44-mako.md), [46](46-mako-controls.md), [47](47-cockpit-in-game.md)):

| Shared piece | ME1 today | Sequel users |
|---|---|---|
| Aim by the hand's ray traced into the world, shots redirected through `GetAdjustedAimFor` | `game/Mako` | mounted guns (1, 2), the Atlas (3, 4), the Hammerhead (6), the laser (5) |
| The hand reticle outside game mode 0 | Mako (mode 1) | ME2 mode 4, ME3 modes 1 and 2 (today the ring is drawn on foot only and the crosshair hidden: the ME3 audit's finding 1) |
| The vignette from the vehicle's motion (`vr::comfort::VehicleMotion`) | Mako | every moving base: the Rannoch chase, the shuttle, the taxi, the Hammerhead, the Atlas |
| Grabbed controls at the seat (`core/vr/MakoControls`) and a cockpit (`core/vr/CockpitPanel`) | Mako | the Hammerhead (owner's rule 13), maybe the taxi and the Atlas |
| On-foot systems standing down by game mode (arm IK, holsters, melee, power wheel, floor lock) | modes other than 0 | check each, since a possession into a pawn (8, 9) may stay in mode 0 |

### Owner questions before building

1. **The Atlas's and a mounted gun's aim:** ME1's rule is "the hand aims, never the head". Should the Atlas's arm cannon and
   a mounted gun follow the right hand (a ray from the controller), or the gun's grips held in both hands (the gun swings with
   them)? The second is the more physical one for a mounted gun.
2. **The Atlas's view:** a cockpit around the player (a model of our own, as the Mako's) or the game's third-person Atlas
   camera on the 3D screen until one exists?
3. **Moving turrets:** first person on the moving base with the vignette, or the cinema screen for the two rail rides?

## Order for the lanes

1. **ME3 mounted guns** (1 and 2): one experience reaches 9 static and 2 moving places. First step: a save at
   `BioD_End001_450Barricade` or `BioD_Gth002_300Chase`, `mevr calltrace` over the buttons in mode 1, snapshots, `hand aim:`.
2. **ME3 Atlas** (3, 4): Cerberus HQ's hangar first (`BioD_Cat004_125HangarBay`), then the Leviathan suit.
3. **Rannoch's laser** (5): one level pair, small.
4. **ME2 Hammerhead** (6), when the owner opens that pass; then the **taxi chase** (7) on the same vehicle code.
5. **Arrival's LOKI** (8) and **Tuchanka's minigame** (9): look first; they may need only the on-foot systems to stand down.
6. Heavy weapons (10) go with the gun-as-prop work.

No save on this machine is known to reach these levels; reaching each is the first step of its lane
(`tools/le2-halcyon-run/load.ps1`, the QA combinations, `tools/save-dictionary.py`).

<!-- SPDX-License-Identifier: MIT -->
# ME2's tutorial gates in VR: Lazarus and Freedom's Progress (lane BETA3, 2026-11-27)

The beta workstream's B1 (docs/knowledge/workstreams/sequels-beta.md): every Kismet check or event in ME2's first two levels
that waits for something the player does which VR routes differently or refuses. Research/23 section 9 found the first one
(the cover tutorial, `game/ScriptedCover`); this is the rest, read from the installed packages and the game's script, then
checked where a run reached them.

## How it was read (offline, no game)

```powershell
# a private scanner build (tools/conversation-scan/README.md); outputs are game data: scratch only
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o <scratch>\cscan -p:LexDir=<LEX nightly> -p:BaseIntermediateOutputPath=<scratch>\cscan-obj\
# every sequence object of every Lazarus and Freedom's Progress package (the text after ':' empty = all)
<scratch>\cscan\conversation-scan.exe <ME2>\BioGame\CookedPCConsole <scratch>\seq\<pkg>.txt --game LE2 --sequence "<pkg>:"
#   for BioD_ProCer*, BioP_ProCer, BioD_ProFre*, BioP_ProFre (23 packages, about 12,000 objects)
# who fires an event class: the game's script
<scratch>\cscan\conversation-scan.exe <cooked> <scratch>\tutorial.txt --game LE2 --script grep:Tutorial --only SFXGame
```

A sequence's graph (an object's outputs followed a few links) is what `python -I <scratch>\reach.py <dump> <regex> <depth>`
printed (a 60-line helper over the dump's tab-separated `class, path, props, out, vars`; not in the repository).

## Who fires the tutorial events (SFXGame's script)

`BioPlayerController.GenerateTutorialEvent(ETutorialHooks)` finds every `SFXSeqEvt_Tutorial*` of that kind in the world's
sequences and `CheckActivate`s it, only while `SFXGame.bGenerateTutorialEvents` (the level's `SFXSeqAct_ToggleTutorialEvents`).
Its callers, and so what VR must reach for each:

| hook | event class | called from | VR's route |
|---|---|---|---|
| 0 Reload | `SFXSeqEvt_TutorialReload` | `SFXWeapon.StartReload.TransitionToReload` (every reload: the button, the automatic one on an empty magazine, `SFXGameModeDefault.TryReload`) | the game's automatic reload; the reload by hand (`[Reload] enabled`, off by default) calls `TryReload`: both reach it |
| 2 Zoom | `SFXSeqEvt_TutorialZoom` | `SFXGameModeDefault.TightAim` (the aim button's exec) | VR aims by hand; no TightAim. Only cancels hints (LS27, LS37) |
| 3 QuickCast | `SFXSeqEvt_TutorialQuickCast` | `SFXGameModeDefault.TryUsePower` | VR casts with `ActivatePower`: never. No instance in either level |
| 4 WeaponSwitch | `SFXSeqEvt_TutorialWeaponSwitch` | `SFXGameModeDefault.TrySwapWeapon` (the swap button) | holsters draw with `SwitchWeapon`: never. Only cancels a hint (LS50, optional office) |
| 5 Storm | `SFXSeqEvt_TutorialStorm` | `SFXGameModeDefault.StormOn`, when `RemappedJoyUp > 0` | VR's sprint lets StormOn run and withdraws `bWantsToStorm` after (game/Sprint): reached |
| 6 OrderHenchmen | `SFXSeqEvt_TutorialOrderHenchman` | `BioPlayerController.HenchmanOrderHoldPosition` | the B arc's `PushMoveToPoint` + HOLD: never. No instance in either level |
| 1, 7, 8 | Melee, WheelHidden, AreaMapHidden | the melee, the wheels' close, `HideAreaMap` | no instance in either level |

The other player-action events: `SFXSeqEvt_CastPower` (`BioPawn.OnPowerCast`, an event the native power code calls: any
cast, the hand wheel's `ActivatePower` included), `SFXSeqEvt_OrderedPower` (`BioPawn.OnPowerOrdered`, native: a squad power
order), `BioSeqEvt_OnCastAt` (`BioPawn`/`BioArtPlaceable`/`SFXPointOfInterest.OnCastAt`: a power that lands on it, any route),
`BioSeqEvt_AffectedByPower` (a placeable a power hit), `SeqEvent_Used` (A's use: VR's A with the gaze, research/40).

## Lazarus (BioP_ProCer): the gates

| sublevel, sequence | waits for | blocks? | VR's route | state |
|---|---|---|---|---|
| `BioD_ProCer_100RezRoom` `LS7_Cover_Tutorial_A` | `SFXSeqAct_IsInCover` loop until "In Cover" | yes | `game/ScriptedCover` | fixed, seen (research/23 10.3) |
| `100RezRoom` `LS10_Reload_Heatsink` | touch `SFXAmmoContainer_1`, then `SFXSeqEvt_TutorialReload` -> the level's next state (a `SequenceReference` with `NewState`) and a save | yes (the state) | any reload | [verify]: below |
| `biod_ProCer_110hallway` `LS15_VaultTutorial` | native `SFXSeqAct_IsPawnInCover` loop until Yes | yes | ScriptedCover's native hook | fixed, seen |
| `BioD_ProCer_120Observe` `LS25_CoverTutorial` | the same | yes | the same | fixed, seen |
| `120Observe` `LS27_MechWaves`, `BioD_ProCer_150ServerRoom` `LS37_BlowMechs` | `SFXSeqEvt_TutorialZoom` | no (cancels the hint) | none | harmless: the hint stays until its sequence ends |
| `150ServerRoom` `LS36_EquipGrenadeLauncher` | `BioSeqAct_GetEquippedWeapon` every few seconds until "Heavy Weapon" -> the next state | **yes** | no holster slot holds ME2's heavy weapon: the game's weapon wheel (the left trigger is the game's LB on the sequels; a wheel's draw is let through, research/le2-vrik.md) | seen (BETA5: the left stick and A on the game's wheel) |
| `150ServerRoom` `LS40_StormTutorial` | `SFXSeqEvt_TutorialStorm` turns `BioTriggerVolume_4` on for 3 s; touching it plays a custom action | probably (the custom action) | game/Sprint lets StormOn run | [verify]: below |
| `Biod_Procer_170logtrans` `LS50_OptionalOffice_PoundingEvent` | `SFXSeqEvt_TutorialWeaponSwitch` | no (cancels a hint) | none | harmless |
| `BioD_ProCer_200Catwalk` `LS65_PullTuto_Spawn_Wave_2` | `BioSeqEvt_OnCastAt` on `BioSquadCombat_4` with the power `Pull` -> the fight goes on, `SFXSeqEvt_CastPower` `Pull` -> its cooldown; also `SFXSeqAct_ForcePlayerIntoCover` (slot 2; both outputs go on) | yes (the fight's start) | the gate is Jacob's Pull (Shepard has none at Lazarus): a squad power order | the forced cover refused (BETA5); Jacob's Pull by voice/order or the game's power wheel: **passed** (BETA6) |
| `BioD_ProCer_250ControlRoom` `LS85_Medigel_Tut` | `BioSeqEvt_OnCastAt` with the power `FirstAid` | yes (the tutorial's gates) | FirstAid on the hand wheel (`mevr powerwheel roster`) | **passed** from LS82 (BETA6: Wilson in the squad first) |
| `250ControlRoom` `LS87_OverloadTutorial` | `SFXSeqEvt_OrderedPower` `Overload` (a squad order) **or** `BioSeqEvt_AffectedByPower` on the crates `BioPhysicsActor_1/2` (any power) -> the same chain (the crates go, the mechs die) | no (either route) | the player's own power on a crate, or a voice order | **passed** by an order (BETA6: `OnPowerOrdered`) |
| `250ControlRoom` `Crate_Explosive01_Prefab` (2), `LS87` `BioSeqAct_GetIsFacingTarget` | IsPawnInCover for a voice line; facing for a hint | no | | harmless |

## Freedom's Progress (BioP_ProFre)

| sublevel, sequence | waits for | blocks? | VR's route |
|---|---|---|---|
| `BioD_ProFre_400Turrets` `Follower_Direction_Tutorial_Completion_Check` (`Cover_1/2/3_Control`) | Jacob (`hench_leading`) and Miranda (`hench_vixen`) inside cover volumes (`BioSeqAct_CheckIfInVolume`), the player in cover at slot 2 (native `SFXSeqAct_IsPawnInCover` + a volume) -> `HMech_Door_Open` | yes (the door to the heavy mech) | the squad by the B arc (`PushMoveToPoint` + HOLD at the ring; it must land inside the volumes), the player by ScriptedCover | [verify] |
| `500Warhouse` `Armour_HeavyMech_Control`, `SFXSeqAct_ForcePlayerIntoCover_1` | IsPawnInCover -> the mech's health; a forced cover then a squad teleport | no (both outputs go on) | ScriptedCover | [verify] the forced cover |
| `300Drones`, `500Warhouse` `BioSeqEvt_OnCastAt` | a power on a drone; the armour tutorial's ambient lines | no | any cast | |
| `100SpacePort` ... `500Warhouse` `TREASURE` | `BioSeqAct_SkillGame_Bypass` / `_Decryption` (the loot's minigames) | no (loot) | B6: the minigames by fingertip | broken in the headset (T39) |

## Run results (fake headset, 2026-11-27 14:56-15:13, three stretches)

Each stretch: `prep.ps1 -Holder BETA3 -CalibrationKey owner -BuildDir <worktree>\build-trilogy`, `launch.ps1`, `load.ps1 -Save
John_32_Vanguard_261126_4c6fa39\Save_0001.pcsav` (the owner's career at LS7: loaded, never written), `tools\game-watch.ps1
-UntilWorld`, the checks, `launch.ps1 -Stop`, `restore.ps1` (`verification: 0 differences` all three; the ASI folder's SHA-256
list the same as before the first; the career folder's three saves untouched). The checks are `tools/le2-halcyon-run/
lazarus-gates.ps1` (new) and `cover-crouch.ps1 -Phases step`. Sessions `%LOCALAPPDATA%\MEVR\sessions\20261127-145643-083-LE2-beta3`,
`...-LE2-beta3b`, `...-LE2-beta3c`.

| gate | what was played | what the log said | |
|---|---|---|---|
| LS7 | `cover-crouch.ps1 -Phases step` (a 0.5 m step and a 0.45 m squat behind `CoverLink_15` slot 0) | `scripted cover: SFXSeqAct_IsInCover asks whether you're in cover: yes (in cover; CoverLink_15 slot 0 at 0.80 m; ... your real step of 0.50 m)` (twice, two stretches) | pass |
| LS10 | Shepard put at `SFXAmmoContainer_1` (`mevr instances SFXGame.SFXAmmoContainer`: `at -1940 -33340 440`; `mevr cover put me`), then the trigger pulled twice with the empty pistol (`stand+grip+rt`), `mevr calltrace 20 generatetutorialevent transitiontoreload savegame` | the touch gave the clips (`magazine 0, used 12, spare 63`), the shot the game's automatic reload: `call trace: script SFXGame.SFXWeapon.StartReload.TransitionToReload <- ...WaitForReload`, `... BioPlayerController.GenerateTutorialEvent <- ...TransitionToReload`, then the tutorial's own `SFXSeqAct_SaveGame_1` (`BeginSave`, `SaveGameEx`): the next state reached; after `magazine 10, used 2, spare 51` | pass (the default route: `[Reload] enabled = 0`) |
| LS40's event | `stand:1,forward+sprint:3,stand:1` (A held, stick forward) under `mevr calltrace 12 generatetutorialevent stormon` | `call trace: event SFXGame.SFXGameModeDefault.StormOn <- native code`, `call trace: script SFXGame.BioPlayerController.GenerateTutorialEvent <- SFXGame.SFXGameModeDefault.StormOn` | pass (the event is fired; the sublevel wasn't loaded, so the trigger volume it turns on is unseen) |
| LS85's power | `mevr powerwheel roster` | `First Aid (FirstAid): enabled (learned true, IsEnabled true)`: on the hand wheel. Pull: `learned false` at this save (LS65 runs later) | the route exists; the cast at the tutorial unseen |

**The reload by hand was off** (`mevr reload try` at an empty magazine with no clips: `the game wouldn't reload now`), so the
gate rests on the game's automatic reload, which the census table's route predicted.

**Not reached by script:** LS36 (the heavy weapon's equip), LS40's custom action, LS65 (Pull at the squad), LS85's cast, LS87;
their sublevels (`150ServerRoom` on) are not streamed at Save_0001, and the runner can't stream ME2's (no `mevr stream` on
ME2; never `streamlevelin`). Walking there needs the level's own transitions (doors, the mechs' fights): the next lane's work.

## B6, the bypass on the wrist (Save 4, Freedom's Progress)

`load.ps1` (VR Shepard's Save 4), `mevr instances SFXGame.BioSeqAct_SkillGame_Bypass` (12 in `BioD_ProFre_100SpacePort`'s
TREASURE; Lazarus's are in `250ControlRoom`, not loaded at LS7), `mevr activate 0 0`: `world ui: the game's open panels: ...
SkillGameBypass (focus)`, `world ui: the SkillGame screen opened by using SFXDoor ...SFXDoor_0`, `projected from the left wrist`,
`menus le2: ... window UV 0.000..1.000 x 0.000..1.000 of the panel's 1450x816 swapchain`. A replayed right ray at the screen
with two trigger pulls (`stand+aim@0@-15+rt`, `aim@15@-15+rt`): `mevr guimouse` read `the movie's mouse (0.0, 0.0) of a 1820 x
1024 stage; the game's window isn't in front` before and after: **the movie's mouse never moved**. The owner's run (2026-11-18)
had it at the right edge with 0 clicks. So the pointer's moves don't reach ME2's minigame movie on the fake headset either.
Where to look next: whether the sequels' `takeGuiEvents` route reaches the SkillGame handler (ME1's minigame takes only pad
events, `world_ui::State::puzzle`), and the first-frame log `game pointer: the flat screen is up (..., 0.42 x 0.00 m ...)`
(the quad's height at the unfold's first frame; `Project` updates it later). The fix is not built.

## Lane BETA5: Lazarus by its level states (2026-11-27, one stretch on the fake headset)

Stretch `%LOCALAPPDATA%\MEVR\sessions\20261127-154728-817-LE2-beta5` (`prep.ps1 -Holder BETA5 -Tag beta5 -CalibrationKey owner
-BuildDir <worktree>\build-trilogy`, `launch.ps1`, `load.ps1 -Save John_32_Vanguard_261126_4c6fa39\Save_0001.pcsav` and the
fixtures below, ended with the new `finish.ps1`: `verification: 0 differences`, the lock released; the three games' ASI folders
the same SHA-256 as before; the career folder's three saves untouched, the fixtures moved aside into the session folder).

### The level states, and why a teleport doesn't get there

Lazarus is one state machine. The plot integer `ProCer_LevelState` (`plot.integers.477`) is set by each tutorial's own
`SequenceReference` (its inner `SeqAct_SetInt` with the reference's `NewState`, then `SeqAct_ActivateRemoteEvent CheckLevelState`);
`BioD_ProCer`'s `CheckLevelState` handler switches on it (`SeqAct_Switch_1`, 120 links) and fires `LS<n>` remote events, which the
room sublevels' `LS<n>_...` sequences hear. The transitions, from every Lazarus package's sequence dump (`conversation-scan
--sequence "<pkg>:"`, every `SequenceReference` with a `NewState`): 100RezRoom LS0, LS1, LS5, LS7, LS10 -> 1, 5, 7, 10, 15;
110hallway LS15, LS17 -> 17, 20; 120Observe LS20..LS30 -> 25, 27, 30, 32; 150ServerRoom LS30_PreGrenLaunchTut, LS35, LS36, LS37,
LS40 -> 35, 36, 37, 40, 50; 170logtrans LS50 -> 57; 200Catwalk LS57, LS60, LS65 -> 60, 65, 70; 220ctrltrans LS70 -> 75;
250ControlRoom LS75, LS80, LS82, LS85, LS87 -> 80, 82, 85, 87, 90; 300ShuttleBay LS90, LS95, LS100, LS110 -> 95, 100, 110, 120.

Rooms stream by where the player stands: ME2 picks the `BioTriggerStream` for the player's position natively
(`BioTierInfo.FindTriggerForPosition`), so calling a volume's `Touch` streams nothing (`mevr stream touch` on BioD_ProCer's
`BioTriggerStream_10`: called true, no level changed), and a pawn put in the server room (`mevr cover put me 1350 -34450 750`)
fell through the world before its art level was visible (the game over screen; a reload). A save restores the state, the
streaming levels it records and the place: **`tools/le2-halcyon-run/lazarus-fixture.py`** writes a copy of an early Lazarus save
at state 35, 65 or 85 with the room's levels loaded and visible and a floor point beside a cover link of the room
(`conversation-scan --class-dump CoverLink --only <room>`), through `tools/le2-save.py`'s recipe (the save tool may now edit the
levels' `should_be_loaded`/`should_be_visible` and the world states' `is_active`). Written as `Save_0091..0093` in the career
folder (never over the player's saves; `restore.ps1` moves them aside), loaded with `load.ps1 -Save`. On load the game fires
`CheckLevelState` itself: the state's own sequences run as on a player's resume.

New console verbs on the sequels: `mevr stream chunks [text]` (each streaming level `loaded= visible= shouldLoad= shouldShow=`),
`mevr stream touch <n>`, `mevr stream hold|drop` (the pawn's physics off and back). `causeevent <name>` works on ME2's console:
`causeevent hench_pickjacob` (BioP_ProCer's own debug console event) put Jacob in the squad.

### The gates

| gate | fixture | what was played | what the log said | |
|---|---|---|---|---|
| LS35 (use the grenade launcher's point of interest) | state 35 at (2096, -33343) | `Walk-To` the POI (`SFXPointOfInterest_3` at 2552, -33402, 940), the head pitched -35 degrees, A | `BioSeqAct_AwardTreasure`, `SFXSeqAct_GivePlotWeapon_0` (SFXHeavyWeapon_GrenadeLauncher), state 36: LS36's `BioSeqAct_GetEquippedWeapon_2` polling | pass (A with the gaze; level-headed nothing was selected: the POI sits 0.9 m below the eyes) |
| LS36 (the heavy weapon equipped) | (the same run) | the left trigger held (the game's LB: `EnterWeaponWheel`), the left stick toward 225 degrees (down-left, the heavy weapon on this wheel), A | `SelectCurrentWheelItem` -> `SelectCurrentWeapon` -> `BioPlayerController.OrderWeaponSwitch`; `SFXSeqAct_ToggleWeaponWheelTutorial_1` (the "Heavy Weapon" output), the poll stopped (0 calls in 4 s), state 37 (LS37's four mechs spawned) | **pass**. The game's wheel takes the left stick and A (`SFXSFHandler_PowerWheel.HandleInputEvent`: LSTICK axes, BUTTON_A); letting the trigger go without A selects nothing |
| LS65's forced cover | state 65 at (300, -25950) | the save loaded (LS65 runs on the load) | before the fix: `SFXSeqAct_ForcePlayerIntoCover_0.Activated` -> `AcquireCover` during the load (game mode 8), then `PlayerWalking -> PlayerInAimBack`, `CurrentLink CoverLink_3 slot 2`, crouched; after: `scripted cover: a script asked the game to put Shepard into its cover at BioD_ProCer_200Catwalk...CoverLink_3 slot 2 ...: refused`, `PlayerInAimBack -> PlayerWalking`, `CurrentLink None` | **fixed** (below) |
| LS65's Pull at BioSquadCombat_4 | (the same) | Jacob in the squad by `causeevent hench_pickjacob`; `mevr say jacob pull the nearest`, `mevr order J\|-\|PLL\|use\|E2` (SabotagedMech_4); the game's power wheel (R3 held, the left stick, A) | `SquadOrderUsePower`, `ApplyTacticalOrders` ("native power order applied"), no `BioActivePower.OnCastAt` or `BioPawn.OnCastAt` in 10 s, Jacob didn't answer; the game wheel's A at 180 degrees -> `SelectCurrentPower` -> `ActivatePower` (which power unknown) | **open**: Shepard has no Pull at Lazarus (`learned false`); the gate is Jacob's Pull ("Just give the order"). Jacob's cast by order is unseen (T46's [verify]); next: the order with the mechs in his sight, `powerRoute = ai`, and the game wheel's icon for Jacob's Pull |
| LS85 (First Aid with Wilson hurt) | state 85 at (4700, -24288), medi-gel 3 | the hand wheel: `mevr powerwheel open`, `pick 2` (First Aid among the enabled tiles), `equip`, `close`, `push` | `power wheel: push: First Aid at no actor (...): started`, `SFXPowerScript_FirstAid.CanStartPower`; no `OnCastAt` traced; the tutorial's `BioSeqAct_CauseDamage_1` loop on Wilson still ran (92 calls in 3 s) | **open**: the gate waits for `BioSeqEvt_OnCastAt` on the player (`SeqAct_AttachToEvent_0`) with `FirstAid`. The hand wheel casts a self power at a point ahead with no target actor; whether the game's own cast passes the caster as the target, and whether First Aid ran at all (the medi-gel count after), are the next checks |

`SFXHeavyWeapon_GrenadeLauncher` in the hand: `weapon: ... muzzle socket 'Flash_2' not found on SkeletalMesh
BIOG_WPN_HVY_R.HVYa.WPN_HVY_MDL: shots and the hand keep the controller's aim`, `not usable`: the heavy weapon isn't held by
VRIK's weapon module (its shots follow the controller). For T22.

### SFXSeqAct_ForcePlayerIntoCover, refused

The op (a script class in the level packages: ME2 `SFXGameContent`, ME3 `SFXGameContentLiveKismet`, the same script) draws a
weapon if none, puts Shepard at the slot (a trace down from the slot, `SetLocation`, `SetRotation`) and calls the controller's
`AcquireCover`, then sets its Success output (both outputs lead on in LS65 and 500Warhouse). ME2's `AcquireCover` goes on only
while `BioPawn.IsPerformingBlockingAction() == FALSE`; ME3's hands to `Internal_AcquireCover`, which goes on only while
`IsDead() == FALSE`. For a VR player with `[Hands] noCover`, in any game mode (LS65 runs during a save's load), that question is
answered yes for the player's pawn inside that function only (`game/ScriptedCover`, rule `vr::scripted_cover::DecideEntry`,
per-game names `engine::adapter::kCoverEntryFunction`/`kCoverEntryGate`): the entry returns untouched and the op goes on.
`mevr cover scripted entry <CoverLink> <slot>` calls the player's `AcquireCover` as the op does: at Save_0001, `CoverLink_15 0`
refused (IsInCover no); with `mevr cover snap on` the game's entry ran (`PlayerInCover`, Shepard carried 2.41 m to the slot) and
posture's exit pushed him out (`TryExitCover`). ME3's Cathedral op is unseen (no fixture).

### B6: ME2's bypass takes the left stick, not the pointer's GUI events

On Save 4 (`mevr activate` of `BioSeqAct_SkillGame_Bypass_5`), `mevr guikey 6 w 48 w w 50 w 11 w 30` (ME2's mouse move, left
down, left up, d-pad up and its release): each `SFXGameModeGUI.GuiKey(n)` reached `MassEffectGuiManager.HandleInputEvent` and
`BioSkillGame_Bypass_PCHandler` (`BioSkillGame_Bypass_Handler.HandleInputEvent`), but that handler takes only
`BIOGUI_EVENT_AXIS_LSTICK_X/Y` (into `m_vLeftInput`) and passes the rest to `BioSFHandler`; the PC handler's mouse is the
Scaleform movie's own (its `_root._xmouse` stayed 0, 0), which GuiKey's mouse events don't move. A replayed left stick push and A
reached the handler natively (94 `HandleInputEvent` calls and `HandleButtonRefresh` in 2 s): **the sticks work as the fallback**.
The fingertip needs a route of its own: the pointer's place on the wrist screen turned into the handler's left-stick input (the
puzzle's selector), or the movie's own mouse fed (ME3's `SFXGUIMovie.SendMouseEvent` has no ME2 counterpart found yet). Not built.

## Lane BETA6: the squad's powers, First Aid by the game's way, Lazarus to LS87 (2026-11-27, one stretch on the fake headset)

Stretch `%LOCALAPPDATA%\MEVR\sessions\20261127-171502-705-LE2-beta6` (`prep.ps1 -Holder BETA6 -Tag beta6 -CalibrationKey owner
-BuildDir <worktree>\build-trilogy`, `launch.ps1`, the fixtures below and Save 4 by `load.ps1`, the mod hot-reloaded between
checks, ended with `finish.ps1`: `verification: 0 differences`, the lock released; the three games' ASI folders the same SHA-256
list as before the run; the career folder's three saves untouched, the fixtures moved aside). Fixtures: `lazarus-fixture.py` of
Save_0001 at states 35, 65, 85 and the new **82** (Save_0091..0094).

### LS65: the squad's power order, the game's way

`mevr order J|-|PLL|use|E1` under `mevr calltrace 20 squadorderusepower henchmanorderusepower givehenchmanorder addorder
instantusepower oncastat ...`: the old route (`BioPlayerController.SquadOrderUsePower`, then `ApplyTacticalOrders`) ran
`SquadOrderUsePower` and `ApplyTacticalOrders -> ClearPlayerOrder` and nothing else: **the native queues nothing on the henchman's
AI** (no `HenchmanOrderUsePower`, `GiveHenchmanOrder`, `AddOrder`), and `ApplyTacticalOrders` is the player's own tactical order
(it draws Shepard's weapon while he explores, then casts `m_currentOrder` as Shepard). The game's own power wheel (the right stick
click held 0.3 s: `EnterPowerWheel`; the left stick toward 270 degrees, Jacob's Pull on Lazarus's wheel; A) traced
`SFXSFHandler_PowerWheel.SelectCurrentPower` (native) -> **`BioPlayerController.HenchmanOrderUsePower`** -> `GiveHenchmanOrder` ->
`SFXAI_Henchman.AddOrder`, then **`BioPawn.OnPowerOrdered` on Jacob**, and on close `ApplyTacticalOrders` (the player's), then
`InstantUsePower` -> `BioActivePower.OnCastAt`. The script: `HenchmanOrderUsePower(oHenchman, oTargetActor, vTargetLocation,
nmPower, nQueue)` is `GiveHenchmanOrder(oHenchman, HENCHMAN_ORDER_USE_POWER=1, ...)`; `AddOrder` queues it (refused only for a
dead henchman) and sets a 0.01 s `InstantUsePower` timer that casts at once with `m_bInstantPowerUse` when the henchman isn't
rendered (`CanInstantlyUsePowers`: `GetTimeSinceLastRender() >= 0.25`), else the `ExecutingOrders` state's `ExecutePowerOrder`
pushes `UsingPower` (`m_bIgnorePowerSuppression`: the tutorial's `SFXSeqAct_EnablePowers` false doesn't stop an order).

**Fix (`game/SquadOrders` `CallUsePower`, ME2 branch; `le2_squad::henchmanUsePower`, `powerOrdered`, `QueuedOrders`):** the order
is `HenchmanOrderUsePower(henchman, target, the target's place or the voice's point, power, 0)`, read back through the AI's
`m_Orders` (it must grow), then the henchman's `OnPowerOrdered(power, target)` as the wheel sends it (a level's
`SFXSeqEvt_OrderedPower` hears it). ME3's route (`SquadOrderUsePower` with its input method) is unchanged. Seen after the hot
reload: `J|-|PLL|use|E2` -> `HenchmanOrderUsePower queued it on the AI (1 order(s) now), OnPowerOrdered sent` -> `InstantUsePower`
-> `BioPawn.OnCastAt on SFXPawn_ProCer_SabotagedMech_3` -> `CheckActivate on BioSeqEvt_OnCastAt_1` ->
`SFXSeqAct_TogglePowerWheelTutorial_1`, `BioSeqAct_CancelHint_0`, `BioSeqAct_SetPowerCooldown_0`: **LS65's gate passed**. (A
Pull at E1, `SFXPawn_HeavyMech_1`, also cast; it isn't `BioSquadCombat_4`'s.)

**A VR player's routes to a squad power on ME2:** a voice order ("Jacob, pull": `squad_orders::Say`, the route above) and the
game's own power wheel (the right stick click held, the left stick, A). Neither needs a menu button.

### LS85: First Aid; the fixture was the problem

At state 85 (BETA5's fixture) the hand wheel's push and the game's own wheel (157 degrees on that wheel) both ran
`BioPlayerInput.ActivatePower` -> `SFXPowerScript_FirstAid.CanStartPower` and nothing more: no `OnImpact`, no `OnCastAt`. The power's
script (`SFXCharacterClass_<Class>.pcc`, `SFXGameContent_Powers.SFXPowerScript_FirstAid`) heals or revives the members of the
caster's squad in `OnImpact`, which accepts only the caster as the impacted actor; the state-85 fixture skipped LS80 and LS82,
where **Wilson joins the squad** (LS82's pickup, plot transitions 573 "Wilson joined" and 1580 "Wilson in squad"), so nobody of
the squad was down and the power did nothing. The game's way: **state 82** (`lazarus-fixture.py --state 82`, the room's
`PathNode_6`), Wilson (`BioPawn_0`, at 6717 -23299) used with A from 1.4 m with the head 40 degrees down, his conversation by the
reply wheel (the left stick at 90 degrees and A: its two replies stand left and right), the medi-gel station
(`StaticMeshActor_1157`, at 6656 -22493 1328; targetable only after Wilson's conversation) used with A (`SFXTreasureUseModule.AwardResource`,
`SFXSeqAct_AwardResource_0`: `PARTY W:PI* ... down`), then First Aid equipped on the hand wheel and pushed:
`ActivatePower` -> `StartPhase` x2 -> `SFXPowerScript_FirstAid.OnImpact` (0.7 s) -> `BioPawn.OnCastAt on SFXPawn_PlayerVanguard`
-> `CheckActivate on BioSeqEvt_OnCastAt_AttachDup` -> the tutorial's damage loop on Wilson stopped: **LS85 passed**, twice (once
with the push passing the caster as the target, once with no target: the same). Then Wilson's conversation, and **LS87** by a
typed order `W|-|OVR|use|E1`: `OnPowerOrdered on SFXPawn_Wilson` -> `CheckActivate on SFXSeqEvt_OrderedPower_AttachDup_0` ->
`BioSeqAct_KillPawn`, `SFXSeqAct_ExplodingPlaceable` x2, `SetIsInCombat` off: passed.

**Fix kept (`game/PowerWheel` `Le2UnknownPower`; rule `pw::Le2AimOfPowerType`, unit-tested):** a power ME2's table doesn't name is
classified by the game's own `SFXPower.PowerType` (`BioPower.EBioPowerType`: 0 unknown, 1 cylinder, 2 target, 3 party, 4 impact
volume, 5 melee): PARTY (First Aid, PowerType 3 as the ammo powers) is a self power (no seeking, no marker, no place: the push casts
it), the rest stay place powers. As a place power First Aid was refused when nothing was under the hand's ray, and with an enemy
sought the push would have aimed the medi-gel at it. `mevr powerwheel roster` names each power's kind and PowerType on ME2.

### Lazarus after LS87, Freedom's Progress, the hitbox

- After LS87 the walk toward the shuttle bay (`BioD_ProCer_300ShuttleBay`, entered by `SFXDoor_13` at 8000 -20955 1045) was
  scripted with `steer-common.ps1`'s `Walk-To` and stuck twice (a ramp's foot at 9106 -21731 1152): a navigation limit of the
  script, not a VR gate. The census has no VR gate left in `300ShuttleBay` (LS90 the door, LS95 a fight whose `OnCastAt` has
  `Touch` alternatives, LS100/LS110 an A on `SFXPointOfInterest_3`). Not reached: the shuttle, the briefing, the Normandy.
- Freedom's Progress's follower check (`BioD_ProFre_400Turrets`) and Veetor: not reached (Save 4 stands at the spaceport).
- The hitbox A/B (research/23 10.8.5): not measured; see there.

### B6: the bypass by the sticks and A (Save 4)

`mevr activate 0 0` (`BioSeqAct_SkillGame_Bypass_5`): the intro screen ("Start Bypass", four "Circuit Locked") on the wrist; a
replayed left stick (right, down, left, up) and A: `BioSkillGame_Bypass_Handler.HandleInputEvent` x219, `ExIntStartGame` (the
board with its selector ring and blue nodes, snapshot `2026-11-27_18-15-53-301`), then `OnFailure` and `ExIntGameOver` when its
timer ran out (no pairs matched: a script can't read the nodes' symbols in time). Nothing of the pointer or the fingertip reached
it (`game pointer: touch from Shepard's drawn fingertip` was logged, the handler took only the stick), and the controller guide
names no fingertip for it.

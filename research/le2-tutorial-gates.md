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
| `150ServerRoom` `LS36_EquipGrenadeLauncher` | `BioSeqAct_GetEquippedWeapon` every few seconds until "Heavy Weapon" -> the next state | **yes** | no holster slot holds ME2's heavy weapon: the game's weapon wheel (the left trigger is the game's LB on the sequels; a wheel's draw is let through, research/le2-vrik.md) | [verify] |
| `150ServerRoom` `LS40_StormTutorial` | `SFXSeqEvt_TutorialStorm` turns `BioTriggerVolume_4` on for 3 s; touching it plays a custom action | probably (the custom action) | game/Sprint lets StormOn run | [verify]: below |
| `Biod_Procer_170logtrans` `LS50_OptionalOffice_PoundingEvent` | `SFXSeqEvt_TutorialWeaponSwitch` | no (cancels a hint) | none | harmless |
| `BioD_ProCer_200Catwalk` `LS65_PullTuto_Spawn_Wave_2` | `BioSeqEvt_OnCastAt` on `BioSquadCombat_4` with the power `Pull` -> the fight goes on, `SFXSeqEvt_CastPower` `Pull` -> its cooldown; also `SFXSeqAct_ForcePlayerIntoCover` (slot 2; both outputs go on) | yes (the fight's start) | the hand wheel's push casts Pull at the locked enemy (`ActivatePower`): reaches OnCastAt | [verify]; ForcePlayerIntoCover may put a VR player into the game's cover |
| `BioD_ProCer_250ControlRoom` `LS85_Medigel_Tut` | `BioSeqEvt_OnCastAt` with the power `FirstAid` | yes (the tutorial's gates) | FirstAid must be on the hand wheel (`mevr powerwheel roster`) | [verify] |
| `250ControlRoom` `LS87_OverloadTutorial` | `SFXSeqEvt_OrderedPower` `Overload` (a squad order) **or** `BioSeqEvt_AffectedByPower` on the crates `BioPhysicsActor_1/2` (any power) -> the same chain (the crates go, the mechs die) | no (either route) | the player's own power on a crate, or a voice order | [verify] |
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

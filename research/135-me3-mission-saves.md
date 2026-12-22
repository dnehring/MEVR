<!-- SPDX-License-Identifier: MIT -->
# 135. ME3 mission saves: a save at every checkpoint, to replay and audit any level

The owner, 2026-12-21: ME1's generated saves "along the whole area" were immensely helpful; build the same for ME3, to audit its
levels quickly, and test the Atlas and the mounted guns with it. This is ME3's counterpart of ME1's validation saves
(`tools/conversation-sweep.py saves`, research/69), for whole missions instead of conversations.

**State: the generator and its offline tests are done; no generated save has been loaded in the game yet.** Everything marked
**[verify]** is read off the script, not seen.

## 1. How to use it

```powershell
python tools/mission-saves.py scan BioP_Cat004                       # once per mission: its script, from the installed game
python tools/mission-saves.py list BioP_Cat004                       # its checkpoints, in order, and what is doubtful about each
python tools/mission-saves.py write BioP_Cat004 BioP_GthN7a --base <save.pcsav>      # a save at every checkpoint with a place
python tools/mission-saves.py write BioP_OmgJck --base <save.pcsav> --package BioD_OmgJck_600DockBay --place=-6950,-26898,-494,0
python tools/mission-saves.py places                                 # every mounted gun and player Atlas in the scanned missions
tools\le2-halcyon-run\mission-saves.ps1 -Holder <you> -Map BioP_Cat004 [-Only 3,14]   # in an open ME3 stretch: load and judge each
python tools/mission-saves.py dictionary                             # every save, what it is for, how its last load went
```

- `--base` is any save of the career and class to play as; it is only read. It must have a weapon loadout. The new saves keep its
  class, powers, weapons, difficulty and the story outside the mission.
- Outputs are game data and stay local: `%LOCALAPPDATA%\MEVR\scene-data\le3\missions` (`<map>.jsonl`, `plot-events.jsonl`,
  `saves\<map>\NN-<name>-<sha8>.pcsav` with `manifest.json` and `results.jsonl`).
- Start Python once for many missions (`write` takes a list): its start costs more than a mission does.

## 2. What a checkpoint is in ME3

Read with `conversation-scan --mission-graph <BioP>` (`tools/conversation-scan/MissionGraph.cs`): every package the mission
streams, its Kismet with links, variables and the few actors the script points at. The packages it follows are the navigation
graph's (`NavGraph.Streamed`); its output for BioP_ProEar is byte for byte what it was before that code was shared.

- Every autosave is a `SFXSeqAct_SaveGame` (or `ForcedSaveGame`), usually inside the shared sequence `REF_Auto_Save`, with a
  `SFXSeqVar_SavedBool` linked to it. The sequence sets the bool, saves, clears it. At a load, `SFXSeqEvt_LevelIsLive` asks "Was
  this save just loaded?" and with the bool still set fires "Save Loaded", which starts the encounter from there.
- **A save's `kismet_records` guid is that variable's `MyGuid`**, its four little-endian ints read as one Windows GUID. Confirmed
  offline: an autosave of the owner's on BioP_ProEar carries the guid of a SavedBool in BioD_ProEar_400.
- Other checkpoints have no saved bool and resume by the plot: `LevelIsLive` leads to `BioSeqAct_PMCheckState` (the hangar of
  BioP_Cat004 asks which waves are done). A save for one is right only if its plot is.
- At a load the persistent level's `REF_PlaceOnceInPersistent_ME3` rebuilds the squad from the plot: 17663 Liara, 17664 Kaidan,
  17665 Ashley, 17666 Garrus, 17667 EDI, 17668 the Prothean, 17692 the Marine, 17836 Tali. 17677 must be set ("henchmen
  handled"), 17807 (a chapter save) and 18821 (squad chosen in the level before) clear.

## 3. What the tool works out for each save

| Part of the save | Rule |
|---|---|
| place | the nearest teleport of the player or touched volume on the way to the save, moved to the nearest floor node (`scene-reach`'s navigation data); without one, the middle of the package's floor |
| plot | every bool the mission's own transitions set is cleared, then the transitions before the checkpoint are replayed in order: the earlier parts' by the mission's own package numbers, then its own chain |
| streaming | the named states switched before it; if its own package still doesn't show there, the state that shows it |
| levels | what the `BioTriggerStream` volumes round the place show and load in those states |
| the encounter | its saved bool in `kismet_records` |
| Shepard | the class's combat pawn, not injured, the loadout's weapons carried (a save from a hub lists none) |
| squad | `--squad liara,garrus` by default |

"The mission's own" means the package's second name part is the map's (`BioD_Cat004_*` for `BioP_Cat004`): what other levels lend
and the squad's levels must not rewind the career.

Over the 42 single-player maps scanned: 558 checkpoints, 452 with a place; 121 with a saved bool, 67 of them with nothing doubtful.
The doubts are in the manifest and `list`: no event with a place (163), no place at all (106), a package that doesn't show (20).
`--place x,y,z[,yaw]` settles a bad one by hand.

## 4. The Atlas and the mounted guns

| What | Where | Note |
|---|---|---|
| The player's Atlas, Grissom Academy | `BioD_OmgJck_600DockBay`, spawned at [-6625, -26898, -494] | an AI factory makes it when the level goes live and plot 21208 (the dock bay fight) is clear: the package's own start is enough **[verify]** |
| Atlases of Cerberus HQ's hangar | `BioD_Cat004_125HangarBay` | wave 1's lower closet, wave 4's left and right: made during the fight |
| Leviathan's surface and diving mechs | `BioD_Lev004_100Surface`, `_200Underwater` | placed as other classes; not in `places` yet |
| Fixed guns | Cat002 100Intro, CerJcb 400Roof, End001 450Barricade, GthN7a 310Turret (two), KroGar 550Barricade | End001's can't be left (`bAllowedToLeave = false`) |
| Guns on a moving base | GthN7a 450Shuttle2, Gth002 300Chase | |

`tools/le2-halcyon-run/atlas-use.ps1` plays the Atlas as a player does (A, look, walk, strafe, turn, fire, left trigger, melee, Y,
out) and judges it by game mode, pawn and where it walked. The guns have `mounted-gun-use.ps1` since research/le3-mounted-guns.md
section 14; a generated save beside a gun replaces its ten minutes of opening the map.

What the code says of the Atlas today (mode 2), before a run: the game's own third-person camera with head look, the sticks and
triggers as the game has them, no hand aim, the arms not posed; the game's crosshair stays visible, because
`plugin/OverlayComposer.cpp` hides it in a seat only while our ring is shown (the ME3 vehicle audit's Finding 1 is out of date).

## 5. Checks

- `tests/MissionSavesTests.py` (ctest `mevr-mission-saves`): an invented mission through checkpoints, places, plot, streaming, the
  written save and the verdicts; the base save's bytes are unchanged.
- `conversation-scan --self-test`; the navigation graph of BioP_ProEar compared before and after.
- In the game: `mission-saves.ps1` gives each load a verdict: `ok`, `off` (what is wrong), `wrong world`, `no load`, `no answer`.

## 6. Next

1. Load one save with a saved bool (GthN7a's tower gun) and one without (Cat004's hangar): does the encounter start?
2. The Atlas at Grissom and one fixed gun, by their scripts.
3. A pass over every mission, a few saves each; fix rules, not single saves.

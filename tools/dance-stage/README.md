<!-- SPDX-License-Identifier: MIT -->
# Dance stage (local)

The companions in Shepard's quarters, each looping one of the clubs' exotic dances, wearing the jiggle-rigged body
(game/Hair's stand-in). ME3 for now; ME2 (Afterlife) and ME1 (Chora's Den) next. Development build only (the console
request file).

## The dances

Copied out of the player's own club levels into `MEVR_Dances_<GAME>.pcc` (game data: never committed or shared):

| Game | Club levels | Animations |
|---|---|---|
| ME3 | `BioD_CitHub_WardsFlux*` (Purgatory) | `HMF_AM_Towny_AM_DanceSexyStanding`, `Kneeling01`, `Kneeling04`, `HMF_WI_Dancing_Sexy_Pod_01..03`, `Sexy_Wall_02` |
| ME2 | `BioD_OmgHub_200Den`, `220DenBar` (Afterlife), `BioD_Nor_002CabinKelly` | `HMF_WI_Dancing_Sexy_Beam_01..03` (pole), `Sexy_Wall_01..03`, `DanceSexyKneeling01..03` |
| ME1 | `BIOA_STA60_05women_DSG` (Chora's Den) | `HMF_AM_Towny_AM_DanceSexyKneeling00..02`, `DanceSexyStanding` |

`mevr-rig dances` (tools/rig/Dances.cs) puts them under one AnimSet of ours, `MEVR_Dances_<GAME>.Dances`, its bone tracks
from the sequences' BioAnimSetData.

## The companions (ME3)

Their romance scenes' characters, streamed into the Normandy: Liara nude (`BioD_Nor_130RomLiara`, LIAd), Ashley in her
romance outfit (`BioD_Nor_131RomAshley`, ASHc; `-Underwear` puts her in NKDc), Traynor in underwear
(`BioD_Nor_135RomTraynor`, NKDc). Miranda, Jack, Samara and Kasumi never come to the Normandy in ME3; EDI has no rig.

## Use

```powershell
tools\dance-stage\build.ps1 -Game LE3          # once, game closed: build and install the package (and its TOC entry)
tools\dance-stage\stage.ps1                    # in the game, on the Normandy: everyone dances in front of you
tools\dance-stage\stage.ps1 -Who liara -Dance pod_01
tools\dance-stage\stage.ps1 -Next              # every dancer to her next dance
tools\dance-stage\stage.ps1 -Stop
tools\dance-stage\build.ps1 -Game LE3 -Uninstall
```

The mod's side is `mevr dance load | list | add <who> <dance|any> [slot] [rate] | next | stop | status` (game/DanceStage).
Dancers stand on an arc 2 m in front of the player, facing them, slot 0 ahead, 1 left, 2 right, 40 degrees apart.

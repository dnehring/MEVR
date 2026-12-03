<!-- SPDX-License-Identifier: MIT -->
# QA combinations: a class, its powers, the equipped power, weapons, a level, on any game

One spec per combination, one tool to set it up, one runner to step through many, unattended (research/88; docs/trilogy-plan.md
T61). Asked by the owner on 2026-11-23 for the power VFX (T59): "we need to build a system to allow us to have many combinations
for all games to properly QA this". No save is made by hand: a sequel's spec is written into a copy of a save the machine already
has; ME1's grants go through the game's own console.

## The spec

```json
{
  "schema_version": 1,
  "id": "le2-vanguard-charge",
  "game": "LE2",
  "base": {"save": "VR_31_Soldier_141126_336072f/Save_0004.pcsav"},
  "class": "Vanguard",
  "powers": [{"name": "BioticCharge", "rank": 1}],
  "equip": "BioticCharge",
  "weapons": {"pistol": "SFXGameContent_Inventory.SFXWeapon_HeavyPistol"},
  "squad": ["Jacob", "Miranda"],
  "level": {"map": "BioP_ProFre"},
  "place": {"x": -1748, "y": 21300, "z": -11900, "yaw": 270},
  "console": ["god"],
  "probe": "cast"
}
```

| key | what | LE1 | LE2 / LE3 |
|---|---|---|---|
| `base.save` | the save to start from: relative to the game's save root (`Documents\BioWare\Mass Effect Legendary Edition\Save\ME<n>`), or a path (`%VAR%` expanded) | only for `place`/`level` by save | required |
| `base.career` | the career folder the new save goes in (default: the base's own folder) | | a fixture kept outside the save root |
| `class` | Adept, Engineer, Infiltrator, Sentinel, Soldier, Vanguard | checked only: the career's | **save**: the pawn class, the class's powers in, the old class's own out (shared ones kept with their ranks) |
| `powers` | `{name, rank}`; `class` (a path) for one the table lacks; ME1 `bonusId`; ME3 `choices` (1 or 2 for ranks 4, 5, 6) | **console**: `GiveBonusTalent`, `ScaleTalentByIncrement` | **save**: the rank (ME2 0..3, ME3 0..6 with its evolutions); **console** `mevr qa power` confirms or adds it and sets the rank |
| `equip` | the power on the hand's wheel | **run**: the wheel's console | **save**: a mapped power (ME3: a hotkey too); **run**: the wheel's console |
| `weapons` | `{slot: Package.Class}` (assault_rifle, shotgun, sniper_rifle, submachine_gun, pistol, heavy_weapon) | not written | **save**: the loadout's slot (whether the game builds the carried list from it is [verify]); ME3: also a carried record of its own (the game didn't make the grenade launcher from it on 2026-12-03: then `mevr give <Package.Class>`, which loads the class with `SFXEngine.GetSeekFreeObject`); the check reads what is carried |
| `squad` | names or tags the squad status shows | checked only | checked only: the level's party is chosen on its own screen |
| `level` | `{map, via: save | open}` | `open` (UNC20 through `tools/mako-start.ps1`) | `save`: must be the base's level (a refused item otherwise) |
| `place` | `{x, y, z[, yaw degrees]}` in Unreal units | the save (`le1-save.py`) | **save**: location and yaw |
| `console` | lines after the setup (god mode, hostiles) | | |
| `probe` | `status` (set up and check) or `cast` (then cast the equipped power at the nearest hostile) | | |

The class tables are `classes.json`, generated: `python tools/qa-combos/classes.py <census folder>` from the power census
(research/86 section 2; identifiers only, rerun after a game update).

## The tool

```powershell
python tools/qa-combos/combo.py validate tools/qa-combos/specs/*.json
python tools/qa-combos/combo.py plan tools/qa-combos/specs/le2-vanguard-charge.json --base <save>     # what will change, what can't
python tools/qa-combos/combo.py save <spec> --base <save> --out <new save> --receipt <new.json>       # never overwrites
python tools/qa-combos/combo.py console <spec>                                                          # the runtime lines
python tools/qa-combos/combo.py check <spec> --status <mevr qa status JSON>                             # exit 1 on a miss
python tools/qa-combos/combo.py matrix tools/qa-combos/matrices/power-vfx.json
```

`save` prints a receipt: every change (before, after) and every item the save can't carry (`refused`), with the hashes of the
base and the new file. The sequels' saves are decoded, edited and **encoded again whole** (`tools/le2-save.py`'s encoder, which
`tools/le3-save.py` shares), then parsed again; an unchanged save encodes back byte for byte (ctest `mevr-qa-combos`, and every
ME2/ME3 save on this machine with `QA_COMBO_TEST_SAVES`).

`mevr qa` in the game (development builds' console; `src/game/QaCombo`):

```text
mevr qa status                                one JSON line: the pawn's class, its powers (class, rank, ME3's evolutions), the
                                              wheel (roster, equipped), the carried weapons, the squad, the world, the place
mevr qa power <Package.Class> [rank] [pkg]    the sequels: SFXPowerManager.GetPowerByClass, else AddPower after loading the class
                                              (ME2: SFXEngine.LoadSeekFreeObject of <pkg>, the class package by BIOEngine.ini's
                                              DynamicLoadMapping, e.g. SFXGamePawns.SFXCharacterClass_Vanguard), then Rank
mevr qa rank <PowerName|Class> <rank>         the sequels: one power's rank
```

## The runner

```powershell
# ME2 (once per task: prep, launch; restore at the end moves the Save_09NN files aside with everything else the runs made)
tools\le2-halcyon-run\prep.ps1 -Holder <you>
tools\le2-halcyon-run\launch.ps1 -Holder <you>
tools\qa-combos\run.ps1 -Holder <you> -Spec tools\qa-combos\specs\le2-vanguard-charge.json
tools\qa-combos\run.ps1 -Holder <you> -Matrix tools\qa-combos\matrices\power-vfx.json -KeepGoing
tools\le2-halcyon-run\restore.ps1 -Holder <you>
# ME3: -Game LE3 -RendererPreview on prep, launch and run.ps1
# ME1: inside a fake-headset session, with the run lock taken by hand
tools\le2-halcyon-run\run-lock.ps1 -Take -Holder <you> -Note qa-combos
tools\fake-headset-session.ps1 -Tag qa -Command "tools\qa-combos\run.ps1 -Game LE1 -Spec tools\qa-combos\specs\le1-soldier-throw.json"
tools\le2-halcyon-run\run-lock.ps1 -Release -Holder <you>
```

Per spec: the save written into the career (`Save_0901` and up) and loaded by `load.ps1` (the engine's own load), the console's
grants, the wheel's equip, `mevr qa status` checked, a snapshot, and with `probe: cast` the cast (ME2/ME3: `powers.ps1 -Only push
-OnlyPower <it>`, a replayed left hand's lock and push, with Freedom's Progress's drone factory for a hostile; ME1: the head-aimed
lock and the console's push). Results in the stretch's `qa-combos-<time>\<spec id>\` and its `summary.txt`.

**The power VFX audit** (research/86 section 10) runs on top of a combination: `specs/le{1,2,3}-*biotics-audit.json` set up
here, then `tools/power-vfx-audit.ps1 -Game <G> -Holder <you>` casts every power of the wheel and freezes the game at the same
moments after each (`mevr powerwheel freeze`), both eyes snapshotted; `tools/vfx-audit-sheet.py` makes the contact sheets.

Rules: one game run at a time (`run-lock.ps1`); the saves and settings are backed up by prep (ME2/ME3) or the fake-headset session
(ME1) and put back after; a generated save is game data: it lives in the career folder for the run and is moved aside by restore,
never committed.

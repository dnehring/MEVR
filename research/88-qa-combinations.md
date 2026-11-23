<!-- SPDX-License-Identifier: MIT -->
# 88. QA combinations: a class, its powers, the equipped power, weapons and a place on every game, without a hand-made save

Date: 2026-11-23. Asked by the owner for the power VFX (T59): "we need to build a system to allow us to have many combinations for
all games to properly QA this". T59 needs an ME2 Vanguard casting Biotic Charge; both ME2 careers on this machine are Soldiers.
docs/trilogy-plan.md T61. Written as an implementation guide: names, files, commands, what was verified and what wasn't.

## 1. The answer first

- **One spec per combination** (`tools/qa-combos/specs/*.json`): game, base save, class, powers with ranks (ME3's evolutions),
  the equipped power, weapons, squad, level, place, extra console lines, and a probe (`status` or `cast`).
- **One tool** (`tools/qa-combos/combo.py`): validates the spec, writes the save part through the game's save adapter, prints
  the runtime console lines, and checks the game's answer (`mevr qa status`) against the spec. Every command says what it set
  and what it couldn't (`refused`).
- **One runner** (`tools/qa-combos/run.ps1`): steps through specs or a matrix in the running game, unattended, through the
  existing protected runners (prep, launch, load, restore; ME1's fake-headset session), and writes a receipt per spec.
- **One runtime verb on every game** (`mevr qa status|place|power|rank`, `src/game/QaCombo`).
- **Per game, the route that is robust:**

| | class | powers and ranks | equipped power | weapons | squad | level | place |
|---|---|---|---|---|---|---|---|
| ME1 | the career's (checked: not rebuilt) | bonus talents by the game's console (`GiveBonusTalent`, `ScaleTalentByIncrement`) | the wheel's console | not set | checked only | `open` (UNC20: `mako-start.ps1`) | `mevr qa place` (or the save: `le1-save.py`) |
| ME2 | **save**: the pawn class and the class's powers | **save**, and `mevr qa power` (AddPower, Rank) at run time | **save** (a mapped power) and the wheel's console | **save**: the loadout slot [verify] | checked only | the base save's | **save** |
| ME3 | **save** (combat or non-combat pawn kept) | **save** with the evolutions, and `mevr qa power` | **save** (a mapped power and a hotkey) and the wheel's console | **save**: the loadout slot [verify] | checked only | the base save's | **save** |

## 2. The routes, evaluated

**Console cheats.** ME1's shipped build runs `GiveBonusTalent <BonusID>` then `ScaleTalentByIncrement <BonusID> <rank>` (research/55
section 7: Throw is 49, Singularity 57, Barrier 63, Electronics 84). ME2's and ME3's have no cheat manager: `givepower` and
`EnableCheats` do nothing (research/86 section 9.8). So cheats are ME1's route only.

**Runtime grants through our reflection layer.** Both sequels have the game's own `SFXGame.SFXPowerManager.AddPower(Class)`,
`GetPowerByClass(Class)` and `RemovePower(Class)` (and `AddPowerByClassName`, an SFXName we don't build). A power needs its class
in memory:
- ME2 keeps a class's powers in `CookedPCConsole\SFXCharacterClass_<Class>.pcc`; a career loads only its own. ME2's
  `BIOEngine.ini` maps **the class package**, not the powers: `DynamicLoadMapping=(ObjectName="SFXGamePawns.SFXCharacterClass_Vanguard",
  SeekFreePackageName="SFXCharacterClass_Vanguard")`, six such lines, one per class. So `SFXEngine.LoadSeekFreeObject
  ("SFXGamePawns.SFXCharacterClass_Vanguard", Class)` should bring the Vanguard's power classes in (the power census sees
  `SFXPower_BioticCharge`'s default object in that package); `LoadSeekFreeObject("SFXGameContent_Powers.SFXPower_BioticCharge")`
  has no mapping and fails (what `mevr vfx givecharge` tried, section 9.8 of research/86). `mevr qa power` takes the class
  package as its third word.
- ME3 has per-power packages too (`SFXPower_BioticCharge.pcc`, `SFXCharacterClass_Vanguard.pcc`) and **no**
  `SFXEngine.LoadSeekFreeObject` (only `ReplicateLoadSeekFreeObject`); `mevr qa power` tries `Core.Object.DynamicLoadObject`.
- A runtime grant doesn't change the pawn's class (a Soldier's pawn with a Vanguard's power), and isn't kept past a load.

**Save writers.** The pawn's class is the save's `player.class_name` (`SFXGame.SFXPawn_Player<Class>`, ME3 also
`...NonCombat`); the game spawns that pawn and makes the powers the save lists. **This is the sequels' class route**, and the
powers, ranks, evolutions, mapped powers and the place go with it. ME1's class is the save's `player_class` with a whole talent
tree (`simple_talents`, `complex_talents` with prerequisites): not rebuilt; ME1 uses a career of the class, or bonus talents.

Licence: Trilogy Save Editor (KarlitosVII, CeCILL-2.1, pinned `6451f23d1fba62358328dce4e87733970f36ebf1`) is format knowledge
only, as for `tools/le1-save.py`, `le2-save.py` and `le3-save.py` before it; no code taken. The class pawn names are what its
class pickers list; `NOTICE.md` names `tools/qa-combos/`.

## 3. The class tables (`tools/qa-combos/classes.json`, generated)

`python tools/qa-combos/classes.py <census folder>` reads the power census (research/86 section 2; `le1.jsonl`, `le2.jsonl`,
`le3.jsonl`, private) and writes identifiers only:
- A sequel class's own powers are the power classes whose default objects sit in its base-game `SFXCharacterClass_<Class>.pcc`
  and have a power name (inherited from their parents), minus every class another one there extends (ME2's `SFXPower_Pull`
  under `SFXPower_Pull_Vanguard`), minus the `_NPC` copies (after the ancestors: their bases go too), minus ME2's evolutions
  (named by a base's `EvolvedPowerClass1/2`, kept as that base's `evolutions`), minus ME2's powers every class has (the two melee
  powers, First Aid, the drone's), minus ME3's drone and turret attacks (a class whose name extends another member's).
- Checked: ME2's Soldier comes out as the six classes a real Soldier save lists (`SFXPower_AdrenalineRush_Soldier`,
  `ConcussiveShot_Soldier`, `CryoAmmo_Soldier`, `DisruptorAmmo_Soldier`, `IncendiaryAmmo_Soldier`, `SoldierPassive`); ME3's
  Vanguard as the nine a real Vanguard save lists (Pull, Shockwave, Incendiary and Cryo Ammo, Biotic Charge, Discharge, Unity,
  the two passives); ME2's bonus powers as the fourteen Trilogy Save Editor's ME2 page lists.
- ME2's Vanguard: `BioticCharge` (`SFXGameContent_Powers.SFXPower_BioticCharge`, evolutions `_Slam`, `_Radius`), `CryoAmmo`
  (`_Vanguard`), `IncendiaryAmmo` (`_Vanguard`), `PullProjectile` (`SFXPower_Pull_Vanguard`), `Shockwave` (`_Vanguard`),
  `VanguardPassive`; its package `SFXGamePawns.SFXCharacterClass_Vanguard`.
- ME1: `BIOG_2DA_Talents_X.Talent_BonusTalents` (BonusID -> TalentID, 50 rows); the census has no talent labels, so a spec gives
  `bonusId`.

## 4. The save adapters (`combo.py`, on `tools/le2-save.py` and `tools/le3-save.py`)

**The sequels' encoder.** `le2-save.py`'s `Save` now records each string's wire form while reading (`string_forms`: the length
word, its sign the encoding) and has `encode(schema, value)` and `rebuild()`: every field encoded again from `self.data` in the
schema's order, then parsed again. A string keeps the form it was read with while that form can carry its value (so an unchanged
save writes back byte for byte), else: empty as length 0, cp1252 narrow, anything else UTF-16. Enums, booleans, finite floats and
32-bit ranges are checked as they are written. `le3-save.py`'s encoder handles its keyed maps and hands every other field to
this one. Checked byte for byte on the synthetic saves of `Le2SaveTests`/`Le3SaveTests` and on every ME2/ME3 save on this
machine (15 files: six ME2, seven ME3, two of AU2's ME3 fixtures).

**A class change** (`sequel_save`): the pawn class set (ME3 keeps the base's combat or non-combat pawn); the old class's own
powers removed **unless the new class has the same class** (ME3's Soldier and Vanguard share Unity and the ammo powers: kept with
their ranks and evolutions); the new class's added at rank 0 (passives at wheel index 0, the rest numbered in table order: what
the wheel index means is [verify]); mapped powers and ME3 hotkeys naming a removed power set to `None`.

**Powers:** the rank (ME2 0..3; ME2's rank 4, an evolution, is refused: how ME2 saves an evolved power is unread); a power the
save lacks is appended (a bonus power, or a class path the spec gives). ME3's evolutions: `evolved_choice_0..5`, read off real
saves: for rank `4 + n`'s pair (slots `2n`, `2n+1`), the chosen one holds `n + 1` (a rank-6 Charge with choices A, B, B reads
`[1, 0, 0, 2, 0, 3]`) [verify that the game takes a written one]. **Equip:** the power's class short name into the first free
mapped slot (ME3: a hotkey too). **Weapons:** the loadout slot; a class the carried list lacks is reported as refused. **Place:**
location and yaw (degrees to 65536 units). **Level:** must be the base's (`refused` otherwise: a level change also needs the
streaming and plot states). **Squad:** refused (checked only).

ME1 (`me1_save`): the level and place through `le1-save.py`'s `set_level`/`set_place`; the class must be the career's (refused
otherwise); weapons and squad refused.

## 5. The runtime verb (`mevr qa`, `src/game/QaCombo`, every game)

- `status`: one JSON line: `game`, `world` (as `mevr state` prints it), `pawnClass`, `place` (x, y, z, yaw degrees), `powers`
  (sequels: name, class, rank; ME2 `evolved`, ME3 `evolvedChoices`), `weapons` (the inventory chain's classes), `currentWeapon`,
  `wheel` (`power_wheel::StatusJson`: roster, equipped, mapped power, the lock's casts), `squad` (`squad_weapons::StatusJson`).
- `place <x> <y> <z> [yaw]`: `Engine.Actor.SetLocation` on the pawn, `SetRotation` on the pawn and its controller.
- `power <Package.Class> [rank] [class package]` (sequels): `FindClass`, else `SFXEngine.LoadSeekFreeObject(<package>)`, then
  of the power itself, else `DynamicLoadObject`; `GetPowerByClass`, else `AddPower`; then `Rank` (journalled). After a save that
  already carries the power it says "already there": the save route's confirmation.
- `rank <PowerName|Class> <rank>` (sequels).
- ReflectCheck rows: `CheckQaCombo` (AddPower, GetPowerByClass, DynamicLoadObject and their parameters; ME2's
  LoadSeekFreeObject; ME3's `EvolvedChoices`).

## 6. In the game (2026-11-23, the fake headset)

**ME2** (stretch `20261123-144527-255-LE2-qa-combos`; restore: 0 differences):
- `run.ps1 -Spec specs\le2-vanguard-charge.json`: the save wrote 6 changes into `VR_31_Soldier_141126_336072f\Save_0901.pcsav`,
  `load.ps1` loaded it (exact descriptor, gameplay). The pawn is `SFXPawn_PlayerVanguard_0`; `mevr qa power ... BioticCharge 1
  SFXGamePawns.SFXCharacterClass_Vanguard` answered "already there ... rank 1 -> 1": **the save alone gave the class and the
  power**. Equipped from the wheel's console (tile 1 of 4); `mevr qa status` matched every item. The roster: Biotic Charge
  learned, `IsEnabled` true; Pull, Shockwave and the ammo powers at rank 0 (untrained, as written).
- The cast: `powers.ps1 -Only push -OnlyPower BioticCharge -Drone` locked the level's drone and the push's `ActivatePower`
  started, but **Shepard didn't move**: drones refuse a charge (`CanBeBioticCharged`), and ME2's charge aims at the game's own
  selection (`BioPlayerController.m_oPlayerSelection.m_oCurrentSelectionTarget`), not `ActivatePower`'s target (the power VFX
  session's findings, same day). Save 4's Vorcha area makes only drones (its three `BioSeqAct_RespawnFactory` made nobody here).
  The runner's cast verdict is the wheel's push, so it read PASS: **a charge needs a non-drone hostile and Shepard's movement
  checked**. The power VFX session cast the same power (runtime-granted to the Soldier) in its own run.
- `specs\le2-adept-singularity.json`: `SFXPawn_PlayerAdept_0`, Singularity rank 2 and Warp rank 1 from the save, Singularity
  equipped: every item passed. Singularity's push at a drone started; its cooldown had run out by the check (no proof either way).
- The runtime route alone (no save) works on ME2 too: the power VFX session loaded `SFXGamePawns.SFXCharacterClass_Vanguard`
  through `LoadSeekFreeObject` and added the Charge to a Soldier. The class package is only in memory until the next garbage
  collection, so the power class is taken in the same call; `FindClass` missed it, a scan of GObjects' classes found it
  (`ScanClass` in `game/QaCombo`).

**ME3** (stretch `20261123-145139-357-LE3-qa-combos-le3`, renderer preview; restore: 0 differences):
- The base: AU2's start-of-map quicksave first, then a quicksave written in the fight (`me3-combat.ps1`, then the console's
  `QuickSave`; kept privately as `%LOCALAPPDATA%\MEVR\qa-combos\fixtures\me3-spdish-fight-QuickSave.pcsav`). The save wrote 9
  changes; `load.ps1` loaded it; the pawn is `SFXPawn_PlayerVanguard`, Charge and Shockwave there, Charge equipped; every item
  passed.
- **ME3 reads a written rank as 0**: `mevr qa power` said "already there ... rank 0 -> 4" (and Shockwave 0 -> 1). The game
  recomputes ranks on load (from the talent points or the evolutions) [verify which]; the runtime verb sets them after the load,
  which is why the runner always sends it.
- **The cast wasn't reached**: a loaded ME3 save has no live encounter (0 pawns after the load; the fight's enemies come from the
  map's start, not the save), and the console route's Soldier (`open BioP_SPDish`) can't be given the Charge at run time: ME3 has
  no `SFXEngine.LoadSeekFreeObject` and `DynamicLoadObject` didn't load `SFXGameContent.SFXPowerCustomAction_BioticCharge`
  ("not loaded"). Next: a save written just before the encounter's trigger, or firing the map's own spawn sequence after the load.
- `load.ps1` refused one load of Save 31 with "Save or runtime artifact changed during load" although the game had loaded it.

**ME1** (fake-headset sessions `2026-11-23_14-58-54-qa-combos` to `2026-11-23_15-06-50-qa-combos4`; every save put back):
- `specs\le1-soldier-throw.json` at UNC20 (`mako-start.ps1`, out of the Mako): `GiveBonusTalent 49`, `ScaleTalentByIncrement 49 1`,
  three hostile soldiers from `mevr spawnpawn`, Throw equipped (`TK_Throw`), the class unchecked (the career's).
- The cast: the head-aimed lock found nothing at first (the soldiers stood 80-100 degrees off the gaze), so the probe now faces
  the nearest pawn the lock's scan lists beyond 3 m (`mevr qa place` with the current place and the yaw toward it) and waits up to
  10 s for a target. Then **Throw at BioPawn_6: started; casts 0 -> 1** (PASS). One of the four sessions had the console answer
  nothing for the whole probe (empty replies); the next one passed.

## 7. What each adapter can and can't set (2026-11-23)

| | can | can't (yet) |
|---|---|---|
| ME1 | bonus-talent powers and ranks (console), the equip, level by `open`, place (`mevr qa place`), extra console lines, the cast | the class (the career's), class talent ranks, weapons, the squad (checked only) |
| ME2 | the class, its powers and ranks 0..3, bonus powers, mapped powers, the equip, place, a loadout slot, runtime grants of any class's power (`mevr qa power` with the class package), the cast through the wheel | rank 4 (an evolution: ME2's save form unread), the carried weapons list, the squad (the level's party screen), a level other than the base's; the Charge's cast check (needs a non-drone target and Shepard's movement read) |
| ME3 | the class (combat or non-combat), its powers with evolutions in the save, ranks (set again at run time: the load reads them as 0), mapped powers and hotkeys, the equip, place, a loadout slot | a runtime grant of a power not in memory, a loaded encounter (no hostiles after a load), the squad, a level other than the base's |

## 8. Setting up an ME2 Vanguard with Charge

```powershell
tools\le2-halcyon-run\run-lock.ps1 -Status
tools\le2-halcyon-run\prep.ps1 -Holder <you>
tools\le2-halcyon-run\launch.ps1 -Holder <you>
tools\qa-combos\run.ps1 -Holder <you> -Spec tools\qa-combos\specs\le2-vanguard-charge.json [-NoCast]
# ... your checks in the same stretch (the save is loaded, Charge equipped on the wheel) ...
tools\le2-halcyon-run\restore.ps1 -Holder <you>
```

Offline, the save alone: `python tools/qa-combos/combo.py save tools/qa-combos/specs/le2-vanguard-charge.json --base <Save_0004>
--out <new file> --receipt <new.json>`. At run time on any ME2 save: `mevr qa power SFXGameContent_Powers.SFXPower_BioticCharge 1
SFXGamePawns.SFXCharacterClass_Vanguard`.

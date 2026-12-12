---
name: qa-combinations
description: Sets up a QA combination in the running game on ME1, ME2 or ME3 without a hand-made save - a class, its powers and ranks (ME3's evolutions), the power equipped on the hand's wheel, weapons, the level and a place - from a small JSON spec, checks it against the game's own answer, optionally casts the equipped power at a hostile, and steps through many such specs (a matrix) unattended. Use when a check needs a class, power, rank or equipped power the machine has no save for (a Vanguard's Biotic Charge on ME2, an Adept's Singularity, an ME1 Soldier with Throw), when a feature must be QA'd across classes or games, or when writing a new combination spec.
---

# QA combinations (tools/qa-combos)

One spec per combination, one tool, one runner (research/88 is the guide, docs/trilogy-plan.md T61). Read
`tools/qa-combos/README.md` for the spec's keys. Rules that always hold: **one game run at a time** (`tools\le2-halcyon-run\run-lock.ps1`);
saves and settings are backed up by `prep.ps1` (ME2/ME3) or the fake-headset session (ME1) and put back after; generated saves are
game data (they live in the career folder for the run, restore moves them aside; never commit them); script the game, no computer use.

## 1. Pick or write a spec

Shipped: `tools/qa-combos/specs/` (`le2-vanguard-charge`, `le2-adept-singularity`, `le3-vanguard-charge`, `le1-soldier-throw`) and
`matrices/power-vfx.json`. A new one: copy the nearest, change `id`, `class`, `powers`, `equip`. Names come from
`tools/qa-combos/classes.json` (each class's powers; ME2's bonus powers; ME1's bonus talent IDs). Check before any run:

```powershell
python tools/qa-combos/combo.py validate tools/qa-combos/specs/<spec>.json
python tools/qa-combos/combo.py plan tools/qa-combos/specs/<spec>.json --base <the base save>   # what changes, what can't
```

Per game: **ME2/ME3** need `base.save` (a save of this machine, relative to the game's save root, or a private fixture with
`base.career`); the class, powers, ranks, equip and place go into a copy of it. Its level is the base's: pick a base in the level
you need. **ME1** keeps the career's class; powers are bonus talents (`bonusId`, e.g. Throw 49, Singularity 57, Barrier 63,
Electronics 84); `level: {map, via: open}`; hostiles by a console line (`mevr spawnpawn <type> <n> <m> <spread> hostile`).

## 2. Run it

```powershell
# ME2 (ME3: add -Game LE3 -RendererPreview to all four)
tools\le2-halcyon-run\run-lock.ps1 -Status
tools\le2-halcyon-run\prep.ps1 -Holder <you>
try {
    tools\le2-halcyon-run\launch.ps1 -Holder <you>
    tools\qa-combos\run.ps1 -Holder <you> -Spec tools\qa-combos\specs\le2-vanguard-charge.json [-NoCast]
    #   ... your own checks in the same stretch (the combination is loaded and equipped) ...
} finally {
    tools\le2-halcyon-run\finish.ps1 -Holder <you>
}

# ME1: the lock by hand, the runner inside a fake-headset session (skill fake-headset-run), the dev build
tools\le2-halcyon-run\run-lock.ps1 -Take -Holder <you> -Note qa-combos
try {
    tools\fake-headset-session.ps1 -Tag qa -BuildDir build-trilogy -Command "tools\qa-combos\run.ps1 -Game LE1 -Spec tools\qa-combos\specs\le1-soldier-throw.json"
} finally {
    tools\le2-halcyon-run\run-lock.ps1 -Release -Holder <you>
}
```

`-Matrix <file> -KeepGoing` runs every spec of that game in a matrix. Results: `<stretch>\qa-combos-<time>\<id>\` (ME1:
`%LOCALAPPDATA%\MEVR\qa-combos\<stamp>\`): `save-receipt.json` (every change and every `refused` item), `console.txt`,
`status.json`, `check.json`, `cast.txt`, and `summary.txt` with one PASS/FAIL line per spec.

In the game by hand (development builds' console, `tools\console.ps1`): `mevr qa status` (one JSON line: pawn class, powers with
class and rank, the wheel's roster and equipped power, weapons, squad, world, place); `mevr qa power <Package.Class> [rank]
[class package]`; `mevr qa rank <PowerName> <rank>`; `mevr qa place <x> <y> <z> [yaw]`. An ME2 Charge on any save:
`mevr qa power SFXGameContent_Powers.SFXPower_BioticCharge 1 SFXGamePawns.SFXCharacterClass_Vanguard`.

## 3. Read the result, and its traps

- **A cast PASS is only the wheel's push** (`casts` went up, `ActivatePower` started). Check the effect yourself: the target's
  state, the player's place, a snapshot, the power's own log lines.
- **ME2's Biotic Charge**: drones refuse it (`CanBeBioticCharged`), and it aims at the game's own selection
  (`BioPlayerController.m_oPlayerSelection.m_oCurrentSelectionTarget`), not the wheel's target. Freedom's Progress Save 4 makes
  only drones: a charge needs another level's hostiles. After a real charge Shepard stands ~8.7 m on: `mevr setloc` him back.
- **ME3 reads a saved rank as 0**: the runner's `mevr qa power` line sets it again after the load ("rank 0 -> 4" is expected).
- **A loaded ME3 save has no live encounter** (no hostiles after the load); ME3 can't grant a power at run time that isn't
  loaded (no `SFXEngine.LoadSeekFreeObject`). Its fight base is a private quicksave
  (`%LOCALAPPDATA%\MEVR\qa-combos\fixtures\me3-spdish-fight-QuickSave.pcsav`: `me3-combat.ps1`, then the console's `QuickSave`).
- **ME2 runtime grants**: the class package must load in the same call (`LoadSeekFreeObject` of `SFXGamePawns.SFXCharacterClass_<Class>`)
  and nothing holds it, so a later collection frees it; a grant isn't kept past a load. The save route is the robust one.
- **ME1**: the class row reads `?` (the career's, not read). The console answered nothing for a whole probe once in four
  sessions; run again before investigating.
- **Not supported yet** (refused by `plan`/`save`): ME2 rank 4 (evolutions), changing a sequel's level, the carried weapons list
  (only the loadout slot is written, [verify]), the squad (checked only). Extend `combo.py` and `tests/QaComboTests.py` together
  (ctest `mevr-qa-combos`), and record what you learn in research/88.

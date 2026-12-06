<!-- SPDX-License-Identifier: MIT -->
# 120: "I am a biotic god" mode

**Status (2026-12-05):** built on ME1, ME2 and ME3 (`src/core/vr/BioticGod`, `src/game/BioticGod`). It is off by default.
The offline tests pass. The in-game checks are listed in section 8, the measured results in section 8.1, and what they still
owe is in section 9.

## 1. What it does

The mode is one switch, the same on the three games, and it affects only the player's pawn. Squadmates and enemies keep the
game's numbers.

| Mechanic | Default | Rule |
|---|---|---|
| Biotic cooldowns | 4x as fast | Each tick the mode takes (speed - 1) more of whatever the game counted down since the last look. Pauses, slow motion and the game's cooldown bonuses carry over. |
| Aim error, pistols and shotguns | x0 | The aim-error function's result is scaled after game/Sights has rewritten it. |
| Pellet cone, shotguns | x0.5 | Every PelletSpread element of the held shotgun is halved. A cone is the extent of those offsets, so it halves too. |
| Barrier | x3 | ME1/ME2: the shield amount x3. ME3: the damage reduction x3, capped at `barrierReductionMax` (0.9), so it is never invulnerability. |

Every value the mode writes goes through a ledger that keeps the game's own value. The value is put back when:
- the mode goes off;
- the player's pawn changes (a level change);
- the shotgun is put away (pellets only);
- the mod unloads (hot reload, `Shutdown(false)`).

A value the game has rewritten since the mode wrote it is left alone: it is the game's again.

An active Barrier keeps the protection it was cast with until it ends, even after the mode turns off. The game copies the
value into the shield or armour effect at the cast.

## 2. Which powers count as biotic

There is one rule: `vr::biotic_god::CountsAsBiotic`. The power's names are its game name and its class name. It is checked
in this order:
1. A name in `excludePowers`: not biotic.
2. A name in `extraPowers`: biotic.
3. The game's own category, if it names one: BIOTICS counts; TECH, COMBAT and GRENADES don't. The category is EBioCapMode
   (WEAPON 0, BIOTICS 1, TECH 2, COMBAT 3, GRENADES 4, ERROR 5), the same in all three games:
   - ME1: `SFXGame.BioPower.m_eDiscipline`, loaded by `BioPower.LoadDiscipline` from the 2DA `Powers_Powers` "Discipline"
     column.
   - ME2: `SFXGame.SFXPower.Discipline`.
   - ME3: `SFXGame.SFXPowerCustomAction.Discipline`.
4. Otherwise (WEAPON, ERROR, or unread) the mod's power-wheel table (`vr::power_wheel::FindPower` / `FindLe2Power`): biotic
   counts. This covers ME1 before its 2DA load, and ME2's ammo powers, which say WEAPON.
5. Otherwise: not biotic.

Census of the game data (offline, `tools/conversation-scan --power-census`, kept in scratch only):
- **ME1 biotics:** TK_Throw, TK_Lift, SD_Warp, SD_Singularity, KF_Barrier, KF_Stasis, plus their NPC variants.
- **ME2 biotics:** Barrier*, BioticCharge*, Crush (Slam), Pull*, Reave*, Shockwave*, Singularity*, StasisNew*, Throw*,
  Warp*, Lift_TwrMwA.
  - **SFXPower_Dominate is COMBAT on ME2** (an owner question; `extraPowers = dominate` makes it count).
- **ME3 biotics:** Barrier, BioticCharge, BioticFlare, DarkChannel, Dominate, Discharge, Pull, Reave, Shockwave,
  Singularity, Slam, Stasis, Throw, Warp, AriaLash, NyreenBubbleShield, LiftGrenade, BioticGrenade, and the biotic passives.
  - Unity is COMBAT.

`mevr bioticgod status` lists each of the player's powers with its game category, its table row and the verdict.

## 3. The fields (what each game's adapter reads and writes)

| | ME1 | ME2 | ME3 |
|---|---|---|---|
| Player's powers | `BioPawn.m_oBehavior` → `BioEpicPawnBehavior.m_powers` | `BioPawn.PowerManager` → `SFXPowerManager.Powers` (learned) | same (Rank > 0) |
| Cooldown timer | `BioPower.m_fCooldownRemaining` | the power's `SFXPower.OldPower` → `BioPower.m_fCooldownRemaining`, only with individual cooldowns (research/107) | `SFXPowerCustomActionBase.CurrentCooldownTime` (`BioPlayerInput.ActivatePower` refuses while > 0) |
| Weapon kind | `BioWeaponRanged.GetRangedWeaponType` (0 pistol, 1 shotgun, 2 rifle, 3 sniper), called once per weapon | IsA `SFXWeapon_HeavyPistol_Base`, `_Shotgun_Base`, `_AssaultRifle_Base`, `_SniperRifle_Base`, `_AutoPistol_Base` (SMG) | IsA `SFXWeapon_Pistol_Base`, `_Shotgun_Base`, `_AssaultRifle_Base`, `_SniperRifle_Base`, `_SMG_Base` |
| Aim error | `BioWeaponRanged.GetPlayerAimError` | `SFXWeapon.GetAimError` | `SFXWeapon.GetPlayerAimError` |
| Pellets | the weapon's `BioWeaponRanged.Stats` → `SFXWeaponStatsBase.PelletSpread` (FVector2D[]) | `SFXGameContent_Inventory.SFXWeapon_Shotgun.PelletSpread` (FirePellets) | `SFXWeapon_Shotgun_Base.PelletSpread` (PollLatentFire) |
| Barrier | `SFXGameContent_Powers.BioShieldEntrenchScript.m_fShieldMax`, set by its StartPhase(RELEASE) from the power's `m_ShieldBonus` and given by OnImpact; scaled in post handlers (ProcessEvent and CallFunction) on that StartPhase, when `BioPowerScript.m_oPower` is the player's own biotic power | `SFXGameContent_Powers.SFXPower_DefensiveShieldBase.ShieldValue` (float per rank) on the player's Barrier (ShieldBoost has the same base and is TECH: left out by the biotic test) | `SFXGameContent.SFXPowerCustomAction_DefensiveShield.DamageReduction.CurrentValue` on the player's Barrier (Fortification has the same base and is COMBAT); re-applied each tick, because `RecalculateAllPowerData` can rewrite it |

Content-package classes (SFXGameContent_Powers, SFXGameContent_Inventory, SFXGameContent) are looked up again at most once
every 10 s while they are missing. They have no ReflectCheck rows (the CheckLe2BioticCharge precedent). The SFXGame and Engine
fields do have rows (`engine/ReflectCheck.cpp`, "game/BioticGod").

## 4. The settings: `[BioticGod]` in `%LOCALAPPDATA%\MEVR\settings.ini`

The section is shared by the three games. It is re-read once a second, so a change applies without a restart. The status line
`biotic god: on 1, cooldownSpeed 4, ...` is logged once each time a value changes.

| Key | Default | Range | Meaning |
|---|---|---|---|
| `on` | 0 | 0, 1 | The mode itself. Also the menu's Controls > Combat > "I am a biotic god". |
| `cooldownSpeed` | 4 | 1..20 | How many times as fast the player's biotic cooldowns run. |
| `aimErrorScale` | 0 | 0..1 | The listed weapons' aim error is multiplied by this. |
| `pelletSpreadScale` | 0.5 | 0..1 | A shotgun's pellet offsets are multiplied by this (only when `shotgun` is in `weapons`). |
| `barrierScale` | 3 | 1..10 | Barrier's protection is multiplied by this. |
| `barrierReductionMax` | 0.9 | 0.15..0.95 | ME3: the most damage the scaled reduction may take away (the game's own value stays if it is higher). |
| `weapons` | pistol, shotgun | pistol, shotgun, rifle, sniper, smg, none | The kinds the aim error applies to. |
| `extraPowers` | (none) | power names | Count as biotic whatever the game says (name or class, any case). |
| `excludePowers` | (none) | power names | Never count. Exclude wins. |

Values are clamped. An unreadable value keeps its default.

## 5. The console

`mevr bioticgod` takes one of these:
- `status`: the mode, the held weapon and its kind, each effect's counts, and each power's verdict.
- `on` / `off`.
- `set <key> <value>`: any key above.
- `clear`.
- `help`.

`on`, `off` and `set` hold for this session over the settings file, so a test never edits the owner's file. `clear` drops
them. The snapshot carries the same state under `"mod"."bioticGod"`.

## 6. The code, and how to add an effect or a game

- `src/core/vr/BioticGod.hpp/.cpp` (engine-free, `tests/BioticGodTests.cpp`):
  - the settings (`Parse`, `Set`, `Describe`, `Help`) and the weapon list;
  - `CountsAsBiotic` and `CooldownStep`;
  - `BarrierValue` (Amount or Reduction);
  - `Ledger` (`Want`, `Restore`, `Forget`);
  - the `Effect` interface (`Name`, `Apply`, `Restore`, `Status`) and the `Runner`. On every tick with the mode on, the Runner
    calls Apply on each effect. When the mode goes off it calls Restore on each.
- `src/game/BioticGod.cpp`:
  - the adapters: `ForEachPower` per game, `KindOf` per game, and each effect's per-game field (in `#if MEVR_GAME_LEn`
    blocks);
  - the four effects: `CooldownEffect`, `AimEffect`, `PelletEffect` and `BarrierEffect`. The last two are `LedgerEffect`s,
    which write a float slot through the ledger and put it back on the same `ue3::Kept` object.
- Wiring:
  - `Mod.cpp`: TryStartup after `sequel_cooldowns::TryStartup`, so its aim handler runs after Sights'; Tick before the power
    wheel's tick; the script hook while the mode is on; Shutdown; the snapshot.
  - `ConsoleRequest.cpp`: the three games' dispatchers.
  - The menu: `assets/menu/main.rml`, `core/vr/MenuSettings.cpp` and `plugin/MainMenuSettings.cpp` write `[BioticGod] on`.
    The mod reads it, so no HostServices change is needed. The host needs a redeploy for the toggle to appear.

**To add a fifth effect:**
1. If it has a number, add a `NumberKey` to `kNumberKeys`: its key, range, default and description. Add its field to
   `Settings` and to the `Field()` table in `BioticGod.cpp`. Add tests.
2. Write a class in `game/BioticGod.cpp` that derives from `bg::Effect`, or from `LedgerEffect` for a float on an engine object.
   Apply finds the object and writes through `Write(object, slot, rule)`. `Slot(object, slot)` returns the float for each game
   (one `#if` row per game).
3. Add it to `gEffects`. Restore and Status come free.
4. Add a ReflectCheck row for any SFXGame/Engine field it reads, and a line in this note's tables.

**To add a game:** give `ForEachPower`, `KindOf`, the aim function, each effect's `Slot` and its object finder an `#elif`
block. The core does not change.

## 7. Coexisting with the other power systems

- **research/107 individual cooldowns:**
  - ME2's speed-up needs them on (the default `[PowerWheel] individualCooldowns = 1`). With shared cooldowns, the status says
    it waits and the shared timer is left alone.
  - ME3's bracket narrows SetSharedCooldown at cast time; the mode only shortens each power's own countdown afterwards.
- **ME1** has its own timers by nature.
- **BioticGestures' 0.6 s `cooldownS`** is the gesture's own debounce and is not touched.
- **The aim handler** is a CallFunction post handler on the same function as game/Sights' (registered after it, so it scales
  what Sights leaves; with ZoomedShots active on the sequels, Sights returns early and the mode still scales). It acts only
  when the call's weapon is the player's `Pawn.Weapon`.

## 8. Verify

Offline: `tools/build.ps1 -Tree build-trilogy -Test` and `-Tree build-mono -Test` (ctest includes `RunBioticGodTests`).

In the game, per game, off against on (`mevr bioticgod off|on`, `mevr bioticgod status`):
1. One biotic power cast twice: its full cooldown from cast to ready, off and on. Expect a quarter.
2. With a pistol, then a shotgun: `aim:` in the status. Expect a scaled count rising, the last `x -> 0`.
3. With a shotgun drawn: `pellets:`. Expect the last `x -> x/2`; the snapshot's PelletSpread values are halved, and back after
   `off`.
4. Barrier:
   - ME2 and ME3: `barrier:` (the last `x -> 3x`, ME3's capped at 0.9).
   - ME1: cast Barrier and look for `barrier: KF_Barrier's shield 400 -> 1200` in the log.
5. A squadmate's power cooldown (the squad wheel, or `mevr cooldowns status` on the sequels): unchanged.

### 8.1 Measured (2026-12-05, fake headset, build-trilogy, console only)

**ME2** (Freedom's Progress; a Vanguard via qa-combos, then an Adept):
- The biotic test:
  - Counted as biotic: the Adept's Warp, Throw, Singularity, Pull, Shockwave and Slam (discipline 1), and Barrier_Player.
  - Not counted: melee (COMBAT 3), FirstAid (TECH 2), and IncendiaryAmmo (discipline 0, table 2).
- Aim error, with a pistol: 3 shots, each 1.25 -> 0. The shotgun's shots were also scaled to 0. With the mode off, 0 calls
  were scaled.
- Pellets: 8 pellets, 16 values; the last -420 -> -210. Put back on switching to the pistol, and on `off`.
- Barrier: ShieldValue, 4 values; 0.75 -> 2.25. Restored on `off` (0 values held afterwards).
- Cooldown (Shockwave, 6 s), about 1 s after the cast:
  - Off: 5.03 s left.
  - On: 0.16 s left.
  - So it runs faster, but the reading is too coarse to confirm 4x exactly. The cast-to-reading time is not pinned (the cast's
    animation and the console's latency fall inside it), and the mod never writes the timer except through the step (its
    unit test is exact).
- With `mevr cooldowns off` (shared cooldowns), the timer was not sped up (5.05 s of 6 s), as designed.
- Squadmate: unmeasured. It is unchanged by construction, since only the player's power manager is iterated.

**ME3** (Biop_SPDish; an Adept via qa-combos):
- The biotic test: Throw, Pull, Singularity and Warp count (discipline 1); Unity (COMBAT 3) doesn't.
- Pellets (Katana): 8 pellets, 16 values; -128 -> -64. Put back on switching to the pistol (0 values held).
- Unmeasured:
  - Cooldown: no cast landed in this level. cooldowns.ps1 failed with the mode off as well, so the level, not the mode, is at
    fault.
  - Aim error: StartFire gave 0 aim calls.
  - Barrier: no Barrier on the class.

**ME1** (UNC20; a Soldier save with Throw and Barrier granted by qa-combos):
- The biotic test: TK_Throw and KF_Barrier count (discipline 1); TC_TakeDown, AT_Immunity and FT_Adrenaline (COMBAT 3), and
  MD_Heal and AR_ShieldBoost (TECH 2), don't.
- `m_eDiscipline` is filled at runtime, which answers the open question below.
- Unmeasured:
  - Cooldown and Barrier: the granted powers were not on the hand's wheel (roster: Biotics, Overkill, No power), so nothing
    was cast.
  - Aim error and pellets: 0 calls and 0 pellets with `mevr weapon pistol|shotgun`; the save's squad probably carries
    neither weapon.

## 9. Open questions

- **ME1 `Stats`:** the `pellets:` log names the object the shotgun fires with. Check in game whether it is an instance
  (`SFXWeaponStats_...`) or shared (a `Default__` object). A shared object would narrow the same make of shotgun in a
  squadmate's hands too.
- **ME1's `m_eDiscipline`:** filled at runtime (section 8.1). The table decides only where it reads 0.
- **ME2's per-name global cooldown:** `BioPower::GetCooldownRemaining` takes at least the world BioPowerManager's per-name
  global cooldown, which the mode does not speed. If an ME2 power isn't ready at a quarter of the time, that is the reason.
- **Owner questions:**
  - Should ME2's Dominate count?
  - Is ME3's capped reduction the right meaning of "3x Barrier"?
  - Should ME2 with shared cooldowns get the speed-up too?

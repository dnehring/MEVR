<!-- SPDX-License-Identifier: MIT -->
# 107: Individual power cooldowns on ME2 and ME3, as ME1 has them (2026-12-02, research and a plan)

The owner, 2026-12-02: ME2 and ME3 drop their shared power cooldown and "fully adopt the idea of individual cooldowns like Mass
Effect 1 has" (no lengthened or partial-lockout variant). Casting one power starts only that power's recharge, its own length as
the game computes it (rank, evolutions, research, ME3's weight); the others stay ready. The repo's rule (docs/trilogy-plan.md rule
18, docs/trilogy-design.md rule 3): the game stays the authority for cooldowns; the mod asks the game to act through its own logic
and keeps no writable second copy. So the question is the smallest change to the game's own logic.

**Answer in one paragraph.** Both games already carry a per-power cooldown path next to the shared one, chosen per power instance by
a bool named `UsesSharedCooldown`; their enemies, ME2's melee and ME3's grenades, ammo powers and Unity already recharge on their
own through it. **ME2**: the shared timer is two floats on the pawn's `SFXPowerManager`, and the choice is made *natively, at every
read and write*, by `SFXPower.UsesSharedCooldown`; clearing that bit on the player's power instances (and nothing else) makes each
power read and write its own legacy `BioPower` timer, which the engine already ticks for every pawn. **ME3**: every power keeps its
own `CurrentCooldownTime`; the "sharing" is one script function, `SFXPowerManager.SetSharedCooldown`, copying the cast power's
cooldown into every power whose `UsesSharedCooldown` is set; bracketing that one call (the other powers' bits cleared for the call
only, ZoomedShots' pattern) leaves the game writing the caller alone, and every other reader of the bit (Cloak's break-stealth rule,
Adrenaline Rush's evolution, the squad AI, the HUD) unchanged. Neither change writes a cooldown value, a save or a package.

Sections: 1 method; 2 ME2; 3 ME3; 4 what the mod reads today; 5 candidates ranked; 6 the implementation, numbered; 7 the test
plan; 8 risks and owner questions; 9 the [verify] list; 10 what was built (2026-12-02) and where it differs from section 6.

**The owner's answer on the squad (2026-12-02): "You have to get the individual cooldowns" = Shepard only.** So question 8.1 is
closed: no squad setting and no squad code (section 6's step 2 and the squad parts of steps 6, 7 and 10 were not built); the
squad keeps the game's shared cooldown.

## 1. Method and sources (2026-12-02, no game run)

- Script, decompiled from the installed packages with `tools/conversation-scan --script grep:Cooldown` (built privately into
  `scratch/cooldowns107/scanner`, the skill `game-data-census`): LE2 `SFXGame.pcc` (65 of 5,865 functions hold "Cooldown") and every
  LE2 package named `*Power*` (6 of 314); LE3 `SFXGame.pcc` (72 of 9,227) and every LE3 `SFXPower*` package, base and DLC (167 of
  3,324). Raw output stays in `scratch/cooldowns107/` (gitignored): it is game code; this note names functions and quotes none.
- Class layouts: LExSDKv2's headers (`external/LExSDKv2/Src/LESDK/LE2|LE3/SFXGame_classes.hpp`), used only as a reference here.
- Defaults: the existing power census (`scratch/power-census/le2.jsonl`, `le3.jsonl`, research/86) for which classes override
  `UsesSharedCooldown`, and `tools/power-census.py show` for ME3's `CooldownTime`; LE2's `Coalesced_INT.bin` read for
  `[SFXGame.SFXGameConfig]`.
- Native code: the LE2 and LE3 Ghidra projects (`tools/ghidra/decompile.ps1 -Game LE2|LE3`, skill `native-code`), the natives dumps
  (`%LOCALAPPDATA%\MEVR\dump\natives-LE2-60AEEFA5.csv`), vtables found from each class's registration (its UTF-16 class name ->
  the static-class function -> the internal constructor that stores the vtable), and byte scans of the spliced exes for every test
  of a flag bit (`test byte ptr [reg+disp32], imm`) and every virtual call through a slot. RVAs are for 2.0.0.48602 (LE2 timestamp
  0x60AEEFA5, LE3 0x60AEF0C4). A byte scan's "no other reader" is strong evidence, not proof.

## 2. ME2 (LE2): where the shared timer lives

### 2.1 The objects

| What | Class.field (LE2 offset) | Notes |
|---|---|---|
| The shared timer | `SFXGame.SFXPowerManager.m_fSharedCooldownRemaining` (0x90), `m_fSharedCooldownTotal` (0x94) | transient floats on each pawn's manager (`BioPawn.PowerManager`, 0x90C); script sees them only through the natives `Get/SetSharedCooldownRemaining`, `Get/SetSharedCooldownTotal` |
| The switch | `SFXGame.SFXPower.UsesSharedCooldown` (bitfield at 0x1A4, mask 0x1) | class default **true** on `SFXPower`; **false** on 31 classes: every enemy `SFXPower_*_NPC`, the Collector/Colossus/Husk/mech/Thresher/Vorcha/robot powers, `SFXPower_KasumiAssassinate`, `SFXPower_Lift_TwrMwA`, `SFXPower_RiotShield`, and the player's `SFXPower_PlayerMelee` (power census). Not saved, not config: an instance gets its class default when the power is added |
| Each power's own timer | `SFXGame.BioPower.m_fCooldownRemaining` (0xA4), `m_fTotalCooldownTime` (0xA0) | ME1's power object, kept by ME2 as the "old" half of every power: `SFXPower.OldPower` (0x160) <-> `BioPower.NewPower` (0x98); the pawn's `BioPawnBehavior.m_powers` (0x150) lists them; `BioPower.m_bFakePower` (0xAC bit 1) answers 0 |
| The length's inputs | `SFXPower.CooldownTime` (FVector2D at 0x118, scaled by rank), `SFXPower.DynamicCooldownBonus` (0x17C, from `SFXGameEffect_PowerCooldownModifier` via `SFXPower.RecalculateCooldownBonus`), research (`SFXBonusList.RchBioticCooldownCache` / `RchTechCooldownCache`), `SFXDifficulty.SquadPowerCooldownMultiplier` | base lengths (`CooldownTime` X at rank 1): Throw 3 s, Pull 3, Singularity 4.5, Cryo Blast 4.5, Warp 6, Shockwave 6, Overload 6, Incinerate 6, AI Hacking 6, Cloak 6, Concussive Shot 6, Adrenaline Rush 5, Combat Drone 3, Tech Armor (`PowerArmor`) 12 |

### 2.2 The native routing (all decided by `UsesSharedCooldown` at the moment of each call)

`BioPower`'s vtable is at RVA 0x1285790; `SFXPower`'s at 0x13B81A8; `SFXPowerManager`'s at 0x13B84E0.

| Native (LE2 RVA) | What it does |
|---|---|
| `BioPower::GetCooldownRemaining` (slot 0x3E0, 0xAD7D20; exec `UBioPower::execGetCooldownRemaining` 0xB42DB0) | 0 for a fake power; else its own `m_fCooldownRemaining`, **or the owner's manager's shared remaining if `NewPower.UsesSharedCooldown`**; then at least the world `BioPowerManager`'s per-name global cooldown (ME1's AI throttle) |
| `BioPower::SetCooldownRemaining` (slot 0x3E8, 0xAE1040) | to the manager's `SetSharedCooldownRemaining` if `NewPower.UsesSharedCooldown`, else its own field |
| `BioPower::GetTotalCooldownTime` (slot 0x3F0, 0xAD9B40) | the manager's shared total if shared; else its own `m_fTotalCooldownTime`, or when that is 0 `NewPower.GetScaledValue(CooldownTime, rank)` |
| `BioPower::SetTotalCooldownTime` (slot 0x3F8, 0xAE1560) | shared -> the manager's total; else its own field |
| `SFXPower::GetCooldownRemaining` (slot 0x2E8, 0xBA55B0; exec 0xB2B3C0) | forwards to `OldPower`'s `GetCooldownRemaining` (above) |
| `SFXPower::GetTotalCooldownTime` (slot 0x2F0, 0xBA72C0; exec 0x4D2CF0) | shared -> the manager's total; **else the unadjusted `GetScaledValue(CooldownTime, rank)`** (not `OldPower`'s adjusted total: see 4.2) |
| `BioPower::GetCooldownTime` (slot 0x310, 0xAD7F10) | `NewPower.GetScaledValue(CooldownTime, rank)` |
| `SFXPowerManager::Tick` (slot 0x2E8, 0xBAF5A0) | counts the shared remaining down, fires `OnSharedCooldownFinished` (script: tells an `SFXAI_Core` controller) at zero, then calls each `SFXPower`'s tick (which only counts `TimeUntilNextUse`) |
| `BioPawnBehavior` per-power tick (vtable slot 0x468, 0xA40C80, called from the behaviour's tick 0xAAB080 -> 0xA40AE0) | every tick, unless a world flag holds it, each `BioPower` in `m_powers` gets `BioPower::Tick` (slot 0x400, 0xAE2460): **its own `m_fCooldownRemaining` counted down to 0**. Every pawn with a behaviour, the player included |

**The start of a cooldown** is native, in `BioActivePower` (the object every ME2 cast runs through, the mod's included: research/55
section 2's `SetCurrentPower` + `AcquireActive(BioActivePower)`): the function at LE2 RVA 0x9B41C0 (call it
`BioActivePower::StartCooldown_guess`; its one caller is 0x9B2640). Unless the cast was cancelled (then it writes 0), it takes the
power's `GetCooldownTime`, lets the power script's `AdjustCooldown` event scale it (`BioPowerScript.AdjustCooldown`: research bonus
and `DynamicCooldownBonus`, party members only), multiplies by a value read from the caster (pointer at +0x180, value at +0x80
[verify] what it is) and by the power's `GetDifficultyCooldownMultiplier` event (`SFXDifficulty.GetCooldownMultiplier`:
`SquadPowerCooldownMultiplier` for the player and henchmen), then calls `SetCooldownRemaining(f)` and `SetTotalCooldownTime(f)` on the
`BioPower`, and sets `NewPower.TimeUntilNextUse = DelayBetweenUses` if that is positive. So **the shared length is already the cast
power's own length**; the routing in 2.2 decides only whether it lands on the manager (everyone reads it) or on the power's own field.

### 2.3 Who reads it

- **The player's casts.** The mod's push and gestures refuse on `Power.cooldown` (`SFXPower.GetCooldownRemaining`, per power);
  the game's own `BioEpicPawnBehavior.SetCurrentPower` (native) answers the remaining too [verify that it refuses].
- **The AI.** `SFXAI_Core.CanUsePower` and `SFXAI_Core.UsingPower.CanStartPower`, `SFXAI_Henchman.InstantUsePower` (a squad order):
  `SFXPower.GetCooldownRemaining() > 0` per power. `SFXAI_Henchman.ArePowersCoolingDown`, `BioPlayerController.
  GetHenchmanAttackOrderPower` and `SFXAI_Henchman.NotifySharedCooldownFinished` (which starts the henchman's `PowerUseDelay`) read
  **the manager's shared timer** directly.
- **The game's UI.** `SFXSFHandler_PowerWheel.SetStatusAndPowerText` writes "Recharging" under a squadmate on the game's power wheel
  from the manager's shared remaining. Two native HUD routines (LE2 0xBDDA10 and 0xBDE130, a per-pawn HUD value that also carries
  health and shields) read the manager's shared remaining / shared total as one fraction [verify which HUD element: probably the
  squad portraits' power ring]. The game's power-wheel and HUD icon natives (`SFXSFHandler_PowerWheel::execSetPowerIconState` ...)
  were not traced [verify].
- **Kismet and design scripts.** `BioSeqAct_SetPowerCooldown.Activated`, `BioPowerScriptDesign.ClearAllPowerCooldowns` and
  `IncreaseAllPowerCooldowns`, Kasumi's and `BioNeuralShockScript`'s `DisablePowers`, `SFXPlayerController.NotifyBump` (the storm's
  melee): all through `BioPower.Get/SetCooldownRemaining`, so they follow the routing (per power once the bit is clear).
- **Squadmates** share the mechanism on their own managers: one shared timer per henchman.
- **Byte scan:** the only natives testing `0x1A4 & 1` are the four `BioPower` routers above, `SFXPower::GetTotalCooldownTime`, and
  one unrelated 4 KB float routine at 0x7B6460 [verify it is unrelated]. No other native reads the bit.

### 2.4 A red herring: `SFXGameConfig.UseSharedPowerCooldown`

LE2's Coalesced has `[SFXGame.SFXGameConfig] UseSharedPowerCooldown=TRUE` (`SFXGameConfig`, bitfield 0xE4 mask 0x8, config). Its only
reader is the script `BioPowerScript.EndPhase` (at the release phase): if set, `GetPowerCooldown` looks the power's `m_nmPower` up in a
switch of ME1-era names (`TK_Throw`, `SD_Warp`, `KF_Barrier`, `TECH_Overload`, `HENCH_*` ...) and, on a match, `SetPowerCooldowns`
writes that length into every `BioPower` of the behaviour except `Rifle_Butt`, `Pistol_Whip`, `MD_SquadHeal`. None of those names
occurs anywhere in ME2's power data (power census: 0 hits each), so for every ME2 power the switch returns false and the path does
nothing [verify in the test: section 7, step L2.4]. No native test of the config bit was found. **Turning this config off is not the
change**; it is the fallback if the test shows the legacy path writing every power (then clear it too, at runtime, on the game's
`SFXGame.gameconfig` object).

## 3. ME3 (LE3): where the shared timer lives

### 3.1 The objects

| What | Class.field (LE3 offset) | Notes |
|---|---|---|
| Each power's timer | `SFXGame.SFXPowerCustomActionBase.CurrentCooldownTime` (0x498), `TotalCooldownTime` (0x49C) | per instance; what the mod already reads (`game/Le3Powers.hpp`) |
| The switch | `SFXPowerCustomActionBase.UsesSharedCooldown` (bitfield at 0x4DC, mask 0x40) | default **true** on `SFXPowerCustomAction`; **false** on 19 classes, among them the player's `SFXPowerCustomAction_GrenadeBase` (every grenade), `SFXPowerCustomAction_AmmoPower` (every ammo power), `SFXPowerCustomAction_Unity`, `_Discharge`, `_MIRVGrenade`, and enemy/clone/turret/drone powers. Not saved (`FPowerSaveRecord` holds only evolutions, name, class, rank, wheel index) |
| The forced lock | `SFXPowerCustomActionBase.bForcedCooldown` (0x4DC mask 0x80, transient) | multiplayer's collector HUD (`SetForcedCooldown`); unused in the campaign |
| Off switches | `SFXGame.SFXPowerManager.SharedCooldownDisabled` (0x108 mask 0x1), `CooldownMethod` (int, 0xF8) | `SharedCooldownDisabled` makes `SetSharedCooldown` return at once: **no cooldown at all** for shared powers (Adrenaline Rush's evolution 5 sets it during the rush). `CooldownMethod`: no script reader [verify natives] |
| The length | `GetPowerCooldown()` = `CooldownTime.CurrentValue` (player) or `HenchmanCooldownTime.CurrentValue` (a henchman), `FPowerData` at 0x110 / 0x144 | `CurrentValue` already holds rank, evolutions and every `ApplyBonus('CooldownTime')`: **the weight** (`SFXPawn_Player.UpdateWeaponEncumbrance` -> `GetWeaponEncumbranceCooldown` -> `ApplyWeaponEncumbrance` -> `SFXPowerManager.ApplyPowerBonus('CooldownTime', CurrentWeaponEncumbrance)` on every power), passives (e.g. `SFXPowerCustomAction_AdeptPassive.OnBioticCombo`'s combo bonus), `SFXPowerCustomActionBase.RecalculateAllPowerData` |
| The tick rate | `SFXModule_GameEffectManager.GlobalCooldownBonus.Value` (`SFXGameEffect_GlobalCooldownBonus`) | multiplies every power's count-down |

Base `CooldownTime.BaseValue` (rank 1, before weight): Throw 4 s, Pull 4, Singularity 4.5, Warp 8, Shockwave 8, Stasis 12, Overload 8,
Incinerate 8, Tech Armor 6, Cloak 10, Barrier 10, Adrenaline Rush 10, Concussive Shot 5 (formula `DivideByBonusSum`).

### 3.2 The flow (all script, in `SFXGame.pcc` unless named)

1. `BioPlayerInput.ActivatePower` refuses a power whose own `CurrentCooldownTime > 0` (per power), then starts its custom action.
2. `SFXPowerCustomAction.ReleasePower` calls `StartPowerCooldown` first, then the release, then `SFXPowerManager.PowerReleased(Self)`
   (which runs the registered `OnPowerReleased` callbacks: Cloak's, Adrenaline Rush's, the Sentinel passive's).
3. `SFXPowerCustomAction.StartPowerCooldown`: nothing when the cheat manager turned cooldowns off; else `fCooldown =
   GetPowerCooldown()`; **if `UsesSharedCooldown`: `m_oPawn.PowerManager.SetSharedCooldown(fCooldown)`; else its own
   `CurrentCooldownTime = TotalCooldownTime = fCooldown`** (the path grenades, ammo powers and Unity take today).
4. `SFXPowerManager.SetSharedCooldown(fCooldown)`: returns if `SharedCooldownDisabled`; else for every power in `Powers` with
   `UsesSharedCooldown` (and not forced, or a longer value) sets `CurrentCooldownTime = TotalCooldownTime = fCooldown`. **This loop is
   the whole of ME3's sharing.**
5. `SFXPowerCustomAction.TickCustomAction` (every power instance, every tick: vanilla's shared cooldowns expire on every power, so
   every instance is ticked) counts its own `CurrentCooldownTime` down by `delta x GlobalCooldownBonus`; at zero a henchman's
   controller gets `SFXAI_Henchman.PowerCooldownFinished` (starts its `PowerUseDelay`).

### 3.3 The powers that start their cooldown another way

| Class (package) | What it does |
|---|---|
| `_TechArmor` (`SFXPower_TechArmor`), `_Barrier`, `_Cloak`, `_NyreenBubbleShield` (DLC EXP_Pack002) | `StartPowerCooldown` empty; the cooldown starts later by a **direct** `PowerManager.SetSharedCooldown(...)`: Tech Armor in `OnShieldExplode` (`GetPowerCooldown()`), Barrier in `DoBlast`, Cloak in `OnCloakEnded` (`FMax(MinimumCloakCooldown, cooldown x time cloaked / duration)`), Nyreen's in `TurnOffBubble` |
| `_Fortification`, `_GethShieldBoost` (Defense Matrix) | `RemoveArmor` calls `SetSharedCooldown(GetPowerCooldown())` |
| `_Marksman`, `_AdrenalineRush` | while the effect lasts, `StartPowerCooldown` calls `SetSharedCooldown(1000.0)` (every shared power locked); `OnEffectEnded` sets `bEffectEnded` and calls the base `StartPowerCooldown`. Adrenaline Rush with evolution 5 instead sets `SharedCooldownDisabled = TRUE` for the rush, registers `OnPowerReleased` and resets every offensive shared power (`SetOffensivePowerCooldowns(0.0)`: a direct field write on `UsesSharedCooldown` instant/projectile powers) |
| `_BioticCharge`, `_Stasis` (also in `SFXPower_Singularity`), `_AriaLash` (DLC) | a chance of no cooldown (an evolution), else the base `StartPowerCooldown` |
| `_SentinelPassive.OnPowerReleased` | a chance (evolution) of `SetSharedCooldown(0.0)`: every shared power ready |
| `_Throw.OnImpact` | evolution 3: `SetSharedCooldown(0.0)` |
| `_Cloak.OnPowerReleased` | releasing any other power with `UsesSharedCooldown` breaks the stealth (evolution 4: the first one doesn't) |
| `BioPlayerController.SetFakePermaCooldown`, `RestoreHenchmenPowers`, `SFXPlayerController.ClientSetSharedCooldown` | exec/debug, the squad's reset on recruitment, a multiplayer RPC: not a power calling |

### 3.4 Who reads it

- The player: `ActivatePower` and `SFXPowerCustomAction.CanUsePower` (per power). The mod: `le3_powers::State` (per power).
- The AI: `CanUsePower` (per power), `BioPlayerController.GetHenchmanAttackOrderPower` (per power), `SFXAI_Henchman.ArePowersCoolingDown`
  (any `UsesSharedCooldown` power with time left), `SFXPowerManager.GetSharedCooldown` (the first shared power's time).
- The UI: `SFXSFHandler_PowerWheel.SetStatusAndPowerText` ("Recharging" under a squadmate: any shared power cooling);
  `SFXGUIValue_PowerIcon` / `SFXGUIValue_HUDPowerIcon` cooldown natives (per icon; grenades and ammo powers already show their own
  timers in vanilla [verify the class powers' icons do too]); one native HUD routine (LE3 0xC51AF0, from a tick at 0xC57AF0) reads,
  per pawn, **the first `UsesSharedCooldown` power's** Current/Total as one fraction, next to health and shields [verify which
  element]. The byte scan found no other native test of `0x4DC & 0x40`.
- Squadmates share the mechanism on their own managers (`HenchmanCooldownTime`).

## 4. What the mod reads today

### 4.1 Fields and functions

| Game | Where | Reads |
|---|---|---|
| ME1 | `game/PowerWheel.cpp` `gCooldownRemaining`, `gTotalCooldown`; `game/SquadContext.cpp` | `SFXGame.BioPower.m_fCooldownRemaining`, `m_fTotalCooldownTime` (individual by nature) |
| ME2 | `game/SequelPowers.hpp` `cooldownRemaining`, `cooldownTotal`, `Seconds()`; `game/PowerWheel.cpp` `Le2Power` (`p.cooldown = remaining / total`, `p.cooldownS`); `game/Le2Squad.hpp` `Powers` (`powerCooldown`) | `SFXGame.SFXPower.GetCooldownRemaining`, `SFXGame.SFXPower.GetTotalCooldownTime` (ReflectCheck has `GetCooldownRemaining` only) |
| ME3 | `game/Le3Powers.hpp` `remaining`, `total`, `State()`; `game/PowerWheel.cpp` `Le3Power` | `SFXPowerCustomActionBase.CurrentCooldownTime`, `TotalCooldownTime` (ReflectCheck rows exist) |

Consumers of `Power.cooldown` / `cooldownS`: the wheel's tiles, the lock's ready marker, gesture refusals ("Cooling down N%"),
the biotic hand's glow and wrist ring (`bio::LookInput.look.shared = true` on LE2/LE3, `PowerWheel.cpp` around line 2444: one
ring for all), the arm's badges (`ArmMetersNow`: already one band per gesture power, its comment pointing here), the squad power
wheel (`SquadPowerWheel.cpp`, tiles' `cooling N%`), voice orders' readiness (`Le2Squad.hpp`). Docs: docs/systems/powers.md (the
arm overlay, "on ME2/ME3 every badge counts down together"), research/88 section 16, research/106.

### 4.2 One ME2 read must change with the bit

With `UsesSharedCooldown` clear, `SFXPower.GetCooldownRemaining` returns the `OldPower`'s own remaining (the adjusted length), but
`SFXPower.GetTotalCooldownTime` returns the **unadjusted** base (`GetScaledValue(CooldownTime, rank)`), not the `OldPower`'s stored
total. With research upgrades or a difficulty multiplier other than 1 the fraction `remaining / total` would start below or above 1.
Read the total from the `OldPower` instead: `SFXGame.SFXPower.OldPower` (0x160) then `SFXGame.BioPower.GetTotalCooldownTime` (its own
`m_fTotalCooldownTime`, the value the cast stored). The game's own HUD may show the same mismatch [verify].

## 5. Candidates, ranked

### ME2

1. **Clear `SFXPower.UsesSharedCooldown` on the player's power instances (recommended).** What: `FieldRef{"SFXGame.SFXPower",
   "UsesSharedCooldown"}.WriteBool(power, false)` for each `SFXPower` on the player pawn's `PowerManager.Powers` and each evolved
   instance (`SFXPowerManager.HasPowerBeenEvolved`), re-applied whenever an instance is new (level and save loads recreate them with
   the class default; an evolution adds one). Thread: the game thread, in the power wheel's tick, outside any script call. Effect:
   every native path in 2.2 routes that power to its own `BioPower` timer, which the native cast start already fills with the power's
   own adjusted length and the behaviour's per-power tick already counts down; nothing else in the game changes. What can go wrong:
   the HUD routines that read the manager's shared timer (2.3) show the player's meter empty [verify]; `SFXPower.GetTotalCooldownTime`
   gives an unadjusted total (4.2); an in-flight shared cooldown at the moment of the switch is dropped (one free cast after a load);
   the legacy `EndPhase` path (2.4) if it is not dead. Saves: nothing is saved; removing the mod restores the game on the next load.
   AI and enemies: untouched (their managers aren't written). Squad: untouched unless the squad setting (8) is on.
2. Set `SFXGameConfig.UseSharedPowerCooldown` false (Coalesced or runtime). Rejected: it gates only the dead script path of 2.4;
   the native routing ignores it. Kept as the fallback in 2.4.
3. Hook the cast start (0x9B41C0) or the `BioPower` setters natively to redirect. Rejected: a raw address and a hook for what one
   bit already selects.
4. Keep our own per-power timers and write the manager's shared timer to the shortest. Rejected: a writable second copy (rule 18).

### ME3

1. **Bracket `SFXGame.SFXPowerManager.SetSharedCooldown`: for that call only, clear `UsesSharedCooldown` on every other power of the
   player's manager, so the game's own loop writes the calling power alone; restore the bits in the bracket's `__finally`
   (recommended).** The calling power is the script frame's Object (the power whose `StartPowerCooldown`, `OnShieldExplode`,
   `OnCloakEnded`, `DoBlast`, `RemoveArmor`, `TurnOffBubble` is running). A reset (`SetSharedCooldown(0.0)`: the Sentinel passive's
   and Throw's evolutions) keeps resetting every power as the game means (6.5). Thread: the game thread, inside the script call.
   What can go wrong: a caller that isn't the power whose cooldown starts (none found; a non-power caller passes through unchanged);
   a reset taken for a start or the reverse (6.5's rule, tested in 7); the native HUD value reading "the first shared power" now
   shows that one power's own timer [verify]. Everything else that reads the bit sees the game's own value between calls:
   Cloak's break-stealth rule, Adrenaline Rush's evolution 5, the squad's AI and "Recharging", `GetSharedCooldown`. Saves: nothing.
2. Clear `UsesSharedCooldown` for good on the player's powers (as ME2) plus a bracket that sets the caller's bit for its own direct
   `SetSharedCooldown` calls. Rejected: casting no longer breaks Cloak (an exploit: `Cloak.OnPowerReleased` tests the bit), Adrenaline
   Rush's evolution 5 no longer resets the offensive powers (`SetOffensivePowerCooldowns` filters on the bit), the native HUD value
   finds no shared power.
3. Snapshot every power's Current/Total before `SetSharedCooldown` and write the others back after. Rejected: the mod writing cooldown
   values (rule 18), and the values are copies.
4. `SharedCooldownDisabled = true`. Rejected: no cooldown at all for shared powers.
5. Bracket `StartPowerCooldown` and each sustained power's function separately. Rejected: a list of classes, DLC ones included, to
   keep in step; the one manager function covers them all.

## 6. The implementation, numbered (for the lane that builds it)

Rules that apply: shared core plus per-game adapter (CLAUDE.md "One trilogy"), every resolved name gets a `engine/ReflectCheck` row, a
failed lookup stands the feature down with one log line, `ue3::Kept` for an object written later, `write_journal` for engine writes
(`FieldRef::WriteBool` journals itself), new files with their SPDX line, scripts/handlers on the game thread only.

### 6.1 Settings (docs/systems/settings-file.md rules)

1. `[PowerWheel] individualCooldowns = 1` (default on: the owner's decision; LE2 and LE3 read it, LE1 ignores it: its cooldowns are
   individual by nature). Add it to the settings text block in `game/PowerWheel.cpp` (the commented defaults around lines 150-240)
   with one line of explanation, read it where `[PowerWheel]` is parsed, and list it in docs/systems/powers.md.
2. `[PowerWheel] squadIndividualCooldowns = 0` until the owner answers question 8.1 (the squad's powers recharge as their game made
   them). Same place.

### 6.2 The shared core (offline-testable)

3. New `src/core/vr/CooldownSharing.hpp` (MIT, header-only, no engine types): `struct Member { void const* power; bool shared; };`
   and `std::size_t Narrow(std::span<Member const> powers, void const* caller, bool callerShared, bool managerDisabled,
   std::span<void const*> outClear)`: returns the powers to clear for one `SetSharedCooldown` call (every other member with `shared`,
   none when the caller isn't a member, isn't shared, or the manager is disabled). Also `bool IsReset(float callerAfter)`:
   `callerAfter <= 0`.
4. Unit tests in `tests/` (a new `tests/CooldownSharingTests.cpp`, registered as the other test files are; stage `tests/Main.cpp` by
   hunk, peers edit it): caller among 5 shared -> 4 cleared; caller not a member -> 0; caller not shared (a grenade) -> 0; disabled
   manager -> 0; a list longer than the roster cap refused (`sequel_powers::kMaxPowers`: 64 on LE2, 128 on LE3).

### 6.3 The game module

5. New `src/game/SequelCooldowns.hpp/.cpp` (MIT), namespace `mevr::game::sequel_cooldowns`, compiled for LE2 and LE3 (`#if
   defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)`; add it to the sequels' source lists in CMake only once it compiles, memory
   "Shared checkout history"). API: `bool TryStartup()` (before the CallFunction hook), `void Tick(ue3::Object* playerPawn)` (game
   thread), `bool Individual()`, `std::string Console(std::string_view)`.
6. **LE2 adapter** (`Tick`): with `individualCooldowns` on, `sequel_powers::ForEach(pawn, ...)` gives the evolved instance; also walk
   the raw `PowerManager.Powers` list so the base instance is cleared too. For each live `SFXPower` whose `UsesSharedCooldown` reads
   true: `WriteBool(power, false)`, remember it in a small list of `ue3::Kept` (dedupe by pointer, cap 128), log once per instance
   `cooldowns: <PowerName> recharges on its own (SFXPower.UsesSharedCooldown cleared)`. With the setting off (or `mevr cooldowns off`):
   write true back on each remembered instance that is still alive (`Kept::Live()`), clear the list. Cost: one bool read per power per
   tick; do it every tick (a new instance is cleared before the player can cast it). With `squadIndividualCooldowns` on, the same for
   each squad member's manager (the squad's pawns from `le2_squad::playerSquad` / `squadMembers`, `game/Le2Squad.hpp`).
7. **LE2 read fix** (`game/PowerWheel.cpp` `Le2Power`, and `Le2Squad.hpp` if the squad is on): when `sequel_cooldowns::Individual()`,
   take the total from the `OldPower`: new `FieldRef{"SFXGame.SFXPower", "OldPower", ue3::kEveryGame}` and `FunctionRef
   {"SFXGame.BioPower.GetTotalCooldownTime", ue3::kEveryGame}` (put them in `game/SequelPowers.hpp` next to `cooldownTotal`, with a
   `TotalSeconds(power)` helper); fall back to `cooldownTotal` when `OldPower` is null.
8. **LE3: extend the CallFunction bracket with the caller** (`src/engine/CallFunction.hpp/.cpp`): add `ue3::Object*
   ScopedCallerObject();`, valid only inside a `ScopedCall::Enter`. In `ScopedCallFunction`, set a `thread_local FFrame*
   tScopedStack = stack` before the `invocation.Begin` loop and null it after; the accessor returns `ReadObject(tScopedStack)` (the
   existing SEH-guarded read of `adapter::kFrame.object`). Document it next to `AnswerCallerObject`. Nothing else in the hook changes.
9. **LE3 adapter** (`TryStartup`, called from `src/mod/Mod.cpp` next to `game::power_wheel::TryStartup()`, i.e. before
   `engine::call_function::Install`): resolve `FunctionRef{"SFXGame.SFXPowerManager.SetSharedCooldown"}`, `FieldRef
   {"SFXGame.SFXPowerCustomActionBase", "UsesSharedCooldown"}` (check `Kind::Bool` and a nonzero `boolMask`, as `ZoomedShots` does),
   `FieldRef{"SFXGame.SFXPowerManager", "MyPawn"}`, `FieldRef{"SFXGame.SFXPowerManager", "SharedCooldownDisabled"}`, the existing
   `le3_powers::powers`, `le3_powers::powerClass`, `le3_powers::remaining`; any missing -> log `cooldowns: ... not found: ME3's powers
   keep their shared cooldown` and return false. Register `AddScopedHandler(fn, &Enter, &Leave)` and `AddPostHandler(fn, &After)`.
10. `Enter(manager, fn)`: return 0 (the game's own call) unless: `individualCooldowns` on; `ScopedCallerObject()` is alive and
    `IsA(le3_powers::powerClass)`; `MyPawn` of the manager is the player pawn (`player::BioPawn(player::Controller())`), or a squad
    member with `squadIndividualCooldowns` on; `SharedCooldownDisabled` reads false; the caller's `UsesSharedCooldown` reads true; the
    caller is in the manager's `Powers` (at most 128). Then `core::CooldownSharing::Narrow` picks the others; for each, clear the bit
    with a raw word write as `ZoomedShots::Enter` does (`*word &= ~mask`, `write_journal::Wrote("SequelCooldowns.UsesSharedCooldown
    (one call)", word, 4)`), keeping the object pointers in a static `std::array<ue3::Object*, 128>` and a count; remember the caller
    and the manager; return 1.
11. `After(manager, fn, result)` (post handler: runs after the game's loop, still inside the bracket): if a bracket is open and
    `CooldownSharing::IsReset(caller.CurrentCooldownTime)`, the call was a reset: set the cleared bits back now (and mark the bracket
    closed), then call the game's own `SetSharedCooldown(0.0)` on the manager through `ue3::runtime::Call` with `ue3::Params`
    (`fCooldown` = 0): every shared power resets as the game means. The nested call goes through ProcessEvent, not CallFunction, so
    the bracket doesn't see it. Count resets.
12. `Leave(manager, fn, token) noexcept`: if the bracket is still open, `*word |= mask` on each remembered object that
    `ue3::runtime::IsAlive`, clear the list. No logging, no allocation (the CallScope contract). Count narrowed calls and pass-throughs
    for the console.
13. `game/PowerWheel.cpp`: `look.shared = !sequel_cooldowns::Individual();` (line ~2444) so the wrist ring and the "ready again" tick
    and log are per gesture; call `sequel_cooldowns::Tick(pawn)` from `power_wheel::Tick` (LE2; harmless no-op on LE3). Re-read the
    `ArmMetersNow` comment (already per power). `SquadPowerWheel.cpp` needs nothing (it shows what the powers report).
14. Console: `mevr cooldowns [status|on|off]` in `game/ConsoleRequest.cpp` (as `zoomshots`): `status` prints per power `name, shared
    bit, remaining s, total s` (LE2 also the `OldPower`'s two fields and the manager's shared remaining; LE3 the bracket's counters:
    calls, narrowed, resets, passed through, and the last caller's name); `on`/`off` override the setting for the session.
15. ReflectCheck rows (`src/engine/ReflectCheck.cpp`): LE2 (in the sequel section next to the existing `SFXPower` rows, line ~2944):
    `CheckField("SFXGame.SFXPower", "UsesSharedCooldown", SDK_BOOL(USFXPower, UsesSharedCooldown))`, `CheckField("SFXGame.SFXPower",
    "OldPower", SDK_FIELD(USFXPower, OldPower))`, `CheckFunction("SFXGame.SFXPower.GetTotalCooldownTime")`,
    `CheckFunction("SFXGame.BioPower.GetTotalCooldownTime")`, `CheckFunction("SFXGame.SFXPowerManager.HasPowerBeenEvolved")` (exists).
    LE3 (next to line ~4182): `CheckField("SFXGame.SFXPowerCustomActionBase", "UsesSharedCooldown", SDK_BOOL(USFXPowerCustomActionBase,
    UsesSharedCooldown))`, `CheckField("SFXGame.SFXPowerManager", "MyPawn", SDK_FIELD(USFXPowerManager, MyPawn))`,
    `CheckField("SFXGame.SFXPowerManager", "SharedCooldownDisabled", SDK_BOOL(USFXPowerManager, SharedCooldownDisabled))`,
    `CheckFunction("SFXGame.SFXPowerManager.SetSharedCooldown")`, `PARAM(USFXPowerManager_execSetSharedCooldown_Parms,
    "SFXGame.SFXPowerManager.SetSharedCooldown", fCooldown)`, `PARMS(...)`.
16. Docs in the same landing: docs/systems/powers.md (the cooldowns paragraph, the arm overlay's "count down together" sentence,
    the settings), docs/trilogy-plan.md T44 (and its row's state), docs/trilogy-parity-ledger.md G29 (`tools/parity-ledger.py --write`
    if a seam or gate changed), research/88 section 16 and research/106 pointing here, `notes/headset-checklist.md` (the feel of
    individual cooldowns in combat, one line per game).
17. Build `tools/build.ps1 -Tree build-trilogy -Test` and `-Tree build-mono`; `python tools/check-spdx.py`.

## 7. The test plan (fake headset, scripted; skills `sequel-run`, `qa-combinations`)

Caps for every run (memory "Cap every game run"): `run-lock.ps1 -Take -Wait` in the background, 30 min, `-Extend` +15, 1 h at most;
back up saves first (prep does); stop if the lock is refused. Hot-reload the mod between steps; ME1 untouched (its compiled code
doesn't change outside the shared engine/CallFunction accessor, which ME1 builds too: `build-trilogy` proves it compiles).

### 7.1 New QA specs (to add under `tools/qa-combos/specs/`, identifiers only)

```json
{"schema_version": 1, "id": "le2-adept-cooldowns", "game": "LE2",
 "description": "research/107: individual cooldowns, an Adept's Throw (3 s) against Warp (6 s) and Singularity (4.5 s) at the Freedom's Progress drone.",
 "base": {"save": "VR_31_Soldier_141126_336072f/Save_0004.pcsav"}, "class": "Adept",
 "powers": [{"name": "ThrowProjectile", "rank": 1}, {"name": "WarpProjectile", "rank": 1}, {"name": "Singularity", "rank": 1},
            {"name": "PullProjectile", "rank": 1}],
 "equip": "ThrowProjectile", "level": {"map": "BioP_ProFre"}, "console": ["god"], "probe": "status"}
```

- `le2-sentinel-cooldowns` (LE2): Sentinel, `PowerArmor` (Tech Armor, 12 s), `ThrowProjectile`, `Overload` rank 1, equip `Overload`,
  the same base and level: a buff against an attack.
- `le3-adept-cooldowns` (LE3): base `%LOCALAPPDATA%/MEVR/qa-combos/fixtures/me3-spdish-fight-QuickSave.pcsav`, career
  `John_12_Vanguard_021024_46e6e39`, Adept, `Throw` (4 s), `Warp` (8 s), `Pull`, `Singularity` rank 1, equip `Throw`, map
  `Biop_SPDish`, console `["god"]`, probe `status` (as `le3-adept-biotic-gestures`).
- `le3-sentinel-techarmor-cooldowns` (LE3): Sentinel, `TechArmor`, `Throw`, `Warp`, `Overload`; same fixture.
- `le3-infiltrator-cloak-cooldowns` (LE3): Infiltrator, `Cloak`, `Incinerate`, `Hacking`; same fixture.
- `le3-soldier-adrenaline-cooldowns` (LE3): Soldier, `AdrenalineRush`, `ConcussiveShot`, `FragGrenade`; same fixture.

Validate each with `python tools/qa-combos/combo.py validate <spec>`; add them to a new matrix `tools/qa-combos/matrices/cooldowns.json`.

### 7.2 Steps and pass rules

Casting: `tools/le2-halcyon-run/powers.ps1 -Holder <you> [-Game LE3] -Drone|-Trooper -Only push -OnlyPower <name>` (the replayed
hand's lock and push at the hostile); self powers: `mevr powerwheel pick <n>` + `equip` + `mevr powerwheel selfcast` through
`tools/console.ps1`. Reading: `mevr cooldowns status` and `mevr powerwheel roster` right after each cast; a snapshot
(`tools/snapshot.ps1`) of the game's HUD panel after L2.2 / L3.2.

- **L2.1 setup:** `run.ps1 -Spec le2-adept-cooldowns.json`; log has `cooldowns: ThrowProjectile recharges on its own` for each power
  (base and evolved); `status` shows every player power's shared bit false, henchmen's true.
- **L2.2 one cast, one timer:** push Throw at the drone. Pass: Throw remaining > 2 s, total equal to the remaining at the cast
  (the `OldPower`'s total, about 3 s x the multipliers), **Warp, Singularity and Pull 0**, the manager's shared remaining 0.
- **L2.3 the others still cast:** within 1 s push Warp. Pass: the cast is accepted (`casts` +1, the log's `cast`), Warp cooling with
  about twice Throw's total; after Throw's total has passed, Throw 0 while Warp is still cooling.
- **L2.4 the legacy path is dead:** in L2.2 nothing but Throw cooled (if Pull cooled with Throw's length, the 2.4 path is live: apply
  its fallback and rerun).
- **L2.5 A/B:** `mevr cooldowns off` (bits restored) and push Throw: every power cooling with Throw's length (vanilla). `on` again.
- **L2.6 buff:** `run.ps1 -Spec le2-sentinel-cooldowns.json`; self-cast Tech Armor: it cools for its own 12 s x multipliers; Overload
  pushed at once is accepted.
- **L2.7 load:** quickload (`tools/le2-halcyon-run/load.ps1`, then `game-watch.ps1 -UntilWorld`): the new instances are cleared again
  before the first cast (log), nothing cooling after the load.
- **L3.1 setup:** `run.ps1 -Game LE3 -Spec le3-adept-cooldowns.json`; `status` shows the bracket installed.
- **L3.2 one cast, one timer:** push Throw at a trooper. Pass: Throw `CurrentCooldownTime` about 4 s / (1 + weight bonus), equal to
  its `GetPowerCooldown`; Warp, Pull, Singularity 0; the bracket counted 1 narrowed call with caller `SFXPowerCustomAction_Throw`.
- **L3.3** push Warp at once: accepted; both cool with their own totals (Warp about twice Throw's).
- **L3.4 weight:** swap to a heavier loadout (the save's weapons, `mevr qa status` to read them), cast Throw: its total moves with
  `CooldownTime.CurrentValue` (the game's number, not ours).
- **L3.5 Tech Armor:** `le3-sentinel-techarmor-cooldowns`; self-cast Tech Armor (no cooldown: its `StartPowerCooldown` is empty), cast
  it again to detonate: only Tech Armor cools (`OnShieldExplode`'s direct call narrowed, caller `_TechArmor`); Throw pushed at once is
  accepted.
- **L3.6 Cloak:** `le3-infiltrator-cloak-cooldowns`; cloak, push Incinerate: **the stealth breaks** (the game's rule kept), Incinerate
  cools with its own total, Cloak with `OnCloakEnded`'s scaled value, Hacking 0.
- **L3.7 Adrenaline Rush:** `le3-soldier-adrenaline-cooldowns`; self-cast it: during the rush only Adrenaline Rush shows 1000 s,
  Concussive Shot pushed during the rush is accepted (the behaviour change of 8.2); after the rush Adrenaline Rush cools with its
  own total.
- **L3.8 reset:** with a Sentinel whose passive has the no-cooldown evolution if a fixture has it (else `mevr qa rank` to give Throw
  evolution 3 and detonate a combo): a reset leaves every power at 0 (the bracket's reset counter +1).
- **L3.9 A/B:** `mevr cooldowns off`, push Throw: every shared power cooling (vanilla).
- **Both: squad untouched** (with `squadIndividualCooldowns = 0`): order a squad power through the squad wheel; the henchman's other
  powers cool with it (vanilla), Shepard's don't.
- **Both: HUD:** the HUD panel snapshot after L2.2/L3.2: record what the game's own HUD shows for Throw and Warp (the [verify] of
  2.3 and 3.4); the mod's wheel tiles and the arm's badges each show their own fill.

### 7.3 Results on the fake headset (2026-12-02)

The check is `tools/le2-halcyon-run/cooldowns.ps1` (section 10): the Biotics tile equipped through the wheel's console, two of its
gestures cast by `mevr powerwheel biotic <gesture>` with the head's ray (`aimhead on`; no controllers), `mevr cooldowns status`
read after the first cast **in the same console request as the second cast** (so the status is what the second cast met), again
after the second, then the same with `mevr cooldowns off`. A first try with Throw and Warp at a Save 4 drone was refused by the
mod ("needs an enemy: none locked": ME2's Throw and Warp are target powers, and the drone had moved off by the cast), so ME2's
check casts two place powers.

**ME2** (session `20261202-102954-811-LE2-cooldowns107`, Save 4 made an Adept by `tools/qa-combos/specs/le2-adept-cooldowns.json`:
Throw, Warp, Singularity, Pull, Shockwave rank 1; the dev build of this branch, `build-trilogy`):
- The module started and the reflect check agreed (`reflect: 1361 of 1361 checks agree`). After the load: `cooldowns: each
  recharges on its own (SFXPower.UsesSharedCooldown cleared on 8 of the player's powers): WarpProjectile, ThrowProjectile,
  Singularity, PullProjectile, Shockwave, AdeptPassive, FirstAid, Slam` (the base save's bonus Slam and First Aid share in
  vanilla too; `Pistol_Whip` and `Rifle_Butt` already had the bit false). PASS.
- **L2.2 one cast, one timer:** the fist slam cast Shockwave (cast +1); 1.0 s later, as the lift was asked: Shockwave `4.99 s of
  6.00 s` (its BioPower `4.99 of 6.00`: `SFXPower.OldPower` is the BioPower the cast wrote, closing that [verify]), **every other
  power 0.00**, the manager's shared timer `0.00 s of 0.00 s`. PASS.
- **L2.3 the others still cast:** the lift cast Singularity at once (cast +1): Singularity `2.77 s of 4.50 s`, Shockwave `2.90 s
  of 6.00 s` (each its own length). PASS.
- **L2.4 the legacy path is dead:** nothing but the cast power ever cooled (Singularity 0 after Shockwave's cast): `BioPowerScript.
  EndPhase`'s `UseSharedPowerCooldown` path does nothing for these powers. PASS (closes that [verify] for Shockwave and
  Singularity; the switch's names are ME1's, so it holds for every ME2 power).
- **L2.5 A/B:** `mevr cooldowns off` set the 8 bits back; the fist slam's Shockwave then put **every** shared power at `5.02 s of
  6.00 s` and the manager's shared timer at `5.02 s of 6.00 s` (vanilla: the shared length is the cast power's own). PASS.
  `auto` cleared the 8 again at once (the manager's timer still ran, `1.88 s of 6.00 s`, unread by the player's powers: the
  in-flight shared cooldown dropped, as section 5 said). PASS.
- The wrist's "ready again" per gesture: `power wheel: biotics ready again (lift)`, then `(fistslam)` 130 ms later (individual),
  where it said "the shared cooldown" before.
- **The game's HUD** (risk 3; snapshot `%LOCALAPPDATA%\MEVR\snapshots\2026-12-02_10-31-43-726-hud.png`, both powers cooling): the
  HUD panel shows the weapon panel, the squad's portraits and the quick-slot bar (1-8, empty on this save); **no player cooldown
  meter anywhere**, so nothing of the game's own reads empty in VR. Which element the native per-pawn routines draw stays
  [verify] (probably the portraits' power ring, which ME2's HUD panel didn't show here).

**ME3** (`-Game LE3 -RendererPreview`; sessions `20261202-103251-527-LE3-cooldowns107-le3` and `20261202-103830-266-LE3-
cooldowns107-le3b`; the Firebase Dagger fight quicksave made an Adept by `le3-adept-cooldowns.json` and a Sentinel by
`le3-sentinel-cooldowns.json`; a Cerberus trooper spawned 10 m ahead by `mevr spawnarch`; ME3's aimed powers are place powers):
- Startup: `reflect: 1432 of 1432 checks agree`; `cooldowns: ME3: ... SFXPowerManager.SetSharedCooldown narrowed to the calling
  power, each call only`; `hooked UObject::CallFunction (27 handlers)`. PASS.
- **L3.2 one cast, one timer:** the fist punch cast Warp at the trooper (cast +1): `cooldowns: Warp recharges on its own: 10.00 s
  (SFXPowerManager.SetSharedCooldown narrowed: 7 other powers kept; the first, by the power's own call)`; as the push was asked:
  Warp `8.16 s of 10.00 s`, **Throw 0.00** (and every other power 0); the bracket `1 calls of the player's manager, 1 narrowed`,
  last caller Warp. So `SetSharedCooldown` reaches the CallFunction hook from `StartPowerCooldown` and the frame's Object is the
  power (closes those [verify]s). PASS, on both classes.
- **L3.3** the push cast Throw at once (cast +1): `Throw recharges on its own: 5.00 s`; Warp `6.05 s of 10.00 s`, Throw `3.16 s of
  5.00 s` (two timers running: every instance is ticked, closing that [verify]). The lengths are the game's with the weight: base
  8 and 4 s, 10 and 5 s with this loadout. PASS (Adept and Sentinel).
- **L3.9 A/B:** `mevr cooldowns off` (the bracket passes every call), a fresh trooper, the fist punch's Warp: Warp `8.68 s of
  10.00 s` **and Throw `8.65 s of 10.00 s`** (vanilla: every shared power takes the caster's length); `auto`: individual again.
  PASS (the Sentinel's run; the Adept's first try had no trooper left for the cast and was refused by the mod, not by this
  feature).
- **The grenade:** the Sentinel's Lift Grenade kept `shared false; remaining 0.00` through both casts: never touched. PASS.
- **L3.5 Tech Armor: not verified.** The Tech tile's chest gesture (`mevr powerwheel biotic shield`) was accepted twice by the mod
  (`Tech Armor at no actor: native request accepted`), and the call trace (`mevr calltrace 16 TechArmor PowerArmor
  SetSharedCooldown`) shows `SFXPowerCustomAction_TechArmor.StartPowerCooldown <- SFXPowerCustomAction.ReleasePower` for each,
  but **never `OnImpact`**, the function that applies the armor or explodes it (`ApplyTechArmor` / `ExplodeTechArmor` ->
  `SFXGameEffect_PowerArmor.OnShieldDestroyed(TRUE)` -> `OnShieldExplode` -> `SetSharedCooldown`). The armor never went on, so
  its cooldown never started in either mode and the bracket saw no call. That the release comes without the impact for a self
  power cast this way (no controllers, the console's gesture) is not this feature's and is left for the headset or a lane on
  T44 [verify]; `OnShieldExplode`'s own call (its caller the Tech Armor power: section 3.3) is still unproven in the game.
- Not run: L3.4 (weight change), L3.6 (Cloak), L3.7 (Adrenaline Rush), L3.8 (a reset: no fixture has Throw's evolution 3 or the
  Sentinel passive's evolution), L2.6/L2.7, the squad (the code never reads or writes a squad manager: `Enter` passes any
  manager whose `MyPawn` isn't the player's, ME2 walks the player's manager only).
- **The game's HUD** (snapshot `%LOCALAPPDATA%\MEVR\snapshots\2026-12-02_10-34-47-333-hud.png`, Warp and Throw cooling): the
  weapon panel, the quick-slot bar (Unity on 3), the health and shield arc with a purple line above it, a codex toast; whether
  that line is the per-pawn power value of section 3.4 (now the first shared power's own timer) stays [verify]; it read full
  while Throw was at 63% here, so probably not.

## 8. Risks and owner questions

1. **The squad (question for the owner).** ME1's squadmates also recharge each power on its own. On ME2 the squad AI reads the
   manager's shared timer to pace itself (`ArePowersCoolingDown`, `NotifySharedCooldownFinished` -> `PowerUseDelay`,
   `GetHenchmanAttackOrderPower`); with its bits cleared those see 0 forever, so henchmen cast as often as each power allows and the
   game's wheel never says "Recharging" under them. On ME3 the bracket leaves those readers working, so the squad is safer to include.
   Default off until the owner says.
2. **Balance.** Throughput of powers roughly doubles to triples (ME2's and ME3's numbers were tuned for one shared timer); ME3's
   combos chain at once (prime with Pull, detonate with Throw immediately). Adrenaline Rush and Marksman lock only themselves during
   their effect (other powers castable: in vanilla the 1000 s lock covered every shared power). ME3's "chance of no cooldown"
   evolutions skip only their own power's cooldown, as their power is the only one cooling. This is what "fully adopt" means; worth
   one line in the owner's next headset round, no setting beyond `individualCooldowns`.
3. **The game's HUD** (biggest risk on ME2): the native per-pawn HUD value (LE2 0xBDDA10/0xBDE130) reads the manager's shared timer,
   which no longer runs for the player; on ME3 its twin (0xC51AF0) reads the first shared power's own timer. If that element is the
   player's power meter, it becomes empty (ME2) or one power's (ME3). In VR the player reads the wheel's tiles and the arm's badges,
   which are per power. Snapshot it in 7.2 before deciding whether it matters.
4. **ME3's caller identification** (biggest risk on ME3): the bracket trusts the frame's Object to be the power whose cooldown starts.
   Every call site found (3.3) is a power's own function or its registered callback; the post handler's reset rule covers the two
   zero calls. A future or DLC power calling `SetSharedCooldown` on behalf of another would narrow to the wrong one: the console's
   last-caller name and the 7.2 runs catch it.
5. **No save risk.** Neither flag nor timer is in a save (`FPowerSaveInfo` / `FPowerSaveRecord`); the mod off or removed, the next load
   is vanilla.
6. **Grenades and charges (ME3):** grenades, ammo powers and Unity are not shared already (`UsesSharedCooldown` false) and never call
   `SetSharedCooldown`; untouched. Biotic Charge's and Stasis's no-cooldown roll still happens in the game.
7. **AI enemies:** never written (the bracket checks the manager's pawn; ME2 writes only the player's instances).

## 9. [verify] list (each closes in section 7 or with one more Ghidra read)

Closed on 2026-12-02 (section 7.3): ME2's `OldPower` is the BioPower the cast writes; ME2's legacy `EndPhase` path is dead;
ME3's `SetSharedCooldown` reaches the CallFunction hook from `StartPowerCooldown` with the power as the frame's Object; ME3 ticks
every instance. Still open, below as they were, plus: ME3's self-power impact (Tech Armor's `OnImpact`) after a console gesture.

- LE2: `SFXPower.OldPower` is the `BioPower` the cast's `BioActivePower` writes (L2.2: the `OldPower`'s remaining rises).
- LE2: the caster multiplier read in 0x9B41C0 (+0x180, +0x80): its name.
- LE2: `BioEpicPawnBehavior.SetCurrentPower` refuses a power still cooling.
- LE2: the legacy `BioPowerScript.EndPhase` path is dead for every ME2 power (L2.4).
- LE2: 0x7B6460's test of `0x1A4 & 1` is another class's field.
- LE2/LE3: which HUD element the per-pawn routines (LE2 0xBDDA10, 0xBDE130; LE3 0xC51AF0) draw, and whether the game's power icons
  show per-power timers for class powers (snapshots in 7.2).
- LE3: `SetSharedCooldown` reaches the CallFunction hook from every caller in 3.3 (script to script; if a narrowed count stays 0,
  the script call trace of the skill `test-loop` shows the route).
- LE3: `SFXPowerManager.CooldownMethod` has no native reader that matters.
- LE3: every power instance is ticked by `TickCustomAction` (inferred from vanilla's shared expiry; L3.3 shows two timers running).

## 10. What was built (2026-12-02) and where it differs from section 6

Built as section 6 says, the player only (the owner's answer above), in one landing:

| Step | Where | What |
|---|---|---|
| 1 | `game/PowerWheel.cpp` `kBlock`, `RefreshSettings` | `[PowerWheel] individualCooldowns = 1` (the sequels' block only; a missing key is 1), passed to `sequel_cooldowns::Configure` once a second |
| 3, 4 | `src/core/vr/CooldownSharing.hpp`, `tests/CooldownSharingTests.cpp` (`RunCooldownSharingTests`) | `Narrow`, `IsReset`, and `ResetsEveryone(callerAfter, refund)` (below) |
| 5, 6 | `src/game/SequelCooldowns.hpp/.cpp` (in the common mod list; ME1 compiles stubs) | ME2: every tick, each live instance in the player's `SFXPowerManager.Powers` whose bit reads true is cleared (`FieldRef::WriteBool`, journalled) and kept as a `ue3::Kept` (at most 128); off, or the mod unloading (not at exit), sets them back |
| 7 | `game/SequelPowers.hpp` `oldPower`, `oldPowerTotal`, `TotalSeconds`; `Le2Power` | the total from `OldPower`'s `BioPower.GetTotalCooldownTime` while individual |
| 8 | `engine/CallFunction` `ScopedCallerObject()`, `ScopedCallerFunction()` | the calling frame, set only around the scoped handlers' `Enter`s (restored before the call body and in the `__finally`) |
| 9-12 | `SequelCooldowns.cpp` (ME3), `src/mod/Mod.cpp` | the bracket on `SetSharedCooldown` (scoped `Enter`/`Leave`, post handler `After`), registered next to `power_wheel::TryStartup`; `EnsureCallFunctionHook()` while `WantsScriptHook()` |
| 13 | `game/PowerWheel.cpp` | `look.shared = !sequel_cooldowns::Individual()`; `sequel_cooldowns::Tick(pawn)` in `power_wheel::Tick` |
| 14 | `game/ConsoleRequest.cpp` (ME2's and ME3's dispatchers) | `mevr cooldowns [status|on|off|auto]` |
| 15 | `engine/ReflectCheck.cpp` `CheckLe2Squad` (LE2), `CheckLe3Cooldowns` (LE3) | every name above, with `SFXGame.SFXPowerCustomAction.ResetPowerCooldown`, the two `BioPower` timer fields and the manager's two shared ones (the status's) |
| 16 | docs/systems/powers.md "Individual cooldowns on ME2 and ME3", docs/trilogy-plan.md T44, the parity ledger's G29, notes/headset-checklist.md | |
| 7.1 | `tools/qa-combos/specs/le2-adept-cooldowns.json`, `le3-adept-cooldowns.json`, `le3-sentinel-cooldowns.json`; `tools/le2-halcyon-run/cooldowns.ps1` | the specs (the Sentinel's carries Lift Grenade: a grenade on a class that has one) and a check that casts by the console's biotic gestures |

**Differences from section 6:**
- **ME2 walks the raw `Powers` list only**, not `sequel_powers::ForEach` too: `SFXPowerManager.HasPowerBeenEvolved` (read with
  `tools/conversation-scan --script grep:HasPowerBeenEvolved`) finds an evolved instance *in* `Powers` (by `EvolvedPowerClass1/2`
  and `Rank > 0`), so the raw list already holds every instance, evolved ones included, and the tick needs no ProcessEvent.
- **A refund stays narrowed.** ME3's `SFXPowerCustomAction.ResetPowerCooldown` calls `SetSharedCooldown(0.0)` for a shared
  power: Biotic Charge's `FinalizePawnMove` when the caster couldn't be moved (and `ClientDoPowerSubsequentImpact`'s -3), and the
  "no cooldown" evolutions' client path of Biotic Charge, Stasis (in `SFXPower_Singularity` and `SFXPower_Stasis`), the Vanguard
  melee passive's copy of Charge and Aria's Lash (DLC). Its meaning is "this cast's cooldown undone"; with individual cooldowns
  that is the caller's alone, as ME1 refunds one power, not every power's (which would also wipe the others' earlier casts). So
  `After` re-makes the game's reset for every power only when the calling frame's function is not `ResetPowerCooldown` (by name,
  `ScopedCallerFunction()`): Throw's evolution 3 (`OnImpact`) and the Sentinel passive's chance (`OnPowerReleased`), the two
  section 3.3 names, still ready every power as the game means. `cs::ResetsEveryone(after, refund)` is that rule.
- **No `squadIndividualCooldowns`**, and `Enter` passes any manager whose `MyPawn` isn't the player's pawn.
- `Individual()` on ME3 also needs the CallFunction hook in (the mod puts it in while the feature wants it), so the wrist's ring
  never goes per gesture while the game still shares.

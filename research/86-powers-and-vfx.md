<!-- SPDX-License-Identifier: MIT -->
# 86. The trilogy's biotic and tech powers by how they attack, and bringing in our own VFX

2026-11-23. The owner: "do an audit of all of the biotic/tech abilities for ME1-3 and categorize them by their attack
specifications and variations. We're going to need to likely build our own VFX for all of the abilities. So I also need
you to do a feasibility on bringing in those vfx. I have vfx from my own game, Jupiter's Stone, which is an Unreal
Engine 5.8 game that could lend themselves here."

Read-only research: no game run, nothing deployed. Every number below is the games' own data, read from the installed
packages and config by the power census (section 2). Units are the games' (100 units = 1 m). Nothing here is
[verify]-free in VR: how each effect reads at arm's length is a headset question.

## 1. The answer first

- **Counted from the games' data:**
  - **ME1:** 6 biotic and 7 tech powers for the player and squad.
  - **ME2:** 21 biotic and tech families. Each has a base and two evolutions at rank 4, plus 11 combat and ammo families.
  - **ME3:** 30 biotic and tech powers. Each has rank 4-6 choices. There are also 16 combat, grenade and ammo powers, and 4 combo explosions.
- **They come down to ten attack shapes** (section 3):
  - bolt
  - instant hit
  - chain
  - placed field
  - ground wave
  - self-centred burst
  - body shell
  - dash
  - construct
  - thrown device
  
  Plus the combo detonations. So a VFX library is about ten effect kits, each with a cast, a travel, an impact and a linger part. Every power is one of them with its colour, size and shape. It is not a hundred bespoke effects.
- **The variations that change what you see are few and repeat across the games** (section 5):
  - single target vs area (ME2's Heavy/Area pairs, ME3's rank 4)
  - two charges (Double Throw/Pull)
  - pierce
  - chain
  - detonate (a bigger blast)
  - lingering damage
  - the combo primed state
- **Bringing in Jupiter's Stone's VFX** (section 7):
  - **What's there:** 435 particle assets, of which only 24 systems and the "bend" materials are the owner's own. The
    rest are 15 Fab packs by VRhinoFX, other Fab content and Epic's.
  - **Licence:** only the owner's own content has a clean path into this public, free mod. Fab content needs the
    seller's permission, and can never go into the public repository.
  - **Technically, Niagara can't run in UE3**, and LE can't compile a new material (research/48 section 25). So there are
    two routes:
    - **Native:** cloned Cascade systems with our textures on the games' own particle materials (1,834 in ME3's power
      packages alone).
    - **Host:** our own VFX renderer, drawing into each eye against the per-eye depth we capture (research/78, 80).
  - **Recommended: both, led by the host route.** Ours for what the player holds and casts (hand charges, bolts from
    the real hand, body shells, the dash); the games' own, or recoloured natively, for impacts and fields out in the
    world.
  - **The effects come over as baked flipbooks, meshes and curves**, not as Niagara systems.
  - **Five questions** for the owner are in section 7.5.

## 2. How the data was read (repeatable, a few seconds per game)

```powershell
# Build the scanner privately (its README), then, per game (outputs are game data: scratch\ only, a NEW file each time):
conversation-scan "<Game>\ME3\BioGame" scratch\power-census\le3.jsonl --power-census --game LE3 --threads 6
python tools/power-census.py families le3 --json scratch\power-census\le3-families.json      # biotic and tech
python tools/power-census.py families le3 --all                                              # combat, ammo, NPC too
python tools/power-census.py show le3 SFXPowerCustomAction_Warp                              # one power, every field
```

**What the census writes** (`tools/conversation-scan/PowerCensus.cs`), for each game's base and DLC packages and its English config:
- every class with its parent;
- every package's copy of the default object of a power-like class;
- the talent and power 2DA tables (ME1);
- the power sections of Coalesced (ME3's tuning lives there);
- the names behind the string references (the .tlk files; ME1's talk tables in packages; redirects followed).

**Per game:**
- **ME1:** 2,448 packages, 733 tables.
- **ME2:** 3,219 packages, 12,328 defaults.
- **ME3:** 4,457 packages, 248 config sections, 1,418 names.

**`tools/power-census.py`:**
- groups ME2's classes into families below `SFXPower`;
- lists ME3's `SFXPowerCustomAction_*` with their config (a value's `BaseValue` and `RankBonuses`) and their rank 4-6 choices;
- reads ME1's `Powers_Powers` and `Talent_TalentEffectLevels`.

**Where each game keeps a power** (what a VFX hook would read):

| | ME1 | ME2 | ME3 |
|---|---|---|---|
| The power | a row of `Powers_Powers` (Engine.pcc) | a class `SFXPower_<Name>` (+ `_Heavy`/`_Radius`/`_Evolved1/2`, `_<Squadmate>`, `_Player`) | a class `SFXPowerCustomAction_<Name>` |
| How it aims | `AimType` (selected target, camera trace, none), `Type` (Target, Cylinder, Party, Melee) | `PowerType` (TARGET 151 classes, PARTY 101, CYLINDER 57, MELEE 10) | `PowerType` (Projectile 39, Buff 24, Instant 3, Melee 1, unset = custom) and `ProjectileClass` |
| Its numbers | `Talent_TalentEffectLevels`, 12 levels (basic, advanced at 7, master at 12) | the default object: per-rank arrays `Damage`, `Force`, `ImpactRadius`, `EffectDuration`, `CooldownTime` | Coalesced `BioGame`: `damage`, `impactradius`, `effectduration`, `projectilespeed`, `maximumimpacttargets`, `Evolve_*` |
| Its look | `VFXAppearance` (a `BioPowerVFXAppearance`: nine slots, research/55 section 9) | `VFX` (an appearance per power, e.g. `BioVFX_B_Powers.01_Throw.Throw_Hench_VFX_Appearance`), the power script's `PS_AoE` | `CE_CasterCrustTemplate`, `CE_ProjectileTemplate`, `CE_ImpactTemplate`, `CE_TargetCrustTemplate`, `CE_DeathEffect`, `CE_ReleaseEffectTemplate` (+ `ReleaseEffectBoneName`) |

## 3. The attack shapes

Each row is what the player sees, in parts a VFX kit has to cover. A power can be in two rows (Warp is a bolt with a
lingering crust; Biotic Charge is a dash with a burst).

| # | Shape | What happens | Parts to draw | Powers (game) |
|---|---|---|---|---|
| A | **Bolt** | a projectile leaves the hand, homes on the target (`SuperSeeking` in ME3), bursts on hit; some leave the target burning, frozen, warped or held | hand charge, travelling core + trail, impact burst, target crust | Throw, Warp, Pull (ME2, ME3), Lash, Flare (ME3), Incinerate, Cryo Blast (ME2 CYLINDER, ME3 30 m/s); ME1's NPC versions of Throw, Warp, Stasis, Lift (type Cylinder, as ME2's CYLINDER powers: a travelling collision cylinder [verify]) |
| B | **Instant hit** | the power lands on the target at once; the cast and the target's crust carry it | hand flash, maybe a short tether, target crust for the duration | ME1 player's Throw, Lift, Warp, Neural Shock, AI Hacking; ME2 AI Hacking, Neural Shock, Energy Drain, Reave, Dominate, Stasis, Slam, Overload [verify: it may fly]; ME3 Energy Drain, Reave, Dominate, Stasis, Slam, Dark Channel, Sabotage |
| C | **Chain** | an instant hit that jumps to more targets | arcs between targets | ME3 Overload (Chain Overload at rank 4 and 6), Combat Drone's and Defense Drone's Chain Lightning |
| D | **Placed field** | something lands at a point and stays: a vortex, a stasis bubble, a burning patch, a beacon that bursts | travel (or none), a persistent field with a lifetime, its pull on bodies, its end | Singularity (all three; ME1 radius 4-8.5 m, ME2 1.25-1.75 m, ME3 1.5 m), ME1 Lift (area at the target), ME1 Overload/Damping/Sabotage (beacon then burst), ME3 Lift Grenade (5 m, 4 s), Stasis Bubble (ME3 rank 6), Inferno Grenade's fire (ME3 5 m, 8 s), Proximity Mine (ME3) |
| E | **Ground wave** | a line of eruptions runs along the floor toward the target | a travelling ground rupture, bodies lifted along it | Shockwave (ME2, ME3: 10 m/s, 2 m radius per eruption; Lifting Shockwave, Reach) |
| F | **Self-centred burst** | a blast around the caster | ring/sphere expanding from the body | Nova (ME3, 4 m; Half Blast), ME2 Assault Armor and ME3 Tech Armor's detonation, ME3 Barrier's Blast Effect, Area Charge (ME2), Exploding Decoy (ME3) |
| G | **Body shell** | a lasting effect on the caster's body | a shell or shimmer on the body (in VR: the hands, arms and edge of view), its break | Barrier (all three), Tech Armor (ME2, ME3), Fortification (ME2, ME3), Geth Shield Boost / Defense Matrix, Shield Boost (ME1), Tactical Cloak (ME2, ME3), Adrenaline Rush (combat) |
| H | **Dash** | the caster crosses the room to the target and hits | a trail along the path, the body's glow, an impact burst | Biotic Charge (ME2, ME3; ME2 radius 3 m), Kasumi's Shadow Strike (ME2: cloak, teleport, strike) |
| I | **Construct** | a thing appears and acts on its own | spawn-in, its own look and attacks (zaps, rockets, flames), its end | Combat Drone (ME2: Attack/Explosive; ME3: Shock/Rockets/Chain Lightning), Defense Drone (ME3, Tali), Sentry Turret (ME3: rockets, flamethrower, cryo), Decoy (ME3) |
| J | **Thrown device** | a grenade or mine flies on an arc and goes off | the thrown object, its fuse, the blast | Flashbang (ME2 Kasumi), Inferno Grenade (ME2 Zaeed, ME3), Cluster and Lift Grenade (ME3 biotic), Frag and Sticky Grenade (ME3), Proximity Mine (ME3) |
| K | **Combo detonation** (ME3) | a primed target hit by a detonator explodes by element | four explosions: biotic, electric (tech burst), fire, cryo | detonators from the data (section 4.3); primers per the wiki [verify] |

Combat and weapon powers (Concussive Shot, Carnage, the ammo powers, Marksman, Overkill, Assassination) use the same
kits: Concussive Shot and Carnage are bolts (A), the ammo powers are a glow on the gun and a hit effect, the weapon buffs
are shells on the gun (G).

## 4. Per game

### 4.1 ME1 (`Powers_Powers`, `Talent_TalentEffectLevels`; levels 1, 7, 12)

The player's powers have **no projectile**: they land at the release, about 0.58 s after the cast (research/55 section 8).
The NPC versions (`_NPC`, `_RAC`, `ASARI_ThrowWarp`; type Cylinder) fly. Every power's VFX `Intensity` steps 1, 2, 3
with its rank: the look already scales with the tier.

| Power | Shape | Aim | Radius | Duration | Other |
|---|---|---|---|---|---|
| Throw | B (area at the target) | selected target | 4, 4, 6 m | instant | force 600-1250 |
| Lift | B/D | selected target | 4, 5, 6 m | 6, 9, 12 s | lifts 3 m |
| Warp | B + lingering | selected target | 4, 5, 6 m | 7, 14, 20 s | damage over time, armour weakened |
| Singularity | D | camera trace (a place) | 4, 6.25, 8.5 m | 4, 6, 8 s | pulls 60/s |
| Stasis | B (one target held) | camera trace | | 12.5-21 s | |
| Barrier | G | none (self) | | 10-23 s | 400-1000 barrier |
| Neural Shock | B | selected target | | 1-5 s | |
| Overload, Damping, Sabotage | D (a beacon thrown to the place, then a burst: `_Delivery` + `_Activation`) | camera trace | per beacon level 1-3 | 20 s beacon life | Overload damages shields, Damping stops powers, Sabotage stops weapons |
| AI Hacking | B | selected target | | 20-30 s | |
| Shield Boost, First Aid | G | none | | 2 s | the omni-tool |

### 4.2 ME2 (`SFXPower_*`; base / rank-4 choices; who has it)

Ranks 1-3 then one evolution at rank 4. **The evolutions are almost all "Heavy" (one target, harder) or "Area/Field/
Unstable/Wide" (a radius at the impact)**: the same effect at two scales.

| Family | Shape | `PowerType` / script | Rank 4 choices | Numbers (ranks 1-4) | Who |
|---|---|---|---|---|---|
| Throw | A | TARGET, `ThrowProjectile` | Heavy Throw / Throw Field | force 500-900 | Adept, Sentinel, Samara, Morinth, Thane |
| Warp | A + linger | TARGET, `BioWarpScript` (+ `WarpProjectile`) | Heavy Warp / Unstable Warp | damage 120-160 | Adept, Sentinel, Miranda, Thane, Liara |
| Pull | A, lifts | TARGET, `PullProjectile` | Heavy Pull / Pull Field | 5-9 s | Adept, Vanguard, Jack, Jacob, Samara, Morinth |
| Singularity | D | CYLINDER | Heavy / Wide Singularity | 1.25-1.75 m, 5-7 s | Adept, Liara |
| Shockwave | E | TARGET | Heavy / Improved Shockwave | force 300-500 | Adept, Vanguard, Jack |
| Charge | H + F | TARGET, range 40 m | Heavy Charge / Area Charge | 3 m, force 350-750 | Vanguard |
| Slam | B (lift and drop) | TARGET | Heavy / Crippling Slam | 3 s | bonus power |
| Reave | B + linger | TARGET | Heavy / Area Reave | 3-4 s | bonus power |
| Stasis | B | TARGET | Deep / Enhanced Stasis | 5-9 s | Liara, bonus |
| Dominate | B | TARGET (game says combat) | Enhanced / Group Dominate | | Morinth, bonus |
| Barrier | G | PARTY | Improved / Heavy Barrier | | Jacob, bonus |
| Overload | B (TARGET; whether it flies is [verify]) | TARGET | Heavy / Area Overload | 1.2 m area, damage 120-160 | Engineer, Sentinel, Garrus, Miranda, Kasumi |
| Incinerate | A + linger | CYLINDER | Heavy Incinerate / Incineration Blast | 1.2 m, 3 s burning | Engineer, Infiltrator, Mordin |
| Cryo Blast | A + linger | CYLINDER | Deep / Full Cryo Blast | 1.2 m, frozen 3-5 s | Engineer, Sentinel, Mordin |
| AI Hacking | B | TARGET | Improved / Area AI Hacking | 5-9 s | Engineer, Infiltrator, Tali, Legion |
| Energy Drain | B | TARGET | Heavy Energy Drain / Area Drain | 1.2 m | bonus |
| Neural Shock | B | TARGET | Heavy Neural Shock / Neural Shockwave | 5-9 s | bonus |
| Combat Drone | I | TARGET | Attack Drone / Explosive Drone | 12-24 s | Engineer, Tali, Legion |
| Tech Armor | G (+ F) | PARTY | Assault Armor (detonates) / Power Armor | | Sentinel |
| Geth Shield Boost | G | PARTY | Heavy / Improved | | bonus |
| Tactical Cloak | G | PARTY | Assassination / Enhanced Cloak | 5-6 s | Infiltrator |
| Shadow Strike | H | TARGET | Deadly / Rapid | | Kasumi |
| Unity | G (squad) | PARTY | | | Shepard |

Combat, for the same kits: Concussive Shot (A), Flashbang and Inferno Grenade (J), Fortification (G), Adrenaline Rush (G),
the six ammo powers (a glow on the gun).

### 4.3 ME3 (`SFXPowerCustomAction_*`; ranks 4, 5, 6 each a choice of two)

| Power | Shape | Delivery | Numbers | Rank 4 / 5 / 6 choices | Detonates |
|---|---|---|---|---|---|
| Warp | A + linger | projectile 30 m/s, homing | damage 250, 10 s | Damage/Detonate; Lasting Damage/Expose; Pierce/Recharge | biotic, tech, fire, cryo |
| Throw | A | two projectiles possible | force 600 | Force/Radius; Detonate/Recharge Combo; Double Throw/Recharge | all four |
| Pull | A, lifts | projectile 30 m/s, homing, 2 targets | 4 s | Duration/Radius; Lift Damage/Expose; Double Pull/Recharge | (primer) |
| Singularity | D | projectile 30 m/s to a place | 1.5 m, 4 s; detonates at 5 m | Duration/Radius; Lift Damage/Recharge; Expand/Detonate | its own |
| Shockwave | E | ground projectile 10 m/s | 2 m per blast | Force & Damage/Radius; Detonate/Reach; Recharge/Lifting Shockwave | all four |
| Biotic Charge | H + F | dash, 40 m | 2 m | Force & Damage/Radius; Weapon/Power Synergy; Bonus Power/Barrier | all four |
| Nova | F | around the caster | 4 m, reach 5.9 m | Force & Damage/Radius; Power Recharge/Half Blast; Pierce/Sustain | all four |
| Slam | B | instant | force 900, 1.5 s | Force/Radius; Detonate/Force; Stun/Recharge | all four |
| Reave | B + linger | instant | 4 s | Duration/Radius; Damage Reduction/Recharge; Barriers & Armor/Damage & Duration | biotic |
| Stasis | B | instant | 6 s | Duration/Strength; Bonus Power/Recharge; Bubble/Vulnerability | |
| Dominate | B | instant | 10 s | Recharge/Duration; Damage/Frenzy; Vulnerability/Rage | |
| Dark Channel | B + linger | instant | 30 s | Damage/Duration; Slow/Recharge; Damage/Pierce | |
| Barrier | G | buff | | Blast Effect/Strength; Shield Recharge/Power Synergy; Power Recharge/Strength | |
| Lift Grenade | D/J | thrown, 30 m/s | 5 m, 4 s | Damage/Radius; Max Grenades/Duration; Slam/Damage & Radius | all four |
| Cluster Grenade | J | thrown, 30 m/s | 4 m | Force & Damage/Radius; Max Grenades/Damage Combo; Shrapnel/Force & Damage | all four |
| Lash (Aria) | A | projectile 40 m/s, pulls | 1.5 m | Damage/Detonate; Recharge/Damage Over Time; Fast Recharge/Shield Penetration | all four |
| Flare (Aria) | A + F | projectile 30 m/s | 6 m blast | Damage & Force/Radius; Recharge/Detonate; Radius/Improved Damage | all four |
| Biotic Protector (Nyreen) | D/G | projectile | 1 m, 4 s | Blast/Bonus Power; Recharge/Duration; Weapon Damage/Damage Reduction | all four |
| Overload | B/C | instant | damage 220 | Chain Overload/Damage; Neural Shock/Recharge; Chain Overload/Shield Damage | tech, fire, cryo |
| Incinerate | A + linger | projectile 30 m/s, homing | 300, 3 s burning | Damage/Radius; Burning Damage/Recharge; Freeze Combo/Armor Damage | tech, fire, cryo |
| Cryo Blast | A + linger | projectile 30 m/s, 2 targets | frozen 3 s | Duration/Radius; Speed Reduction/Cryo Explosion; Recharge/Frozen Vulnerability | (primer) |
| Sabotage | B (+ area) | custom (`PowerType` unset; the projectile fields are the base's) | 2.5 m, 12 s | Duration/Backfire; Explosive Hack/Recharge; Berserk/Tech Vulnerability | |
| Energy Drain | B | instant, 2 targets | 1.5 m | Damage/Radius; Drain/Recharge; Damage/Armor Boost | tech, fire, cryo |
| Tech Armor | G (+ F) | buff | | Damage & Radius/Durability; Power Damage/Melee Damage; Power Recharge/Durability | |
| Defense Matrix | G | buff | | Durability/Shield Bonus; Shield Recharge/Power Synergy; Power Recharge/Durability | |
| Tactical Cloak | G | buff | 8 s | Duration/Damage; Recharge/Melee Damage; Bonus Power/Sniper Damage | |
| Combat Drone | I | instant | | Shields & Damage/Detonate; Shock/Shields & Damage; Rockets/Chain Lightning | tech, fire, cryo |
| Defense Drone (Tali) | I | instant | 5 m, 45 s | Duration/Range; Attack Rate/Damage & Range; Incapacitate/Chain Lightning | |
| Sentry Turret | I | thrown | | Shields & Damage/Shock; Cryo Ammo/Armor-Piercing Ammo; Rockets/Flamethrower | |
| Decoy (EDI) | I | placed | 15 s | Duration/Durability; Shock/Recharge; Exploding Decoy/Shields & Duration | tech, fire, cryo |

Combat, for the same kits: Concussive Shot and Carnage (A), Frag, Sticky and Inferno Grenade and Proximity Mine (J/D),
Fortification, Adrenaline Rush, Marksman, Stimulant Pack (G), five ammo powers (the gun).

**The four combo explosions** (`SFXGameEffect_PowerCombo_Biotic`, `_Electric`, `_Fire`, `_Cryo`):
- **Which powers detonate which** is the `ComboDetonators` list on each power's default object (the column above).
- **Primers:** the powers that leave a target in the biotic, electrified, burning or frozen state. The [Mass Effect Wiki](https://masseffect.fandom.com/wiki/Power_Combos) lists them, e.g. Pull, Singularity, Lift Grenade, Stasis, Dark Channel, Warp for biotic and Incinerate for fire. **[verify]** that list against the game effects the powers apply.
- **ME2's ancestor:** Warp on a lifted target.

## 5. The variations that change the picture

| Variation | Where | What it means for the VFX kit |
|---|---|---|
| **Single vs area** | ME2 every family's rank 4 (Heavy vs Area/Field/Unstable/Wide/Blast/Shockwave); ME3 rank 4 Radius | the impact at one body or a radius around it: one parameter, the burst's size and whether bodies around get the crust |
| **Two charges** | ME3 Double Throw, Double Pull; ME3 grenades' Max Grenades | the hand keeps a second charge glowing; two bolts |
| **Pierce** | ME3 Warp, Nova, Dark Channel | the bolt carries on through the first body |
| **Chain** | ME3 Chain Overload, drones' Chain Lightning | arcs hop to 2-3 more targets |
| **Detonate / bigger blast** | ME3 Warp, Throw, Shockwave, Singularity, Slam, Lash, Flare, Combat Drone | the impact scales up, or the field ends in a blast |
| **Lingering damage** | Warp, Reave, Dark Channel, Incinerate (burning), Cryo Blast (frozen), Sabotage (hacked) | the target crust's duration and its end |
| **Primed state** (ME3) | every primer | a crust that says "detonate me", per element |
| **Expose / vulnerability** | ME3 Warp, Pull, Stasis, Cryo Blast, Sabotage | a debuff crust |
| **Splits into several objects** | ME3 Cluster Grenade's Shrapnel, Sentry Turret's ammo types, drones' Rockets | sub-projectiles |
| **Rank tier** | ME1's `Intensity` 1-3 | the same effect brighter or bigger with the rank |

## 6. What the games' own effects are made of, and what VR changes

- **ME1:**
  - A power's `BioPowerVFXAppearance` has nine slots: caster crust and material, the using effect, the framebuffer effect, target crust and material, impact, world impact, and the casting beam. It also names a projectile and a release template (research/55 section 9).
  - The player's biotics have the charge, the flash and the impact but **no projectile picture**.
  - Our prototype flies the enemy version's projectile from the left hand (`mevr powerwheel bolt`, research/55 section 9).
- **ME2:**
  - Each power has an appearance object, e.g. `BioVFX_B_Powers.01_Throw.Throw_Hench_VFX_Appearance`.
  - Each power script has effects of its own, e.g. `PS_AoE = BioVFX_B_Biotics_Charge.Particles.Biotic_AOE_Blast`.
- **ME3:**
  - The default object names each part: `CE_CasterCrustTemplate`, `CE_ProjectileTemplate`, `CE_ImpactTemplate`, `CE_TargetCrustTemplate`, `CE_DeathEffect`, `CE_ReleaseEffectTemplate`. Warp's are `BioVFX_B_Warp.VCFX.Warp_Projectile_VCFX` and so on.
  - **The tech powers release from `LeftWrist`** (`ReleaseEffectBoneName`, the omni-tool's `BioVFX_T_TechBall`). With arm IK on the left arm, that may already be the player's tracked wrist **[verify]**.
- **Their materials** (ME3's 87 power packages, `--class-dump Material --only SFXPower`): 1,834 distinct materials.
  - 1,799 of them are unlit.
  - Blend: 1,055 additive, 643 translucent, 92 masked.
  - Usage flags: 1,452 used with particle sprites, 488 with SubUV, 296 with beam trails.
  - **420 drive distortion** (the biotic "bent air").
  - Generic families like `BioVFX_Z_MATERIALS.glow.*` are shared by many powers.
- **What VR changes:**
  - The cast starts at the player's real hand, not Shepard's animated one. ME1 has nothing to start there at all.
  - Effects near the face must not blind or nauseate: body shells (row G) belong on the hands, arms and the edge of view, never across it.
  - What reads from 5 m on a TV reads differently at 0.5 m in stereo: hand charges and shells need more detail than impacts.
  - Every effect must be stereo-correct. A screen-space trick (ME1's framebuffer effect, a flat flash) shows once per eye at the wrong depth.

## 7. Bringing in VFX: feasibility

Sources:
- **Jupiter's Stone:** a read-only inventory of its UE 5.8 project (`C:\Users\<owner>\Documents\Unreal Projects\Jupiters
  Stone\Jupiters_Stone`). Every particle asset's package tables were parsed; nothing was opened in the editor or watched
  running, so looks and colours are inferred from names and structure.
- **LE's class lists:** `external/LExSDKv2/Src/LESDK/LE{1,2,3}/Engine_classes.hpp`.
- **Legendary Explorer:** the source at `reference/LegendaryExplorer` (Beta 94b46ce) and its wiki.
- **Our own research:** research/47, research/48 section 25.
- **Fab's licence pages** (cited in 7.2).

### 7.1 What Jupiter's Stone has

**435 particle assets** (398 Niagara systems, 24 standalone Niagara emitters, 13 Cascade systems), of four kinds:

| Source | What | Licence |
|---|---|---|
| **The owner's own** | `Generated/VFX`: 24 Niagara systems, the Pneuma power system's Blink (`NS_BlinkDepart`, `NS_BlinkRift`) and Resonance Blast (`NS_ResonanceBlast_Depart/_Arrive`, CPU twins included, plus test variants). `Migration/Pneuma`: the "bend" materials (`M_PneumaBend`, `M_PneumaBendRing`, `M_PneumaField`, `M_PneumaShimmer`, `M_PneumaCloak`), and `M_VFX_ShieldWarp`, `M_VFX_FlipbookMV` and others. Flipbooks generated with Wan 2.2 (Apache-2.0); meshes and materials made by code (`I:\game-asset-pipeline`) | the owner's: the only content with a clean path into a public, free mod |
| **15 packs by VRhinoFX on Fab** | 313 systems: Magic Shields, Ground Impact 1 and 2, Ground Explosion, Lightning bundle, Laser Beams (charge-ups and beams), Meteor, Environment, Realistic and Cinematic Weapons, Explosion 1 and 2, Gas Explosion, Stylized Lightning and Fire. Saved as UE 4.27 packages | Fab Standard License; most flagged NoAI |
| **Other Fab content** | Hivemind's Sci-Fi Mega Bundle (13 Cascade systems from an "EpicContent" folder, 21 Niagara), Ultra Dynamic Sky | Fab Standard License |
| **Epic's** | `Effects` (Lyra Starter Game), `XRFramework` and `LevelPrototyping` (UE 5.8 templates) | Lyra: Fab-listed, status unclear; the templates are UE EULA content: don't port |

What they are made of:
- **The packs:** mostly CPU sprite, mesh and ribbon emitters on curves. Many are one flipbook sprite. Some emitters are GPU. Curl noise and vector fields appear in several packs, and a light renderer in most systems. No simulation stages, grids or fluids.
- **The owner's systems:** **23 of the 24 spawn from a skeletal mesh's surface**. Every one of the owner's materials uses Custom HLSL or SceneColor.
- **Visual language:** the owner's Pneuma language is "distortion, not bloom" (`Docs/PneumaDesign.md` M13). That is close to what ME's biotics already are: 420 distortion materials in ME3's power packages (section 6).

**Best matches by attack shape:**

| Shape (section 3) | The owner's own | Fab (only with the seller's permission, else a look-alike rebuilt from scratch) |
|---|---|---|
| H Dash (Biotic Charge, Shadow Strike) | `NS_ResonanceBlast_Depart_CPU` / `_Arrive_CPU`: a body that dashes, leaves crystals and a chevron shell, re-forms with a strike; `NS_BlinkDepart` / `NS_BlinkRift` | |
| G Body shell (Barrier, Tech Armor, Cloak) | `M_VFX_ShieldWarp`, `M_PneumaCloak`, the Blink flipbooks for a cloak's vanish | Magic Shields' `N_TranslucentShield` (one refractive mesh), `N_EnergyShield`, `N_LightningShield`; Lightning bundle's `N_ElectricAura` |
| E/F Ground wave, self burst (Shockwave, Slam, Nova) | `M_PneumaBendRing` (a refracting ring on the floor) | `N_PhysicalStrengthImpact` (dust, pebbles, a refractive ball), `N_ChaosExplosion`, `N_GalacticImpact`, `N_DarkMistImpact` |
| A Bolt, hand charge (Warp, Throw, Singularity, Cryo Blast, Incinerate) | `M_PneumaBend` for the impact's bend | `N_VoidChargeUp` (a charge in the hand), `N_FrostChargeUp` / `N_FrostLaserBeam` (the only cryo content), `N_Comet` (a core with a trail), the stylized fire flipbooks |
| C Chain (Overload) | | `N_LightningStrike` (a noisy beam: Cascade's Beam2 + BeamNoise) |
| K Combos | | `N_LightningBlast` (tech burst), `N_FlameBlast` (fire), `N_ChaosExplosion` (biotic) |

### 7.2 Licences

- **The owner's own systems and materials can come.** The UE EULA leaves assets the licensee developed (other than Epic's
  starter content) usable with other engines. The flipbooks' generator is Apache-2.0, and the meshes and materials are
  made by code.
- **The owner must still say under what licence they go into this public repository.** The cockpit's Tripo models went
  in as MIT, listed in `NOTICE.md`.
- **Fab content in a mod is doubtful without the seller's written permission.**
  - Fab's summary says the Standard License is "not limited to Unreal Engine" ([fab.com/eula](https://www.fab.com/eula)).
  - But the EULA lets a Project ship content only as an incorporated dependency, and the licensee "must restrict end
    users from extracting" it. That clause is as quoted on
    [Epic's forum](https://forums.unrealengine.com/t/all-free-assets-including-ue-ones-are-now-standard-license-on-fab-meaning-no-commercial-use/2080626);
    the full EULA page didn't load for the inventory.
  - Anyone can open an LE mod package with Legendary Explorer and export its textures and particle systems.
- **Fab content can never go into this public GitHub repository.** That is standalone redistribution, and it can't be put
  under GPL-3.0 / MIT terms.
- **The packs flagged NoAI must not be fed to a generator.** That includes an agent re-authoring them, and a model pass
  over their textures.
- **The templates can't come, and Lyra is unclear.** The UE template folders are Epic EULA content; Lyra's Fab status
  couldn't be pinned down.

**So:**
- Build on the owner's own content.
- Ask VRhinoFX if a pack effect is wanted as it is.
- Otherwise use the packs only as a reference to look at, never as an input.

### 7.3 What LE can and can't run

**Particle features**, from the three games' engine class lists (identical in LE1, LE2 and LE3 except LE1's PhysX fluid):

| Niagara feature | LE (Cascade) | Verdict |
|---|---|---|
| Sprites with colour, size and rotation curves; SubUV flipbooks; dynamic parameters | `ParticleSpriteEmitter`, Color/Size/Rotation modules, `ParticleModuleSubUV`, `ParameterDynamic` | direct |
| Mesh particles | `TypeDataMesh` | direct |
| Ribbons, beams with noise | `TypeDataTrail2`, `TypeDataRibbon`, `TypeDataAnimTrail`; `TypeDataBeam2` + `BeamNoise` | direct in concept |
| Collision, events, attractors, orbit | `ParticleModuleCollision`, `EventGenerator`/`EventReceiver*`, `AttractorPoint`, `Orbit` | direct in concept, CPU |
| **GPU simulation** | none (no `TypeDataGpu` in any of the three) | CPU only: fewer particles |
| **Curl noise, vector fields** | none | approximate, or bake into a flipbook |
| **Particle lights** | none (no `ParticleModuleLight`) | a separate light the mod spawns [verify] |
| **Skeletal or static mesh surface sampling** | none (no `LocationSkelVertSurface`, `LocationBoneSocket`) | the mod places emitters at bones, or the game's own crust (a material on the pawn) |
| Materials: translucent, additive, unlit, depth fade, distortion, scene colour, fresnel, panner | the expressions exist | **only through an existing game material** (below) |

There is no Niagara-to-Cascade converter (UE5's `FXConverterUtilitiesLibrary` converts the other way): a native port is
a rebuild.

**Materials are the wall:**
- **LE can't compile a new material** (research/48 section 25). There's no shader compiler in the game, and a material
  draws only with its shader map in a loaded cache.
- **What can change is an instance's scalar, colour and texture values**, on a parent the game has compiled for that use
  (particle sprites, SubUV, beams, meshes). Donor materials can also be ported with their shader caches between packages
  of the same game ([LEX wiki](https://github.com/ME3Tweaks/LegendaryExplorer/wiki/Detailed-guide-on-porting-assets-from-other-games)).
- **The donor library is large.** ME3's power packages alone hold 1,834 particle-style materials (section 6). ME1 and ME2
  have their own; none was surveyed for particle use yet.
- **Every owner material (Custom HLSL, SceneColor taps) must be re-expressed through such a donor**, or drawn by us
  (route B below).
- **LE3 may one day compile materials.** Legendary Explorer's Beta source has an LE3 material compiler
  (`LegendaryExplorerCore/Shaders/LE3MaterialShaderCompiler.cs`): graph to HLSL to D3D bytecode, with the expressions
  these effects use, `Distortion` among them. Its own header says "shader-map construction still requires verified
  serialization rules", and nothing calls it yet. LE1 and LE2 have nothing like it.

**Textures:**
- LE takes power-of-two textures up to 8K, in DXT1/BC1, DXT5/BC3, BC5 and BC7, with high mips in a TFC
  ([LEX wiki](https://github.com/ME3Tweaks/LegendaryExplorer/wiki/Textures-in-the-Mass-Effect-Trilogy)).
- Several packs' flipbooks are 16384², 10240² or not a power of two (5120², 3584², 3072², 2560²): they must be repacked,
  and for VR memory to 2048-4096.
- The owner's Blink flipbooks are 2048² 8x8: already fine.

**Delivery:** a package of new particle systems goes into `CookedPCConsole` with a TOC entry, as the cockpit's did
(research/47). The mod can spawn a game VFX template at a place already (`BioVisualEffect.CreateVFXOnPosition`,
research/55 section 9).

### 7.4 Three routes

| | A. Native (Cascade in our packages) | B. Our own VFX renderer in the host | C. Both |
|---|---|---|---|
| What | clone game particle systems in Legendary Explorer, re-point their modules, our textures on MICs of donor materials; swap them into the powers' appearance and `CE_` slots | a small VFX runtime in the host (sprites with flipbooks, ribbons, beams, meshes, distortion) drawing each frame into each eye with the eye's matrices, tested against the per-eye depth we capture | B for what the player holds and casts (hand charges, bolts leaving the hand, body shells, the dash), A or the game's own for what happens out there (impacts, crusts, fields, combos) |
| Looks | ME's own vocabulary: what the donors allow, no Custom HLSL, no new lighting models | anything a shader can do: the owner's bend, motion-vector flipbooks, soft particles, refraction from the eye image | both |
| Lit by the scene, lights it | the game's (but particle lights are out) | no (it can spawn a game light [verify]) | |
| Stereo | the engine's; distortion and scene colour must be checked under the one-Draw replay (sharePass 5) [verify] | ours, per eye, exact | |
| One code for three games | no: three games' donors, packages and slots | yes: one shared module with per-game adapters for the events, the trilogy rule | the host half yes |
| Depends on | Legendary Explorer authoring (by hand, or a packager like `tools/cockpit/package`); a donor survey per game | the per-eye depth capture (research/78, built for LE1, sequels research/80; off by default; gameplay frames still [verify]); a VFX event feed from the mod (a HostServices slot) | both |
| Cost | per effect, by hand, per game; low frame cost | a runtime to build once; render-thread time per frame (measure: the VR budget) | |
| Jupiter's Stone fit | only as baked flipbooks and meshes (the materials don't come) | the owner's materials' ideas come almost directly (re-expressed in our HLSL) | |

**Recommendation: C, led by B.**
- **The parts VR changes most are the player's:**
  - the charge in the hand at 0.4 m in stereo;
  - the bolt leaving the real hand (ME1 has none, research/55 section 8);
  - the shell on one's own arms;
  - the dash.

  They need what B gives: exact stereo, any shader, one implementation for the three games.
- **Impacts and crusts at 5-40 m on enemies read fine with the games' own effects.** Later they can be recoloured or
  re-textured natively (A) where the owner wants a different look.
- **Assets come from Jupiter's Stone as baked data, not as Niagara systems:**
  - flipbooks (the Niagara Baker);
  - meshes (FBX or glTF);
  - curves and parameters (JSON written by a UE Python script).

  The project has editor-scripting bridges (`PythonScriptPlugin`, its MCP bridges), so the export can be scripted.

### 7.5 Open questions for the owner

1. **The route.** **Answered 2026-11-23: "Both, host-led"** (route C led by B). Our renderer draws the player's hand,
   body and dash. The games' own effects, or native ones, cover the world. The work is docs/trilogy-plan.md T59.
2. **Replace or add.** **Answered 2026-11-23: replace.** Where ours draws, the game's own part goes (its `CE_` or
   appearance slot set to none, journalled, put back on unload). Impacts and fields in the world stay the game's.
3. **Licence for your own assets in this public repository.** **Answered 2026-11-23: MIT, like the cockpit.** They go on
   Git LFS and are listed in `NOTICE.md`. Not asked: VRhinoFX permission, so no pack effect is an input.
4. **Art direction.** **Answered 2026-11-23**, the owner: "I'd do a blend to get a bit more of a modern look, but we do
   need to stay true to the design language of mass effect". So: Mass Effect's identity (biotics blue-violet with their
   distortion, tech the omni-tool's orange), drawn with modern technique (Pneuma's bend, soft particles, motion-vector
   flipbooks).
5. **The first effect.** **Answered 2026-11-23: the Biotic Charge dash** (ME2, ME3), from the owner's Resonance Blast.

## 8. If B is chosen: the first prototype, step by step

1. **Confirm the per-eye depth on gameplay frames.** Run research/78 section 9's check on ME1 (fake headset, `[Stereo]
   submitDepth = 1`): `snapshots\depth\` alignment (0, 0) on an on-foot frame. B's occlusion stands on it.
2. **The core, game-independent** (`core/vr/Vfx`, unit-tested in `tests/VfxTests.cpp`):
   - emitter kinds: sprite (with SubUV), ribbon, beam (with noise), mesh, distortion sprite;
   - curves over life;
   - a CPU simulation in tracking space;
   - kits as data (cast, travel, impact, linger);
   - an offline preview (`mevr-vfx-preview`, PNGs like `mevr-power-wheel-preview`).
3. **The host's renderer** (`plugin/Vfx`, the shared module for the three hosts):
   - It draws into a layer of its own per eye, with each fragment tested against `plugin/DepthLayer`'s depth (soft particles from the same depth).
   - Distortion samples the eye image Halcyon released (`testloop::SetReleaseTap`, as the scope's picture does).
   - Its swapchain is made through `plugin/Swapchains`.
   - It logs `vfx:` with its cost every 10 s.
4. **The event feed.** A HostServices slot `setVfx` carries a list of {kit, start pose, end pose or actor id, start
   time, lifetime, colour}, size-checked (host and mod deploy together).
   - On ME1 the mod sends it from `game/PowerWheel`'s push cast (the hand, the locked target, the learned release delay).
   - On ME2 and ME3 it follows the game's own projectile actors (`SFXProjectile_PowerCustomAction` and ME2's power
     projectiles) each tick, so the effect stays where the game's hit lands.
5. **Assets:**
   - A UE 5.8 editor script exports a chosen Niagara system's baked flipbooks (Niagara Baker), meshes and parameter
     curves to a folder.
   - `tools/vfx-import` turns them into our kit files and BC7 DDS.
   - The owner's own only; committed on Git LFS, as the cockpit's models are.
6. **Measure:**
   - snapshots of both eyes (the layer composited);
   - the perf probe's render-thread and GPU time with 0, 1 and 20 effects up;
   - then the headset.

## 9. The first kit: the Biotic Charge dash (design, 2026-11-23)

The owner chose the dash first. It is ME2's and ME3's Biotic Charge, built from the owner's Resonance Blast
(`I:\game-asset-pipeline`, `docs/ai-vfx-unreal-state.md` sections 10-12; its clock `runners/resonance_timeline.py`, its
arrowhead `runners/vfx_shell_mesh.py`).

### 9.1 What the games do

ME2 (`SFXPowerScript_BioticCharge`) and ME3 (`SFXPowerCustomAction_BioticCharge`) have the same fields: one adapter reads
both.

| Field | Value | Meaning |
|---|---|---|
| `TeleportStartDelay` | 0.5 s | the departure effect starts |
| `TeleportDelay` | 0.8667 s | Shepard is moved to the target |
| `ImpactDelay_Min` / `_Max` | 1.1 / 1.8 s | the hit is applied |
| `TimeCurve` | 0.2 throughout | the world's time scale during the charge (slow motion) |
| `TimeStingerDelay`, `CameraImpactDelay` | 0.3, 0.5 s | the slow motion's start; the camera's impact |
| `PS_TeleportOut` | `BioVFX_Crt_Praetorian.Particles.Teleport__out` | the departure, at Shepard |
| `PS_TeleportIn` | `BioVFX_B_Vanguard.Particles.Charge_Blast` | the arrival blast, at the target |
| `CrustEffect` (ME2) / `CE_CrustEffect` (ME3) | the lift crust | on the target |
| ME3 `CE_ChargeImpact` | `BioVFX_B_Vanguard.VCFX.Charge_Imp_VCFX` | the impact on the target |
| Range, radius | ME2 40 m, 3 m; ME3 40 m, 2 m (Radius evolution +2 m) | |

### 9.2 What the player sees in first person, and what is ours

| Time (game's) | Resonance's stage | In first person | Ours or the game's |
|---|---|---|---|
| 0-0.5 s | CHARGE | biotic veins crawl over the player's own hands and forearms, sparks on them | ours (replaces the caster crust) |
| 0.5-0.87 s | DISINTEGRATE, PHASE | shards peel off the player's arms and stream forward along the dash toward the target; the arrowhead (four nested shells, `vfx_shell_mesh.py`) flies ahead and lands at the arrival point, its warp bending the room it cuts through | ours (replaces `PS_TeleportOut`) |
| 0.87 s | the teleport | the view is moved by the game | the game's; a comfort dip or vignette is a separate choice [the owner's] |
| 0.87-1.6 s | REFORM, MATERIALIZE | shards converge from behind onto the player's arms; the veins fade; a landing ring at the feet | ours |
| 1.1-1.8 s | the impact | the blast on the target | the game's `PS_TeleportIn`, `CE_ChargeImpact`, the lift crust (the world stays the game's) |

The echoes (Resonance's ghost bodies along the path) are behind the player and are left out in first person.

The look is a modern blend true to Mass Effect, as the owner asked:
- **Colour:** Mass Effect's biotic blue-violet. A white-hot core, violet edges, dark-blue shards with bright heads.
- **Technique:** Resonance's. The bend of the arrowhead's warp (a refraction of the eye image), kite-shaped streak
  shards stretched by speed, fresnel shells, and soft particles against the depth.

### 9.3 Its clock

The game's two delays set the kit's stages: Resonance's 0.30 s charge stretched to `TeleportStartDelay`, and its 0.70 s
teleport put on `TeleportDelay`. Its curves are smoothsteps of the stage times, as in `resonance_timeline.py`.

**Which clock: [verify] in the headset.**
- The charge's slow motion (`TimeCurve` 0.2) slows the world: the kit's own parts run on the player's real time, and the
  game's delays are read in game time.
- How the two line up under the stinger is a headset check.

### 9.4 Built in this order (T59)

1. **`core/vr/Vfx`:** the dash kit's clock and particle states as pure functions of time and the dash frame (A, B, the
   body points). Unit-tested.
2. **The renderer and an offline preview:**
   - `plugin/VfxDraw`, D3D11: sprites, the shell mesh, the warp;
   - `mevr-vfx-preview` writes a first-person strip and a side strip of PNGs over a synthetic room.
3. **The host's layer per eye**, against the depth capture.
4. **The event feed from the mods:**
   - `game/PowerWheel`'s cast, or the game's own `ActivatePower` / custom action start;
   - the dash's A and B from the pawn before and after the teleport;
   - the body points from arm IK.
5. **Replacing the game's departure** (`PS_TeleportOut` and the caster crust, journalled) on ME2, then ME3.

### 9.5 Built: the kit's core and the renderer, offline (2026-11-23)

- **`core/vr/VfxDash`** (game-independent, stateless, `tests/VfxDashTests.cpp`):
  - `ResonanceTime` puts Resonance's clock on the game's two delays.
  - `Evaluate` gives a frame for a time and the dash as the mod sees it: sparks on the arms, the departing stream, the
    re-forming shards, the arrowhead's pose and the landing ring.
  - `ShellMesh` / `ShellDepth` port `vfx_shell_mesh.py`.
  - The tests follow Resonance's own gate: the clock; the break-up on the body; travel; the streaks along the path; the
    arrowhead leading the stream and landing within 12% of B; the ring only after it lands; the re-form from behind;
    a clean end; the world-fixed arrowhead across the teleport; the mesh.
- **What first person changed from the third-person original:**
  - the arrowhead is drawn smaller (radius 0.35, length 1.0) and starts with its whole stack ahead of the eyes;
  - shards are 3 cm and fade out within 0.7 m of the eyes;
  - the re-forming shards pass the head 0.35-0.75 m to its sides, never through the face;
  - after the teleport the crackle gathers on the forearms and hands;
  - a shard still flying at the teleport keeps its path in the world (the body's shape is taken relative to where the
    player stands).
- **`plugin/VfxDraw`** (D3D11, HLSL compiled at start):
  - sprites from a structured buffer: sparks as round glows; shards as soft kites lying along their motion as the eye
    sees it, so a stream flying away radiates from the view's centre;
  - the shells with fresnel, banded rims and travelling lines;
  - a pass bending the eye's own image behind the shells;
  - the ring;
  - everything tested against a linear depth image, with premultiplied output.
- **`mevr-vfx-preview <folder> [--distance m]`** draws it over a grey test room (a pillar beside the path for occlusion, a
  box beyond B). It writes a first-person strip (the player at A, then at B after the teleport), a side strip, and frames
  at 0.36, 0.48, 0.60, 0.76 and 0.86 s Resonance time.
- **Seen in the preview (2026-11-23):**
  - the arrowhead from behind reads as concentric rings leading to the target;
  - the stream radiates toward it;
  - from the side the arrowhead leads the stream to the ring, and the pillar hides what is behind it.
- **Not yet:**
  - the host's layer per eye against the captured depth (T56's capture gives device depth; a conversion to linear metres
    goes with it);
  - the mods' feed;
  - replacing the game's `PS_TeleportOut` and caster crust;
  - the headset.

### 9.6 The look pass (2026-11-23)

The owner, on the first preview: "a useful start but it doesn't really look that great"; wanted better particles,
colours and waves. What changed, in order of what it did for the picture:

1. **Light with no upper limit, a bloom and a white burn.** `plugin/VfxDraw` now draws into its own RGBA16F effect buffer
   and blooms it (five levels down and up, a dual filter). The composite adds it the way light adds to a picture
   (`1 - (1 - scene)(1 - (1 - e^-light))`, so nothing passes white), and burns to white only what is very bright
   (luminance over 2.5).
2. **The effect lights the room.** The kit sends up to four lights (`Frame::lights`):
   - the hands while lit;
   - the stream's light riding in the arrowhead;
   - the flash at the break-up;
   - the landing's flash at B.

   The composite adds them to what the eye sees. It reconstructs each pixel's place from the linear depth, takes its
   normal from the depth's neighbours (the nearer side), and gives it a wrapped falloff. The scene's own colour stands in
   for its albedo.
3. **Distortion.** An RG16F buffer of how far each pixel's picture moves (`Look::distortUv` 0.016 of the view at full
   strength), with a colour split proportional to the move. Four things write to it:
   - the arrowhead's lens;
   - four pressure waves (`Frame::waves`): the floor at A, across the path at the break-out, the landing's shockwave at
     B, a ring around the player at the re-form);
   - shimmer sprites (`SpriteKind::Haze`: the arms, the stream, the landing);
   - the wisps.
4. **Soft energy instead of gems.** The particle kinds are now:
   - needles: a hot core line in a halo, oriented by their motion on the screen;
   - ribbons (`Frame::trails`): each a particle's own path sampled back in time, possible because the kit is stateless;
   - the corona's flames: noise flowing back through a teardrop, drawn out upward, eroded into tendrils as they age;
   - the dragged smoke;
   - motes.

   The kit's noise is a 256x256 tileable texture made at start: two fbms, ridged filaments and a coarse fbm.
5. **Flow.** Every departing path spirals about the dash's line (1 to 2.5 turns, either way) with its own small
   turbulence.
6. **A palette by heat** (`vr::vfx::Heat`): white-hot, electric blue, blue-violet, deep violet, then the dark-energy
   smoke. Wisps colour themselves by their own density.
7. **The arrowhead as a lens.** Its own light is now faint contour lines and energy flowing back along it; the bend of
   the picture is the main thing.

Things streaming away fade within 0.4-1.6 m of the eyes (they had piled into white in front of the face); what sits on
the arms keeps its 0.25-0.7 m fade.

To check it: `mevr-vfx-preview <folder>` writes the strips, key frames (1280x720: first person, a chase camera from behind
and above) and `hands-020/080.png` (looking down at the hands). `--distort 0.06 --bloom 0` exaggerates the distortion and
turns the bloom off, to see that the distortion works.

What would raise it further: the owner's own baked flipbooks (research/86 section 8 step 5) in place of the procedural
noise; then the headset.

### 9.7 In the game: ME2's eyes and the Charge's feed (2026-11-23)

**What ME2's charge does** (its script, read with `conversation-scan --script grep:Teleport --only BioP_Char.pcc`; the text
stays in scratch):
- Every phase of a power script starts with `SFXGame.BioPowerScript.StartPhase`; the charge calls it first, as its super.
- In the casting phase the charge:
  - asks the game for slow motion (`TimeCurve` 0.2 over `ImpactDelay / CounterTimeScaleValue`);
  - sets the caster's `CustomTimeDilation` to `CounterTimeScaleValue` (5), so the caster's own timers run at about real time;
  - sets three timers on the caster: `StartTeleport` at `TeleportStartDelay` (the departure's particles at the caster), `Teleport`
    at `TeleportDelay` (a projectile toward the target, the pawn moved to `CachedTeleportLocation` and hidden), `Impact` at
    `ImpactDelay` (1.1 to 1.8 s by the distance over 40 m: the pawn shown, the blast, the shield);
  - plays the `SFXCameraTransition_VanguardSlam` camera and ignores look and move input until the impact.
- `CachedTeleportLocation` comes from `ValidateTarget`: short of the target by the larger collision radius plus 120 units, else
  beside or past it.

**The pieces:**
1. **The mod: `game/PowerVfx`.**
   - A CallFunction post-handler on `BioPowerScript.StartPhase`. The charge script is recognised by its class's name: its class
     lives in the level package BioP_Char, so it isn't resolved at start; its fields are resolved at the first cast.
   - The next tick confirms the cast: the script's `Caster` is the player's pawn, and the pawn runs at the counter time scale.
   - Each tick it sends the clock (real time since `StartPhase`), A (the floor under the pawn at the cast), B (the floor under
     `CachedTeleportLocation`) and the drawn arms' bones, all in tracking space, through HostServices v45 `setVfx`
     (`vr::vfx::DashEvent`). One last event with `active = 0` ends it.
   - The pawn's jump is logged against `TeleportDelay`, to check the clock.
   - **Off by default** (`[Vfx] dash = 0`): without the depth capture the kit draws over walls, and the feed hasn't seen a real
     cast. Then no handler is registered and the CallFunction hook isn't asked for; `mevr vfx dash` still works.
2. **The host: `plugin/Vfx`** at the new seam `MevrSeams::EyeEffects`.
   - ME2's renderer calls the seam in `CopyTextureToEyeFullFrame` right after the eye's copy, only for the stereo pair's tagged
     eyes, with the pose and FOV the image is submitted with.
   - The host:
     - runs the event's clock on between the mod's ticks;
     - evaluates the kit once a frame (both eyes share it);
     - copies the image (the scene);
     - draws with `plugin/VfxDraw` on its own device context state, against the world depth of the eye's render pass
       (`depth_layer::capture::PeekWorld`, the engine's device depth turned into metres by the projection's range;
       `Inputs::depthA/B/UnitsPerMetre`).
   - The shaders compile on a worker thread at the first stereo frame. Compiled at the first use they had stalled the render
     thread 280 ms in the run below; the worker is built after it, not yet run in the game.
3. **The test without the power:** `mevr vfx dash <metres> [at <game seconds> [holdS]]` (ME1, ME2 and ME3 consoles). A dash
   straight ahead of the pawn; with `at`, the kit is held at that moment for snapshots. The `at` time is the game's clock:
   0.66 s is mid-flight, 0.86 s the teleport.

**The run** (fake headset, ME2, Freedom's Progress Save 4, session `20261123-112822-359-LE2-vfx-dash`, `prep.ps1
-SubmitDepth`):
- The kit was drawn into both eyes, a consistent stereo pair, with the eye's depth (both eyes aligned (0, 0)).
- Mid-flight: the streaks swirl down the dash, the smoke follows, and the snow under the stream takes the blue light.
- At 0.86 s the arrowhead stands at B with its ring.
- A live 10 m dash ran its 2.02 s and ended cleanly.
- Cost on the render thread: 0.06-0.3 ms an eye, after the first compile, which this run still did on first use.

**Not yet (each named where it lives):**
- **The real cast:** both careers on this machine are Soldiers; the Charge feed needs a Vanguard save. Then check: the
  StartPhase confirmation, B against where the pawn lands, and the clock (the jump line).
- **The depth needs the depth layer's spike** (`[Stereo] submitDepth = 1`). Without it the kit draws over everything and
  lights nothing. The capture should run whenever the VFX want it.
- **The game's own departure is still drawn:** `PS_TeleportOut` at 0.25 scale and the caster's crust. Replacing them is
  research/86 section 9.4 step 5.
- **The VanguardSlam camera in VR**, and the comfort dip at the teleport (the owner's call).
- **ME3's adapter:** `SFXPowerCustomAction_BioticCharge`, and its renderer's call of `EyeEffects`.
- **LE1:** the power-wheel casts, and `PeekWorld` from the one-Draw capture.
- **ReflectCheck rows** for `BioPowerScript.StartPhase` and `Actor.CustomTimeDilation`; the charge script's fields can only
  be checked when BioP_Char is loaded.
- **The GPU's cost**, with the perf probe.
- **The headset.**

### 9.8 Depth in normal play, the test's teleport, the caster's clock (2026-11-23)

1. **Depth for the VFX whatever the depth layer says.** `plugin/DepthLayer` has a capture-only mode: same taps and pair latch
   as the layer, no swapchain, nothing submitted.
   - It runs on hosts whose capture offers its depth (`capture::OffersPeek`: the sequels, not ME1) with `[Vfx] on`.
   - The taps copy only on gameplay frames while a dash is fresh (`vfx::WantsDepth`), so ordinary play copies nothing.
   - Its render taps are hooked at attach with `[Stereo] submitDepth = 1`, or with `[Vfx] on` and `dash = 1` (`RenderLevers`;
     only where one-Draw stereo stands down, so never ME1). The feed is off by default, so players get no new hooks; a test
     dash has depth only with `[Vfx] dash = 1` at the game's start (then `mevr vfx feed off` if the game's casts shouldn't
     feed it).
   - Run (ME2, the layer off): 586 of 588 eye draws had the eye's depth.
2. **The test dash teleports like the game:** `Actor.SetLocation` to B at `TeleportDelay`; seen at 0.872-0.883 s against
   0.8667. `stay` keeps it in place; a held test never moves. The test knows no walls: a few in a row walked Shepard into a
   building. Reload the save between them.
3. **The caster's clock.** The kit's clock is the game's own for the charge's timers: the world's `TimeSeconds`, times the
   caster's `CustomTimeDilation`. A `pause` freezes the kit with the game's effects (how `tools/le2-halcyon-run/vfx-dash.ps1`
   snapshots a moment).
4. **The real cast on this machine: not reached that day; reached on a Soldier since (section 9.10).** Both careers are Soldiers.
   - The shipped build has no cheat manager: `givepower` and `EnableCheats` do nothing.
   - The first `mevr vfx givecharge` asked for the power's class by name, which no loader finds (section 9.10 says why and what
     works).

### 9.9 The landing as a burst, and the body's projection (2026-11-23)

The owner, on the landing rings: "not that compelling ... something more like a partial explosion, very similar to what the game
already does"; and, of their own charge: "projections of our body disintegrated".

1. **The landing is a burst at the game's impact**, not rings at the teleport.
   - The arrowhead fades as it arrives; the ring is gone.
   - At `ImpactDelay` (the event carries it and the charge's `CachedTarget`), 0.6 m toward the player from the target's
     centre (its body hid the flash), opening away from the player:
     - a small blue-white flash: a charge ends at melee range, about a metre from the eyes, and the first version whited the
       view out;
     - debris thrown in a hemisphere;
     - eight small wisps of smoke: at 34 large ones the game showed a wall of smoke a metre away;
     - shimmer;
     - a shock front facing the player that bends the picture with a faint edge;
     - a ring along the floor;
     - the room lit.
   - In ME2 after the test's teleport: debris around the hit, the ground rippling, the view clear.
2. **The body's projection** (Resonance's hologram and echoes; `Settings::projection`, on).
   - A body of light in a charge pose at the player's height, lunges from 0.9 m ahead of the player to B level with the stream's
     front. The pose: leaning, the lead fist out, the other arm swept back, the legs in a stride.
   - It sheds from its back as a dissolve front eats it.
   - Five echoes are born where it passes and dissolve over half a second.
   - It is made of points over 15 capsules (none inside another part), brightest at the outline, the dissolve's edge burning
     (`SpriteKind::Point`).
   - It replaces the arrowhead (`Settings::arrowhead`, off with it) and carries the stream's light; the stream is thinner
     while it runs.
   - In first person it is ahead of the player through the flight: the teleport hasn't happened.
   - In ME2 at 0.61 s: a body of light lunging ahead through the room, the room lit blue.
   - Not yet: the pose from the player's own arms.
3. **The host evaluates the kit,** so a change to `core/vr/VfxDash` needs the host redeployed (the game closed), not only the
   mod's hot reload.

What the owner asked to see, the game's own effect beside ours, needs the real cast (point 4 above): section 9.10.

### 9.10 The Charge on a Soldier, and the game's own effect beside ours (2026-11-23)

The owner asked to see the game's own Biotic Charge without our VFX, and for a QA system that sets up any class and power on every
game (its own session; this section is the ME2 power grant it builds on).

1. **How ME2 loads a power it hasn't loaded** (its script, read with `tools/conversation-scan --script grep:LoadSeekFreeObject`):
   - Every class, power and heavy weapon outside the level's packages comes through `SFXEngine.LoadSeekFreeObject(ObjectName,
     class'Class')`, asked only when `SFXEngine.IsSeekFreeObjectSupported(ObjectName)` says yes (`SFXPowerManager.LoadPowers`,
     `AddPowerByClassName`, `SFXSaveGame.LoadPower`, `SFXPawn_Player.PostBeginPlay`).
   - What it supports is `BioGame/Config/BIOEngine.ini`'s `[SFXGame.SFXEngine] DynamicLoadMapping=(ObjectName=...,
     SeekFreePackageName=...)`, 178 rows: the six `SFXGamePawns.SFXCharacterClass_<Class>` (each its own package,
     `SFXCharacterClass_<Class>.pcc`), the heavy weapons, the weapon families, and the bonus powers' `_Player` classes.
   - The class powers are not rows: they ship inside their class's package. `SFXGameContent_Powers.SFXPower_BioticCharge` by name
     returns None, and `DynamicLoadObject` doesn't load a seek-free package either.
2. **What works** (`mevr vfx givecharge`, `game/PowerVfx`):
   1. `LoadSeekFreeObject("SFXGamePawns.SFXCharacterClass_Vanguard", class'Class')`. The whole package comes in: the Vanguard's
      class and its powers' classes (`SFXPower_BioticCharge` with its evolutions `_Radius` and `_Slam`, Shockwave, Pull,
      `VanguardPassive`, Incendiary and Cryo Ammo `_Vanguard`).
   2. In the same call, the power class: found by scanning the object table for children of `SFXGame.SFXPower` named
      `SFXPower_BioticCharge` (a `ClassRef` by path didn't find it). Nothing holds a seek-free object, so the next collection frees
      the package's objects; `PostBeginPlay` makes its `new(Self) CharacterClass` at once for that reason. Once the power exists it
      holds its class.
   3. `SFXPowerManager.AddPower(class)` on the player's `BioPawn.PowerManager`, then the power's `Rank` 1, as the shipped but unused
      `BioCheatManager.GivePower` does.
   - Seen on Save 4 (a Soldier): `AddPower called true: SFXPower_BioticCharge ... SFXPawn_PlayerSoldier_1.SFXPower_BioticCharge_0`;
     the hand's wheel then lists Biotic Charge, and equips it.
   - `SFXGame.pcc` still has `BioCheatManager` (GivePower, FindPowerClass, FindWeaponClass); the controller's `CheatManager` is None
     in the shipped build. Whether `PlayerController.AddCheats(true)` makes one is untried (the QA session's).
3. **The feed never saw a real cast until this day.** Section 9.7's handler was a script-call (CallFunction) post-handler on the
   base `SFXGame.BioPowerScript.StartPhase`, and two real casts at a drone gave 0 phases:
   - `StartPhase` is an `event` that ME2's script never calls (no caller in `SFXGame.pcc`): the power's native code sends it,
     through ProcessEvent.
   - Both hooks match the function that runs, and the engine runs a script's override: `SFXGameContent_Powers.
     SFXPowerScript_BioticCharge.StartPhase` (one of 28 overrides in memory on Save 4), not the base. A ProcessEvent handler on
     the base also saw nothing.
   - `game/PowerVfx` adds both handlers on the charge's own `StartPhase` once its class is in memory (at startup, then every 2 s
     while the feed or a freeze wants it; again for a new function after a level loads the class again). Handlers added after
     the hook is in are safe: both handler tables reserve their room up front (`engine/ProcessEvent`, `engine/CallFunction`).
4. **Moments of a real cast, frozen** (`mevr vfx freeze <s> ... | off`): armed, the mod watches the charge whatever the feed, and
   pauses the game (the console's `pause`) when the dash's own clock (the caster's game time) passes each moment. With the feed off
   nothing goes to the host: the game's own effect alone. `tools/le2-halcyon-run/vfx-dash.ps1 -Only strip [-Moments ...]
   [-StripFeeds off,on]` casts twice at a drone 10 m ahead, the feed off then on, a snapshot at each frozen moment, the same
   moments in both.
5. **What else stood between the push and a real cast** (each found with `mevr calltrace <s> startphase charge ...`):
   - **The Charge takes the game's own selection, not the push's target.** `SFXPowerScript_BioticCharge.CanStartPower` reads
     `BioPlayerController.m_oPlayerSelection.m_oCurrentSelectionTarget`; `ActivatePower`'s `oTarget` is ignored, so every
     hand-locked Charge the reticle hadn't picked was refused (`PlayFailedChargeEffects`). A player-facing bug of the hand power
     wheel on ME2: `game/PowerWheel`'s push now puts the lock's target in the selection for the `ActivatePower` call and the
     game's back after (the game picks again each tick; journalled `PowerWheel.SelectionTarget`).
   - **Drones refuse to be charged** (`SFXPawn_AssaultDrone` overrides `BioPawn.CanBeBioticCharged`, which says yes), and Save
     4's Vorcha area spawns only drones: `mevr vfx chargedrones on|off` answers the override yes for tests (test only, off by
     default).
   - **The caster's dilation read a tick late:** the casting phase sets `CustomTimeDilation` 5 inside the call; a tick later it
     read 1.00, so the feed refused the cast. It is read as the call returns now (logged per phase).
   - **The class index misses a level's class** that arrived in reused slots with the object count unchanged (the reflection
     layer rebuilds only on a new count; the family of gotchas/stale-class-index): `mevr instances SFXGame.SFXPawn_AssaultDrone`
     said "no such class" with four drones alive. The test's hooks find the drone's class by scanning live class objects;
     `vfx-dash.ps1` lists drones through the base class `SFXGame.SFXPawn`.
   - The drones' area streams in after a load (the script waits for its factories), and after a charge Shepard stands 8.7 m on
     (`mevr setloc` him back between casts; the eyes are scanned again before each).
6. **Seen** (session `20261123-135126-844-LE2-vfx-charge`, `vfx-dash-143552` the game alone, `vfx-dash-144130` with ours; both
   from the same spot; the left eye at 0.15, 0.40, 0.60, 0.80, 0.96, 1.10, 1.26, 1.40, 1.71, 2.21 s):
   - The kit's clock against the game's: `the pawn moved 8.7 m at 0.868 s (TeleportDelay 0.867: the kit's clock is +2 ms off)`.
   - The game alone: blue biotic flame crawls over the arms and the floor while charging; the view jumps 8.7 m at the teleport;
     the impact (here with the drone's own orange death explosion and white arcs) and a blue wash over the whole view around
     1.4 s that fades by 2.2 s.
   - With ours: our body of light lunges ahead with the stream from 0.4 s, the impact cluster at the target, sparks through the
     blue wash. The drone's death differed between the two casts (no orange cloud in the second), so not every difference is
     ours.
   - No eye depth in this run (`0 with the eye's depth`): the depth taps hook at attach only with `[Vfx] dash = 1`, and the feed
     was turned on live. A humanoid target, with depth, is the next comparison.
7. **The owner's refusals and the late hit** (2026-12-02, the owner's ME2 session 22:01-22:14, a Vanguard; `game/BioticCharge`,
   docs/systems/powers.md "ME2's Biotic Charge"). The owner: about 15 Charges at a target the game showed as valid, Shepard saying
   he had no target each time but a few; and the blast "doesn't seem to happen once I charge".
   - **What the log showed:** 3 of 15 charged (at 19.5, 6.0 and 15.6 m); the refusals came in runs after a success and at 26 to
     29 m; no refused lock was "behind cover" (the push's own seek). Every refused cast was logged "started": the mod reported
     `ActivatePower`'s answer, which is true whenever the power manager takes the request, and the Charge's own check runs inside
     or after it with no answer of its own but Shepard's line. The game's own gaze selection matched the lock in two of the three
     successes and in three refusals, so the selection alone doesn't decide it. The log can't say which part of the check refused.
   - **The check, in order** (read from `SFXPowerScript_BioticCharge` in `BioP_Char.pcc`, described here in words): the caster must
     be human-controlled (`Pawn.IsHumanControlled`); the target is the controller's selection
     (`BioPlayerController.m_oPlayerSelection.m_oCurrentSelectionTarget`); hostile (`BioPawn.IsHostile`); `ValidateTarget`: drawn
     within the last 0.5 s (`Actor.LastRenderTime` against `WorldInfo.TimeSeconds`), `BioPawn.CanBeBioticCharged`, and one of three
     landing spots reachable (`TryMove` short of the target by its collision radius plus 120 units, at it, and half-way); then a
     `FastTrace` from `CameraCache.POV.Location` to the target's head (aim node 1) or chest (aim node 4), the failed line kept in
     `FailedLineCheckStart`/`End`/`Name`. Any failure plays `PlayFailedChargeEffects` (the "no target" line). Candidates for the
     night: the far targets' landing spots (26-29 m on a mech-strewn yard), the line from the camera (the camera is the game's, not
     the eyes: `engine/SelectionGaze` swaps it to the head only for the selection search), the 0.5 s render age right after a
     success (the dash's slow motion and camera transition), or a check run a tick after the push restored the game's selection.
   - **Instrumented:** post handlers on `CanStartPower` (ProcessEvent and CallFunction) and `ValidateTarget` read the check's state
     (`CachedTarget`, the render age, `FailedLineCheckEnd` zeroed before each check so a stale one isn't read) and log `biotic
     charge: the game admitted|refused the Charge at <who> ...: <why>` with the first failing part. A refusal inside the hand
     wheel's `ActivatePower` call makes the cast a refusal (`powerwheel: ... the game refused it: <why>`, the buzz). For a check run
     later (within 1.5 s), a CallFunction scoped handler on `Pawn.IsHumanControlled`, entered only from `CanStartPower`
     (`engine::call_function::ScopedCallerFunction`), puts the lock's target in the selection for that check and back after (FastTrace
     has its own opcode and skips CallFunction, so the scoped handler is on the call before it). `mevr powerwheel charge` counts
     refusals by reason.
   - **The hit:** `StartPhase` sets `ImpactDelay` = Lerp(`ImpactDelay_Min`, `ImpactDelay_Max`, distance / 4000 units clamped), 1.1 to
     1.8 s, and timers on the caster: `Teleport` at `TeleportDelay` (0.867 s) and `Impact` at `ImpactDelay`; the world slows by a
     `SFXGame.TimeDilationCurves` entry lasting `ImpactDelay / CounterTimeScaleValue` while the caster runs at `CustomTimeDilation`
     5. `Teleport` launches the projectile at the speed that arrives at `ImpactDelay` and moves Shepard; `Impact` deals the hit.
     So the blast waited 0.23 s (point-blank) to 0.93 s (40 m) after the move, 0.34 to 0.57 s at the owner's distances, while our
     dash (section 9.11) puts the view at B at the teleport. `[PowerWheel] chargeImpactOnArrival` (on by default) calls
     `Actor.SetTimer(TeleportDelay + 0.05, false, 'Impact', script)` on the pawn after `StartPhase` (the same function's timer is
     reset, not doubled), writes `ImpactDelay` (the projectile's speed and `game/PowerVfx`'s burst and thump read it after), and
     sets the newest curve entry's `TotalTime` to the new length over the counter, so the slow motion ends with the hit. The damage
     immunity keeps the game's length (a little longer than needed). Logged `biotic charge: the hit on arrival: ...` and `the hit
     came X s after the casting phase began`.
   - **Seen in the headset** (the owner, 2026-12-02 23:37-23:38, build e9ae7204, the sabotaged mechs at Freedom's Progress; "this
     looks a lot better now"): three fist-push Charges, all admitted inside the cast's call (the hooks found the class 27 s
     before the first); `the hit on arrival: at 0.917 s, 0.05 s after the move (the game's 1.444 / 1.315 / 1.359 s)` and `the hit
     came 0.872 / 0.878 / 0.879 s after the casting phase began`: about half a second sooner than the game's. No refusal that
     session, so the night's cause is still unnamed; the verdict lines will name it when it comes back.
   - **Still to verify:** Save 4 with a Vanguard (`tools/qa-combos/specs/le2-vanguard-charge.json`) at the drones,
     `mevr vfx chargedrones off`: the verdict "can't be charged"; `on`: admitted, and `the hit came` about 0.92 s (0.867 + 0.05)
     with the drone killed at the landing; `mevr powerwheel charge impact off` puts the game's time back. Then the owner's next
     tries: the verdict lines name the failing part, and the next fix follows from it.

### 9.11 The player's move through the charge: a dash (2026-11-23)

The owner asked whether a partial fade to black or something else should carry the feeling of moving through space. Three
options went to them (a dash, a biotic blink, the instant snap); they chose the dash, as the one behaviour, with no setting.

1. **What the game does in first person:** at `TeleportDelay` (0.867 s on the caster's clock) the pawn moves 8.7 m (Save 4's
   drone) in one frame, and the first-person view with it: an 8.7 m snap with nothing around it. The game also sets
   `IgnoreLookInput` and `IgnoreMoveInput` for the charge; the head still turns.
2. **The dash** (`core/vr/VfxDash`'s `vfx::move`, unit-tested in `tests/VfxDashTests.cpp` `TestMove`):
   - **The sweep:** over the last `sweepS` (0.18 s) before `TeleportDelay` the view moves from A to B, eased in and out
     (smoothstep: peak about 72 m/s for 8.7 m), in a straight line, never turned. It runs **before** the teleport because the
     game's camera is then still at A, so everything the sweep passes is in front of it and drawn (after it, the space between A
     and B is behind the game's camera and culled).
   - **The hold** (`move::Step`, the host's per-frame state): the view's base is kept at `anchor + sweep * (B - A)`, the anchor
     the game's camera where the sweep began, so the pawn's own small moves change nothing and the game's teleport landing a frame
     early or late moves nothing. After the sweep the view stays at B until the game's camera lands there (or 0.25 s), then the
     remainder eases out over 0.12 s; if the charge never moved the pawn, the view goes back over 0.35 s. The tests step 120 frames
     at 90 Hz with the landing early, on time, late and never: no frame moves the view more than 0.9 m.
   - **The tunnel:** centred on the head (the periphery's motion is what makes a move sickening; never the target's), closing over
     0.10 s before the sweep, closed through it, opening over 0.30 s after the teleport. Partial: the edge keeps 15% of the world
     with a deep biotic tint; our effect draws on top, undimmed (`plugin/VfxDraw`'s composite, the `move` constant).
   - **The streaks:** the world smeared toward where the dash heads (a zoom blur along the travel direction, 6% of the way at the
     peak), with the sweep's speed.
   - **The hands:** a hum building while it charges (0.10 to 0.35), a surge through the sweep (0.75), a kick at the teleport and a
     thump at the impact (`game/PowerVfx` `Buzz`, `HostServices::hapticPulse`); nothing while paused or for a held test moment.
3. **Where:** the mod adds `worldMove` (B - A in world units) to the dash event (`DashEvent` grew: host and mod deploy together);
   the host's `vfx::ViewMove` answers the new seam `MevrSeams::ViewMoveOffset` in ME2's view hook (`calcview_hook.cpp`, `[MEVR]`,
   next to `FloorViewTranslation`: the offset joins the floor lift and the lean as one world translation of both eyes; the second
   pass reuses the first's). It runs with the feed (`[Vfx] dash`, off by default until the headset), for real casts and for tests
   that move the pawn (`mevr vfx dash <m>`). ME3's view hook doesn't call the seam yet (its charge isn't fed).
4. **Seen in ME2** (session `20261123-152413-729-LE2-vfx-move`, `vfx-dash-154650`; a real Charge on Save 4 frozen at 0.63, 0.71,
   0.75, 0.79, 0.82, 0.86, 0.90, 1.06, 1.21 s; the left eye): the view leaves A as the tunnel closes (0.71), runs down the walkway
   with the floor and rails streaking toward the target (0.75-0.82), is at the landing at 0.86 (the container wall close, the edges
   dark) before the game's teleport (the pawn moved 8.8 m at 0.885 s on our clock), and stays there through it; the tunnel open by
   1.06. No frame showed a part of the world missing on the way (the game's camera at A sees it all).
5. **A pause mid-sweep** (found in that run's first try: the frozen 0.864 s frame showed the view back at A): the host ran the
   dash's clock on between the mod's ticks during the pause (up to 66 ms), past the sweep's end, and the hold's wait for the
   teleport counted real time, so after 0.25 s of pause it eased the view back to A. Fixed: the event says whether the clock runs
   (`DashEvent::running`, 0 while the game is paused or a test moment is held: nothing runs on), and the wait counts the dash's own
   clock (`HoldInput::clock`; `TestMove`'s pause case: 3 s paused at the sweep's end, the view stays at B, no step after).
   `vfx: move:` traces the hold frame by frame for each dash (240 lines at most, a pause's repeats left out).

### 9.12 The renderer in ME1's and ME3's eyes (2026-11-23)

Every renderer now calls `MevrSeams::EyeEffects` for its head-tracked world eyes, with the pose and FOV each eye image is
submitted with; never for the 3D cinema screen, a head-locked cinematic (Halcyon's VR cine with head tracking off), the flat
panel or a menu. The kit, `plugin/Vfx` and `plugin/VfxDraw` are unchanged.

1. **ME3** (`src/halcyon/le3/me2_xr.cpp`, as ME2's): `CopyTextureToEyeFullFrame` calls the seam right after `CopyIntoImage`,
   with its tag's pose and FOV, when its new argument `mevrEffects` is set. Only the Stereo 2 pair's two copies set it:
   `!mevrScreenNow && !sfrLockedCine`. The AER paths and the flat panel pass nothing.
   - ME2's call (`src/halcyon/le2/me2_xr.cpp`) now has the same argument and the same rule. Before, any copy with a tag drew
     the effect, the 3D screen's eye images included (a dash during a cutscene can't happen; a test dash could).
2. **ME1** (`src/halcyon/le1/xr_session.cpp`): its eyes are filled before the pose they are declared with is known. The copy
   (`CopyStereoPassCaptureToEyes`) runs early in `RunFrame`; the pose tag (the delayed rendered-at pose, the frozen tag of a held
   pair) is chosen about 600 lines later, just before the projection views are built, and its history and lane latch are
   statics of that block, so it can't be worked out twice. So:
   - `MevrSeams::EyeEffectsWanted()` (new, `plugin/Seams.cpp`: `vfx::Prepare()` then `vfx::WantsDepth()`: on, and a dash or
     the biotic hand fresh) is asked on each Stereo 2 frame that isn't the 3D screen or a head-locked cine.
   - While it says yes, the pair's two images stay acquired after their fill (`MevrReleaseEyeImage` in the raw copy and the blit,
     `g_mevrEffectsHold`).
   - After the projection views' loop, `MevrEyeEffectsSubmit` draws the effect into each held image with its view's declared
     pose and its FOV before the runtime's crop (the image's whole window: the crop only narrows the rect), then releases it.
     The release still comes before xrEndFrame and before anything reads the images: the test loop's snapshot and the scope's
     copy, which tap the release, see the effect.
   - Every other frame releases at once, as upstream: players without a dash run exactly upstream's order.
   - `vfx::Prepare()` (new in `plugin/Vfx`: the settings and the shaders' compile, once) because ME1 calls `DrawEye` only while a
     dash runs; without it the first dash of a session would draw nothing until the compile (about 0.4 s) finished.
   - ME1 has no eye depth for it (`capture::OffersPeek` false): the effect is drawn over everything and lights nothing.
3. **The mods** already sent the dash on every game: `game/PowerVfx` is built for all three, HostServices v45 `setVfx` is
   served by all three hosts, and `mevr vfx` is in each game's console. Only ME2 feeds a real cast; ME3's view hook doesn't call
   `ViewMoveOffset`, so a running test dash on ME3 isn't swept.

**Seen on the fake headset** (`mevr vfx dash 8 at 0.6 <holdS>`, then `at 1.3`, each with `tools/snapshot.ps1 -Delay`):
- ME3 (`prep.ps1 -Game LE3 -RendererPreview`, `John_12_Vanguard_021024_46e6e39\Save_0031.pcsav`, the Normandy's corridor):
  at 0.6 s the body of light lunging down the corridor with the stream and the floor's grating bent under it, in both eyes, a
  consistent pair; at 1.3 s the burst over the CIC's table, its shock front bending the picture; nothing after the dash.
  394-606 eye draws every 10 s while held (the game at 15-42 fps), 0.08-0.36 ms of the render thread an eye (the first draw 87
  ms: the renderer's resources), no eye depth (the depth taps hook at attach only with `[Vfx] dash = 1`). Snapshots `2026-11-23_17-02-33-882`,
  `17-03-00-238`, `17-03-25-769` (none) in `%LOCALAPPDATA%\MEVR\snapshots`.
- ME1 (`tools/fake-headset-session.ps1`, the development build from build-trilogy, session
  `2026-11-23_17-06-42-vfx-seams-le1`): the shaders compiled at the first Stereo 2 frame (427 ms, on the worker), the same
  body and stream in both eyes at 0.6 s, the burst at 1.3 s; 414 eye draws in the 6 s held dash, the first 36 ms, the rest
  0.86 ms of the render thread on average. The snapshots (taken at the release) show it: `2026-11-23_17-08-58-559`, `17-09-15-668`,
  `17-09-26-728` (none).

**Not yet:** ME3's Charge feed (`SFXPowerCustomAction_BioticCharge`) and its view's sweep; ME1's power-wheel feed and its depth
(the one-Draw capture); the effect's frame cost in the GPU; the headset.

## 10. The audit: the games' own biotic effects as the headset shows them (2026-11-24)

The owner, 2026-11-24: "I think we'll be keeping the games charge effect and ours is an addition. For throw and pull I'd
actually see if we can reference the vfx for mass effect Andromeda if the base game doesn't already have a good baseline to
augment. Let's have you run the audit first, then bolt."

So:
- **The game's own Charge stays, and ours is added to it.** T59's "replace the game's departure" is dropped.
- **Andromeda is the reference for how Throw and Pull look.** We take the look only; none of its files.
- **The order:** the audit first, then the bolt (shape A).

### 10.1 How it was run (repeatable, unattended, about 2 minutes a power)

1. **A combination per game** (tools/qa-combos, research/88):
   - **ME2,** `specs/le2-adept-biotics-audit.json`: Save 4 made an Adept with Throw, Pull, Warp, Singularity and Shockwave, plus the bonus powers Barrier, Slam, Reave, Stasis and Dominate.
   - **ME3,** `specs/le3-adept-biotics-audit.json`: the Firebase Dagger quicksave made an Adept with Warp, Throw, Pull, Singularity, Shockwave, Cluster Grenade and Stasis. The Vanguard's Nova (`Discharge`) doesn't load on an Adept.
   - **ME1,** `specs/le1-biotics-audit.json`: UNC20, with the bonus talents Throw 49, Lift 50, Warp 56, Singularity 57, Barrier 63 and Stasis 64, and three hostile soldiers from `mevr spawnpawn`.
2. **`tools/power-vfx-audit.ps1 -Game LE1|LE2|LE3 -Holder <you> [-Powers ...] [-Moments ...] [-Pitch deg]`** casts every power on the wheel in turn. After each cast it freezes the game at the same moments and snapshots both eyes at each. It uses three new test-only commands in `game/PowerWheel`:
   - **`mevr powerwheel freeze <s> ...`** pauses the game at those moments after every cast the module makes.
     - The moments are on the world's clock (`WorldInfo.TimeSeconds`), which stops while the game is paused.
     - The status JSON's `castFreeze` counts the freezes.
   - **`mevr powerwheel biotics off|on|auto`** turns biotics by gesture off for the session, so every biotic power gets its own tile and the push casts it. It is never written to the settings file.
   - **`mevr powerwheel anyplace on|off`** lets a target power with no enemy locked fly to where the hand's ray lands.
     - ME3's loaded fixture has no live enemies (research/88 section 6), so this is how ME3 casts at all.
     - With it on, ME3's own range check is left to the game.

   How each game gets a target:
   - **ME2:** the level's drone factory makes a drone, the script brings it 10 m ahead and pushes at once, because the squad shoots it within seconds.
   - **ME1:** Shepard is turned to the nearest pawn the lock lists (`mevr qa place`).
   - **ME3:** the casts go to a point on the floor 7 m ahead. `-Pitch -12` tips the hand's ray down so it lands.

   Only the left hand is replayed (`tools/make-power-recording.py`), held raised 0.45 m ahead, 0.20 m left and 0.10 m down; the right hand isn't replayed.
3. **`python tools/vfx-audit-sheet.py <audit folder> [--width] [--crop x0,y0,x1,y1] [--power]`** makes a contact sheet per power: each frozen moment's two eyes side by side. The sheets are game imagery, so they stay in the run folder.
4. **The runs,** all under `%LOCALAPPDATA%\MEVR\sessions`:
   - ME2: `20261123-233546-699-LE2-vfxaudit` (`vfx-audit-233952`, `-234227`, `-000132`).
   - ME3: `20261124-000803-668-LE3-vfxaudit` (`vfx-audit-002315`, `-002508`).
   - ME1: `2026-11-24_00-34-48-vfxaudit\vfx-audit`.

   Every stretch was restored with 0 differences. On ME1, 25 saves were unchanged and 3 restored.

### 10.2 What the eyes show

Both eyes agree in every frame of every game. The games' effects are placed in the world; no effect showed in one eye only.
What differs between the games is where the effects start and what comes near the face.

| | where the cast starts | what flies | near the face | verdict |
|---|---|---|---|---|
| **ME1** | The caster crust on the tracked left hand (a purple crackle, 0.3-0.9 s). Stasis's beam leaves the hand. | **Nothing.** Throw, Lift, Warp and Singularity just appear at the target 0.6-0.85 s after the cast. | **Throw and Lift fill both eyes with pink flecks for 0.1-0.3 s. Warp, Singularity and Stasis lay a grey haze over the upper view for up to 0.9 s.** Both come from the appearance's framebuffer effect. | The bolt is ours to draw. The framebuffer effect has to go in VR. |
| **ME2** | The charge burns on the tracked left arm (0.05-0.35 s). | The projectile leaves **Shepard's animated body**: Throw from his open right hand; Pull, Warp, Singularity and Reave from his chest. | **The cast animation brings the torso (Pull, Warp, Reave, Singularity) or the right arm (Throw) in front of the eyes at 0.3-0.5 s.** Throw's refraction sphere passes right in front of the eyes at 0.33 s and magnifies what is behind it, like a lens. Pull's bright cone shoots out of the chest. Warp darkens the whole view for 0.3-0.5 s. | The projectile should start at the tracked palm. The body's cast motion is T55's. |
| **ME3** | The tracked left hand: Throw's orb appears at the fingertips at 0.32 s, and Pull, Warp and Singularity start from the same place. | The projectiles fly out from the hand, as they should. | **Shockwave's first eruption, 1-2 m ahead, whites out about 80% of both eyes at 0.3-0.4 s. Warp hitting a point 7 m away whites out about 60% at 0.42 s. Pull's release draws a horizontal flare streak across the whole width.** The cast animation takes the right arm off the rifle and sweeps it across the lower view (0.2-0.8 s). The Cluster Grenade appears mid-air 4 m out, so its throw isn't seen. | The origin is right. The flashes need taming. |

These looked fine in all three games:
- **The effects at the target:** Slam, Stasis's bubble, Reave's swirl, Pull's lift and Singularity's field.
- **Barrier:** a sheen on the arms and the gun; on ME1 also a ripple along the floor around the player.
- **Shockwave's eruptions** further out.

### 10.3 What it means for the kits

1. **The bolt is the first kit after the dash,** as planned. That's shape A: Throw, Pull, Warp, Lash and Flare, plus Singularity's flight. Each game needs something different:
   - **ME1:** ours **is** the projectile. The existing prototype flies the enemy version's effect from the hand (`mevr powerwheel bolt`).
   - **ME2:** the game's own projectile must start at the tracked palm instead of Shepard's chest: its spawn is moved, the way ME1's grenade is re-aimed from the hand. Then ours is added to it.
   - **ME3:** the game's projectile already starts at the hand, so ours is simply added.
   - **Our part, after Andromeda's look (10.4):**
     - a compact charge on the palm;
     - a release that opens beyond the hand;
     - a comet core with a short tail, riding the projectile;
     - for Pull, a tether, and the hand crackling while the target is held;
     - an impact burst that never whites out the view.
2. **Flashes that fill the view are a VR comfort problem of their own,** and get a kit of their own after the bolt:
   - ME1's framebuffer effect: off for the player's casts in VR.
   - ME3's Shockwave and Warp blowouts, and Pull's frame-wide streak: their brightness and size capped near the eyes.
3. **The cast animations still play on the first-person body** (rule 33, T55): ME2's torso and right arm, ME3's right arm. That's T55's own work, not a VFX change.
   **Done (lane BETA10, 2026-11-28; research/76 section 14):** ME2's "torso in front of the eyes" was the cast's additive moving
   the Camera bone the camera hangs on 1.4 m back; ME3's "right arm off the rifle" was the rifle carried 68 cm off the hand while
   the hands stayed on the controllers. The cast cover (`game/PoseCovers`) and a borrowed base pose take both to under 0.5 cm;
   the projectile still leaves at the same moment (ME2's from the tracked palm since 10.7, item 1 here).

### 10.4 Andromeda's Throw and Pull, as a reference (the look only)

The sources:
- **Gameplay footage, watched frame by frame:** randomChievos' Andromeda biotic showcase (youtube.com/watch?v=COltde0OCAg). Pull is at 0:18.8-0:19.6 and 0:33-0:35, Throw at 1:29.9-1:30.6.
- **Fextralife's power pages.**

Colours were read by eye from compressed video, so treat them as ±10%.

- **Throw:**
  - **Wind-up:** almost none.
  - **The palm:** a palm-out push flares a compact orb at the palm for 0.1-0.2 s. It is a white-cyan core (#E6F4FF) in an electric-blue halo (#3D6BFF-#4C7DFF) with a violet fringe (#6A4BFF).
  - **Release:** a short fan of streaks, about 1 m long, opens forward.
  - **Flight:** a comet about 0.4-0.5 m across, with a short tail, flies at about 40-60 m/s and curves round cover to a locked target.
  - **Impact:** a translucent burst about 2 m across lasts 0.15-0.2 s. It has a pale centre (#CFE6FF), a streaky blue shell (#5A8CFF) and a violet rim (#7A5CFF).
  - **After:** a faint violet haze along the path fades by 0.5 s.
- **Pull:**
  - **Release:** with the palm forward, a flowing ribbon of pale cyan-blue light (#9FD4FF core, #4A86FF edges) reaches from the palm to the target in about 0.2 s.
  - **Hit:** a cyan-white flash, with electric filaments wrapping the body.
  - **The gesture:** **the hand closes into a fist and yanks back.**
  - **The held target:** it floats 1-2 m up with a pale lavender rim light and wisps coming off its limbs. **The caster's hand crackles blue-violet the whole time the target is held.**
- **For VR:**
  - Start everything at the tracked palm, and keep the palm's flare under 0.15 m.
  - Start the release fan 0.3 m beyond the hand.
  - No screen-space bloom or streaks: use lights and emissive cards in the world instead.
  - Do the distortion per eye, against depth.
  - Give the hand effect more detail than the impact: it is seen at 0.5 m.

### 10.5 Tool notes (what bit while building the audit)

- **ME2's drones:**
  - A drone placed by `mevr setloc` right after its factory made it sometimes flew back before the lock saw it.
  - The squad shoots a drone within 2-3 s.
  - So the script places the drone and pushes at once, and repeats until a cast takes.
- **ME3:**
  - The fight's own map (`open BioP_SPDish`, me3-combat.ps1) has enemies, but it forces a Soldier.
  - The Adept's powers can't be loaded onto that Soldier at run time. There is no `SFXEngine.LoadSeekFreeObject`, and `SFXPower_Throw.pcc` and the others are separate seek-free packages.
  - The Adept's quicksave has the powers but no live encounter. Hence the casts at a point.
- **ME1's QA check** reads the wheel's roster before the wheel has ever been opened, so the roster is empty and it reports "MISS power ...". The audit opens the wheel and finds all six powers.
- **Replay length:** each frozen moment's snapshot takes about 10 s of real time, so the replayed hold has to be long enough to outlast them all.

### 10.6 The bolt kit, built offline (2026-11-24)

The bolt is `core/vr/VfxBolt`, stateless like the dash: a frame is a function of the time since the cast and what the mod sends
(`bolt::Event`: the kind, the clock, the release, the speed, the hit once it's seen, Pull's hold, the palm and its facing, the
game's projectile when it is seen, the target). It fills the same `vfx::Frame` the dash and the biotic hand use, so `plugin/VfxDraw`
draws it as it is. Unit-tested in `tests/VfxBoltTests.cpp` (8 groups).

**The parts:**
- **The charge,** from the cast to the release: an orb in the palm that grows to 0.08 m (Andromeda's is head-sized; at 0.5 m in VR
  that would fill the view), motes drawn into it, the hand lit.
- **The release:** the palm flares, and 22 streaks open forward in a 15-degree fan starting 0.30 m beyond the palm, 0.7 m long, gone
  in 0.18 s.
- **The flight:**
  - The comet: a hot core 0.10 m across, a glow, a halo 0.5 m across that shrinks when the head is nearer the eyes than 1.2 m.
  - Flame-like wisps flicker round the head.
  - Eight twisting ribbons trail it, up to 1.3 m behind; sparks are shed along the way.
  - A haze bends the picture round the head, and a faint violet haze lies along the path for half a second.
  - The comet rides the game's projectile when the mod sees it; otherwise it flies straight from the palm to the target at `speedMS`.
- **Pull:** a flowing ribbon tether from the palm's orb to the comet, widest at the palm. Then, while the target is held (`holdS`):
  a soft light round its body, large wisps rising off it, crackle on it and at the palm, and the tether stays faint and pulsing.
- **Warp:** dark-violet wisps churn round the head, in a violet-magenta palette.
- **The impact:** a flash, 70 shards and 6 smoke wisps opening away from the player, a ring of bent picture and a light.
  - It sits 0.5 m on the struck side of the target's centre: at 0.3 m it was half inside the target.
  - Nearer the eyes than 3 m it is drawn smaller and dimmer, in proportion (at least a quarter).
- **Nothing in the face:**
  - Every sprite and ribbon within 0.20 m of the eyes is dropped, and fades from 0.45 m in.
  - No sprite is larger than 0.45 of its distance (about 25 degrees across).
  - The tests sweep the whole cast for four targets, including one behind the player, whose path runs past the head.

**Palettes** (`bolt::Palette`):
- **Throw:** the dash's blue-white core in electric blue with violet edges.
- **Pull:** a paler cyan-blue (Andromeda's ribbon).
- **Warp:** violet-magenta.

The renderer colours wisps and ribbons from one palette per draw. A Warp or Pull bolt drawn in the same frame as the dash or the
biotic hand therefore needs a draw of its own in `plugin/Vfx` (the host stage).

**Offline look:** `mevr-vfx-preview <folder> --bolt throw|pull|warp [--distance m]` renders strips (first person and from the side)
and large frames: the charge, the release, the flight, the impact, and Pull's hold. The palm is raised 0.45 m ahead, 0.20 m left
and 0.15 m down (the audit's replayed hand).

**Not yet** (in order; items 1-3 were built the same day, section 10.7):
1. The host: `plugin/Vfx` holds the bolts (two at once, for ME3's Double Throw) and draws each with its palette; a HostServices slot
   `setVfxBolt`, so host and mod deploy together.
2. The mod's feed in `game/PowerVfx`:
   - **Each cast** of a bolt power (the push, a gesture) starts a bolt: the palm from the drawn left hand (the biotic hand's
     bones), and the target from the lock.
   - **The release:**
     - ME1: the learned `ReleasePower` delay; it replaces the prototype's enemy-effect bolt (`mevr powerwheel bolt`).
     - ME2 and ME3: the game's projectile, once seen.
   - **The speed:** ME3's projectiles fly at 30 m/s; ME2's [verify].
   - **The hit,** when the projectile is gone.
   - A test command `mevr vfx bolt <kind> [m]`, like `mevr vfx dash`.
3. **ME2's own projectile from the tracked palm:** the projectile actor's place and velocity set at its spawn, as ME1's grenade is
   re-aimed from the hand.
4. The game run of each kind, frozen with `tools/power-vfx-audit.ps1` beside the game's own effect. Then the headset.

### 10.7 The bolt in the games (2026-11-24)

The bolt is wired into the three hosts and the three mods. **`[Vfx] bolt = 1` by default since 2026-11-24** (the owner: "Turn it
on by default"; it was 0 until then, as the dash still is); `mevr vfx bolt feed off` turns it off live. Section 10.8 says what the
default changed.

**What was built:**
1. **One pass for every effect's colours.** `vfx::Frame` carries up to three palettes of its own (`Frame::palettes`,
   `palettesSet`), and every sprite and ribbon names its palette (`Sprite::palette`, `Trail::palette`: 0 the draw's
   `Settings`). `bolt::Evaluate` tags what it adds with its kind's palette (1 Throw, 2 Pull, 3 Warp). The renderer's shaders take
   the palette per sprite (`SpriteGpu::palette`, `TrailGpu::info.w`, the constants' `palAlt[15]`). So the dash, the biotic hand
   and bolts of different kinds share one draw. Seen in ME2 with a Pull and a Warp drawn in the same frame.
2. **The host** (`plugin/Vfx`): HostServices v48 `setVfxBolt(bolt::Event const*)` (with `vfxBoltSize`). Two slots, each kept by
   its event's serial (ME3's Double Throw may need two); drawn while under 250 ms old; the clock runs on between the mod's
   ticks while `running`. The depth taps (`plugin/RenderLevers`) now also hook at attach for `[Vfx] bolt = 1`. Logs
   `vfx: bolt N (kind) drawn (...)`; the snapshot's `"vfx"."bolts"`.
3. **The mod's feed** (`game/PowerVfx`, `game/PowerVfxBolt.inc`):
   - `game/PowerWheel`'s two cast sites (the push, the biotics gestures) call `CastBolt`, which calls
     `power_vfx::NoteBoltCast` for every accepted cast of an aimed power. `bolt::KindOfPower` (unit-tested) maps the shown name:
     Throw; Pull, Lift (both held 2.5 s) and Lash as Pull; Warp, Flare and Singularity as Warp. Others fly no bolt.
   - Each tick: the clock is the caster's (the world's `TimeSeconds` times `CustomTimeDilation`; a pause stops it). The palm is
     the drawn left hand (`DrawnLeftHand`, factored out of the biotic hand: the wrist, along the fingers 7.5 cm, 2.5 cm out of
     the palm), else the left controller's grip, else the cast's origin. The target is the locked actor's centre while it
     lives, else the point.
   - **ME1** flies nothing of the game's: our bolt leaves the palm at a quarter of the learned cast-to-release delay (0.08-0.15 s)
     and arrives at the release itself (`impactS`). `BioPawn.ReleasePower` (`NoteBoltRelease`) moves the arrival to the
     moment the game really released it. With the feed on, the prototype's enemy-effect bolt (research/55 section 9) stands down.
   - **The sequels** fly a projectile of their own. The charge holds in the palm until it is seen (at most 1.0 s on ME2, 0.9 s on
     ME3, then ours flies alone), then rides it; its Explode (or its end) is the hit. Found in the games' scripts:
     - ME2: `SFXGame.BioActivePower.SpawnProjectile` is an event (ProcessEvent) and returns the projectile
       (`SFXProjectile_Power_SuperSeeking` for Throw, Pull and Warp at 2000 units/s; `_Singularity` at 1250). Its hit:
       `SFXGame.SFXProjectile_Power.Explode`.
     - ME3: `SFXGame.SFXPowerCustomAction.ReleaseProjectilePower` is a script call and returns it
       (`SFXProjectile_PowerCustomAction_SuperSeeking`, 3000 units/s; Lash 4000). Its hit:
       `SFXGame.SFXProjectile_PowerCustomAction.Explode`.
     - Both games pool their projectiles: a later cast may reuse the same actor, and `PostBeginPlay` fires only for a new one.
       A run takes only the projectile handed over while it waits, and only one that starts within 4 m of the player (not an
       enemy's or a squadmate's).
     - The game data names `RightWrist` as the start bone in both games (ME2's appearances' `nmProjectileAttachPoint`, ME3's
       `ProjectileAttachPoint` default) **[verify which bone ME2's native reads]**.
4. **ME2's projectile from the palm:** inside `SpawnProjectile`'s call, before the frame is drawn, the projectile is put at the
   palm (6 cm out of it toward the target) with the game's own `Actor.SetLocation`. Its velocity and its seeking are kept, so
   it still curves onto the target. ME3's starts at the hand already and is left alone.
5. **The test:** `mevr vfx bolt <throw|pull|warp> [metres] [at <s> [holdS]]` flies one from the palm (or 0.45 m ahead, 0.20 m
   left and 0.15 m down of the eyes) to a point ahead, without a power; `mevr vfx status`'s `"bolt"` lists the runs.

**Seen in the games (fake headset, 2026-11-24):**
- **ME2** (session `20261124-075354-387-LE2-bolt`, Save 4 with the Adept combination, a drone 10 m ahead):
  - The test bolts: Throw mid-flight in both eyes with the eye's depth; a Pull held on its point and a Warp in flight drawn in
    one frame, each in its own colours.
  - Real casts of Throw, Pull and Warp, frozen at 0.20, 0.40, 0.55, 0.75 and 1.10 s (`tools/power-vfx-audit.ps1`, the feed on):
    each projectile seen 0.29 s after the cast and moved 0.49 m to the left palm; each went off 0.74-0.75 s after the cast. The
    comet flies from the left hand to the drone with the game's projectile, Pull's ribbon runs from the palm to it and stays on
    the floating drone. The right arm still swings the gun across the view at 0.40 s (T55's work).
- **ME3** (session `20261124-080442-923-LE3-bolt3`, the Adept's save, casts at the floor 6 m ahead, no eye depth in this run: the
  preview's settings text is protected, so the feed was turned on from the console and the depth taps weren't hooked):
  each projectile seen 0.26-0.27 s after the cast and went off 0.39-0.43 s; ours rode it from the left hand. Warp's own white
  blowout still fills the view up close (the flashes kit).
- **ME1** (session `2026-11-24_08-11-06-le1-bolt`, UNC20 with the biotics as bonus talents and a hostile soldier ahead, the
  development build without eye depth on ME1):
  - The test Throw held mid-flight in both eyes.
  - Real casts of Throw and Lift, frozen at 0.10, 0.30, 0.45, 0.60 and 0.85 s: the comet leaves the left hand at 0.14 s, flies
    to the soldier and bursts at 0.55 s; Lift's ribbon and glow hold on him. Warp found nobody left to lock (Lift had thrown
    him). The first frame is ME1's own pink framebuffer effect over the whole view (the flashes kit).
  - **`BioPawn.ReleasePower` wasn't seen in this run** (no `released the power` line; the console's pauses between the
    moments may be why), so the arrival kept the default 0.55 s **[verify]** against a run without freezes.

**The first draw of a session costs 18-19 ms** of the render thread (the renderer's resources made on first use; later draws
0.2-2 ms). It is the same for the dash. Since section 10.8 the renderer warms up once, at load, and the first cast pays nothing.

**Not yet:**
- The headset.
- ~~ME3 with the eye's depth~~: seen with the default on (section 10.8).
- ME3's second projectile of a Double Throw or Pull (`SFXPowerCustomAction_MultiProjectile.ReleaseSecondProjectile`) as a second bolt.
- The flashes kit (ME1's framebuffer effect off, ME3's blowouts capped near the eyes).

### 10.8 On by default (2026-11-24)

The owner, after section 10.7: "Turn it on by default". So `[Vfx] bolt` is 1 by default: `game/PowerVfx`'s `LoadSettings`, and
`plugin/RenderLevers`, which reads the same key at attach. No settings file had the key (nothing ever wrote it), so nothing is
moved. The dash stays off (`[Vfx] dash = 0`).

**What the default changes:**
1. **The sequels' depth taps are hooked at attach for every player** (`plugin/RenderLevers`: `[Vfx] on` and `bolt = 1`): the
   foreground pass and the scene render's finish, on ME2 and ME3. They copy only while a bolt or a dash is fresh. ME3 had never
   run with them hooked (lane DEP5 built them, not run); it has now (below).
2. **The renderer warms up once** (`plugin/Vfx`: `WarmFrame`, `gWarmed`). The first draw of a session made the renderer's
   resources and paid the driver's first use of each shader at the player's first cast (18-19 ms of the render thread, section
   10.7). Now, as soon as the shaders are compiled (a worker starts them at the first stereo frame), the next eye with nothing
   to show is drawn once with an invisible frame: one sprite and one ribbon 2 m behind the eye, no depth, nothing lit. With no
   effect the composite gives the eye its own picture back (`saturate(scene)`). The dash's arrowhead and wave shaders aren't
   warmed (the dash is off). Log `vfx: the renderer warmed up on eye N (WxH: X ms of the render thread, once, ...)`.

**Seen on the fake headset, nothing switched on by hand:**
- **ME3** (session `20261124-112300-715-LE3-boltdefault3`, the Adept's save, casts at the floor 6 m ahead): the taps hooked at
  attach (`render levers: the depth layer's taps are hooked on LE3`); the renderer warmed in 24.4 ms while the save loaded; the
  first bolt drew in 0.25 ms; 424 of the 426 eye draws in its 10 s window had the eye's depth, the first ME3 bolts with it (the
  comet in flight at 0.32 s). The projectile was seen 0.26 s after the
  cast and went off at 0.42 s.
- **ME2** (session `20261124-112838-642-LE2-boltdefault2`, Save 4 with the Adept combination, drones 10 m ahead): warmed in
  18.4 ms; the first bolt drew in 0.27 ms, with the eye's depth; the projectile moved 0.49 m to the left palm when seen at 0.29 s
  and went off at 0.71 s. This launch's "VR session ready" line never reached Halcyon's log although frames ran
  (`testloop.status` `framesRunning`), while the mod's line from the same call (`OnSessionCreated`, just before it) is in the
  mod's log: a write lost while the file was busy, most likely [verify if it recurs]. `launch.ps1` then stops waiting for the
  marker; the run was continued by hand on the same launch.
- **ME1** (sessions `2026-11-24_11-36-59-le1-bolt-default` and `2026-11-24_11-41-44-le1-bolt-warm`, UNC20 with the biotics
  as bonus talents): ME1 calls `DrawEye` only while an effect is wanted (section 9.12), so the first try warmed up only after
  the first bolt, which still took 18.2 ms. Now `MevrSeams::EyeEffectsWanted` also answers yes while the warm-up waits
  (`vfx::WarmPending`: on, the shaders compiled, not warmed yet), which hands it that one frame: warmed in 19.5 ms during the
  load, the first bolt then 0.10 ms. Throw and Lift flew from the palm to the target, under ME1's own pink framebuffer effect
  (the flashes kit's). `BioPawn.ReleasePower` was again not seen during the audit's casts, so they arrived at the default
  0.55 s (research/55 measured the game's release at about 0.58 s) [verify in play].

**Not yet:** the headset; ME1's release timing without freezes; ME3's second projectile; the flashes kit.

### 10.9 Seeking and curving round cover: what the games do (2026-11-24, before a design)

The owner, 2026-11-24: "I know in mass effect the bolt may be allowed to fire at nothing, I'm curious if we can improve that
behavior so that it can auto lock on a target/heat seeking missile. In mass effect Andromeda the bolt may curve around
obstacles to strike the enemy if they're behind cover." What is there now, read from the games' scripts (the player's own game
files, decompiled locally, not kept here) and our code:

1. **ME2** (`SFXGameContent_Powers.SFXProjectile_Power_Seeking` / `_SuperSeeking`, in `BioP_Char`): the projectile seeks only
   when the cast carries a target (`TargetActor`) its `CanLockOn` admits (a hostile `BioPawn`, or a combat-targetable `KActor`:
   no line-of-sight test). It then flies a circular arc onto the target's aim node: `AcquireTarget` sets `InterpRate` from the
   chord's arc length, and `Tick` slerps from `StartRotation` to the target's direction by `InterpRate * TimeAlive`. The Super
   version's `InitializeRotation` starts it at the camera's rotation plus twice the camera's offset from the target's direction,
   so aiming to one side of an enemy sends the projectile out further that side and back onto it: ME2's own "curve round cover",
   a player's skill, not a path search. The camera is `PlayerCamera.CameraCache.POV` (the projectile's `CameraLocation` /
   `CameraRotation`, used when zero). With no target it flies straight.
2. **ME3** (`SFXGameContent.SFXProjectile_PowerCustomAction_Seeking` / `_SuperSeeking`, in each power's package): the same idea.
   `CanLockOn` admits hostiles, `SFXPlaceable`s and combat-targetable `KActor`s (no sight test); `InitializeRotation` offsets the
   start from the camera's rotation away from the target (scaled by distance: `OffsetAimMinDistance`/`OffsetAimMaxDistance`,
   capped at `MaxAngleOffset`, less downward: `DownwardPitchScale*`), and `TickAimRotation` bends onto the target harder as it
   nears (`ApexDist`, `CornerStrength`, `InterpRate`, `UpperBound`). An evade (`PawnEvadedPower`) drops the target. No target:
   straight.
3. **Neither game looks for a clear path.** The arc is fixed by the start; one that meets the cover bursts on it.
4. **ME1** flies nothing: the power lands on its target at the game's release. Whether ME1 lets a power land on an enemy it
   can't see is [verify].
5. **Ours** (`game/PowerWheel`, `[PowerWheel] lock*`): the push refuses a target power (Throw, Lift, Warp; the sequels' Throw,
   Pull, Warp, Slam, Reave, Stasis) with nothing locked ("needs a locked enemy"), and so do the biotics gestures. The lock takes
   a hostile within 9 degrees of the left hand's ray (kept to 16), or with `autoLock` the best within 30 degrees of the hand or
   20 of the gaze, only in sight from the hand (`Actor.FastTrace`), and lets go after 0.35 s hidden (`lockGraceS`). So a bolt
   never flies at nothing in VR, and never at an enemy wholly behind cover. The sequels' casts pass the lock's target, so their
   projectiles seek; their curve's start comes from the game's camera (in VR the head's view), not the hand.

What can be built on it, for the owner to choose (asked 2026-11-24):
- **Seeking at the push:** with nothing locked, the push takes the best enemy in a cone round the push's direction (seen or
  not) instead of refusing; with nobody there it flies straight and bursts where it lands.
- **The curve:** (a) automatic, Andromeda's way: at the push, arcs to the left, right and over are traced against the level
  (`Actor.Trace`) from the palm to the target and the gentlest clear one is flown, by our bolt and, on the sequels, by the
  game's projectile (its start rotation set so its own arc is that one, or moved along ours); (b) the hand shapes it: the games'
  own rule fed from the hand's push instead of the camera (the projectile's `CameraLocation`/`CameraRotation` set before
  `InitializeRotation`); (c) both: the push's side picks the side, the automatic search when that arc is blocked.
- **Locks through cover:** a locked enemy that ducks behind cover stays locked for a few seconds, so the curve has somewhere
  to go.

### 10.10 Round cover, automatic (2026-11-24)

The owner, after section 10.9: "Let's focus on automatic". So the bolt finds its own way round cover, Andromeda's way, with no
hand shaping; the seeking at the push and the lock through cover came with it, since an arc needs an enemy to go round to.
Built:

1. **The search** (`core/vr/PowerArc`, unit-tested in `tests/PowerArcTests.cpp`): from the palm to the target's chest, the
   straight line first (one trace), then quadratic curves (start, one control point, end) at bends 0.18, 0.32, 0.48, 0.66 and
   0.85 of the line's length (the control point's offset; the curve's widest swing is half of it, capped at `arcMaxBendM`, 9 m),
   each tried to the left, the right, over, over-and-left and over-and-right (`arcOver`), each as a middle bend and a late one
   (the control point 72% of the way: a hook round cover just in front of the target). The gentlest clear one wins; at the same
   bend the side the hand's ray leans to across the line goes first. Every curve is traced in 8 pieces from its start; the first
   blocked piece ends it; at most 220 traces (a hitch's bound). No way: the straight line, as the games fly it.
2. **The traces** (`game/PowerArc`): `Engine.Actor.Trace` from the player's pawn with actors and a 12-unit box (the
   projectile's size); clear when it meets nothing, the target itself, or the level within 29 units of the way's end (the
   arrival: a place lies on a surface, and every cast at the floor was "no clear way" until ME3's run showed it). A squadmate in
   the way blocks (the game's projectile would go off on them).
3. **The lock through cover** (`core/vr/PowerWheel` `LockSettings::coverS`, `[PowerWheel] lockCoverS` 3): a locked enemy hidden
   from the hand stays locked 3 s (0.35 s before, `lockGraceS`); a hidden one is still never taken in the first place.
4. **Seeking at the push** (`game/PowerWheel` `Seek`, `[PowerWheel] seekDeg` 25): a push (or a biotic gesture) of an aimed power
   with nothing locked takes the scanned enemy nearest the hand's ray within 25 degrees, seen or not, if a way reaches it (three
   tried at most); before, it was refused ("needs a locked enemy"). A place power seeks when the ray meets nothing; **where the
   ray meets the level, only an enemy hidden from the hand more than a metre beyond that surface** goes before the place (the
   player aimed at the cover it hides behind), else the power lands where the ray met (section 10.10.1: ME3's aimed powers are all
   place powers, and against a hidden enemy the ray always meets its cover first; until then ME3 cast at the wall).
   **Superseded the same evening by section 10.11 (enemy first):** every aimed power takes the sought enemy before a place, with
   no "a metre behind the surface" condition, and the marker shows that enemy before the push.
5. **The bolt flies the curve** (`core/vr/VfxBolt`: `Event::bend`, `curved`; the size changed, host and mod deploy together):
   the comet, its tail, the haze along the way and Pull's tether follow the curve; the release's fan opens along its first part,
   the burst on the side it arrives from.
6. **The sequels' projectile flies it too** (`game/PowerArc`): the cast arms the module; the projectile the player's cast spawns
   within 1.5 s and 4 m of the player (the same spawn calls as section 10.7) is taken: its own seeking is switched off for the
   flight (ME2's `SFXProjectile_Power_Seeking.AcquiredTarget` set to None, ME3's `SFXProjectile_PowerCustomAction_Seeking.
   bSeekingEnabled` cleared: their `Tick` would set `Velocity` toward the target every tick; both are fields of content classes,
   read by name on the projectile's own class), and each tick of the mod its `Velocity` takes it along the curve at its own
   `MaxSpeed` (`power_arc::Steer`: onto the curve from wherever it was spawned, then straight at the target's chest past the
   curve's end; the curve's end follows the target), so it touches the enemy and goes off there. At the curve's end, a flight
   that hasn't gone off within 0.03 s is handed back: a cast at an enemy gets its seeking back as it was (the game's own arrival
   touches the target: ME3's `Timer`, ME2's `bExplodeNextFrame`), a cast at a place gets the projectile's own `Explode` called at
   the point (ME3's steered projectile hovered at a place on the floor and never went off by itself). Its Explode is logged with
   its distance from the target's chest (or the way's end), and the target's `Physics` 0.6 s later.
7. **ME1** flies nothing of the game's: the curve is the bolt's alone; whether ME1 lands a power on an enemy it can't see is still
   [verify] (below).

Settings (`[PowerWheel]`; a fresh file's block says them): `arc = 1`, `arcOver = 1`, `arcMaxBendM = 9`, `lockCoverS = 3`,
`seekDeg = 25`. Console: `mevr powerwheel arc [on|off|auto | find [maxM]]` (`find`: round the player, a spot 2 m behind a wall
2.5-10 m out on open floor with a way round it, for tests); `tools/power-vfx-audit.ps1 -DroneAt "x y z"` puts ME2's drone there
before each push. Logs `power arc:`, `power wheel: nothing locked: the push seeks ...`; snapshot `"mod"."powerArc"`.

**Balance:** reaching enemies wholly behind cover makes the aimed biotics stronger than in the base games (most on ME1, whose
powers never needed a line of flight). `arc = 0` and `seekDeg = 0` are the games' rules.

Test tools: `mevr powerwheel arc find [maxM]` (points round the player, 4 m out to maxM, at chest height over the ground under
them, hidden from the eyes and 0.5 m round them, with a way round: the gentlest is the answer), `mevr powerwheel arc force
<left|right|over> <bend> | off` (every way planned is that curve where it is clear: the steering checked without cover), and
the target's physics (the sequels: health and shields too) logged 1.2 s after every cast (`power arc: <power> cast <way>: its
target ... physics A -> B, health ..., shields ...`).

**Seen in the games (fake headset):**
- **ME2** (session `20261124-134325-228-LE2-arccover`, Save 4's spaceport, the Adept combination; `arc find 16` found a point
  14 m out behind the edge of the platform; the drone put there before each push, `tools/power-vfx-audit.ps1 -DroneAt`): the
  search ran against the level in 0.1-0.5 ms (33-220 traces). Throw: the drone (13.3 m) was locked from the hand (the lock's
  thin line saw it), but the 12-unit box clipped the cover's top, so the way was **round over (bend 0.48, late; 27 arcs, 178
  traces, 0.4 ms)**; the game's projectile (`SFXProjectile_Power_SuperSeeking`) was taken at its spawn, its `AcquiredTarget`
  switched off, steered over at 2000 units/s for 20 ticks and **went off 0.02 m from the drone's chest** (0.64 s after it was
  taken, 0.94 s after the cast). The bolt lobbed with it: high over the cover at 0.46 s, coming down onto the drone at 0.62 s
  (both eyes). Warp's drone had risen into plain sight: straight (1 trace). The drone's physics didn't change for either (a
  drone isn't thrown; health and shields are logged since). With the finder's stricter test (hidden from every line round the
  eyes and 1 m higher) the spaceport offered only points deep behind buildings, none with a way round within 9 m: their casts
  fly straight, as the games' do.
- **ME1** (sessions `2026-11-24_13-54-21-le1-arc`, `..._13-58-19-le1-arc2`, `..._14-01-44-le1-arc3`): UNC20's landing has
  nothing that hides a point within 30 m (open hillside), so the check found no spot; not seen.
- **ME3** (sessions `20261124-140613-379-LE3-arccover3` to `20261124-142643-535-LE3-arccover3`, the Adept in Firebase Dagger's
  fight; no trooper came within the scan, so Throw and Pull were cast at the floor 5.7 m ahead, `anyplace on`, with `arc force
  left 0.35`): the search ran on ME3's level (`arc find 20`: 30 points hidden, 29 with a way round, at most 0.4 ms). The game's
  projectile (`SFXProjectile_PowerCustomAction_SuperSeeking`) was taken at its spawn, its `bSeekingEnabled` switched off,
  steered left at 3000 units/s, and went off 0.16 m from the way's end 0.45 s after the cast (0.42 s straight). The runs found
  three bugs, fixed before the last: a hit at the way's end counted as cover (every place cast "no clear way"); the arm window
  counted real seconds, so a test's freezes expired it before the spawn (now the game's clock); and the hand-back at the end
  set ME3's `bSeekingEnabled` to true where the place cast had it false (now put back as it was), while a steered projectile at
  a place never went off by itself (now its own `Explode` there).

**Not yet (as of the runs above; section 10.10.1 took the next two):** the headset; seeking an enemy wholly hidden from the hand,
on any game (ME2's drone was locked from the hand, ME3's troopers stayed out of the scan); whether a curved hit takes on the target
(drones were neither thrown nor visibly hurt; the health and shields are logged since); ME1 on a level with cover, and whether
ME1's power lands on an enemy it can't see.

#### 10.10.1 The hidden-enemy fixture (2026-11-24)

The owner chose a fixture over the headset for the case the runs above missed: an enemy wholly hidden from the hand and the eyes.
`tools/power-arc-cover.ps1 -Game LE1|LE2|LE3 -Holder <you>` runs inside an open stretch with the class's powers set up (ME2:
Save 4 and `specs/le2-adept-biotics-audit.json`; ME3: the fight fixture and the le3 adept spec; ME1: a fake-headset session
after `specs/le1-biotics-audit.json`):

1. **The spot:** `mevr powerwheel arc find <FindM>` round the player (hidden from the head and 0.5 m round it, a way round it);
   else Shepard moved to each of `-Places`, or 7 m from each of the level's `-CoverPlaces N` nearest `Engine.CoverLink`s in four
   ways, until one has a spot. Shepard turned to face it (`mevr qa place`).
2. **The enemy there before each push:** the sequels move one of the level's own (`mevr instances <Class> <text>` +
   `mevr setloc <n> x y z`; ME2's drones from the level's own factory when none is alive, `mevr activate`); ME1 spawns one
   (`mevr spawnpawn <ActorType> 1 <m> 0 hostile`, along Shepard's facing). One the lock's scan no longer lists (dead, dormant)
   is never moved again.
3. **Hidden, checked by the game:** `mevr powerwheel lock`'s scan says of each hostile "in sight of the ray" or "behind cover
   from the ray" (the lock's own `FastTrace` from the palm, added for this); the push goes only with the enemy behind cover and
   nothing locked, else the next try (6 at most; the later ones at a crouched height).
4. **The push:** the left arm raised by a replayed recording, `mevr powerwheel push`; the game paused at `-Moments` after the cast
   for both eyes' snapshots (`powerwheel freeze`).
5. **The answer** from `mevr powerwheel arc` (no log reading): `lastSeek` (the push's seek: the enemy, "behind cover", the way),
   `lastFlight` (the sequels: the steered projectile's Explode, its distance from the chest, and **what the Explode's own call
   did**: the target's shields and health in the tick before it against right after it, so the squad's fire is kept apart; the
   squad shot Save 4's drones throughout), `lastWatch` (shields, health and physics 1.2 **game** seconds after the cast: the
   watch counted real seconds until this run, and the fixture's freezes made it read the target before the hit).
   `<out>\cover.md` and `cover.json`: hidden, curved, the game's projectile on it, took effect, per power.

**ME2** (session `20261124-181814-420-LE2-archidden`, Save 4's spaceport, the Adept): the spot 15.7 m out at yaw 210 behind the
platform's edge; each drone moved there showed "behind cover from the ray" with nothing locked. Every push sought it:
"nothing locked: the push seeks SFXPawn_AssaultDrone_N (15.7 m, 8.4 deg from the hand's ray, behind cover): round over (bend
0.18; 6 arcs, 27-28 traces, 0.1 ms)". The game's projectile, steered over 55-57 ticks, went off 0.28-0.65 m from the chest, and
in the Explode's own call:

| power | shields | health | then |
|---|---|---|---|
| Throw | 23 -> 0 | 1 -> -11 | killed, physics 0 -> 10 (ragdoll) |
| Pull | 180 -> 146 | 1 -> 1 | not lifted (ME2's Pull moves no target with shields up: the game's rule) |
| Warp | 180 -> 16 | 1 -> 1 | |

(Earlier passes the same afternoon, before the hit was measured in the Explode's call: Throw 157 -> 56 and Warp 180 -> 14 over
1.2 s, sessions `20261124-181011-916-LE2-archidden` and `20261124-181439-085-LE2-archidden`.) So on ME2 a power cast at an enemy
the player can't see reaches it round the cover and does what it does to a seen one. Two bugs of the fixture's own, fixed: the
lock's answer "target nothing;" was compared with its semicolon (no push in the first pass), and a drone killed by the first
cast was moved behind cover for the next (now never again).

**ME3** (session `20261124-185028-879-LE3-archidden3`, the Adept quicksave in Firebase Dagger; Shepard alone on the map, so
every change to the trooper is the cast's). The way there, each step a finding:
- A loaded ME3 save has no live encounter (research/88 section 6): the scan listed one pawn, Shepard. The map's two
  `SFXSeqAct_AIFactory2`s (`spawn_Ennemies_navpoint_01/02` in `BioD_MPDish_100SP`) took `ForceActivateInput(0)` and made nobody.
  The fight fixture by console (`me3-combat.ps1`, live troopers) makes Shepard the map's Soldier, whose wheel has no aimed power
  (Adrenaline Rush, Incendiary Ammo, Unity), and the biotics can't be granted there ("not loaded").
- **`mevr spawnarch <n> x y z [yawDeg] [noai]`** (new, the sequels; `game/ConsoleRequest`): `Engine.Actor.Spawn` with a pawn
  archetype in memory as its `ActorTemplate` (the quicksave carries `Char_Enemies.Archetypes.Cerberus.AssaultTrooper`),
  `Engine.Pawn.SpawnDefaultController`, then the level's combat squad's own `AddMember` (`BioSquadCombat_2`): ME3's hostility
  is the squad's (`BioPawn.Squad`), so a trooper without one was "hostile to the player: false", and without its controller too.
- With its AI the trooper walked into sight between a move and a push, and once seen my own lock kept it through cover for 3 s
  (`lockCoverS`): the fixture now spawns it behind the cover and pushes in the same console request (one tick); the seek's line
  says whether it was hidden.
- **ME3's aimed powers are all place powers** (`Le3Power`: `Aim::Place` for everything not a buff), and the push sought only
  when the hand's ray met nothing: against a hidden enemy the ray meets its cover, so ME3 cast at the wall and its own range
  check refused it ("Power location is outside its native range"). Fixed for every game (item 4 above): where the ray meets the
  level, an enemy hidden from the hand more than a metre beyond that surface, within `seekDeg`, goes before the place.

Then, each push with nothing locked at a trooper spawned 9.6 m out behind the cover (2 degrees off the hand's ray):

| power | the seek | the game's projectile | 1.2 game seconds after the cast |
|---|---|---|---|
| Throw | behind cover: round left (bend 0.18; 2 arcs, 9 traces) | steered 26 ticks, went off 0.43 m from the chest | thrown (physics 1 -> 10), health 251 -> 85 |
| Pull | the same | went off 0.37 m from the chest | pulled (physics 1 -> 10), health 251 -> 190 |
| Warp | the same | went off 0.48 m from the chest | health 251 -> 60 |

ME3's damage comes after the Explode's call (its health was unchanged inside it, unlike ME2's), so the 1.2 s watch is its measure.

**ME1** (fake-headset sessions `2026-11-24_18-59-14-archidden1` to `2026-11-24_19-09-54-archidden1`, UNC20 with the six biotics as
bonus talents; ME1 flies nothing of the game's, so the answer is the target's own state):
- UNC20's landing has nothing that hides a point within 30 m and **the level has no `Engine.CoverLink` at all** (an uncharted
  world): `-DensityPlaces 6` drops Shepard (god mode) 8 m beside each of `mevr density 3000`'s densest mesh cells; the first, a
  rock formation near (101300, 49500), gave a spot 16 m out at yaw 150 with a late hook round the right.
- `mevr spawnpawn` makes the mercenary at Shepard's height along his facing: one fell 14 m off the ledge there, 32 degrees below
  the hand's ray (outside `seekDeg`). **`mevr setloc <n> x y z`** (new on ME1: the n-th object `instances` listed; the sequels had
  it) puts it on the spot. Seen on its way, it is locked, and the lock holds through cover 3 s: the fixture waits that out, and
  moves an earlier cast's enemy that a throw left lying in sight (holding the lock) 60 m away.
- The watch reads ME1's health and shields now (`game/PowerArc` `Vital`: the behaviour's `m_PawnAttributes.m_HealthCurrent` and
  `m_oShield.m_pAttributes.m_DamageCapacity`, game/VrCover's chain).

| power | the seek (nothing locked, the mercenary behind cover) | 1.2 game seconds after the cast |
|---|---|---|
| Throw | 15.8 m, 11.6 deg off the ray: round right (bend 0.18, late; 5 arcs, 17 traces) | thrown (physics 1 -> 10), health 45 -> 41, shields 60 -> 60 |
| Lift | 15.7 m, 14.5 deg: round over (bend 0.18; 6 arcs, 18 traces) | lifted (physics 1 -> 10), health 45 -> 45 |
| Warp | 15.8 m, 11.7 deg: round right (bend 0.18, late) | health 45 -> 39 |

So **ME1 lands a power on an enemy it can't see** (its powers need no line of flight; the bolt is the only thing that curves).
Earlier in the same runs Throw was seen once on a mercenary standing off the spot (`2026-11-24_18-59-14`: thrown, no health yet).

**Not yet:** the headset (the curve as a player sees it, the seek's 25 degrees and the place rule's feel); enemies that move
while a power flies (every fixture's enemy stood still or had just spawned); ME3's projectile against a moving trooper.

### 10.11 Enemy first, shown before the push (2026-11-24)

The owner, after the hidden-enemy runs: "I'm looking for something that would create the most consistency between the games and
high confidence for the player so they can rely on these gestures". Section 10.10's place rule failed both: the same aim did
different things on different games (ME2's aimed powers are all target powers, ME3's all place powers, ME1 has both), and its
condition ("an enemy more than a metre beyond the surface the ray meets") is one a player can't judge. And a hidden enemy had no
marker until the push picked it. The owner's yes ("Let's move forward with your recommendation") was for this:

1. **One rule for every aimed power on every game** (`core/vr/PowerWheel` `PickAim`, unit-tested in `tests/PowerWheelTests.cpp`
   `TestEnemyFirst`): the locked enemy; else the sought one (the hostile nearest the hand's ray within `seekDeg` 25, in sight or
   behind cover, that a way round reaches); else, for a power that can land on a spot, where the hand's ray meets the level; else
   nothing, and the push is refused with the refusal buzz. The power's kind matters only when no enemy is there.
2. **The marker shows the answer before the push** (`game/PowerWheel` `UpdateSought`, `FillMarker`): with nothing locked the
   sought enemy is kept current while the arm is raised (its place from each tick's scan; the search, `Seek`, again every 0.2 s;
   held as it was through the wind-up, as the lock is), and the marker stands on it. The search order is core `SeekOrder`: within
   seekDeg and range, the smallest angle first (0.05 degree per metre for a near tie), **the one shown last kept first** while it
   stays within seekDeg + 5 degrees and no other beats it by 4 (the marker doesn't flick between two enemies the hand points
   between). A search that finds no way to an enemy skips it for 1 s (a failing search costs up to 220 traces).
3. **What it marks is what the push takes** (`TakeSought`): the push, or a biotic gesture, with nothing locked takes the enemy
   the marker shows, its way planned again from the palm (the hand moved during the push), else the marker's own way; only when
   nothing is shown does it search then. Its line says so: `power wheel: nothing locked: the push of Throw takes <enemy>, shown
   0.84 s (12.1 m, 3.0 deg from the hand's ray, behind cover): round left (...)`, and it is `mevr powerwheel arc`'s `lastSeek`.
4. **A hostile behind cover has a look of its own** (`LockView::hidden`, a byte of its old padding: the size is unchanged; host
   `plugin/PowerWheelDraw` `DrawLock`): each bracket in two short pieces with a gap at the corner, a hollow ring at the chest
   instead of the diamond, and an arch between the top brackets (the way round). In sight: the solid brackets and the diamond as
   before; a place: the dashed ring with a cross. A locked enemy that ducks behind cover (kept 3 s, `lockCoverS`) changes to the
   hidden look too. Offline: `mevr-power-wheel-preview`'s `lock-hidden.png`, `lock-hidden-cooling.png`. The host logs each
   change of look: `power wheel: lock marker on a hostile behind cover at ...`.
5. **The biotic gestures share one target**: the lift, pull and slam seek by the gaze too (their hand doesn't point), so every
   gesture's preview and cast now does (the smaller of the hand's and the gaze's angle); before, the push gesture used the hand
   alone. In the wheel's push the hand alone, as before.
6. **The place marker only where a place cast can go**: the biotics' marker showed a place ring for a target power (ME2's Throw),
   whose push is refused without an enemy; now `PickAim` decides the marker too.

The trade-off, by design: an area power (Singularity, Stasis) aimed within 25 degrees of an enemy goes onto that enemy rather than
the empty spot beside it. To place one on empty ground, point away from enemies; the marker shows which before the push.
`seekDeg = 0` (no sought enemy: the lock or the place) and `arc = 0` (the games' straight lines, no seeking) stay the off
switches.

Status: `mevr powerwheel lock` (`the marker shows <pick>; the push would seek <enemy> (...)`, the searches' count and cost) and the
status JSON's `lock.pick`, `lock.sought`, `lock.soughtHidden`, `soughtShows`, `soughtTaken`, `soughtSearches`, `soughtMsMax`;
the heartbeat's `power wheel: enemy first: ...` line. Test verb: `mevr powerwheel push marked [s]` pushes on the first tick the
marker shows a hostile behind cover with nothing locked (the fixture's push since: it proves the marker showed the enemy first).

**Seen in the games (fake headset, `tools/power-arc-cover.ps1`, the push now `push marked`):**
- **ME2** (sessions `20261124-213104-525-LE2-archidden` for Throw, `20261124-214825-597-LE2-archidden` for Pull and Warp; Save 4's
  spaceport, the Adept, a drone 15.8 m out behind the platform's edge, 9.7 degrees off the hand's ray): before each push the
  status said `the sought enemy: SFXPawn_AssaultDrone_N (behind cover)` and the host logged `lock marker on a hostile behind
  cover`; each push took that drone (`takes SFXPawn_AssaultDrone_N, shown 3.37 s / 15.06 s / 3.52 s`), round over (bend 0.32,
  70-74 traces, 0.2-0.5 ms), the game's projectile steered over and gone off 0.12-0.69 m from the chest: Throw shields 44 -> 9 in
  its Explode's call; Pull lifted it (physics 0 -> 10), shields 67 -> 32, dead within 1.2 s; Warp shields 180 -> 14. The marker's
  searches, every 0.2 s while the arm was raised: 0.01-0.06 ms each on average, 0.34 ms at most. The snapshot
  (`2026-11-24_21-33-49-204-left.png`) shows the hidden look over the platform's edge, the Throw icon beside it.
- **ME3** (sessions `20261124-215622-949-LE3-archidden3` and `20261124-220058-088-LE3-archidden3`; the Adept quicksave in Firebase
  Dagger, a Cerberus trooper spawned 9.6 m out behind the cover with `push marked 1.5` in the same request): each push went on the
  first tick the marker showed the trooper behind cover (`shown 0.00 s`) and took it, round left (bend 0.18, 9 traces): Throw
  thrown (physics 1 -> 10), health 251 -> 144; Warp health 251 -> 60; Pull pulled (physics 1 -> 10), health 251 -> 201. In the first
  session the Pull took the trooper Throw had thrown, still hidden 10.9 m out and shown 7.94 s, not the one just spawned: the rule
  as built (the one shown first stays), though the fixture had expected the new one. The first session's Warp was accepted by
  ME3 and never released a projectile; without the fixture's pauses (`-Moments ','`) it hit, so the freeze 0.25 s into the cast is
  the suspect, not the rule.
- **ME1** (fake-headset session `2026-11-24_22-03-49-efirst1`; UNC20 with the biotics as bonus talents, `-DensityPlaces 6`: the rock
  formation's spot 16 m out at yaw 150; a mercenary spawned and put there before each push): the status before each push said
  `the sought enemy: BioPawn_N (behind cover)` and each push took it, shown 7.02 s, 5.01 s and 4.51 s, round right (bend 0.18,
  late; 17 traces, 0.1 ms): Throw thrown (physics 1 -> 10), health 45 -> -5, shields 60 -> 0; Lift lifted (physics 1 -> 10);
  Warp health 45 -> 39. The snapshot (`2026-11-24_22-06-30-980-left.png`) shows the hidden look on the ridge the mercenary hides
  behind, the game's own target name above it.
- Two things of the runs' own, fixed: the scan's text for `mevr powerwheel lock` stopped at 900 characters, so with several
  drones in range the one moved behind the cover wasn't listed and the fixture took it for dead (now 6000); and ME2's
  launcher's settings wait ended before the power wheel appended its block (arm IK's hook took 3.5 s to go in), so two loads in a
  row were refused (`gotchas/mod-settings-appended-after-xr-ready`: the wait also needs `power wheel: settings:` now).

### 10.12 The gun's target first (2026-11-25)

The owner, after ME1's arena (pistol in the right hand, biotics in the left, waves 12 m out): "I would frequently be firing at a
nearby enemy but the biotic aim is still at the far away one. The gaze based system likely needs to have improvements."

**What the logs showed** (both sessions of 2026-11-25, every `power wheel: biotics locked on` line): 589 locks, 418 of them (71%)
automatic ("nothing pointed at"), their median distance 16.5 m (230 over 15 m, 54 under 8 m) though the waves spawned 12 m out;
the pointed ones' median 18.8 m. Two causes in the core: the automatic resolver ranked by the hand's and the gaze's angle with
distance worth 0.1 degree a metre (the seek 0.05), so a far enemy near the line of sight beat a near one a little off it; and the
gun in the other hand was never consulted (the pistol has no sight, so nothing even traced what it aimed at).

**The rule since** (the owner's yes to the recommendation, the same day; core `UpdateLock`, `SeekOrder`, `tests/PowerWheelTests.cpp`
`TestGunFirst`):

1. The left hand pointed at a hostile (within `lockAcquireDeg` 9): that one, as before.
2. Else the hostile within `[PowerWheel] lockGunDeg` 5 degrees of the held gun's barrel, seen from its muzzle (`game/PowerWheel`
   `Scan` from `weapon::Current()`; `Seen::gunDeg`, `LockCandidate::gunDeg`; the scan keeps hostiles within 8 degrees of the barrel
   whatever the hand's and the gaze's cones). Locked as the gun's (`LockState::gun`), kept while the barrel stays within 8 degrees
   (`kGunKeepMarginDeg` 3) or for `kGunHoldS` 1 s after it leaves (a gun lowered to cast); the gun on another hostile takes it there;
   an automatic lock gives way to it; the left hand pointing at another takes over.
3. Else the automatic resolver, nearness weighed 1 degree a metre (`kAutoNearDegPerM`; hand 24 + gaze 10 + 8 m = 42 now beats
   20 + 2 + 30 m = 52), and the seek (nothing locked: the marker's search and the cast's), the gun's targets first (in sight or
   behind cover, nearest the barrel first), then the angle + 0.6 degree a metre (`kSeekNearDegPerM`).
4. Else a place power's spot, else refused, as section 10.11.

The lock line says which (`...; your gun's target: nothing pointed at`, and each hostile's angle from the barrel); `mevr powerwheel
lock` names `(your gun's target)`; status `lock.gun`. `lockGunDeg = 0` turns the gun's part off. Not checked yet: in the headset.

<!-- SPDX-License-Identifier: MIT -->
# 92. The hit flinch refused in VR first person (lane HIT1, 2026-11-26) [WIP]

The owner, 2026-11-26: "when Shepard's being shot at and being hit, we do a flinching animation ... So when we're aiming down
scope, it breaks. I'd like to stop this behavior entirely." Game not named: all three games (ME2 continues ME1).

Status: built for all three games (`core/vr/HitReaction`, `game/HitReaction`), measured on ME2 and ME3 on the fake headset,
**not run on ME1**, not seen in the headset. The owner is testing it now (the lane was stopped at that point).

## 1. Where each game's flinch comes from (read from the game's script with `tools/conversation-scan --script`)

- **ME1**: `BioPawnBehavior.ProxyTakeDamage` calls `PlayDamageAnim(CurrentDamage, Momentum)` on every hit that doesn't ragdoll
  (the `else` branch after the physics-threshold test). It only sets `m_bPlayDamageAnim = TRUE`, `m_fDamageAnimMag`,
  `m_vDamageAnimDir` on the behaviour; native code plays the AnimTree's `AddDamage0/1` additives (research/38's tree,
  research/72's row) from the flag.
- **ME2**: `BioPawn.PlayHit` and `PlayShieldHit` (and `SFXShield_Base.ApplyDamageToShields`) ask the native
  `CanPlayAnimatedReaction` and then `SFXPawn_Player.PlayAnimatedReaction(CustomAction, ...)`, which asks
  `SFXPlayerController.CanDoCustomAction(id)` -> `CustomActions[id].CanDoCustomAction()` (`BioCustomAction`'s, final, no
  parameters) and starts the custom action (`SFXCustomAction_PlayerStandardImpact`, id 51, of the
  `SFXCustomAction_DamageReaction` family: a body stance with root motion). Separately, with the shields down,
  `BioPawn.DoPhysicsBodyImpact` blends physics into the hit bone (`SetRigidBodyMode(1)`, `Mesh.AddImpulse`), gated by
  `BioPawn.bCanPlayPhysicsHitReactions`. The hit's screen shake (`SFXPawn_Player.PlayHit`'s `HitShake`) already goes to the
  disabled `ScreenShakeModifier` (game/CameraShake).
- **ME3**: `BioPawn.PlayHit` asks the native `RequestWeaponReaction`, which starts the reaction through `BioPawn.StartCustomAction`
  -> `CanDoCustomAction` -> `CustomActions[id].CanDoCustomAction(SyncPawn, bForced)` (seen live: `PlayerStandardImpact` 81,
  `...Forward` 83, `...Left` 84, `PlayerShieldStandardImpact` 100). `SFXCustomAction_DamageReaction.StartCustomAction` plays
  the body stance with root motion, applies its timeline, and with `bRotateOnHit` turns the pawn toward the shooter; the
  reaction is what puts ME3 in `SFXCameraMode_HitReaction`. ME3's `ZoomHitShake`/`HitShake` go to the disabled modifier.

## 2. The fix (commit 6b29a2ba and the next)

- `core/vr/HitReaction` (MIT, `tests/HitReactionTests.cpp`): `IsFlinch(class, isDamageReactionFamily)`: a damage reaction that
  `knockdown::ActsOnPlayer` doesn't claim (knockbacks, staggers, blows, grabs keep research/76 10.2's dip and hide);
  `Refuse(facts)`: refusing, VR first person on foot, the player's own; `PulseDue` (a pulse at most every 150 ms).
- `game/HitReaction` (every game; per-game names in `engine/GameAdapter.hpp`: `kCustomActionPawn`, `kPhysicsHitReactions`):
  - ME1: a CallFunction post-handler on `BioPawnBehavior.PlayDamageAnim` clears `m_bPlayDamageAnim` on the player's behaviour
    (journalled `FieldRef::WriteBool`) before the AnimTree reads it.
  - ME2, ME3: a CallFunction post-handler on `BioCustomAction.CanDoCustomAction` answers false for a flinch whose pawn
    (`oPawn` / `m_oPawn`) is the player's: nothing starts. ME2: `bCanPlayPhysicsHitReactions` cleared on the player's pawn while
    refusing (`ue3::Kept`, put back when not).
  - A pulse in both hands (0.06 s, 0.35) where a flinch was refused.
  - Damage, shields, death, sounds, the stopping power (ME3 `HandleMomentum`) and knockdowns stay the game's.
- Settings (file-only): `[Body] hitReactions = 0` (default: refused; 1 the game's flinch), `[Body] hitHaptic = 1`.
- Console: `mevr flinch [status | refuse | game | auto | pawns | hit <damage> <n> [damage type class] | play <id>]`
  (`game` is the broken run; `hit` calls the pawn's own `TakeDamage` from pawn n; `play` ME2's `PlayAnimatedReaction`, ME3's
  `StartCustomAction`). Logs `hit reaction:`; snapshot `"mod"."hitReaction"`; the tick warns `got through anyway` if a flinch
  runs on the player while refusing.
- ReflectCheck `CheckHitReaction` (ME2 1257 of 1257 agree with it).

## 3. Measured (fake headset, standing hands replay `make-walk-recording.py --plan stand:60 --pitch -10 --hands view`)

Per-tick traces (`mevr camera trace 12`, `mevr armik trace 12`) with the game's flinch (`mevr flinch game`) and refused, judged by
a scratch script: each bone's largest distance from its trace median (component space, cm), the camera POV against the pawn.

| | Head | Chest2 | Camera bone | camera vs pawn | pawn step | right wrist off controller |
|---|---|---|---|---|---|---|
| ME2 flinch (play 51 + drone hits 60) | 8.5 | 7.1 | 2.7 | 2.7 | 1.1 | 2 cm |
| ME2 refused | 0.19 | 0.14 | 0 | 0 | 0 | 0 |
| ME3 flinch (play 81 + hits 20) | 4.3 | 2.4 | 0 | 0 | 0 | 0 |
| ME3 refused | 0.13 | 0.16 | 0 | 0 | 0 | 0 |

- ME2 session `%LOCALAPPDATA%\MEVR\sessions\20261126-124001-166-LE2-hit1-le2` (Save 4; a hostile drone from the level's factory as
  the shooter); traces `camera-trace-2026-11-26_12-46-53-game.csv` / `12-47-30-refuse.csv` and `hands-trace-...`. The game's
  own hits reached `PlayAnimatedReaction` (from `ApplyDamageToShields`) and `DoPhysicsBodyImpact` (call trace); refused: 9
  flinches, 0 got through. Restored with 0 differences.
- ME3 session `%LOCALAPPDATA%\MEVR\sessions\20261126-124854-484-LE3-hit1-le3` (Save 31, `me3-combat.ps1`, god off for the
  hits): the Cerberus troopers' real fire was refused (`PlayerShieldStandardImpact`, `PlayerStandardImpactForward`,
  `...Left`). Traces `camera-trace-2026-11-26_12-57-47-le3-game.csv` / `12-58-09-le3-refuse.csv`. A snapshot inside the window
  made 3-10 cm wrist errors in both modes (its hitch, not the flinch): no snapshots in a measured window. Restored, 0 differences.
- On the fake headset's ADS replay (`make-ads-recording.py`) ME2's arm anchor went third person (view 200 units from the
  animated head) and the measure was useless: use the walk recording with `--hands view`.

## 4. Not done

- ME1 not run (no measurement of `AddDamage0/1`, no regression set); its compiled code changes by this module only.
- ADS with a scope not measured directly (the hands-at-the-eye replay, pistol); the scope picture's state around a hit not traced.
- ME3's `SFXCameraMode_HitReaction` not confirmed gone in Halcyon's log (the reaction that sets it never starts).
- Docs: research/76 C4/Q4, the parity ledger, trilogy-plan entry, CHANGELOG, headset checklist: not written yet.

## 5. Staggers refused too (the owner, 2026-12-01)

- **The report** (ME2, a Vanguard's Biotic Charge by the fist push into Freedom's Progress's sabotaged mechs): "my avatar's then
  kind of moved back almost about 2 or 3 feet, and then it looks like my body almost disappears temporarily while there's a type of
  explosion."
- **The log** (`LE2MEVR.log`, build 0.5.0+9db24626a0): both Charges ended in `SFXCustomAction_PlayerStagger` and research/76 10.2's
  dip and hide (`knockdown: Shepard knocked down in first person (the custom action SFXCustomAction_PlayerStagger)`), 2.31 and
  2.33 s. Charge 1 killed its mech (`health 24 -> -45`); the stagger came 0.53 s after the impact. Charge 2: `vr cover: a hit from
  SFXPawn_ProCer_SabotagedMech_10 at 0.8 m`, its flinch (`PlayerStandardImpact`) refused, the stagger 4 ms later. The stagger's root
  motion carried the pawn, and the view hung on it, straight back along the Charge, the stick at rest: from the landing (1534,
  -28477) to (1548, -28535) 0.6 s in and (1566, -28604) at its end, 1.31 m. The explosion the owner saw: most likely the mech's own
  blast as it died [verify].
- **Where the player's stagger starts** (ME2's script: `conversation-scan <cooked> <out> --game LE2 --script
  grep:PlayAnimatedReaction --only SFXGame`): every reaction of the player's starts in `SFXPawn_Player.PlayAnimatedReaction`, which
  asks `PC.CurrentCustomAction == None` and `PC.CanDoCustomAction(id)` before `PC.DoCustomAction`. So section 2's post-handler on
  `BioCustomAction.CanDoCustomAction` refuses a stagger as it refuses a flinch. `BioPawn.TryStagger` and
  `BioPowerScriptDesign.CauseDamageReaction` are the AI's (`SFXAI_Core`); `TryStagger` names PlayerStagger's id: 47. ME3 starts
  through `BioPawn.StartCustomAction` -> `CanDoCustomAction` (section 1).
- **The owner's choice** between refusing staggers as flinches and keeping the stagger with the player held in place: "Refuse
  staggers".
- **The change**: `hit_reaction::IsStagger` (a class name with `stagger` or `stumble`: ME2's `PlayerStagger`, `PlayerShortStagger`,
  `PlayerStaggerImpact`, `PlayerStumbleForward`; ME3's `StaggerImpact*`, `ShieldStaggerImpact`, `Staggering`, `StumbleForward`),
  and `IsFlinch` true for it before the knockdown test. `knockdown::ActsOnPlayer` still claims staggers, so with `[Body]
  hitReactions = 1` they keep the dip and hide. A refused stagger gets a flinch's pulse. Knockbacks (`PlayerKnockback`,
  `ExplosiveKnockback`, `KnockbackImpact`), blows taken (`Meleed`), ragdolls and grabs keep research/76 10.2's dip and hide. Log
  `hit reaction: Shepard's custom action ...: a stagger (refused in VR first person with the flinches)`; one that starts anyway
  warns `... started on Shepard although refused`.
- **Verified**: `tests/HitReactionTests.cpp` (each stagger name refused by family or name, still a knockdown's when let through;
  knockbacks and blows not refused). **Not verified in the game**: on ME2, `mevr flinch play 47` (PlayerStagger through
  `PlayAnimatedReaction`) should log the refusal and no `knockdown:`; the real case is a Charge into a sabotaged mech on Freedom's
  Progress (the headset checklist's line). ME3 not run.

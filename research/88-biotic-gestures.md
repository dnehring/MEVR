<!-- SPDX-License-Identifier: MIT -->
# 88: Biotics by gesture: one Biotics tile, a gesture per power (2026-11-23)

The owner, 2026-11-23: "For biotics we should have an option where the power wheel just has 'biotics' where it's
entirely gesture based. So we would have lift which would be the arm starting palm up low and the user would raise
it. Push is similar to what we have now, pull would be the inverse. Shield would be tapping the chest and pressing the
grip button. This would need to work for all 3 mass effect games so it's possible we'd have to make these assignable
for other variants."

Status: built in all three games' mod, unit-tested, **off by default** (`[PowerWheel] biotics = 0`) until the owner has
tried it in the headset and answered the questions in section 6. Not yet run in a game.

## 1. What each game's biotics are

From the games' own power classes (LExSDKv2's generated headers, `SFXPower_*` in LE2, `SFXPowerCustomAction_*` in LE3),
the power tables we already read (`core/vr/PowerWheel.cpp` `FindPower`, `FindLe2Power`; research/55 section 3) and the
power census from the games' data (research/86 section 4, which also has each power's attack shape, ranks and who has it):

| Power | ME1 (2DA label) | ME2 (base name) | ME3 (PowerName) | How it aims |
| --- | --- | --- | --- | --- |
| Throw | `TK_Throw` | `Throw` | `Throw` | an enemy |
| Lift | `TK_Lift` | none | none (Lift Grenade is a grenade) | an enemy |
| Pull | none | `Pull` | `Pull` | an enemy |
| Slam | none | `Slam` (bonus) | `Slam` (bonus, Javik) | an enemy |
| Singularity | `SD_Singularity` | `Singularity` | `Singularity` | a place |
| Warp | `SD_Warp` | `Warp` | `Warp` | an enemy |
| Stasis | `KF_Stasis` | `Stasis` (bonus) | `Stasis` (bonus) | ME1 a place, else an enemy |
| Barrier | `KF_Barrier` | `Barrier` (bonus) | `Barrier` (bonus) | nothing (yourself) |
| Shockwave, Charge, Reave, Dominate, Nova, Dark Channel, Flare | none | some | some | an enemy or a place |

So the four gestures can't name the same power on every game: ME1 has Lift and no Pull, the sequels Pull and no Lift.
That is why every gesture's power is a setting (section 3).

## 2. The design as built

**The tile.** With `[PowerWheel] biotics = 1` the wheel at the left hand shows one tile, **Biotics**, first, in place of
the biotic powers the four gestures cast (`FoldBiotics` in `game/PowerWheel.cpp`). Every other power keeps its tile
(tech, combat, and biotics no gesture casts: Warp, Shockwave...). Nothing changes when no gesture has a power on this
save (the tile isn't shown). Its enabled state and cooldown are the best of its powers'.

**Equipped**, it puts the push's power (else the first assigned) into the game's mapping (ME1's
`BioPlayerInput.MappedPower`, the sequels' own selection), so the game's own controls and HUD show a real power, and
`TickBiotics` takes the place of the lock-and-push tick. Another power mapped by any route (our wheel, ME1's own power
wheel on the right stick's hold) ends the mode; a load or a new pawn equips the tile again for it.

**The gestures** (`core/vr/BioticGestures`, game-independent, `tests/BioticGestureTests.cpp`). All with the left hand,
the right free for the gun (the owner's rule of 2026-11-05: every power with the left hand alone):

| Gesture | What the hand does | Thresholds (`[PowerWheel]` key, default) |
| --- | --- | --- |
| Lift | open, low (`bioticLiftLowM` 0.30 m under the eyes) with the palm up (its normal within 57 degrees of up, `bioticLiftPalmUp` 0.55), raised `bioticLiftSpeedMS` 1.0 m/s over the last 0.15 s and at least `bioticLiftTravelM` 0.15 m, the palm still up | |
| Push | the push the wheel has had since research/55 section 7 (`StepPush`: 1.6 m/s along the hand's ray over 0.10 m, cast once the arm is out) | `pushSpeedMS`, `pushTravelM` |
| Pull | open, the arm out (`bioticPullReachM` 0.35 m ahead of the eyes, flat), the hand brought in toward the body at `bioticPullSpeedMS` 1.4 m/s over the last 0.12 s and at least `bioticPullTravelM` 0.15 m, more level than down | |
| Shield | the hand on the chest point (the chest self-cast's: 0.28 m under the eyes, 0.14 m ahead, radius `bioticShieldRadiusM` 0.12 m) and a new grip squeeze there or within `bioticShieldWindowS` 0.6 s after leaving it | |

Arbitration, in the order the core checks them each tick: the shield, the push, the pull, the lift; one cast a tick.
Between any two casts `bioticCooldownS` 0.6 s. After a push, a pull or a lift the other two motions don't cast for
`bioticSwitchS` 0.5 s: a push's hand coming back is no pull, a lift's coming down no pull (logged `biotics: a pull held
back`). A pull needs its travel larger than its drop, so an outstretched arm dropped fast is no pull. A lift or a pull
that matches with nothing locked is only logged (`biotics: lift not cast: ... needs a locked enemy`): a stray motion
never buzzes. A push or a shield refused buzzes as the push always has; the shield's refusal is the chest gesture's red
flash with its reason ("Cooling down 40%", "Not available now", "Nothing assigned").

**The grip.** The shield reads the left squeeze only when nothing else took it: on ME1 the grenade at the left chest
(`throwables::ClaimedLeft`: the grenade slot sits 13 cm left of the shield's point, their edges overlap), the gun's
foregrip (`support_grip::Held`), the vent and the radio (`vent::`, `voice::ClaimedLeft`). On the sequels the left chest
is only reserved (no grenades), so the shield wins there. A squeeze also stops the push for 0.4 s, as before.

**The target.** The lock as the push's (research/55 section 7: pointed, else resolved by the hand's line or the gaze),
with one change: the scan also runs with the arm in, since the lift starts low where only the gaze can find the enemy.
A place power (Singularity) lands where the hand's ray meets the world with the arm out, else where the gaze does.

**The cast** is the push's `Cast` (`BioPlayerInput.ActivatePower` with the gesture's power, its target and point). On
the sequels the selection is set to the gesture's power for the call and put back (ME3's `Cast` checks the selected
power, and ME2's Charge reads the game's selection: research/86 9.10).

## 3. Which power each gesture casts

`[PowerWheel] bioticLift`, `bioticPush`, `bioticPull`, `bioticShield` = `auto` (default), `none`, or a power's label as
`mevr powerwheel roster` prints it (case doesn't matter; a label also answers to its last word: `SFXPower_Singularity`
is `Singularity`, `TK_Lift` is `Lift`). Explicit labels are given first, then `auto` takes the first of its list the
player has learned and no other gesture took (`vr::biotics::ResolveAll`):

| Gesture | ME1 | ME2 | ME3 |
| --- | --- | --- | --- |
| Lift | `TK_Lift` | `Slam`, else `Singularity` | `Slam`, else `Singularity` |
| Push | `TK_Throw` | `Throw` | `Throw` |
| Pull | nothing (ME1 has no Pull) | `Pull` | `Pull` |
| Shield | `KF_Barrier` | `Barrier` | `Barrier` |

Slam for the lift on the sequels because it is the one that lifts its target (and slams it down); Singularity because
it lifts what it holds. Both are my proposals (section 6, question 2).

## 4. How to try it

1. `%LOCALAPPDATA%\MEVR\settings.ini`, `[PowerWheel] biotics = 1` (read within a second).
2. `mevr powerwheel biotics`: the assignment on this save and each gesture's counts.
3. Hold X, pick **Biotics**, let go. The log: `power wheel: Biotics equipped: lift Lift (TK_Lift), push Throw (TK_Throw),
   pull nothing, shield Barrier (KF_Barrier); the game's mapped power holds TK_Throw`.
4. Without tracked hands: `mevr powerwheel aimhead on` (the head's ray locks), then `mevr powerwheel biotic lift|push|
   pull|shield` fires one gesture on the next tick through the same refusals and cast.
5. Logs `power wheel: biotics ...`; the status JSON's `"biotics"` (`mevr powerwheel`).

## 5. What is checked

- `mevr-tests` (`RunBioticGestureTests`): the lift (palm up, palm sideways, slow, from the chest, a fist, two in a row),
  the pull (out and in, half out, a dropped arm, a push's return), the shield (on the chest, away, after a tap, too late,
  the grip taken by something else, a grip already closed, the cooldown), the hand lost, the assignment on each game.
- `build-trilogy` (all three games) and `build-mono`.
- **Not checked:** any of it in a game (ME1's `ActivatePower` with a power other than the mapped one is what the push
  already does on ME1 only for the mapped one [verify]; the sequels' selection swap around `Cast`), the thresholds on a
  person, the palm's axis on every controller (OpenXR's grip +X out of the left palm), the shield against ME1's grenade
  slot in the headset. A replayed recording (`tools/make-power-recording.py`) of each motion is the next step on the fake
  headset.

## 6. Questions for the owner

1. **ME1's pull.** ME1 has no Pull. Leave the pull empty there, or give it Singularity (it draws enemies in) or another?
2. **The sequels' lift.** ME2 and ME3 have no Lift: the lift casts Slam, else Singularity. Right, or something else?
3. **The other biotics** (Warp, Singularity when unassigned, Stasis, Shockwave, Charge, Reave, Dominate, Nova, Dark
   Channel, Flare) keep their own tiles beside Biotics, and equipping one of them leaves the gesture mode (its push is
   that power's). Options: (a) as built; (b) gestures of their own, e.g. Warp a twist of the open hand at the target,
   Shockwave the palm slammed down toward the floor, Charge a lunge of the head and hand together, Stasis a closed fist
   held at the target; (c) assign them to the four gestures in place of the defaults.
4. **The shield's place.** The chest's centre (the chest self-cast's point), the grip squeezed; on ME1 a squeeze at the
   left chest is a grenade first. Keep it at the sternum, or the heart side with the grenade moved?
5. **The pull's hand.** Any palm orientation now (only the arm out and the hand yanked in). A grab (the grip closed at
   arm's length, then yanked) would be harder to make by accident; it costs the shield's grip rule nothing.
6. **On by default** once you have tried it? Until then `biotics = 0`.
7. **A how-to card.** Equipping Biotics shows no coach card yet (the host draws one gesture per card): a card with the
   four gestures needs a host drawing.

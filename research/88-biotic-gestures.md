<!-- SPDX-License-Identifier: MIT -->
# 88: Biotics by gesture: one Biotics tile, a gesture per power (2026-11-23)

The owner, 2026-11-23: "For biotics we should have an option where the power wheel just has 'biotics' where it's
entirely gesture based. So we would have lift which would be the arm starting palm up low and the user would raise
it. Push is similar to what we have now, pull would be the inverse. Shield would be tapping the chest and pressing the
grip button. This would need to work for all 3 mass effect games so it's possible we'd have to make these assignable
for other variants."

The owner's answers the same day (section 6): Singularity on ME1's pull if nothing else has it; Slam is the lift's inverse
(the hand high, then slammed down); the shield at the middle of the chest; the motions need the left trigger held with the
hand off the gun, "otherwise the risk of a miscast is high"; on by default; a basic how-to. On the trigger's conflict with
the squad's weapon wheel: the foregrip routes it "for now", and the squad's weapon changes and power use need a better
design.

Then, for the biotics no gesture had: "A fist layer" (section 9): the same four motions with the grip closed cast a second
set.

Status: built in all three games' mod and host, unit-tested, **on by default** (`[PowerWheel] biotics = 1`; an earlier
file's `0` moves to 1 once). Not yet run in a game or the headset.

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

So the gestures can't name the same power on every game: ME1 has Lift and no Pull or Slam, the sequels Pull and Slam
and no Lift. That is why every gesture's power is a setting (section 3).

## 2. The design as built

**The tile.** With `[PowerWheel] biotics = 1` (the default) the wheel at the left hand shows one tile, **Biotics**, first,
in place of the biotic powers the gestures cast (`FoldBiotics` in `game/PowerWheel.cpp`). Every other power keeps its tile
(tech, combat, and biotics no gesture casts: Warp, Stasis, Shockwave, Charge...). The tile isn't shown when no gesture has
a power on this save. Its enabled state and cooldown are the best of its powers'.

**Equipped**, it puts the push's power (else the first assigned) into the game's mapping (ME1's
`BioPlayerInput.MappedPower`, the sequels' own selection), so the game's own controls and HUD show a real power, and
`TickBiotics` takes the place of the lock-and-push tick. Another power mapped by any route (our wheel, ME1's own power
wheel on the right stick's hold) ends the mode; a load or a new pawn equips the tile again for it.

**The gestures** (`core/vr/BioticGestures`, game-independent, `tests/BioticGestureTests.cpp`), all with the left hand, the
right free for the gun (the owner's rule of 2026-11-05):

| Gesture | What the hand does (`[PowerWheel]` keys, defaults) |
| --- | --- |
| Lift | trigger held, hand open, low (`bioticLiftLowM` 0.30 m under the eyes) with the palm up (its normal within 57 degrees of up, `bioticLiftPalmUp` 0.55), raised `bioticLiftSpeedMS` 1.0 m/s over the last 0.15 s and at least `bioticLiftTravelM` 0.15 m, the palm still up |
| Push | trigger held; the push the wheel has had since research/55 section 7 (`StepPush`: `pushSpeedMS` 1.6 m/s along the hand's ray over `pushTravelM` 0.10 m, cast once the arm is out) |
| Pull | trigger held, hand open, the arm out (`bioticPullReachM` 0.35 m ahead of the eyes, flat), the hand brought in toward the body at `bioticPullSpeedMS` 1.4 m/s over the last 0.12 s and at least `bioticPullTravelM` 0.15 m, more level than down |
| Slam | trigger held, hand open, high (at most `bioticSlamHighM` 0.10 m under the eyes, or above them) with the palm down (the lift's 57 degrees, of down), brought down `bioticSlamSpeedMS` 1.4 m/s over the last 0.15 s and at least `bioticSlamTravelM` 0.25 m, the palm still down |
| Shield | the grip alone (since 2026-11-25, section 12): the hand on the chest point (the chest self-cast's: 0.28 m under the eyes, 0.14 m ahead, radius `bioticShieldRadiusM` 0.12 m), a new grip squeeze there with the hand still (`bioticShieldStillMS` 0.8 m/s), held there `bioticShieldHoldS` 0.15 s, the trigger off throughout and for `bioticShieldFocusClearS` 0.4 s before (`bioticShieldWindowS` 0: no squeeze after leaving the point; 0.6 was the old rule) |

**The trigger, the biotic focus** (`bioticTrigger = 1`; 0 casts the motions without it). The trigger must be held where the
motion's window starts and at its end, so a trigger pulled as the motion begins casts and one pulled at its end doesn't; a
motion that matched without the trigger keeps its chance until the trigger has been held through the window, and is logged
at most every 2 s (`biotics: a lift without the left trigger held: not cast`). **Who a pull belongs to** is decided as it
goes down (at 0.5, before the squad's 0.6) and kept until it is let go (`gBioTriggerOwned` in `game/PowerWheel`): the
biotics' with Biotics equipped, on foot, the left hand free (not on the gun's foregrip), no wheel or menu open; else the
squad's weapon wheel's, as before (on ME1 with the hand on the foregrip that is the game's own LB, whose 0.3 s hold opens
the same wheel; on the sequels it always was the game's LB). While the biotics have it the game sees neither LB nor LT from
it (`power_wheel::AdjustPad`), and `power_wheel::OwnsLeftHand` says so (the squad stands down; the crouch click, the
reload's and the scene actions' left-hand claims wait). A tick on the left hand when a pull becomes the focus. **So with
Biotics equipped the squad's weapon wheel is reached with the left hand on a drawn gun's foregrip**; with no gun drawn, by
equipping another power. The owner wants a better design for changing the squad's weapons and using their powers
(section 7).

Arbitration, in the order the core checks them each tick: the shield, the push, the pull, the slam, the lift; one cast a
tick. Between any two casts `bioticCooldownS` 0.6 s. After a push, a pull, a lift or a slam the other motions don't cast for
`bioticSwitchS` 0.5 s: a push's hand coming back is no pull, a lift's coming down no slam (logged `biotics: a pull held
back`). A pull needs its travel larger than its drop, so an outstretched arm dropped fast is no pull (with the palm down and
the trigger held it may be a slam). A lift, pull or slam that matches with nothing locked is only logged: a stray motion
never buzzes. A push or a shield refused buzzes as the push always has; the shield's refusal is the chest gesture's red flash
with its reason ("Cooling down 40%", "Not available now", "Nothing assigned").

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

**The how-to** (the owner: "a basic tutorial/how-to"). Equipping Biotics shows a card where the wheel was (`Coach::Biotics`,
the first 3 equips a session as every power's card, for 20 s instead of 8, staying through the first casts): each assigned
gesture drawn in turn, the hand and an enemy's marker moving, "TRIGGER HELD" lit while it is (`DrawBioticsCoach` in
`plugin/PowerWheelDraw`), beside the list of the gestures with this save's powers. `View` grew (`coachBiotics`,
`coachTrigger`): host and mod deploy together. Offline: `mevr-power-wheel-preview`'s `coach-biotics-le1-<n>.png` and
`coach-biotics-le2-<n>.png`. The menu's controller guide has a "Biotics by gesture" row (`guide_biotics`), and its left
trigger line says what the trigger does with Biotics equipped.

## 3. Which power each gesture casts

`[PowerWheel] bioticLift`, `bioticPush`, `bioticPull`, `bioticShield`, `bioticSlam` = `auto` (default), `none`, or a power's
label as `mevr powerwheel roster` prints it (case doesn't matter; a label also answers to its last word:
`SFXPower_Singularity` is `Singularity`, `TK_Lift` is `Lift`). Explicit labels are given first, then `auto` takes the first
of its list the player has learned and no other gesture took (`vr::biotics::ResolveAll`), so Singularity goes to ME1's pull
"if not already assigned":

| Gesture | ME1 | ME2 | ME3 |
| --- | --- | --- | --- |
| Lift | `TK_Lift` | `Singularity` | `Singularity` |
| Push | `TK_Throw` | `Throw` | `Throw` |
| Pull | `SD_Singularity` | `Pull` | `Pull` |
| Slam | nothing (ME1 has no Slam) | `Slam` | `Slam` |
| Shield | `KF_Barrier` | `Barrier` | `Barrier` |

The fist layer's gestures (`bioticFistLift`, `bioticFistPush`, `bioticFistPull`, `bioticFistSlam`) and their defaults are
section 9. `auto` fills the gestures in `vr::biotics::kResolveOrder` (the open hand's, then the fist's, the fist slam before
the fist lift).

Singularity on the sequels' lift follows ME1's pull's rule (the gesture with no power of its own; it lifts what it holds):
the owner's yes is still wanted (section 7).

## 4. How to try it

1. On by default. `mevr powerwheel biotics`: the assignment on this save and each gesture's counts.
2. Hold X, pick **Biotics**, let go. The log: `power wheel: Biotics equipped: lift Lift (TK_Lift), push Throw (TK_Throw),
   pull Singularity (SD_Singularity), shield Barrier (KF_Barrier), slam nothing; the game's mapped power holds TK_Throw`, and
   the card where the wheel was.
3. Without tracked hands: `mevr powerwheel aimhead on` (the head's ray locks), then `mevr powerwheel biotic lift|push|pull|
   shield|slam` fires one gesture on the next tick through the same refusals and cast (no trigger needed for it).
4. Logs `power wheel: biotics ...`; the status JSON's `"biotics"` (`"focus"`: the trigger is the biotics' now).

## 5. What is checked

- `mevr-tests` (`RunBioticGestureTests`): the lift (palm up, palm sideways, slow, from the chest, a fist, two in a row),
  the trigger (none, pulled at the end, pulled at the start, `bioticTrigger = 0`, the shield without it), the slam (high and
  palm down, palm up, from the chest, slow, right after a lift), the pull (out and in, half out, a dropped arm, a push's
  return), the shield (on the chest, away, after a tap, too late, the grip taken, a grip already closed, the cooldown), the
  hand lost, the assignment on each game (Singularity on ME1's pull only if no other gesture has it).
- `build-trilogy` (all three games), `build-mono`, ctest; the card's look in `mevr-power-wheel-preview`.
- **Not checked:** any of it in a game (ME1's `ActivatePower` with a power other than the mapped one [verify]; the sequels'
  selection swap around `Cast`; the trigger kept from the game while it is the focus), the thresholds on a person, the palm's
  axis on every controller (OpenXR's grip +X out of the left palm), the shield against ME1's grenade slot in the headset. A
  replayed recording (`tools/make-power-recording.py`) of each motion is the next step on the fake headset.

## 6. The owner's answers (2026-11-23)

| Question | Answer | Done |
| --- | --- | --- |
| ME1's pull | "singularity if not already assigned" | `SD_Singularity` in ME1's pull list; auto never takes a power twice |
| The sequels' lift (Slam) | "I would expect slam to be the inverse of lift, so starting with hand position high and then slamming it down" | the Slam gesture; Slam off the lift |
| The other biotics | asked to talk it through | section 7 |
| The shield's place | "middle of the chest is fine" | unchanged |
| The pull's hand | "most of these gestures need to likely need unequipped left hand and trigger otherwise the risk of a miscast is high" | the trigger as the focus for every motion, the hand off the gun |
| On by default | "on by default" | `biotics = 1`, an earlier 0 moved once |
| A how-to | "we should have a basic tutorial/how-to for this" | the Biotics card, the guide's row |
| The other biotics (option C of three: keep their tiles, a gesture each, a fist layer) | "A fist layer" | section 9 |
| The trigger against the squad's weapon wheel | the foregrip routes it, "for now ... but we likely need to design a better system for squad weapon change. Same with squad power use." | built; section 7 |

## 7. Still open

1. **The fist layer's defaults** (section 9): ours, from the powers' attack shapes; a yes wanted. Biotics still without a
   gesture (Lift Grenade, a second of a kind: a Vanguard's bonus Warp) keep their tiles.
2. **Singularity on the sequels' lift** (by ME1's pull's rule): a yes wanted.
3. **Changing the squad's weapons and using their powers** need a design of their own (the owner, 2026-11-23): with
   Biotics equipped the weapon wheel is reached only from the gun's foregrip.

## 8. The biotic hand: the hand glows with the focus, the wrist's ring is the timer (2026-11-23)

The owner, 2026-11-23: "When we select biotic from our omni tool I'm curious if our left hand, when holding trigger would have
the biotic glow ... we also need a clean way to show biotic timers." Three choices went to them; their answers: **our own glow on
the hand** (not the games' caster glow), **the glow is the timer plus a ring at the wrist**, and **holding the left trigger primes
biotics** (the hand glows and the gestures cast only while it's held; with Biotics equipped the left trigger no longer opens the
weapon wheel).

1. **The games' own assets** (the power census, research/86 section 2): every biotic power has a caster glow, the same family on
   the three games: ME1 `BIOG_V_B_ChargeInflux.Prefabs.Biotics_Charge_001` (`PlayerCrust`), ME2
   `BioVFX_B_Biotics_Charge.VFX.Biotics_Charge_VFX` (a `bIsCrustEffect` template with the "Biotics" material; per power
   `Warp_Charge_VFX`, `Pull_Charge_VFX`, `Singularity_Charge_VFX`), ME3 `BioVFX_B_Biotics_Charge.VCFX.Biotics_Charge_VCFX`
   (`CE_CasterCrustTemplate`, 115 power entries). A crust covers the whole pawn (arms, legs and chest seen looking down), so it
   wasn't chosen. No animation state is used: Shepard's authored animation never plays on the first-person body (research/76).
2. **The trigger** is section 2's focus (another session built the owner's answer the same day, e02f1bf6: the motions with the
   left trigger held and the hand free, kept from the game while held): the hand glows while it is the focus
   (`gBioTriggerOwned`, or always with `bioticTrigger = 0`). A first version of this section's work had its own prime and pad
   flag; they were dropped for the focus as built.
3. **What the hand shows** (`biotics::StepLook`, unit-tested `TestLook`): the glow 0 unprimed; primed, an ember (0.18) while
   cooling rising with the recharge (0.18 + 0.42 x the fill), full (1) when ready, eased over 0.12 s; a flare (0.35 s) and a tick in
   the left hand the moment a power is ready again (the tick also unprimed); the ring only while primed: one ring where the game
   shares one cooldown (ME2, ME3), a segment per gesture with a power where each has its own (ME1: Lift, Throw, Barrier, three).
4. **The drawing** (`core/vr/VfxDash` `EvaluateHand`, host `plugin/Vfx` with the dash's renderer; `TestHand`): a soft core of wisps
   wrapped round the hand, motes born on the hand drifting out and up, a corona off the hand and wrist, a crackle along the forearm,
   the room lit blue from the hand (with the eye's depth), and 64 points of light round the wrist 5 cm out (ME1's segments with
   14-degree gaps), lit as far as each has recharged, a ready segment breathing. The hand where it's drawn: the arm's `LeftWrist`
   and `LeftElbow`, its direction from the wrist to `LeftMiddleFinger` and its palm across `LeftIndexFinger` and `LeftPinkFinger`
   (the game's hand model sits 90 degrees off the controller's grip, `[Hands] handPitch`; the controller's grip is the fallback).
   The event is HostServices v46 `setVfxHand` (`HandEvent`, size-checked: host and mod deploy together); `game/PowerWheel` decides,
   `game/PowerVfx` publishes. Logs `vfx: the biotic hand drawn`, `power wheel: biotics ready again`.
   Seen on ME2 (the QA tool's `tools/qa-combos/specs/le2-adept-biotics.json`, an Adept from Save 4; the run's snapshots of
   six states: the trigger let go nothing, primed and ready a full ring and the hand lit, a Throw cast at the level's drone,
   the ring refilling, ready again). The first frame with the hand cost 26 ms (its first draw's set-up), once.
   **Seen again on main with the focus** (f8565209, session `20261123-171949-807-LE2-biotic-hand2`): the focus taken as the
   trigger went down (`biotics: the left trigger is the focus`), the hand drawn (18 ms the first frame), a focused push's Throw at
   the drone, the ring refilling, `biotics ready again`. One tick came 3 s after the focus with no cast before it (a power's
   availability changing, not a cooldown ending): to watch in the headset. ME2's held test dash still draws after research/86
   9.12's narrowing of its eye copies.
5. **Where it draws:** ME2 today; ME1 and ME3 once their renderers call `MevrSeams::EyeEffects` (section 9.12 of research/86,
   in progress the same day).

## 9. The fist layer (2026-11-23)

The owner chose it of three ways for the biotics no gesture had (keep their tiles; a new gesture each, e.g. a twist for Warp;
a fist layer): **the same four motions made with the grip closed too** cast a second set. Nothing new to learn, and the
grip tells the layers apart: the core (`core/vr/BioticGestures`) reads the hand's shape through each motion's window
(`Sample::grip`): open (grip under 0.3 where the window starts and now) is the open hand's gesture, a fist (over 0.6 at
both, the squeeze ours to read: `gripFree`) the fist layer's, a grip closed or opened midway neither. A fist has no palm
rule (a hammer fist's palm faces sideways): the fist lift is any fast rise from low, the fist slam any fast drop from high,
both with the trigger and the grip held. The fist push is StepPush's push with the grip held (the 0.4 s after a squeeze no
longer stops the push in the Biotics mode: the core tells them apart).

| Gesture | Key | ME1 | ME2 | ME3 | Why |
| --- | --- | --- | --- | --- | --- |
| Fist punch (the push) | `bioticFistPush` | `SD_Warp` | `BioticCharge`/`Charge`, else `Warp`, else `Flare` | the same | a punch at them: you charge in, or throw a bolt |
| Fist yank (the pull) | `bioticFistPull` | nothing | `Reave`, else `Dominate` | `Reave`, else `DarkChannel`, else `Dominate` | grab and drain or seize them |
| Fist slam | `bioticFistSlam` | nothing | `Shockwave` | `Nova`, else `Shockwave` | a fist into the ground: the blast around you, or the wave ahead |
| Fist lift | `bioticFistLift` | `KF_Stasis` | `Stasis`, else `Shockwave` | the same | hold them up: frozen, or lifted by the wave's columns |

Worked: ME1's Adept gets Warp on the punch and Stasis on the fist lift (Singularity is the pull's); ME3's Vanguard Charge on
the punch, Nova on the fist slam and so Shockwave on the fist lift; ME2's Vanguard, without Nova, Shockwave on the fist slam
(`tests/BioticGestureTests.cpp` `TestAssignment`). Labels the games use that we haven't seen in a roster yet (ME2's Charge's
base name, ME3's `DarkChannel`, `Nova`, `Flare`) are [verify]: `mevr powerwheel roster` on a save with them; an explicit
`bioticFist* = <label>` works meanwhile.

**The shield and the fist.** With the trigger held a squeeze makes a fist, never the shield (`Settings::requireTrigger` and
`Input::focus`): the shield is made without the trigger. **ME1's grenade:** a left squeeze while the power wheel has the
left hand (open, or the biotics' focus: `power_wheel::OwnsLeftHand`) takes no grenade (`throwables::Claim`, logged
`a fist, no grenade`), so a fist made at the chest with the trigger held is the fist layer's.

**The card.** With any fist gesture assigned the Biotics card lists two columns, OPEN HAND and FIST (GRIP TOO), each
gesture's name and power; its header says how the gesture being drawn is made; the fist's drawings show a closed hand and
"TRIGGER + GRIP". `View::coachBiotics` grew to nine (host and mod deploy together). Offline: `mevr-power-wheel-preview`'s
`coach-biotics-le1-<n>.png` (ME1 Adept), `-le3-` (ME3 Vanguard), `-le2-` (no fists: one column).

Checked: `RunBioticGestureTests` (the fist punch, yank and slam, the open hand's slam refused with the palm sideways, a grip
closed midway, a squeeze something else took, the chest with the trigger held, no trigger; the assignments above), the
builds, ctest. Not checked: anything in a game or the headset.

**The hand's ring and tick after the fist layer** (the biotic hand session's notes, 2026-11-23): the wrist's ring draws
at least 64 points and enough for about 12 lit ones a segment (`vfx::EvaluateHand`: an ME1 Adept's six segments had 7 each, nine
would have had 5; `TestHand` checks nine), and "ready again" (the flare and the tick) comes only after the gesture's cooldown
ran (`LookState::cooled`): a power the game disabled and enabled again while ready gave a stray tick on ME2 (`TestLook`).

## 10. In the game: ME1 on the fake headset, replayed gestures (2026-11-23)

The first run in a game (the owner: "Yes please" to checking the gestures with replayed hand motions). Build
`0.4.0+7d55dee8a5-dirty` (main at 7d55dee8), ME1 at UNC20 on foot, god mode, four hostile soldiers in a row 20 m ahead.

**How it is run** (repeatable; the recording and the run script are in the repository):

1. `python tools/make-biotics-recording.py <out.mevrrec>` writes 48.8 s of the left hand: lift (3.0 s), push (7.4), pull
   (11.6), slam (15.9), shield (20.3), fist punch (24.1), fist lift (28.3), fist yank (32.7), fist slam (37.0), the open lift
   again without the trigger (41.4); the motion is about 1.3 s after each segment's start. The trigger is held from 0.5 s
   before each motion, the grip through the fist layer's; the shield is made without the trigger. Offline, the same file
   through `StepGestures` and `StepPush` (a scratch harness, as `TickBiotics` calls them) fires each gesture once, nothing
   else, and the last lift only as `unfocused`.
2. `tools\le2-halcyon-run\run-lock.ps1 -Take -Holder <you>`, then `tools\fake-headset-session.ps1 -Tag biotics -Run
   tools\biotics-check-le1.ps1 -IgnoreSlot` (build `build-mono` first): `mako-start.ps1`, `power-arena.ps1 -Here -Count 4 -Row`,
   every bonus talent (`GiveBonusTalent` / `ScaleTalentByIncrement` 7, 14, 21, 49, 50, 56, 57, 63, 64, 84, 86, 91, 93),
   `mevr powerwheel open`, the Biotics tile picked from `mevr powerwheel status`'s roster (read **while the wheel is open**:
   closed, the roster is empty), `equip`; Shepard turned to the row's middle (`mevr qa place ... <yaw>` from `mevr powerwheel
   lock`'s scan: the replayed head looks along his facing, and the row stood 80-100 degrees off it after leaving the Mako);
   then the recording replayed with `-Inputs`. Results in `<session>\biotics\after.txt` and the log's `power wheel: biotics:`.

**What happened** (session `2026-11-23_20-48-51-biotics`):

| Gesture | Power (auto) | In the game |
| --- | --- | --- |
| lift | Lift | `Lift at BioPawn_6 ... started`: the soldier lifted in its blue field (snapshot) |
| push | Throw | `Throw at BioPawn_6 ... started` |
| pull | Singularity | `Singularity at BioPawn_7 ... started` |
| slam | nothing on ME1 | `not cast: ... no power of the player's is assigned to it` |
| shield | Barrier | `Barrier at no actor: started` |
| fist punch | Warp | `Warp at BioPawn_5 ... started` |
| fist lift | Stasis | `Stasis at BioPawn_5 ... started` |
| fist yank, fist slam | nothing on ME1 | not cast, the same line |
| lift without the trigger | | `a lift without the left trigger held: not cast` |

Every motion was recognised once and nothing else fired. Also seen: the wheel folds the six biotics into one tile (`Biotics,
Overload, Damping, AI Hacking, Sabotage, Overkill, No power`); the card stands in the room with its two columns (OPEN HAND:
Lift, Throw, Singularity, Barrier; FIST: Lift Stasis, Punch Warp); the lock takes a soldier pointed at, and the automatic
resolver one 10 degrees off; `throwables: a left squeeze at the grenade slot while the power wheel has the left hand (the
biotics' focus): a fist, no grenade` on the fist punch (its grip at the chest: section 9's guard, working).

The run before it, with the soldiers 80 degrees off the view and nothing locked, refused the lift, the push and the fist punch
with `... needs a locked enemy` and cast the rest: the pull's Singularity and the fist lift's Stasis landed at the place the
gaze met the ground (both `Aim::Place` in the power table, as for the wheel's push).

Not checked here: the hand's glow and ring (section 8) in a snapshot timed to the focus, and anything a person feels: the
thresholds' comfort in the headset stays on notes/headset-checklist.md. ME2 and ME3: section 11.

## 11. ME2 and ME3: the left trigger's first frame, and the runs (2026-11-23)

**The bug the runs found.** The first ME2 run (stretch `20261123-220009-636-LE2-biotics`, an Adept from
`tools/qa-combos/specs/le2-adept-biotic-gestures.json`, a drone brought 10 m ahead for each targeted gesture) recognised every
gesture, but each one with a power was refused with `... is still cooling down (91% to go)` though nothing of ours had cast: the
game's PowerWheel panel was created 3 ms after `the left trigger is the focus`, and 0.6 s later the shared cooldown (about 6.6 s
on an Adept at rank 1) stood at 91%. The cause: `gBioTriggerOwned` was decided on the pull's first tick, but the host builds the
pad from the flags the mod sent on its **previous** tick (`plugin/PadMerge` `Options`), so the pull's first frame reached the game
as LB. On ME2 that cast the game's mapped power and started the shared cooldown under every gesture; on ME1 it was a weapon-swap
tap nobody saw. The fix (`game/PowerWheel`): `gBioTriggerArmed`, the same conditions without the pull (Biotics equipped, on foot,
no menu, the wheel shut, the hand off the gun, the squad's wheel shut), is decided every tick, and `AdjustPad` withholds LB and
LT while armed and not pulled, as well as while owned. A pull that began while not armed (the hand on the foregrip) stays the
game's LB to its end.

**How the sequels are run.** `tools/le2-halcyon-run/biotics.ps1 -Holder <you> [-Game LE3] [-Drone]` in an open stretch with the
class set up (`tools/qa-combos/run.ps1 -Spec ...`): it equips the Biotics tile through the wheel's console, then for each gesture
writes `tools/make-biotics-recording.py <out> --only <gesture> --lead 1.5 [--yaw <deg>]`, brings a target (ME2 `-Drone`: the
level's drone factory, as `powers.ps1 -Drone`; otherwise the recording is turned to the nearest non-squad pawn the lock's scan
lists), replays it with its inputs, reads `mevr powerwheel biotics`' per-gesture counts before and after, and waits `-RestS` (9 s)
for the shared cooldown. Verdicts in the stretch's `biotics-<time>\verdicts.txt`. The generator's `--only`, `--rest`, `--lead`
and `--yaw` (positive to the left, as `make-power-recording.py`) came with it.

**ME2 with the fix** (stretch `20261123-225834-456-LE2-biotics`, Freedom's Progress, restore: 0 differences): 10 of 10.

| Gesture | Power (auto) | In the game |
| --- | --- | --- |
| lift | Singularity | `Singularity at SFXPawn_AssaultDrone_0 ... started` |
| push | Throw | `Throw at SFXPawn_AssaultDrone_3 ... started` |
| pull | Pull | `Pull at SFXPawn_AssaultDrone_1 ... started` |
| slam | Slam (in the loaded save's roster) | `Slam at SFXPawn_AssaultDrone_2 ... started` |
| shield | nothing (no Barrier) | refused: nothing assigned |
| fist punch | Warp | `Warp at SFXPawn_AssaultDrone_5 ... started` |
| fist lift | nothing (Shockwave went to the fist slam first: `kResolveOrder`) | refused: nothing assigned |
| fist yank | nothing (no Reave or Dominate) | refused: nothing assigned |
| fist slam | Shockwave | `Shockwave at SFXPawn_AssaultDrone_4 ... started` |
| lift without the trigger | | not cast |

ME2's labels (`ThrowProjectile`, `PullProjectile`, `WarpProjectile`) resolved to the auto candidates' `Throw`, `Pull`, `Warp`.

**ME3** (stretches `20261123-230620-262-LE3-biotics` and `20261123-231741-953-LE3-biotics`, an Adept from
`specs/le3-adept-biotic-gestures.json` in Firebase Dagger's map, the fixed build; restore: 0 differences): the assignment as
designed (lift Singularity, push Throw, pull Pull, fist punch Warp, fist lift Stasis, fist slam Shockwave; slam, shield and fist
yank nothing), every gesture recognised, the unassigned ones refused by name and the lift without the trigger not cast; but every
assigned one ended in `... needs a locked enemy`: the loaded save has one pawn, Shepard (research/88-qa-combinations section 6:
the fight's enemies come from the map's start; `me3-combat.ps1`'s `open BioP_SPDish` brings them but puts the career's Soldier
back, and ME3 can't load a missing power class at run time; `mevr classes` and `mevr crowd` are ME1's). **A cast at a target on
ME3 is not shown yet**: it needs an ME3 hostile with the class's powers in place (a save written before the encounter's trigger,
or the map's spawn sequence fired after the load).

The fixed build ran on ME2 and ME3 from a worktree (`prep.ps1 -BuildDir`); ME1's run (section 10) was before the fix and passed
anyway (its LB tap only swaps weapons). Not checked: ME1 again with the fix (its next run), the headset.

## 12. The shield only with the grip alone; the bolt only for the throw kind (2026-11-25, the owner's headset session)

The owner played ME1's arena (`tools/power-arena.ps1 -Waves -NoCooldown`, UNC20, the six biotics as bonus talents, god mode) on
the real headset (a Quest over Virtual Desktop) and said: the shield "is impacting throw and others since when I push from my
chest, it won't always work with the biotic barrier, so that should only nudge when I'm only doing grip on chest", and "the
biotic charge where it throws a bolt should only be on the throw types of abilities".

**What the log showed** (`LE1MEVR.log`, 21:01-21:18; casts by gesture lift 4, push 37, pull 23, shield 4, fist lift 12, fist
push 13; refused: slam 12, fist yank 25, fist slam 11, all for "no power assigned"):

- The old shield rule took a squeeze up to `shieldWindowS` 0.6 s **after** the hand left the chest, and needed only the trigger
  off at the squeeze's tick. A push or a punch wound up at the chest, the grip closing a moment before the trigger (the trigger
  lagged the motion 0.2-0.5 s: 98 `a push without the left trigger held` lines, each followed by `the left trigger is the
  focus`), came out as Barrier: at 21:10:21.504 the trigger counted, at 21:10:22.574 `shield ... Barrier ... started`, and the
  Throw pushed at 21:10:24.794 `the game refused it`.
- The shield started the gestures' one cooldown (0.6 s), so a real shield held back the next push (the old test "a push 0.3 s
  after a shield is held back").
- The chest point's tick ("the hand is on the chest") and its target showed whenever the hand came to the chest, the trigger
  held or not: every push wound up from the chest buzzed as if it were the shield's.

**The rule since** (`core/vr/BioticGestures` `StepGestures`, `tests/BioticGestureTests.cpp` TestShield):

1. A new grip squeeze with the hand in the chest point, still (under `shieldStillMS` 0.8 m/s over the last 0.1 s), the trigger
   not held and not held in the last `shieldFocusClearS` 0.4 s, starts a pending shield; it casts once the grip has been held
   there `shieldHoldS` 0.15 s. The trigger coming, the hand moving off or leaving the point, the grip opening or the squeeze going
   to something else (ME1's grenade) drop it, logged once a second: `power wheel: biotics: a squeeze on the chest, no shield:
   <why>` (`Step::shieldDropped`).
2. `shieldWindowS` 0 by default: no squeeze after the hand left the point (0.6 brings the old rule back).
3. The shield has its own cooldown (`State::lastShield`); the motions keep theirs among themselves (`State::lastMotion`).
4. `Step::shieldOffered` (the point is the shield's: the hand in it, the trigger off for `shieldFocusClearS`) drives the tick
   (`shieldEntered` is its rising edge) and the target (`game/PowerWheel`: hidden while the trigger is held).

**The bolt** (`core/vr/VfxBolt` `KindsFromList`, `game/PowerVfx` `NoteBoltCast`): `[Vfx] boltPowers` lists the kinds a cast flies
a bolt for, `throw` by default: Throw's bolt only; Lift, Pull and Lash (the pull kind), Warp, Flare and Singularity (the warp
kind) fly none (`throw, pull, warp` or `all` is the bolt as it was; `none` none). The heartbeat counts the casts left out.
`mevr vfx bolt <kind>` still draws any kind for tests.

**The arena's waves by kills** (the owner: "I kill 10, then wave 2 starts with 12"): `tools/power-arena.ps1 -Waves` sends
10, then 12, 14 ... (`-WaveSize`, `-WaveGrow`), the next once as many hostiles as the last wave had are down (or none is left;
counted from the squad context's groups, the peak since the wave less the living), 3 s after (`-WaveGapS`); `-WaveEveryS` > 0
adds a timer; `-NoCooldown` zeroes every `BioPower.m_fCooldownRemaining` each second through the console's `set`.

**The fist layer by the motion's main direction** (the owner: "fist pull almost is triggering stasis instead of fist lift";
both sessions' logs read for every `power wheel: biotics:` line with what matched within 0.6 s after it):
131 fist detections: fist pull 30 (ME1 has no power for it: nothing cast), fist push 17, fist lift 16, fist slam 12 (nothing
assigned either). **15 of the 16 fist lifts (Stasis) were followed 0.01-0.4 s later by a fist push held back by the switch
gate**, and 10 of the 12 fist slams the same: a punch from low that rose on its way crossed the lift's threshold (0.15 m up at
1 m/s, no palm rule for a fist) before the push detector's (1.6 m/s over 0.10 m along the aim ray), one from high the slam's;
only 3 fist pulls had a fist lift before them. Each detector fires on its own threshold, first come first served, and a real
arm's motion is never along one axis.

Since: the lift and the slam (open hand and fist) need the main direction too: over their 0.15 s window the hand rose (fell)
at least `liftUpright` (1.0, `[PowerWheel] bioticLiftUpright`) times as far as it moved across, flat. A motion mostly forward
is a push or a punch whatever it does up or down; a fist lift drifting 8 cm forward over 30 cm up is still the lift
(TestFist's four new cases). The pull already needed its drop under its travel.

Not checked yet: the shield's 0.15 s hold, the trigger rule and the main-direction rule in the headset (the owner's next try).

## 13. Let go like a ball; a feel for every gesture (2026-11-26, the owner)

The owner after the arena: "I would start the drag and then almost let go halfway through the cast, because that's almost what
I expect. It's as if you're like throwing a ball", and asked for haptics "to correspond with different modes", the gesture felt
"before we actually do the biotic, just so we have a better sense of confidence on what's going to happen". Their answers to
the options the same day: **the grace window**; **all four cues, "in different combinations depending upon the biotic in
question"**; **a wind-up of its own per gesture**.

**Why a throw let go halfway cast nothing.** Every motion needed the trigger held at the tick it was recognized (`focused()`:
`in.focus` now and at the window's start). A minimum-jerk push (a model of the hand's travel, run through the push detector's rule: 1.6 m/s over
its 0.12 s window, 0.10 m of it) is recognized here:

| push | peak speed | recognized at | of the way | after the half-way point |
| --- | --- | --- | --- | --- |
| 30 cm in 0.2 s | 2.8 m/s | 111 ms | 60% | 11 ms |
| 30 cm in 0.3 s | 1.9 m/s | 189 ms | 73% | 39 ms |
| 40 cm in 0.2 s | 3.8 m/s | 89 ms | 40% | -11 ms |
| 40 cm in 0.3 s | 2.5 m/s | 156 ms | 53% | 6 ms |
| 40 cm in 0.4 s | 1.9 m/s | 222 ms | 60% | 22 ms |

(20 cm pushes, and 30 cm in 0.4 s, are never recognized.) A trigger let go at the half-way point, as a ball is, comes 0-40 ms
before the cast's tick: refused as "a push without the left trigger held". The arena's log (only what the transcript kept: the
line is rate-limited to one in 2 s) had at least 9 pushes, 4 pulls and a fist pull refused so.

**The grace** (`core/vr/BioticGestures`, `Settings::focusGraceS` 0.25, `focusMinS` 0.1; `[PowerWheel] bioticFocusGraceS`,
`bioticFocusMinS`; tests `TestGrace`):

1. A motion counts as focused when the trigger is held now and at its window's start (as before), or when it was let go at most
   `focusGraceS` before the motion is recognized, after a hold of at least `focusMinS` that began before the motion's window
   (`State::focusSince`, `lastFocus`). A tap (under 0.1 s) is no focus; a trigger let go 0.4 s before is none.
2. The same for the fist: a fist with the focus (`State::fistSince`, `lastFist`: the grip past 0.6, free, with the trigger)
   opened within the grace still makes the motion the fist layer's (a punch thrown open is the punch, not the open push), and
   while such a fist is that recent the motion is not the open hand's. The shield's squeeze (no trigger) is no such fist: a push
   0.15 s after a Barrier is the push.
3. `Step::graced`, `releasedS`; logged `power wheel: biotics: the <gesture> counted though the trigger was let go N s before it
   was recognized (the grace ...)`. 0 is the old rule.

**The wind-up** (`Step::building`, `Step::progress`): each detector says how far its motion is toward firing, the lesser of its
speed and its travel over their thresholds (the push from `pw::Push::progress`, `StepPush`; the pull with the arm out, the lift
and the slam from where the hand was low or high, upright; the shield's hold from the squeeze), only where the motion would cast
(focused or within the grace, the hand's shape right, not held back by the cooldown or the arm's return). The furthest wins.
`game/PowerWheel` passes it on only for a gesture whose power is assigned, available, ready, and has a target where it needs
one (the lock or the sought hostile), so the hum means "this will cast". A wind-up past half that ends with nothing cast is
logged once a second: `power wheel: biotics: a <gesture> wound up to N% of its thresholds and stopped: not cast` (the
thresholds' tuning; counted in `mevr powerwheel biotics`).

**The feel** (`core/vr/BioticHaptics`, tests `tests/BioticHapticsTests.cpp`; `[PowerWheel] bioticHaptics` 1, 0 the plain
ticks; strengths at `haptic` 0.35, scaled by it; played on the left controller through HostServices `hapticPulseHz` and
`hapticContinuous`, both since v10, so no host change):

| gesture (ME1's power) | wind-up | commit (the cast) | release (the power leaves the hand) |
| --- | --- | --- | --- |
| push (Throw) | smooth hum rising 160-240 Hz | one sharp snap | a push-off |
| pull (Singularity; the sequels' Pull) | low pulsing tug, 9 Hz | two tugs | a slow swell |
| lift (Lift; the sequels' Singularity) | light hum rising 220-320 Hz | three rising ticks | a soft float |
| slam (the sequels' Slam) | falling tremble, 16 Hz | one heavy thud | none (lands at once) |
| shield (Barrier) | a swell through the 0.15 s hold | the chest's own two beats (unchanged) | none |
| fist push (Warp; Charge) | rough hum, 22 Hz | a hard punch and its kick | a thump |
| fist lift (Stasis) | a rising whine 260-340 Hz | a crisp freeze, two clicks | a tick |
| fist pull (Reave, Dark Channel) | slow deep pulse, 6 Hz | a draining three-beat rumble | a deep thump |
| fist slam (Nova, Shockwave) | heavy tremble, 18 Hz | a double impact | none |

The layers: a click when the trigger takes the focus (replacing the 15 ms tick at 0.18, too faint to feel), a heavier, lower
one when the fist closes with it. Open-hand gestures are lighter and higher, the fist layer's heavier and lower
(`TestFeels` holds every pair to it). Rhythm and strength carry each feel; the frequencies are hints a runtime may flatten
(Virtual Desktop's is untested). Rules: one beat a tick; a commit (priority 3) and a release (2) are never cut short by a click
(1); the hum holds off 0.3 s after a commit (the arm's return), rises in 0.02 s, fades in about 0.15 s, and a stop is sent once.
The release: ME1's `BioPawn.ReleasePower` after a gesture's cast (within 3 s; `OnReleasePower`); the sequels' power projectile
spawned within 4 m of the player (`power_vfx::PlayerProjectileSpawns`, within 2 s of the cast; powers with no projectile have
none). The lock's tick, the ready-again tick, the shield's chest tick and the refusal buzz are as they were.

Not checked yet: all of it in the headset (the owner's next try): whether the grace's 0.25 s feels right for a throw, whether
the nine feels can be told apart on a Quest over Virtual Desktop, and whether a near miss's hum (wound up, not cast) helps.

## 14. A gesture with nothing on it spends nothing; the Charge only at an enemy (2026-11-29, the owner's ME2 session)

The owner on Freedom's Progress (a Vanguard: Biotic Charge the only biotic, auto-assigned to the fist push), against two
sabotaged mechs: the punch "doesn't seem to be registering". Their `LE2MEVR.log`, 20:34:05-20:34:20, six tries:

| time | what the detector saw | outcome |
| --- | --- | --- |
| 05.560, 09.949, 13.272 | an open push (the grip under 0.3 at the window's start and at its end) | refused: "no power of the player's is assigned to it" |
| 11.189, 12.302 | a fist pull (the fist out, drawn back fast: the punch's draw) | "fistpull not cast: ... no power ... assigned" |
| 11.564 | the fist push, 0.37 s after that fist pull | "held back (another cast 0.37 s ago: ... the arm's return after a fistpull)" |
| 13.672 | an open pull after the open push | held back the same way |
| 20.221 | the fist push | "Biotic Charge at no actor (3800, -23312, 1379): started"; no `a Biotic Charge phase began` followed (no hostile awake since 17.927: the mechs were down) |

**Why.** `StepGestures` fired whatever matched, assigned or not: the unassigned fist pull set `State::last` and `lastMotion`,
so the cooldown (`cooldownS` 0.6) and the arm's-return gate (`switchS` 0.5) held back the punch the draw was winding up. And the
Charge isn't in ME2's power table: its PowerType 2 made it a place power, so with no enemy locked or sought it was cast at the
spot the gaze landed on; `ActivatePower` answered true, the game did nothing.

**The rule now** (`core/vr/BioticGestures`, `Input::live`, `Step::unassigned`; test `TestUnassigned`):

1. `game/PowerWheel` passes the gestures with a power (`gBioPowers`) as `Input::live`, a bit per `Index(gesture)`; all by default.
2. A motion that matches, focused, with no power on it is reported once (`Step::unassigned`, its `armed` spent) and spends
   nothing else: no cooldown, no arm's return, no wind-up (`consider` skips it, so the hum is the live gesture's). The shield
   without a power neither builds nor casts. A drawn-back fist before a punch, or a quick reach out before a pull, no longer holds
   the real gesture back.
3. The game answers it as before ("Nothing assigned": the refusal buzz for a push, a punch or the shield; a log line for the others).
4. The cost: the return of an unassigned motion is no longer held back either (an open push with nothing on it, then the hand
   coming back fast, can cast an assigned pull). Accepted: the unassigned push already buzzed "Nothing assigned".

**The Charge** (`ChargeLike` in `game/PowerWheel`, ME2's `Le2UnknownPower` and ME3's `Le3Power`): `BioticCharge` is a target
power (`pw::Aim::Target`): with no enemy locked or sought the cast is refused "needs an enemy" (the "No target" buzz) instead.
ME2's `SFXPowerScript_BioticCharge.CanStartPower` wants a selection target; the lock's target is made the selection for the call
(section 11), unchanged. Since 2026-12-02 (the owner's Charges refused at a valid lock) the check says which part refused, a
check run a tick late gets the lock's target too, and the hit lands as the dash does: research/86 section 9.10 point 7,
`game/BioticCharge`.

The open pushes (three of six tries) were the hand open: the fist layer needs the grip past 0.6 through the motion. Not checked
yet: the owner's next try in ME2.

## 15. Tech by gesture: a Tech tile, the same motions (2026-12-01, the owner)

The owner, 2026-12-01: "we likely need to extend our power wheel basis gestures to extend also to tech-based effects because
they're very similar to biotic-based attacks ... the user's own power menu on the left hand ... the same approach that we use
with biotics now to be applied for tech." Asked as two choices the same day (the options and his picks):

| Question | Options | His pick |
| --- | --- | --- |
| How tech joins the gestures | a Tech tile, the same motions / one tile for both (biotic first, tech in the free motions) / new omni-tool motions beside the biotics' | **a Tech tile, the same motions** |
| The defaults | by what the hand does (attacks, deployables and armour on motions) / only the attacks | **by what the hand does** |

**As built.** `[PowerWheel] tech = 1` (on; the block's comment says so) puts a **Tech** tile on the wheel after Biotics, in place
of the tech powers its motions cast (`FoldTile` in `game/PowerWheel`; Overload's icon, the tech colours). Equipped, everything
section 2 says of the Biotics tile holds for it: the push's power (else the first assigned) in the game's mapping, the left
trigger as the focus with the hand off the gun, the same detectors, thresholds (`biotic*` keys), the fist layer, the grip on the
chest for its shield, the lock, the cast, the haptics, the hand's glow and the wrist's ring. One tile is equipped at a time
(`gBioKind`); a Sentinel switches between the two on the wheel. `techLift` ... `techFistSlam = auto | none | <label>` as the
biotic keys (`bio::Key(gesture, Kind::Tech)`; an explicit label may name any power).

**Which power each motion casts** (`vr::biotics::AutoCandidates(game, gesture, Kind::Tech)`; the first the player has learned
wins, a power never on two motions):

| Motion | Why | ME1 (2DA label) | ME2 (base name) | ME3 (PowerName) |
| --- | --- | --- | --- | --- |
| Push | a zap pushed at them | `EL_EMP_Delivery` (Overload) | `Overload` | `Overload` |
| Fist punch | a fireball punched out | `DC_Sabotage_Delivery` (Sabotage) | `Incinerate` | `Incinerate` |
| Pull | their shields drawn in | `DC_Hacking` (AI Hacking: to your side) | `ShieldJack` (Energy Drain) | `EnergyDrain` |
| Fist yank | their systems seized | `MD_Shock` (Neural Shock) | `AIHacking` | `Hacking` (Sabotage) |
| Lift | a drone raised from the palm | nothing | `CombatDrone` | `CombatDrone`, `ProtectorDrone` (Defense Drone) |
| Fist lift | frozen, as Stasis on the biotics' fist lift | nothing | `CryoFreeze` (Cryo Blast) | `CryoBlast` |
| Slam | something set down | `EL_Damping_Delivery` (Damping) | nothing | `SentryTurret`, `Decoy` |
| Fist slam | | nothing | `NeuralShock` | nothing |
| Shield (grip on the chest) | the armour | `AR_ShieldBoost` (Shield Boost) | `PowerArmor` (Tech Armor), `GethShieldBoost` | `TechArmor`, `GethShieldBoost` (Defense Matrix) |

The labels are what each roster gives (`mevr powerwheel roster`): ME1's 2DA labels (`core/vr/PowerWheel` `FindPower`), ME2's
`BaseName` through `FindLe2Power` (else the base name), ME3's `PowerName` (its Sabotage's is `Hacking`: `tools/qa-combos/classes.json`).
**Checked offline against the game files** (2026-12-01): the power census (research/86 section 2, `scratch/power-census/
le<n>.jsonl`, private) holds every power class's default `PowerName` and `BaseName`; the labels above are the base classes'
(`SFXPower_ShieldJack` BaseName `ShieldJack`, `SFXPowerCustomAction_ProtectorDroneBase` PowerName `ProtectorDrone`,
`SFXPowerCustomAction_GethShieldBoost` PowerName `GethShieldBoost` for ME3's Defense Matrix, `SFXPowerCustomAction_AIHacking`
`Hacking`...); an evolved class's default leaves `BaseName` unset, so a live evolved power keeps its base's. ME1's six labels are
each in its `Powers_Powers`. The first guesses had three wrong (ME3's `DefenseDrone`, `DefenseMatrix`; ME2's names only as
second choices). **The same check found ME2's power table wrong since it was written:** `CryoBlast`, `EnergyDrain`, `TechArmor`
and `TacticalCloak` are ME3's names or none, so ME2's wheel showed Cryo Blast, Energy Drain and Tech Armor as "Cryo Freeze",
"Shield Jack", "Power Armor" with a generic icon, and Tech Armor and Tactical Cloak (`Cloak` on both sequels) had no chest
gesture. `FindLe2Power` and the self-gesture table now also carry `CryoFreeze`, `ShieldJack`, `PowerArmor` and `Cloak`.
Not checked: a roster in a game. Tactical Cloak and the tech powers no motion takes keep their tiles.

**What the player sees.** The how-to card says **TECH** and calls the chest row **ARMOR** (`View::coachTech`, the padding byte
`coachPad` was: the View's size unchanged); `mevr-power-wheel-preview`'s `coach-tech-le3-<n>.png` (ME3 Engineer) and
`coach-tech-le1-<n>.png` (ME1 Engineer). The hand's glow and the wrist's ring are the omni-tool's orange instead of the
biotics' blue (`BioticHand::tech` -> `vfx::HandEvent::tech`, the padding byte it was; `vfx::EvaluateHand` draws with
`vfx::TechPalette()` on the frame's palette 4, `kPalettes` 5, the host's shader `palAlt[20]`; an older host draws it blue). The
menu's controller guide names Tech beside Biotics (`GuideInput::tech`). Logs and console say `tech` where the tile is Tech:
`power wheel: Tech equipped: ...`, `power wheel: tech: push (...): ...`; `mevr powerwheel tech` (the assignment, `tech on|off|auto`
for a session); `mevr powerwheel biotic <gesture>` fires for whichever tile is equipped; status `"biotics"."tile"`.

**Checked:** `RunBioticGestureTests` `TestTechAssignment` (ME1's and ME2's and ME3's Engineers, ME2's Sentinel with both tiles,
the bonus powers, an explicit label), `TestHand` (the tech hand's palette and light), the three build trees, ctest; the card
offline. **Not checked:** ME1 and ME3 in a game (ME1's beacons are place powers; ME3's turret and decoy deployables [verify]),
the headset.

**In ME2 on the fake headset** (2026-12-01, session `20261201-144421-942-LE2-tech`; `tools/qa-combos/specs/le2-engineer-tech.json`
on Save 4, then `tools/le2-halcyon-run/biotics.ps1 -Tile Tech -Drone -Only push,fistpush,fistlift,fistpull,lift,pull`): the roster
read Overload, Incinerate, Cryo Blast (`CryoFreeze`, now named as the game names it), AI Hacking, Combat Drone; the wheel
Biotics (the save's bonus Slam), Tech, First Aid, No power; the assignment exactly the table's. Each replayed motion, at an
assault drone from the level's factory 9.6-9.8 m ahead, locked by the left hand, cast once: the push Overload, the fist punch
Incinerate, the fist lift Cryo Blast, the fist yank AI Hacking, the lift the Combat Drone (`started`); the pull, with nothing on it,
refused by name. The card in the game said TECH with those powers; the hand with the trigger held glowed orange with the orange
wrist ring (snapshots `2026-12-01_14-46-12-454-powerhint`, `..._14-50-32-062-left`). The six refused pushes in the counts were the
runner's own aiming replays before each drone was brought ("needs an enemy: none locked"). Restored with 0 differences.

**In ME3 on the fake headset** (2026-12-01, session `20261201-151722-518-LE3-tech3`, renderer preview;
`tools/qa-combos/specs/le3-engineer-tech.json` on the private Firebase Dagger quicksave, then `biotics.ps1 -Game LE3 -Tile Tech
-Trooper`: a Cerberus trooper spawned 9.4-9.7 m ahead from the level's archetype before each motion, `mevr spawnarch`): the
roster and the assignment matched the table (Sabotage as `Hacking`); the wheel Tech, Unity, No power. Each motion, locked on its
trooper by the left hand, cast once: the push Overload, the fist punch Incinerate, the fist lift Cryo Blast, the fist yank
Sabotage, the lift the Combat Drone, the slam the Sentry Turret; ME3 answers "native request accepted" (the release not
observed by the log, as for every ME3 cast). The TECH card and the orange hand with its ring seen in the eyes (snapshots
`2026-12-01_15-19-09-000-powerhint`, `..._15-23-17-080-left`). Restored with 0 differences. The card showed Sabotage as
"Hacking": ME3's shown names for `Hacking`, `ProtectorDrone` and `GethShieldBoost` are now Sabotage, Defense Drone and Defense
Matrix. Not checked: the effects on the target (the casts' requests only); the headset.

**In ME1 on the fake headset** (2026-12-01, session `2026-12-01_16-06-09-tech`; `tools/biotics-check-le1.ps1` with `$Tile =
'Tech'`: UNC20 on foot, god mode, four hostile soldiers 20 m ahead, every bonus talent, 84, 86, 91, 93, 98 and 99 among them):
the Tech tile's assignment was the table's, Neural Shock included (talent 98 or 99); Shield Boost was not on the roster (the
chest had nothing). The wheel read Biotics, Tech, Overkill, No power. The replayed recording cast, each at a soldier 19.6-20.1 m
off, locked by the left hand or the automatic pick: the push Overload, the pull AI Hacking, the slam Damping, the fist punch
Sabotage, the fist yank Neural Shock (`started`); the beacon powers (Overload, Damping, Sabotage: ME1's camera-trace place
powers) took the locked soldier's place. The motions with nothing on them (lift, fist lift, fist slam) refused by name; the lift
without the trigger cast nothing. The TECH card seen in the eyes (snapshot `2026-12-01_16-09-04-752-powerhint`); the hand's glow
not caught (the hand out of the eye at the snapshot). Restored: saves, settings and the installed build as before.

## 16. The arm's cooldown overlay: badges on the arm, the arm in its energy (2026-12-01, the owner's concept art)

**On by default again** (`armOverlay = 1`, Biotics and Tech) since the owner's "We need to turn them on by default" of 2026-12-02.
It was off from 2026-12-01, when he saw it the first time: the badges hover over the arm as menus and the energy is unconvincing.
The redesign, as part of the character on any armour: research/106 (a plan). What follows is the first version.

The owner, 2026-12-01, with concept art (the left forearm held out, wrapped in violet biotic energy, six dark pill badges on the
forearm and hand, each a power's icon, seconds such as "3.8s" and an arc): "This is concept art for how I want the biotic cool
down overlay to appear on our arm when we look down at it. Each area would correspond with the target power. The vfx for the
biotic energy needs to look high fidelity as possible. Likely borrowing from how we did the biotic charge." His answers the
same day: the badges are **the equipped tile's powers** (Biotics or Tech, a badge per gesture with a power); on ME2 and ME3,
whose powers share one cooldown, **every badge counts down together**; it shows **when you look at the arm** (the left
trigger's focus brings the energy without the badges).

**As built.**
- **When** (`core/vr/ArmOverlay` `StepLook`, unit-tested): a gesture tile equipped, on foot, the left hand tracked, the gaze
  within `armLookDeg` 22 degrees of the arm (elbow to 10 cm past the wrist, 48 samples), kept to 32, the forearm at least 30
  degrees off the line of sight (a hand pointed at an enemy runs along it: aiming a power brings nothing up), the arm within 0.95 m;
  hidden while the hand moves faster than 1.3 m/s (a cast, a reach); fading in over 0.15 s, out over 0.3 s. `[PowerWheel]
  armOverlay = 1`, `armLookDeg`. Log `power wheel: <tile> on the arm shown (the gaze N deg from the arm, the arm M m off)`.
- **Where** (`Slots`, `Anchor`): the open hand's motions along the forearm (push nearest the elbow, then pull, lift, slam,
  shield, between 0.22 and 0.86 of it), the fist's on the hand and just past it (punch, yank, lift, slam, 1.16 to 1.70 forearm
  lengths), alternate sides, the hand's first across from the forearm's last; each badge's point 5 cm beside the arm square to
  it and to the eye's ray, 4 cm toward the eye.
- **Drawn** (`plugin/PowerWheel` `ArmLayer`, `plugin/PowerWheelDraw` `DrawArm`): one canvas (`powerarm`, 1536x1024 at 0.60 m,
  one swapchain through `plugin/Swapchains`) facing the eyes through the badges' middle; each badge where the eye's ray through
  its point meets it (`Project`), so they ride on the arm however it is turned; neighbours the turn brought together pushed apart
  up and down (`Separate`). A badge (9 x 3.2 cm): a dark pill, the power's icon, the seconds still to run (the game's own count:
  ME1 `m_fCooldownRemaining`, ME2 its cooldown seconds, ME3 `CurrentCooldownTime`; "READY" at none) and a C-shaped arc at its end
  lit from the bottom as it recharges; violet for Biotics, the omni-tool's orange for Tech; ready badges breathe. The power wheel's
  host layers have room for four quads now (the arm's beside the marker and the card). The View carries it (`pw::View::arm`,
  `arm_overlay::View`): host and mod deploy together.
- **The energy** (`vfx::EvaluateHand`, `HandEvent::arm`; the Charge kit's pieces): the arm a chain from the elbow to the
  fingertips (the forearm a tapering round, 6.2 to 4.7 cm, the armoured arm as drawn: the first 4.4 to 2.9 cm sat inside it; the hand flat across the palm): its surface in 408 points of light,
  bands flowing toward the hand (the Charge's body of light); ten veins of light, two pulses each, running to the fingertips and
  winding round it (ribbons); seven arcs crackling over it, a new set fourteen times a second; fourteen wisps rising off it; the
  room lit. Its strength: looked at, 0.55 to 1 with the powers' readiness; with the focus, the hand's glow; Tech in the
  omni-tool's palette (sprites and ribbons on palette 4).

**Checked:** `RunArmOverlayTests` (the gaze, the hysteresis and fades, a fast hand, distance, not allowed; the places; the anchor
square to the arm, its lift; the projection; the separation; the timer's text), `TestHand` (the arm's energy: points within the
arm's reach, veins and arcs, its light), the three build trees, ctest; offline `mevr-power-wheel-preview`'s `arm-biotics-me1.png`,
`arm-biotics-ready.png`, `arm-tech-me3.png`.

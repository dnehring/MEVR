<!-- SPDX-License-Identifier: MIT -->
# 89. The gun in either hand

The owner, 2026-11-24: guns "could be switched to be left or right-handed instead of them to be just strictly left or
right-handed ... pull from the holster something like a shotgun and be able to switch it", leaning into Half-Life: Alyx;
then, asked what the free hand's controls do while the left hand holds the gun: "I think it would be reasonable to flip the
squad powers and mirror them". Step 2 of the order in research/73 section 5.4 (step 1, the gun's collision, is research/73
section 5; step 3, the gun as a prop, is section 7 below). Built 2026-11-24 on every game, on by default; unit-tested, **not
yet run in a game** ([verify], section 6).

## 1. What the player does

- **Draw with the left hand:** with the weapon away, squeeze the left grip at a holster (any slot that carries its weapon:
  ME1's pistol at the right hip, shotgun at the left hip, rifles at the shoulders; the sequels' slots, research/le2-vrik.md).
  The left hand draws it and is the gun hand.
- **Pass it:** hold the gun with both hands (the support grip on the foregrip, as always), then let go with the gun hand. The
  hand still on the gun keeps it. Works both ways.
- **Holster it** with the hand that holds it, as always (let go at its slot). With no gun out, everything is where it always
  was: the right hand is the gun hand again 0.3 s after the gun is away (holstered, put away by the game, a load, the Mako).
- **While the left hand holds the gun the controls are mirrored** (the owner's answer): the left trigger fires, the left grip
  holds the gun, X is the game's A (use) and Y the squad arc (it leaves the gun hand's aim, as B does from the right hand);
  the right trigger is the squad's (the weapon wheel, LB, the biotics' focus), the right grip the support grip, grenades and
  the voice radio (at the right ear), A the power wheel (at the right palm, picked by the right hand's travel), B the left
  hand's Y. **The sticks stay where they are:** the left stick walks, L3 crouches, the right stick turns, R3 held is the
  game's power wheel. The controller guide's texts don't swap yet (section 6).
- `[Controls] eitherHand = 0` keeps the gun in the right hand.

## 2. How it works

**Roles, published by the host** (`core/vr/Handedness`). Every feature speaks of the gun hand as `right` and the free hand
as `left` (about 300 uses across the mod and the host: the holsters, the trigger that fires, hand aim, the sights, the kick,
the support grip, the vent, the power wheel, the biotics, the squad's trigger and arc, the grenades, the pad mapping). While
the gun is in the left hand the host publishes the controllers in **role order** (`ToRoles`: the two `Hand`s swapped, then
each stick's axes and click and the menu button swapped back onto their own controller; `State::gunInLeft` set), so all of
them follow the gun to the other hand as a mirror image and nothing else changes. `Physical()` undoes it.

- The host: `plugin/HalcyonBridge` (ME1) and `plugin/HalcyonSequelBridge` (ME2, ME3) apply it where they publish the sample,
  after the calibration and our menus took the physical one (`handedness::Wanted`, the mod's wish while under 1.5 s old;
  `NotePublished`). The mod's vibrations arrive by role and go to the physical controller (`plugin/ModLoader`'s haptic
  entries through `handedness::PhysicalOfRole`). The wrist HUD's offset, authored in the LEFT grip's axes, is mirrored onto
  the right grip (`OtherHandOffset`: x negated; `plugin/HalcyonOverlays`, `plugin/HudPieceLayers`).
- The mod tells the host each tick: **HostServices v49 `setGunHand(int gunInLeft)`** (`GunHandPublisher`). Host and mod
  deploy together (`controllers::State` grew a field: `controllerStateSize` checks it).

**Which hand holds it** (`core/vr/GunHand`, rules unit-tested; `game/GunHand`, at the end of the mod's tick, after every
feature that claims the free hand's squeeze):
- A new squeeze of the free hand's grip at a holster (`holsters::FreeHandSlot`: the slot spheres the holsters computed this
  tick, carrying their weapon), the weapon away, still held there one tick later and claimed by nothing else
  (`throwables`, `vent`, `voice`, `reload::ClaimedLeft`, `power_wheel::OwnsLeftHand`, `support_grip::Held`): that hand
  becomes the gun hand (`Event::Draw`). **The holsters need no change:** in the host's next sample that hand is `right` with
  its grip down, the pad mapping's grip latch sees a new squeeze (`GamepadMapping`, counted in `HostServices::rightGripFree`),
  and the holster machine draws at that slot as for any grab.
- The support grip held, the free grip down, and the gun hand's grip let go: the gun passes (`Event::Pass`). The holsters see
  the old hand's release (a return armed, `releaseGrace` 0.2 s) and, one or two frames later, the new gun hand's squeeze,
  which cancels it ("squeezed again").
- A draw by the free hand that brings no weapon (refused; let go first; 1.5 s without one): back to the right
  (`DrawNothing`). The gun away for `revertS` (0.3 s): back to the right (`Back`).
- No event fires while the host hasn't published the last change (`Input::published`, the sample's `gunInLeft`).
- The left hand gets the gun only where the writer can mirror its hold (`arm_ik::GunCanChangeHands`: both hands' anatomical
  frames and the gun's bones found); else a warning and the right hand.

**The hold** (`engine/BonePose` `Mirror`, `core/ik/HandMirror`; ported from the unmerged branch `left-hand-mode`, research/61
there): the game hangs every gun on `Prop01` under the right wrist (ME1 and ME2: research/le2-vrik.md). Arm IK computes the
hold as for a right hand (`role == right` drives the gun's aim, its rotation a right hand's from `ik::HandForBarrel`), on
Shepard's LEFT arm (`arms[0]`), the free hand's goal on his right arm; the writer swaps the goals into role order, runs the
support grip, the sight shift, the kick and the contact (research/73 section 5) as always, then mirrors the hands in the gun's
plane of symmetry (through the bore, along the barrel and its top): Shepard's left hand is the mirror image of the right hand
that would hold the gun at the goal (its rotation from the two hands' anatomical frames, `MirrorHandRotation`, never a
reflected matrix), the gun (Prop01 and what hangs on it, `gunBones`) where that right hand carries it, moved by what the
reflection moved the wrist; his right hand on the mirrored foregrip as far as the support grip holds, else at its own goal.
The right hand bone the gun hangs on as written is published (`MirroredGunHand`) for what measures the gun in the right hand:
game/weapon's grip and off-hand socket (`GunHand()`), the support grip's foregrip (`RequestSupport`). The gun kick's sample
pivots on it, so the shots still follow the drawn gun minus the kick.

**Body-tied readers** map roles back (`BodyOfRole`/`RoleOfBody`): arm IK (each of Shepard's arms follows its role's
controller), the fingers (each hand from its own physical controller, `Physical()`; the gun rule on the side that holds it,
`Inputs::gunSide`), the voice radio (at the free hand's ear), hand contact's palms (`ApplyContact`'s `mirrored`) and the
gun's wall traces (the gun arm's shoulder and goal, `FillGun`).

**Calibration:** the gun stances are the right grip's (research/25), so with the gun in the left hand `StanceFor` and
`TwoHanded` give none and the runtime's aim pose aims the gun, as for an uncalibrated controller (section 6).

## 3. Files

`core/vr/Controllers.hpp` (`State::gunInLeft`), `core/vr/Handedness`, `core/vr/GunHand`, `core/ik/HandMirror`,
`game/GunHand`, `engine/BonePose` (`Mirror`, `MirroredGunHand`, the writer's swap, mirror and gun bones), `game/ArmIk` (role
mapping, `gunBones`, `GunCanChangeHands`, the mirror request), `game/Weapon` (`GunHand`), `game/Fingers` (`gunSide`),
`game/BodyCalibration` (no right-grip stance for the left hand), `game/Voice` (the ear), `game/Holsters` (`SlotsLive`,
`WeaponInHand`, `FreeHandSlot`, `SlotName`), `game/HandContact` (`FillGun`'s gun arm), `mod/ModApi.hpp` (v49),
`plugin/ModLoader`, `plugin/HalcyonBridge`, `plugin/HalcyonSequelBridge`, `plugin/HalcyonOverlays`, `plugin/HudPieceLayers`;
tests `tests/GunHandTests.cpp` (the role swap, the rules, the mirror).

## 4. Settings, logs, tools

- `[Controls] eitherHand` (1). Read once a second; no block is appended (the default applies).
- Console `mevr gunhand [status | left | right | auto]`: `left`/`right` hold the gun in that hand until `auto`, for tests
  without controllers (the host swaps; the fake headset's replayed hands then drive the mirrored roles).
- Logs `gun hand:` (each draw, pass and return, the heartbeat's counts), `arm IK: the gun's bones for the left hand: ...` once
  per skeleton. Snapshot `"mod"."gunHand"` (on, gunInLeft, published, eligible, weaponOut, override, counts, status, last).

## 5. Not done

- **The menus' texts** (the controller guide, the calibration's steps) still name the right hand's jobs; the branch had
  `SwapLeftRight` for them. They describe the default layout, which is what the player has with no gun out.
- **The omni-tool's gauntlet** stays on Shepard's left forearm while the left hand holds the gun; the power wheel's light
  comes from the free hand's grip without a display there. The branch's `MirrorOntoOtherHand` is ported for it.
- **The wrist tap** for the omni-tool's rail and the wrist screens still expect the left wrist (they don't open with a gun out).
- **A left-hand calibration** (`[Calibration.<key>.left]` on the branch, or the right one mirrored).
- **Hand contact's wall push in the left hand** tests the gun before the mirror's offset moves it (a few centimetres: the wrist's
  distance from the gun's plane, twice), so a gun at a wall may sink that much into it.
- **The sequels' Hammerhead and ME3:** the mod asks for the left hand only on foot with a gun out; ME3's skeleton's `Prop01`
  is [verify] (without it the warning, and the right hand).

## 6. [verify]

1. **In a game** (fake headset): `mevr gunhand left` with a gun drawn and a hand replay: the snapshot's left hand holds the
   gun (the drawn left wrist at the left controller, the muzzle along its aim), the shots leave the gun, the right trigger is
   the squad's, `mevr gunhand` says "the gun hand is the left". Then a replay that squeezes the left grip at the left hip with
   the weapon away: "gun hand: the left hand draws at hipLeft", the holsters' draw, the shotgun in the left hand.
2. **The pass** in a replay: both hands on a rifle, the right grip let go: "the gun passes to the left hand", no return.
3. **The mirrored hold looks right** on ME1's and ME2's rigs (the left hand wraps the grip, not inside the gun) and the
   fingers (the gun rule on the left hand) close on it.
4. **Haptics** reach the hand that holds the gun (the kick's pulse, a holster's buzz).
5. **Headset:** drawing with either hand, passing, and the mirrored controls in a fight: is "X uses, Y the squad arc, A the
   power wheel" while the left hand holds the gun the right mirror, or should some buttons stay put?

## 7. Next: the gun as a prop (step 3)

A toss, a flip, a catch, a drop, on top of this: our own flight (the release velocity from `core/ik/Throwing`'s history and
the controller's turn, gravity, `Engine.Actor.Trace` for bounces and rest), `Prop01` written to the flying gun (it is culled by
its own padded box, game/ArmIk), an assisted catch by either grip within about 10 cm (the catching hand becomes the gun hand
through game/GunHand), the game's weapon left drawn (nothing fires while it flies; switches and holsters bring it back; a
cinematic or a level change puts it in its holster); a dropped gun lies where it fell and goes back to its holster after a few
seconds or 2 m away.

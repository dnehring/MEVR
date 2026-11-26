<!-- SPDX-License-Identifier: MIT -->
# 89. The gun in either hand

The owner, 2026-11-24: guns "could be switched to be left or right-handed instead of them to be just strictly left or
right-handed ... pull from the holster something like a shotgun and be able to switch it", leaning into Half-Life: Alyx;
then, asked what the free hand's controls do while the left hand holds the gun: "I think it would be reasonable to flip the
squad powers and mirror them". Step 2 of the order in research/73 section 5.4 (step 1, the gun's collision, is research/73
section 5; step 3, the gun as a prop, is section 9 below: built 2026-11-25, on by default the same day). Built 2026-11-24 on every game, on
by default; unit-tested; **run on ME1's fake headset the same night** (section 6: the pass, the left-hand hold, the holster, the
left hand's own draw), the rest [verify] (section 7).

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

## 6. In the game (ME1, fake headset, 2026-11-24)

Session `%LOCALAPPDATA%\MEVR\sessions\2026-11-24_23-45-25-gunhand` (main 462e8310, the players' build; the Citadel save the game
continues, before the Lower Markets' locked door; run script: draw, pass, hold, holster, draw with the left hand; replays from
`make-walk-recording.py` with its new `lgrip` and `lat@X@Y@Z` parts). `arm IK: the gun's bones for the left hand: 2 from Prop01`;
no writer rejection.

1. **The right hand draws** (`--grip`, `mevr weapon pistol`): the pistol in the right hand, `gun hand: the gun hand is the
   right`, the gun's two traces a tick running (research/73 section 5).
2. **The pass, by itself:** switching the replay to one with the left grip held and the right let go, with the pistol out, the
   support grip took the left hand and the rule passed the gun: `gun hand: the gun passes to the left hand (both hands held it,
   the right let go)`. Then `mevr gunhand left` held it. The snapshot: **the pistol in Shepard's left hand, his fingers round
   the grip, the right hand free; the wrist HUD (health, medi-gel) on his right wrist and the gun's panel on the gun**
   (`2026-11-24_23-47-46-976`). The host published `left`, the left grip held the gun (`gun grip down`).
3. **Let go, back to the rules:** the gun went back to its holster and the right hand was the gun hand again.
4. **The left hand draws by itself:** the left hand put at the holsters' left shoulder slot (from the snapshot's slot centres),
   then a new left squeeze: `gun hand: the left hand draws at shoulderLeft (sniper rifle): it is the gun hand now`, the holsters
   drew it as for any grab, the sniper rifle in the left hand (`2026-11-24_23-48-13-103`).

Saves 28 unchanged, the settings restored. Not run: the left trigger firing (no shot fired), the mirrored buttons, the haptics,
ME2 and ME3.

## 7. [verify]

1. **Firing from the left hand** and the shots leaving the gun's muzzle; the left trigger's squad wheel moved to the right.
2. **The mirrored buttons in play** (X uses, Y's squad arc, A's power wheel at the right palm, the grenade and radio on the
   right) and the vibrations in the hand that holds the gun.
3. **ME2 and ME3** (ME3's Prop01 [verify]).
4. **Headset:** drawing with either hand, passing, and the mirrored controls in a fight: is "X uses, Y the squad arc, A the
   power wheel" while the left hand holds the gun the right mirror, or should some buttons stay put? Does the left hand's hold
   look right up close?

## 8. Next: the gun as a prop (step 3)

The plan of 2026-11-24 (a toss, a flip, a catch, a drop on our own flight, `Prop01` written to the flying gun, an assisted
catch by either grip, the game's weapon left drawn, a dropped gun back to its holster after a few seconds or 2 m away): the
owner's "Yes, start it" (2026-11-25). Built as section 9.

## 9. The gun as a prop (built 2026-11-25)

**On by default** (`[GunToss] on = 0` turns it off): built off by default (the owner's rule for a new control flow, memory "ask
before interaction designs": the let-go that tosses is new), turned on the same day by the owner's "Turn it on now" after the
fake-headset run, before a headset try (section 9.5). Every game; unit-tested (`tests/GunTossTests.cpp`); section 9.4 the run.

### 9.1 What the player does

- **Toss it:** with the gun out on foot, let go of the grip with a throw (the hand at 1.6 m/s or faster, `tossSpeedMS`) or a
  flick of the wrist (540 degrees a second or faster, `tossSpinDegS`: a flip), away from a holster and with the other hand off
  the gun. A slower let-go is the holsters' as ever (back to its holster after `releaseGrace`); a let-go at the gun's own slot
  holsters it; a let-go with both hands on the gun is the pass (section 1).
- **Catch it:** squeeze either grip as the gun comes to that hand: its handle (from the wrist bone 60% of the way to the
  muzzle) within 10 cm of the controller (`catchRadiusM`), the squeeze up to 0.15 s early (`catchBufferS`). A grip already
  held as it was tossed never catches (a fresh squeeze only). The hand that threw it can't catch it in its first 0.12 s (the
  grip's own bounce). The other hand's catch makes it the gun hand (section 1's controls move with it), with `eitherHand`.
- **Pick it up** where it fell: a fresh squeeze with the handle within 14 cm (`pickupRadiusM`).
- **Leave it:** lying 4 s (`returnS`), or the player 2 m away (`returnDistanceM`), or 5 s in the air without landing: it goes
  back to its holster (the holsters' let-go return, below); it lies where it is until the game has put it away.
- **Nothing fires** while it's out of the hand (the gun hand's trigger kept from the game); a switch, a cinematic, a load,
  anything that puts the gun away ends the toss at once (the gun is the game's again).
- Haptics: a tick in the throwing hand, a click in the catching hand, a tap in the nearer hand when it hits something fast.

### 9.2 How it works

- **The rules and the flight: `core/ik/GunToss`** (`Machine`: `Toss` from a `Release`, `Update` each tick with the hands and
  a trace callback; phases `Held`, `Flying`, `Resting`, `Caught`, `Returning`). The gun is a rigid body: its "carrier" (the
  bone it hangs on, Shepard's right hand bone, as game/weapon's grip measures the gun in it: `barrel`, `up`, `muzzle`), its
  centre of mass 40% of the way up the bore, the release velocity at the centre of mass the controller's plus the wrist's turn
  times the lever (`velocity + spin x (com - grip)`), gravity 9.81 m/s². One trace a tick from the centre of mass to its next
  place plus the gun's half thickness (`gunRadiusM` 0.03); a hit sets it a half thickness off the surface, turns the speed into
  it back by `restitution` (0.25) and takes `friction` (0.45) of the speed along it, the spin to 0.6; slower than 0.35 m/s on
  a floor (normal z > 0.6) it rests, turned onto its side over 0.15 s (`RestRotation`: its side along the normal, the bore along
  the floor where it pointed). A catch freezes the carrier and moves it with the catching hand while the weight eases 1 to 0
  over `blendS` (0.12 s, smoothstep), then `Done`.
- **The game: `game/GunToss`.** `Update` runs inside arm IK's drive (first person, the controllers) with the tracking frame, the
  mesh's transform and the drawn carrier (the right hand bone as drawn, or `MirroredGunHand` with the gun in the left hand). It
  keeps each physical hand's world place (a `throwing::MotionHistory` in world metres: the walk and the turns count, the gun
  inherits them) and turn (world quaternions, the fastest pair 30 ms or more apart in the last 120 ms). The release: its own
  latch of the gun hand's grip (role order) going open with the weapon in hand (`holsters::WeaponInHand`, `weapon::Key`), the
  holsters live, the hand in no slot, no support grip, the grip measured, the gun's bones known. The trace: `Engine.Actor.Trace`
  from the player's pawn with actors, pawns and the player's own things passed over (hand contact's rule). The catch by the
  other hand calls `gun_hand::CaughtBy` (core/vr/GunHand `Machine::Take`), and the holsters wait until the host publishes the
  swap (0.3 s at most).
- **The gun drawn where it flies: `engine::bone_pose::Request::prop`.** Arm IK puts the carrier into the request in the frame
  the mesh will be drawn in (its world place kept: the mesh's move over the last tick repeated, as the goals' frame of
  research/84 is predicted), with the gun's bones (`SkeletonInfo::gunBones`: Prop01 and what hangs on it, the same as the
  mirror's) and the weight. The writer, after the arms (and the mirror), moves those bones rigidly from where the hand carries
  them to the carrier, blended by the weight (`PropBonesMatch` checks their names; `PropWrites()` counts). The body scale
  unscales the carrier with the goals.
- **What stands down while it's out of the hand** (`gun_toss::OutOfHand`): arm IK's hold (both hands empty hands; the fingers
  too), so the support grip, the sight shift, the kick and the gun's contact have nothing to work on; `weapon::SetOutOfHand`
  pauses game/weapon's readings (`ReadHeld` answers nothing: the aim, the sights, the scope and the kick stand down) and its grip
  measurement (the grip is kept); `gamepad::Options::rightTrigger = false` (`kFlagNoRightTrigger`, bit 29, inverted: an older
  mod keeps RT) keeps the gun hand's trigger from the game; the holsters skip their machine (`gun_toss::HoldsForHolsters`:
  flying or lying, or a catch by the other hand until the swap), so a let-go's return never starts and a squeeze is never a
  holster's. When it is to go back (`Returning`) the holsters go on with the grip open and their own let-go return puts it
  away (`TryHolster`, or ME2's own last step in a fight); a grip held then waits for its let-go.
- Arm IK not driving the hands for 0.3 s (a scene, a menu, third person) ends the toss (`gun_toss::Tick`).

### 9.3 Settings, console, logs

`[GunToss]` in the settings file (appended once): `on` (1; an older file's 0 moved to 1 once, marker `onMoved`), `tossSpeedMS` 1.6, `tossSpinDegS` 540, `catchRadiusM` 0.10,
`catchBufferS` 0.15, `returnS` 4, `returnDistanceM` 2; file-only `pickupRadiusM` 0.14, `restitution`, `friction`. Console
`mevr guntoss [status | on | off | auto | throw <m/s ahead> [spin deg/s] [m/s up] | drop | returns <s>|auto]`: `throw` and
`drop` make the next let-go of the gun a toss with that velocity (ahead along the view, spinning about the gun's side), for tests
without controllers; the status gives the handle's place in tracking space (for a replayed hand: `make-walk-recording.py`'s
`rat@`/`lat@`). Logs `gun toss:`, `weapon: the gun is out of the hand`, `holsters: the gun is out of the hand (tossed): the
holsters wait`; snapshot `"mod"."gunToss"` (phase, place, weight, counts).

### 9.4 In the game (ME1, fake headset, 2026-11-25)

Sessions `%LOCALAPPDATA%\MEVR\sessions\2026-11-25_14-33-29-guntoss`, `..._14-39-53-guntoss2`, `..._14-43-56-guntoss3`,
`..._14-49-16-guntoss4` (the players' build of the worktree commit 2625551f and its fixes; the Citadel save the game continues, the
Lower Markets' locked door ahead; replayed hands from `make-walk-recording.py`: `--hands view` with the right grip held, then a
recording that opens it; `mevr guntoss throw` gave each let-go its velocity, the fake headset's hands being still). No writer
rejection; saves unchanged.

1. **The flight.** `throw 0 540 2.5` (2.5 m/s up, flipping): `the gun leaves the right hand at 2.50 m/s ... turning 540
   degrees a second`, both hands open and empty, the weapon's readings paused, the holsters waiting. Held still 0.25 s in
   (`freeze at 0.25`): **the pistol in the air above the open right hand, turned about 135 degrees** (snapshot
   `2026-11-25_14-42-17-747`). Let go on, it fell to the floor: `lies still after 1.20 s and 3 bounces`. The first run's flip at
   720 degrees a second and the same throw was not caught: the wrist's turn times the lever to the centre of mass (15 units)
   carried it 0.5 m sideways off the hand in its 0.5 s up and down, as the physics says.
2. **The catch.** `throw 0 0 2.5` and a recording that opens the grip for 0.42 s and squeezes again: **`caught by the right
   hand after 0.48 s`** (the arithmetic: back within 10 cm at 0.465 s), the pistol back in the fist with its panel and the
   reticle (snapshot `2026-11-25_14-42-39-805`).
3. **Lying on the floor.** `throw 1.2 0 1.0`: 1.56 m/s, landed 1.4 m ahead after 1.10 s and 3 bounces, **flat on its side**
   (snapshot `2026-11-25_14-42-58-917`, looking down 45 degrees); `mevr guntoss` gave its handle in tracking space
   (0.063, -1.765, -1.39).
4. **Picked up by the right hand:** a replayed right hand there (`rat@...`) and a fresh squeeze: `picked up by the right hand
   after 10.54 s`, the pistol in his hand reaching for the floor (`2026-11-25_14-46-29-152`).
5. **Picked up by the left hand:** `lat@...` and `lgrip`: `gun hand: the left hand caught the tossed gun: it is the gun hand
   now`; the holsters waited for the swap and went on with the grip held. The snapshot showed a gap of the step-2 hold, not of
   the toss: with the controller on the floor and the replayed player standing, Shepard's left arm stopped at its stretch and the
   mirrored gun was drawn at the controller (the goal), not in the drawn hand. Fixed in the writer: the mirrored gun moves by the
   gap between the left wrist as solved and its goal (section 2's mirror; the right hand's gun always hangs on the drawn hand).
   Checked in `..._14-49-16-guntoss4`: picked up by the left hand again, **the pistol in his stretched left hand**
   (`2026-11-25_14-51-49-852`).
6. **Back to its holster.** With `returnS` 4: lying 4 s, `the gun goes back to its holster (left lying ...)`, the holsters went
   on with the grip open, `let go 0.20 s ago away from hipRight: the pistol goes back in its holster (TryHolster)`, `over (the
   game put the gun away)`.

Not run: a real throw's velocity estimate (the fake headset's hands don't move: every toss was `mevr guntoss throw`), the
trigger kept from the game while it flies, haptics, a bounce off a wall, ME2 and ME3.

### 9.5 On by default (2026-11-25)

The owner, asked after section 9.4 whether to try it in the headset first: "Turn it on now". `ik::gun_toss::Settings::on` is
true and the appended block writes `on = 1` with the marker `onMoved = 1`. A settings file that already had the first build's
block (`on = 0`, appended by any game that ran it, the fake-headset runs included) is moved to 1 once by
`vr::settings_file::MoveDefault(path, "GunToss", "on", "0", "1", "onMoved")` in `game/GunToss`'s `RefreshSettings`, the marker in
the same write, so a 0 set later is the player's (log `gun toss: [GunToss] on 0 -> 1 (moved once ...)`). The risk taken on: a
fast let-go meant as a holster now tosses (the threshold, 1.6 m/s or 540 degrees a second, is untested with real hands), and ME2
and ME3 haven't run it; `notes/headset-checklist.md` has the check.

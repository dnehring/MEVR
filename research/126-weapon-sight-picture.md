<!-- SPDX-License-Identifier: MIT -->
# 126. Weapon sight picture: one fixed grip angle for every gun (investigation and plan, 2026-12-08)

**Status: plan only. Nothing is built.** The owner's questions in section 5 come first: their answers decide the build
(the owner's rule: new interaction designs go to him as options first).

**Why.** A player's report, relayed by the owner on 2026-12-08: the way a gun lines up with the eyes isn't what they expect, and
"the hand offset on the pistol grip" is hard to predict. The owner's ask: a separate option, probably called **Weapon sight
picture**. With it on, the angle the gun has in your hand when you hold the pistol carries over unchanged to every other
weapon. That is the usual easy-to-learn approach in VR shooters, instead of the angles our guided calibration measures.

## 1. How a gun is held today

Every game runs this code (`game/BodyCalibration`, `game/ArmIk`, `game/HandAim`, `game/Sights` and `game/SupportGrip` are
shared modules; ledger row G16; the measurements are one file for the three games, `%LOCALAPPDATA%\MEVR\calibration.ini`).

### 1.1 Without a calibration: the runtime's aim pose

`game/ArmIk.cpp` (around line 1647): the barrel follows the right controller's OpenXR **aim** pose (`hand.aim`), else
`ik::TouchReferenceRotationUe()` (20.6 degrees, `core/ik/TouchReference.hpp`). `game/HandAim.cpp` `HandRotation` takes the
same aim pose for the shot when the barrel isn't measured. The aim pose is the runtime's own guess per controller. Touch and a
PS VR2 Sense under SteamVR's Touch profile share it exactly: 44.4 degrees under the grip (comment on
`vr::calibration::PointingLine`, `core/vr/Calibration.hpp`, 2026-12-08). Every gun gets the same angle, but players don't
choose it and can't change it.

### 1.2 With a calibration (the default once the first-run prompt has been followed): measured stances

The guided calibration (research/25, `plugin/Calibration`, solved in `core/vr/Calibration` `Solve`) measures **two
stances**, each from three aims at targets:
- **pistol**: the right hand alone, an orb or pistol silhouette;
- **rifle**: both hands on an imaginary rifle at the cheek.

Each stance stores:

| Field | What it is |
|---|---|
| `trim` | The gun frame in the right GRIP frame: the barrel is `grip * trim`. It includes yaw to the side as well as pitch. |
| `line` | Where the sight line passes the grip. |
| `eyeRelief` | How far the grip is ahead of the aiming eye. |
| Rifle only: `foregrip`, `leftTrim`, `handsLine`, `stock` | The left hand's place and angle, and the stock point at the shoulder. |

`body_calibration::StanceFor(weaponType)` (`game/BodyCalibration.cpp` around line 295) gives:
- **pistol (0):** the pistol stance;
- **shotgun (1):** `cal::BlendHold(pistol, rifle, support_grip::Blend())`, the pistol's hold one-handed, eased onto the rifle's
  as the left hand takes it (`[Controls] shotgunOneHanded = 1`);
- **assault rifle (2), sniper rifle (3):** the rifle stance, or the pistol's when no rifle stance was measured
  (`StanceBorrowed`).

What the stance then does to the gun, all on by default:

| # | Effect | Where | Size |
|---|---|---|---|
| a | Barrel = `grip * trim`, a different trim for pistol, shotgun (blended) and rifles | `ArmIk` (gun hold), `HandAim` (shot ray), `Sights` (gun top), `Mako.cpp` (pistol stance for the turret aim) | see 1.3 |
| b | The drawn gun and Shepard's hand are moved across so the gun's own sight sits on the calibrated eye line (`StanceShift`, `Request::gunShift`) | `ArmIk` | up to 20 cm |
| c | Alignment assist: raised to the face, the gun slides so its sight line runs through the aiming eye | `Sights`, `[Sights] assist*` | dots 3 cm, holos 5 cm, scopes 10-15 cm |
| d | Two hands: the span the two-hand aim keeps is the calibrated one when the left hand starts within 8 cm of the calibrated foregrip point (`CalibrateSupport`, `useCalibratedSpan`) | `ArmIk`, `engine/BonePose` | |
| e | Shoulder: "at the shoulder" is a zone around the measured stock point; with both hands there, the gun hand is moved onto the stock point and the gun pivots from it (`support_grip::StockGrip`, `[Controls] shoulderStock = 1`) | `SupportGrip` | |
| f | The shot converges on what the sight line hits (`[Sights] converge`) | `HandAim` | |

### 1.3 How far the stances differ: the owner's own four calibrations

Decomposed from `calibration.ini` (2026-12-08). The barrel's angle is measured from the grip pose's forward axis, the same
convention as the 44.4 degrees of the aim pose. These are one person's numbers:

| Controller type | Pistol: down / side | Rifle: down / side | Pistol to rifle |
|---|---|---|---|
| Quest 3 (Oculus runtime) | 61.0 / -0.3 | 81.9 / +4.1 | 21.4 degrees |
| Quest Pro | 69.6 / +0.6 | 79.5 / +10.7 | 14.2 degrees |
| Touch through SteamVR (Oculus) | 66.4 / -7.8 | 77.4 / +0.4 | 13.7 degrees |
| PS VR2 Sense through SteamVR | 55.9 / +11.2 | 62.8 / +25.3 | 15.6 degrees |

The runtime's aim pose is 44.4 degrees down on Touch and on the PS VR2 under SteamVR, which is **12 to 25 degrees above**
where this player points a pistol naturally. That matches the common complaint about games that use the aim pose as the gun
(Half-Life: Alyx players with Touch report the pistol about 20 degrees high; see section 6).

### 1.4 Why the report finds it unpredictable

1. **The angle in the hand changes with the weapon:** 14 to 21 degrees between the pistol and the rifles, and the shotgun
   changes as the left hand arrives (1.2 a, 1.3).
2. **Yaw to the side** is part of the measured trim: up to 25 degrees on the PS VR2, so the gun doesn't point straight out
   of the fist.
3. **The drawn gun isn't where the controller is:** it is moved up to 20 cm onto the eye line (b), and slides again when
   raised (c). The hand you see isn't the hand you hold.
4. **The result depends on how well three aims went** (spread limits of 3 and 4.5 degrees, a pair accepted after two
   failures), and on which controller type the calibration was saved for.
5. Two hands and the shoulder each add their own measured offsets (d, e).

Each one is reasonable alone. Together the gun is placed for you, and a player who wants to learn one hold and bring the sights
to the eye has nothing fixed to learn.

## 2. What typical VR shooters do (section 6 has the sources)

- **One gun-to-controller transform for every gun.** The grip of the gun sits at the controller's grip, and the barrel has a
  fixed angle to it, usually set per controller model by the developer. The weapon type doesn't change it.
- **A grip-angle setting** for the player: a single pitch slider, sometimes with yaw (Contractors VR has in-game grip-angle
  options; Pavlov players have long asked for one; Sniper Elite VR offers weapon alignment modes, one of them close to
  Pavlov's).
- **Nothing moves the gun to the eye.** The player raises it until the sights line up. That is the "sight picture", and it is
  learnable because the gun never moves relative to the hand.
- **Two hands:** the barrel runs from the rear hand through the front hand on the gun's own foregrip.

## 3. The proposal: `Weapon sight picture`

A menu choice that replaces the stances for guns only. It is one shared path for the three games, built into the shared
modules above, never as a per-game copy.

### 3.1 Behaviour with `Fixed grip`

1. **One gun frame for every weapon:** `trim = FixedTrim(pitch)`, a rotation about the grip's +X by `pitch` with zero yaw. The
   roll follows the grip as today, plus `[Hands] gunRoll`. The pistol, shotgun (one or two hands), assault rifle, sniper rifle
   and the Mako's hand aim all use it. `pitch` = the controller type's default (3.2) + the player's **Gun angle** offset.
2. **The gun stays in the hand:** no `StanceShift` (b) and no alignment assist slide (c). The drawn gun's grip is exactly at
   the controller's grip; the player brings the sight to the eye.
3. **Two hands:** the barrel points from the rear hand to the left hand on the gun's own foregrip. That is `TwoHandRotation`
   with the gun's span (`ik::OnGun`) at the grab, not the calibrated span (d off).
4. **Shoulder:** the fixed shoulder zone of `ik::Shouldered` decides "at the shoulder"; no move onto a measured stock point
   (e off, decision Q4).
5. **The shot** still converges on what the sight line hits (f), and the red dot and scopes are unchanged (research/21): the
   picture through the sight is the same, only the hold is predictable.
6. **A gun in the left hand** mirrors the same frame. Today a left-hand gun falls back to the aim pose
   (`StanceFor` returns nullopt with `gunInLeft`).
7. **Everything else in the calibration stays:** body height, crouch, arm length, the hands' neutral trims, holsters, the
   manual calibration's grip corrections, and the squad arc's pointing line (`PointingLine`; it is pointing, not a gun, Q5).

### 3.2 The default angle per controller type

This is a table keyed like the calibration (`vr::calibration::ProfileKey`: the interaction profile plus the headset). It
starts from the owner's natural pistol holds in 1.3, rounded, **[verify] with a second player**:

| Controller type | Default pitch |
|---|---|
| Touch on the Quest 3 / Quest 2 (Oculus) | 61 degrees |
| Touch Pro | 70 degrees |
| Touch through SteamVR | 66 degrees |
| PS VR2 Sense through SteamVR | 56 degrees |
| Anything else (Index, Vive, WMR) | the runtime's aim pose angle + 15 degrees **[verify]** |

**Alternative (Q2):** seed the default from the player's own pistol calibration, pitch only with the yaw dropped, so that "the
pistol's pitch carries over to every gun" is literally theirs. A button **Use my pistol calibration** would set the slider from
it once, rather than tracking the calibration live.

### 3.3 The settings

| Key | File | Values | Notes |
|---|---|---|---|
| `[Controls] sightPicture` | `%LOCALAPPDATA%\MEVR\settings.ini`, one for the three games (not `PerGame`) | `calibrated` (today, the default) or `fixed` | the menu choice |
| `[ManualCalibration.<key>] gunPitchDeg` | `calibration.ini` | -25 to +25 degrees, 1-degree steps, positive = barrel down | the **Gun angle** slider. Per controller type, beside the manual offsets, so a new guided calibration never erases it (`core/vr/ManualCalibration.hpp` `kFields`) |

The menu: **Controls > Weapons > Weapon sight picture**, `Calibrated` / `Fixed grip`, and the **Gun angle** slider under it,
shown only with `Fixed grip`. The Weapons group is disabled on ME2 today ("Not available in Mass Effect 2 yet",
`assets/menu/main.rml`); this row must be enabled there and on ME3, since the code is shared (ME2 continues ME1).

## 4. Build steps (for whoever builds it, after the owner's answers)

1. **`core/vr/Calibration.hpp/.cpp`:** add `Stance FixedStance(float pitchDeg)`. It returns a valid stance with
   `trim = rotation about +X by pitchDeg` (the sign so that a positive pitch turns -Z toward -Y), `line = {0,0,0}`,
   `eyeRelief = 0` and `hasLeft = false`. Unit tests in `tests/Main.cpp`:
   - the barrel `Rotate(trim, {0,0,-1})` makes exactly `pitchDeg` with -Z and has x = 0;
   - `GunOrientation(grip, FixedStance(p))` keeps the grip's roll;
   - the same stance comes back for every weapon type.
2. **The default table:** `core/vr/GunHold.hpp` (new, MIT) with `float DefaultGunPitch(std::string_view profileKey,
   float aimPoseDeg)` and the table of 3.2, plus tests for each key and the fallback.
3. **`core/vr/ManualCalibration.hpp`:** a 14th field `{"manual_gun_pitch", "gunPitchDeg", 25.0f, true}`. It isn't a grip
   correction: `Apply` must skip it (test: `Apply` leaves both grips unchanged for any `gunPitchDeg`).
4. **`game/BodyCalibration.cpp`:** read `[Controls] sightPicture`, re-read with the file like the other settings.
   With `fixed`:
   - `StanceFor(t)` returns `FixedStance(DefaultGunPitch(key, aim) + gunPitchDeg)` for t in 0..3, mirrored when `gunInLeft`
     (`vr::calibration::PointingLine`'s mirror across the grip's YZ plane), even with no calibration or `use = 0`;
   - `StanceBorrowed` is false;
   - `TwoHanded()`, `ShoulderZone()` and `StockPoint()` return nullopt, so `CalibrateSupport`, the calibrated shoulder zone
     and `StockGrip` stand down by themselves (verify each call site does when nullopt).
5. **`game/ArmIk.cpp`:** skip `StanceShift` with `fixed` (gunShift 0). Check that `calibrated` there doesn't switch on any
   other calibrated-only path.
6. **`game/Sights.cpp`:** no assist slide or scope pull with `fixed` (`AssistTarget` / `AssistSpring` give no move). Keep
   the dot, the scope picture and convergence.
7. **`game/Mako.cpp` (around line 910):** it already takes `StanceFor(Pistol)`, so it follows. Check that the cockpit
   turret's aim (docs/systems/mako.md) is the hand aim and not the head.
8. **The menu:**
   - `src/core/vr/MenuSettings.cpp`: the schema gets `sight_picture` (choice) and `gun_pitch` (Number, -25..25, degrees);
   - `src/plugin/MainMenuSettings.cpp`: read and write them (the slider writes on rest, as the resolution slider does with
     its 600 ms debounce: RmlUi sends every move);
   - `assets/menu/main.rml`: the row and the slider, enabled on all three games;
   - `tools/menu-preview`: a scenario that shows both states.
9. **Logs:** `body calibration: sight picture fixed, pitch N (default D for <key>, offset O)` once per change. The snapshot's
   `body` block gets `sightPicture` and `gunPitchDeg`.
10. **Docs, in the same landing:**
    - docs/systems/hands-and-body.md (Guided calibration) and weapons.md (sights, support grip);
    - docs/systems/main-menu.md;
    - the parity ledger row G16 (`tools/parity-ledger.py --write`);
    - a trilogy-plan entry;
    - CHANGELOG;
    - notes/headset-checklist.md: the reporter's check, the pistol to rifle to shotgun angle felt the same, and the default
      pitch on Touch and PS VR2.

### 4.1 The checks that close it

- **Offline:** mevr-tests for steps 1-3; `build-trilogy` and `build-mono` with `-Test`.
- **Fake headset, ME1** (skill `fake-headset-run`): one replayed still grip pose. Draw the pistol, assault rifle, shotgun
  and sniper rifle in turn and record snapshot `mod.armIk` plus the gun's barrel from `weapon::Current`. Expected:
  - the barrel's angle to the grip within 1 degree of the same value for all four;
  - the gun's grip within 1 cm of the controller's grip (no shift);
  - the same four with `calibrated` showing today's 14-21 degrees, as a baseline.
- **ME2 and ME3** (skill `sequel-run`): the same four-gun check (ME3 at `-Fixture citadel-gameplay`, ME2 at Save 4).
- **Headset (the owner or the reporter):** that the hold is learnable is a feel judgement, the one thing a snapshot can't give.

### 4.1 Built and checked on ME2 (2026-12-08, 5738ae60 + 033cabe6)

The owner's answers took every recommendation of section 5. Built: `core/vr/GunHold` (unit-tested), the menu's Weapon sight
picture row, Gun angle and Use my pistol calibration, `[Controls] riflesOneHanded` (section 1.3's 14-21 degrees gone in
Calibrated too), the alignment assist off and no two-hand stance or stock in Fixed grip. Auto picks Fixed only for a known
controller type, so the fake headset's null driver (no type) keeps the aim pose and the replayed runs keep their guns.

The ME2 fake-headset check (Save 4, `prep.ps1 -CalibrationKey owner`, the SteamVR Touch key; a still right hand 8.5 cm under
the eye from `make-ads-recording.py --grip-pitch 66`; pistol, shotgun, assault rifle, sniper rifle drawn in turn under each
mode; snapshots' `"mod"."calibration"` and `"mod"."sights"."assist"`):

| Mode | Stance per gun (pitch, yaw) | The sight moved onto the eye | Eye to the sight line, settled |
|---|---|---|---|
| Calibrated | 66.4, -7.8 for all four | yes (the pistol 13.7 cm; long guns logged 20 cm, capped, on the first tick of the draw, before the gun unfolded) | 5.7-6.2 cm left, 2.3-2.9 cm up, 8.8-10.7 degrees: the same picture on all four |
| Fixed grip | 66, 0 for all four (the Touch-through-SteamVR default) | no (no `follows the calibrated stance` line, assist off) | no move: each gun's sight where its model puts it |

So both modes now give one hold for every gun; Fixed grip is the one where nothing moves the gun. Still the headset's: the
feel (notes/headset-checklist.md "The weapon sight picture"). research/127 compares this with Max Payne VR's handling.

## 5. Questions for the owner (before building)

| # | Question | Recommendation |
|---|---|---|
| Q1 | Where does the default angle come from? | **The table of 3.2** (no calibration needed, the same for everyone with a controller type) plus the Gun angle slider. |
| Q2 | Also a **Use my pistol calibration** button to seed the slider? | Yes, as an extra. It is the literal "the pistol's pitch carries over". |
| Q3 | Should `Fixed grip` be the default for players who never calibrated? Today they get the runtime's aim pose, 12-25 degrees high for you. | Yes. Players who calibrated keep `calibrated` until they choose otherwise. |
| Q4 | Two hands and the shoulder in `Fixed grip`: the barrel from the rear hand to the front hand, with no stock pivot? | Yes, the typical behaviour. |
| Q5 | Does the squad arc's pointing (just changed to calibrated pointing on 2026-12-08) follow the gun angle in `Fixed grip`, or stay calibrated? | Stay calibrated (it is pointing, not aiming). |
| Q6 | Should the guided calibration skip its pistol and rifle steps in `Fixed grip` (a shorter calibration)? | Later, not in the first build. |

## 6. Sources

- The code paths named above, `research/25-calibration.md` sections 1, 5, 8 and 13, and docs/systems/hands-and-body.md and
  weapons.md (2026-12-08).
- The owner's `calibration.ini` (local, not committed); the decomposition is a scratch script, not part of the repository.
- Contractors VR, players on its grip-angle options:
  https://steamcommunity.com/app/963930/discussions/0/1779387743945812851
- Pavlov VR, the request for an adjustable gun angle:
  https://pavlovvr.featureupvote.com/suggestions/88915/adjustable-gun-angle-gun-angleoffset-configuration-optionscustomize-stock
- Sniper Elite VR's weapon alignment modes (September patch): https://rebellion.com/?p=3575
- Half-Life: Alyx players on the Touch pistol angle: https://steamcommunity.com/app/546560/discussions/0/1861616237339300563
- Forum reports of Quest 3 controllers pointing differently from earlier Touch:
  https://communityforums.atmeta.com/discussions/GamesApps/quest-3-pointer-offset-problem-fix/1343867

These are players' and developers' posts, read for the convention, not as measurements.

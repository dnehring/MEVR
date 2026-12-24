<!-- SPDX-License-Identifier: MIT -->
# 133: Two-handed guns "flip around erratically" (a player's report, 2026-12-17)

## The report

A player (Quest 3 over Steam Link, version unknown, "since the 1st release"): every two-handed weapon "acts weirdly". One
hand is "kind of fine", but the scope's reticle is "always buried in the weapon". With two hands "I can't really aim them":
"it's almost like the parent and aim goal are too close together and the weapon axis flips around erratically. Its like the
weapons parent joint is flipping around like crazy when 2 handed." No log, snapshot or recording from the player.

## How two hands aim the gun (the code as of 36a5c6df)

- `engine/BonePose.cpp` `ApplySupport`: the right hand's rotation becomes `ik::TwoHandRotation(one, span, right.wrist,
  left.wrist, minSpan)` (core/ik/TwoHand.cpp): the shortest rotation that puts the foregrip (or the calibrated span) on the
  line from the right wrist goal to the left wrist goal. Hands closer than `minSpanMeters` (0.08 m) give no axis.
- `game/HandTargets.cpp` (line 101): while `support_grip::StockGrip` has weight, **the right wrist goal is not the right
  controller**: it is moved to the guided calibration's stock point (`rifleStock` in calibration.ini) placed in the torso's
  frame at the eyes (`ik::ShoulderGrip`), eased over 0.15 s. The weight's goal is `support_grip::AtShoulder()` (both hands on a
  two-handed gun and the right controller in `ik::ShoulderZoneAround(stock, 0.12)`, hysteresis 0.05 m). Since 98b3f24b
  (2026-12-02, released in 0.5.0), on by default (`[Controls] shoulderStock = 1`, file-only, not in the menu). Only with a
  calibrated stock point, i.e. after the guided calibration that uncalibrated players are prompted for once.

## Finding 1: the stock pivot jumps, and the barrel swings with it (measured)

While the stock holds, the barrel runs from the shoulder point to the left hand whatever the right controller does, and the
pivot moves with the head. Each time the right controller crosses the zone's edge, the pivot jumps between the controller
and the shoulder point, and the barrel swings toward the new line over 0.15 s.

- **The owner's own ME1 log** (report 2026-12-11-194133-LE1, sniper rifle): `support grip: the stock on the shoulder` /
  `off the shoulder` at 19:32:37.7, 39.7, 45.5, 46.9, 53.8, 55.5, 58.2: on and off every 1-7 s while aiming.
- **Replayed headset recordings** (a scratch script; the zone rule of core/ik/TwoHand reimplemented in Python, the owner's
  first `rifleStock` (0.0426, -0.1457, -0.1595), the head's facing for the torso's, "two hands" = left squeeze > 0.5 with the
  left grip 5-80 cm ahead of the right): at every on/off the pivot jumped **11-38 cm** and the line to the left hand turned
  **15-71 degrees** (2026-12-08_11-57-37-946: 17.5 cm / 21.6, 37.9 cm / 58.1, 19.0 cm / 64.1, 30.1 cm / 44.5;
  2026-12-08_13-50-39-099: 14.7 / 30.1, 34.6 / 71.0, 18.9 / 20.8; report 2026-12-12-224114-LE1: 10.8 / 14.7, 18.1 / 28.8;
  report 2026-12-04-143745-LE1: 11.0 / 18.6). The synthetic ADS recordings (one clean shoulder entry) show 6-11 degrees.
- Why it is large: the zone around the stock point is ±0.12 m (+0.05 forward, +0.05 hysteresis once inside, at least
  0.20 m sideways), so the controller can be 15-20 cm from the point it is replaced by; with the hands 25-35 cm apart that is
  a 20-40 degree turn of the barrel, and more when leaving (the widened zone).

This matches the report's words closely: the gun's "parent joint" (the right hand's place) jumps, the aim line runs between
two points that are not the player's hands, and it happens only with two hands on a rifle, shotgun or sniper rifle.

## Finding 2: the line runs wrist to wrist (a smaller, steady bias)

`left.wrist` and `right.wrist` are the wrist goals, 7-8 cm behind each controller's grip and turned with it
(`hand_targets::WristFromGrip`, `handle_hold::WristForFist`), so the barrel depends a little on how each controller is
turned, not only where it is. On the same recordings the wrist-to-wrist line differs from the grip-to-grip line by a median
1-10 degrees (p90 5-21); the frame-to-frame turn is not amplified (1.29 vs 1.34 degrees per frame). A bias, not a flip.

## Not explained here

- "The zoom lens reticle is always buried in the weapon" one-handed. Under the fixed grip (`sightPicture = auto` without a
  pistol calibration) the scope is never pulled to the eye (`game/Sights` turns the assist off), so the eyepiece can sit
  inside the near plane when the eye goes to it; with the calibrated hold, a sniper rifle in one hand takes the pistol's hold
  (`riflesOneHanded = 1`). Needs eye snapshots at a scoped hold on both sight pictures (the skill `test-loop`).
- Whether the player had calibrated (the stock needs it). Without a calibration, finding 2 applies and finding 1 does not.

## The player's workaround

`%LOCALAPPDATA%\MEVR\settings.ini`, under `[Controls]`: `shoulderStock = 0` (the gun then always hangs from the right
controller). Not in the menu.

## Fixes to choose from (the owner's call: the stock was a yes "to try", 2026-12-02)

1. `shoulderStock = 0` by default (no code: the default in `HandCalibration.cpp` and its template text).
2. Keep the stock, without the jump: the pivot's weight by the controller's distance from the stock point (full within
   ~3 cm, none past ~8 cm), so the pivot never moves more than a few centimetres from the hand and the barrel never swings
   more than a few degrees at the edge. Test: replay the recordings above (the swing at the edge under 5 degrees).
3. Independently of either: the two-hand line from grip point to grip point (the right fist on the controller, the left
   controller's grip position) instead of wrist to wrist, so turning a controller does not turn the barrel.

## The fix: a gradual stock (the owner's choice, 2026-12-17: "Gradual stock")

Fix 2, with the band ending at the zone's tolerance rather than 8 cm. `ik::StockPulled` (core/ik/TwoHand) pulls the gun
hand's grip toward the stock point by its distance from it: onto the point within 3 cm (`kStockFullMeters`), no pull from
12 cm (`kStockNoneMeters`, the tolerance of `ShoulderZoneAround`), a cubic Hermite between, continuous in value and slope,
never decreasing and never past the stock point (the pulled grip moves at most 1.8 times as fast as the hand, radially).
`support_grip::StockGrip` applies it under the zone's eased weight as before. Since the pull is nil wherever the zone's edge
is (12 cm and more from the stock point), the zone switching on or off no longer moves the gun; the stock holds only a
hand that is actually at the shoulder. Tests: `StockKept` / `StockPulled` in mevr-tests.

Replayed over the recordings with the scan above (the head frame, left squeeze as "both hands"): the largest extra barrel
swing in one frame, beyond the controllers' own turn, went from 5.3 / 9.3 / 3.0 / 1.4 degrees (the owner's 2026-12-08
sessions) and 1.1 / 2.7 (reports 12-04, 12-12) to 0.0 / 0.0 / 0.0 / 0.0 and 0.9 / 0.3. In the owner's 12-08 sessions the
controller sat 11-21 cm from the stock point while "at the shoulder" (p10-p90), so the stock now rarely acts there; in the
two reports' recordings it sat 4-8 cm away and keeps a partial pull. Fix 3 (grip-to-grip line) is not made.

## A player's recording (2026-12-23): consistent with the stock, and a second turn the fix leaves

A 15.8 s pose recording (36 Hz, seated). It holds neither the MEVR version, the weapon nor the calibration, so it can't
prove which code moved the gun. From 6.45 to 9.92 s the left grip is pressed and released **seven times** (0.2-0.3 s each)
with both hands still (under 0.3 cm a frame), the right grip 34 cm ahead of the eyes and the hands 25 cm apart: whatever
swivelled came from the grab, not from tracking. Per press, computed offline (not seen in a game):

- **The stock (before dcae2e2a; calibrated, sight picture not Fixed grip).** 34 cm sits on the zone's front limit: of the
  owner's four calibrations as stand-ins, one has the grip in the zone throughout, one in 62 of 141 frames, two never. Where
  it engages, the grip slides about 16 cm toward the face and the barrel turns about 10 degrees more. The gradual stock: 0 cm.
- **The two-hand aim (still there).** From v0.5.4 (d2854754) each grab turns the barrel from the one-handed aim onto the
  hands' line: about 18 degrees here (the fixed grip's barrel; the barrel's axis standing in for the foregrip's line, 7 cm
  behind each grip for the wrists). Until v0.5.3 an uncalibrated hold captured the line, with no turn at the grab.

Arm length is not in the shoulder test; it only scales reach, smoothly and alike for both hands on a gun. The fix was checked
by unit tests and offline replay only: the player's fault has not been reproduced in a running game, before or after it.
Needed from the player: the version, the weapon, whether they calibrated, and the sight picture.

## The cause: the two-hand aim's own rule (2026-12-24)

The players answered: the latest MEVR; one had calibrated; they tried both sight pictures. Fixed grip turns the stock off
(`StockPoint` nullopt), so if the swivel is there in both modes, finding 1 can't be the whole cause. What both modes shared
since v0.5.4 (d2854754) is the turn at each grab:

- **Fixed grip: the foregrip went on the line between the wrists.** The owner's ME1 logs put the rifles' foregrip 20 units from
  the right wrist and 28-30 degrees off the barrel (barrel (0.192, -0.965, -0.178), foregrip (-3.8, -19.0, 3.3) in the hand's
  axes). Over the recording's seven presses, trying every side of the barrel the foregrip could lie on, the gun turns 13-45
  degrees at each press (15-30 for a foregrip below or left of the barrel) and then points 18-41 degrees off the line between
  the controllers. The one-handed barrel is 15 degrees off that line. The owner's log has 12.4 degrees of swing on a real hold.
- **Calibrated: the span was measured between other points than it was applied to.** `CalibrateSupport` took both wrists from
  `hand_targets::WristFromGrip` (7 units along the handle), the arms since cf4540a1 (2026-11-18) from
  `handle_hold::WristForFist`: an estimated 1-13 degrees of turn in the very pose the player calibrated. It was also kept from
  the hold's first write, when the gun hand is still easing from the one-handed hold to the rifle's (14-21 degrees apart on
  the owner's calibrations).

**The change (the owner: "Line between controllers"):** `ik::TwoHandLineRotation` turns the barrel onto the line between the two
controllers' grips; calibrated, it turns the calibrated line between the grips onto it. `game/ArmIk`'s `SupportLine` measures
both every tick in the gun hand's axes. In the recording's pose a press still turns the gun about 15 degrees, now onto the
hands' line. This is fix 3 above, with the barrel in the foregrip's place. Unit tests: `TestSupportZone`.

### In the game, before and after (ME1, fake headset, 2026-12-23)

`tools/fake-headset-session.ps1 -CalibrationKey oculus_touch_controller__meta_quest_3`, UNC20 on foot, the assault rifle; the old
and the new mod DLL hot-reloaded in one launch; two still poses replayed, the left grip open for 12 s, then held: a frame of
the player's recording (8.2 s), and the owner's calibrated Quest 3 rifle pose built from calibration.ini. The drawn barrel is
the snapshot's `aimRay`, against the line between the snapshot's two grips.

| Sight picture, pose | Barrel off the controllers' line, held: before / after | Drawn barrel's turn at the grab: before / after | Logged swing: before / after |
|---|---|---|---|
| Fixed grip, the player's | 17.9 / **0.0** | 32.5 / **15.5** | 33.5 / 15.5 |
| Calibrated, the player's | 29.3 / **4.0** | 14.0 / 16.1 | 38.5 / 17.8 |
| Calibrated, the calibrated pose | 35.6 / **3.3** (4.0 as calibrated) | 9.6 / 24.6 | 33.2 / 1.6 |

- **The report is reproduced, in both modes.** In the pictures the old rule throws the rifle across the view at the grab in
  Fixed grip; the new one points it where the hands point. The player's own seven presses replayed: 15.6 degrees each.
- **Calibrated: the held aim is fixed, the turn at the grab is not smaller.** What remains is the step from the one-handed hold
  (the pistol's, `riflesOneHanded = 1`, the owner 2026-12-08) to the rifle's: 24.5 degrees apart on the Quest 3 calibration,
  13.7-15.6 on the other three. The old errors partly hid it. The logged swing is only the two-hand aim's own part.
- Not checked: the feel in a headset, the sequels in the running game (shared code), and the one-handed "reticle buried".

## Two reports from the headset (GitHub issues 10 and 11, 2026-12-24): the old rule, on a calibrated Quest 2

Two reports 8 s apart from one ME1 session, MEVR 0.5.6 (8dae7199b9: neither dcae2e2a nor b7d6952f), a Quest 2 over Virtual
Desktop, calibrated the same day, `sightPicture = auto` (so Calibrated), `shoulderStock = 1`. No description. The log, the
calibration and the 30 s pose recording before the first report were read; the eye images had been dropped for size.

- **What the player did:** 14 two-handed grabs of the assault rifle and the shotgun in about two minutes, 13 of them let go
  within 1.6 s. In the recording the left grip opens at each: let go by the player, not lost by the mod.
- **Logged in the player's game:** `two-hand aim (the calibrated line), swing 41.9 degrees` (23:13:30, blend 0.87), and the
  stock went on and off the shoulder 7 times.
- **Offline, the recording's five holds with the player's calibration** (a scratch model of both rules; the pistol's and the
  rifle's calibrated holds are 37 degrees apart here, 24.5 on the owner's Quest 3):

| Hold (s) | Barrel off the controllers' line: 0.5.6 / main | Turn at the grab: 0.5.6 / main | Stock moves the grip: 0.5.6 / main |
|---|---|---|---|
| 9.5-10.4 | 18 / 1 | 8 / 8 | 23 / 0 cm |
| 11.2-11.5 | 32 / 1 | 34 / 10 | 0 / 0 cm |
| 18.8-19.7 | 17 / 1 | 11 / 7 | 16 / 0 cm |
| 20.5-24.2 | 40 / 1 | 13 / 4 | 8 / 0 cm |
| 25.1-25.5 | 21 / 1 | 8 / 12 | 18 / 0 cm |

  In the fourth, the stock let go mid-hold with the controller 24 cm from the stock point: the barrel jumped 12 degrees in one
  frame (main: 2.1, the hands' own turn).
- **How far to trust it:** against the in-game table above the model gives main's numbers within a degree, and 0.5.6's 2-9
  degrees too small. This recording was not replayed in a running game.
- No sniper rifle was drawn in either logged session, so nothing here on the scope "buried in the weapon".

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

---
type: Gotcha
title: A scripted controller's guessed angle bends the drawn wrist off the forearm the arm IK makes
description: Test recordings hold the left controller at a hand-written pitch and roll, but the arm IK puts the elbow low at the side so the forearm rises steeply; the drawn hand follows the controller and leaves the forearm's line by 100-170 degrees; solve the controller from the drawn arm (tools/arm-pose-solve.py) instead of guessing.
tags: [test-loop, arm-ik, recordings]
status: stable
timestamp: 2026-12-02T14:15:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-02T14:15:00Z }
bitten: [2026-12-02, 2026-12-02]
---

# Symptom

| when | what it looked like |
|---|---|
| 2026-12-02 (morning) | The owner on the biotic arm's frames: "please fix the wrist, it still looks like it's bent and not a natural pose at all". A sweep of `--hand-pitch` (-30 to 75) picked 60 / 45 / 60 by eye. |
| 2026-12-02 (later) | "the angle of the hand is complete bent ... look at the top of the wrist, right now it looks somewhat twisted inward". Measured from the dumps: the hand 100 to 170 degrees off the forearm's line in every pose, the eye's pick included. |

# Cause

`tools/make-walk-recording.py` orients the controllers from the head's yaw, `--hand-pitch` and `roll@`; the drawn hand takes the
controller's orientation, but the forearm's direction is the arm IK's (the elbow placed from the shoulder and the hand's position, low
at the side for hands held 0.2-0.4 m under the eyes: the forearm rises 45-60 degrees). No guessed pitch and roll lines the two up in
every pose, and judging by eye on a fist seen from above missed it.

# Check

`python tools/arm-pose-solve.py measure <dump>` on a `mevr armfx shell dump` of the pose: flexion and deviation should be within a
few degrees of 0.

# Fix in place

`tools/arm-pose-solve.py solve <dump> <recording> keep|top` turns the recording's left grip so the drawn hand runs on the forearm's
line (`top`: and the back of the hand toward the eye), for `make-walk-recording.py --left-quat`; two solve steps in one game run take
every pose under 1.5 degrees (2026-12-02: the wrist-top view, the concept's push, reach and side poses). The right hand goes down at
the side (`rat@0.28@-0.60@-0.05`) so the left isn't taken onto the rifle's foregrip.

# Citations

- [research/106](../../../research/106-biotic-arm-as-asset.md) stage 4, round 3.
- `tools/arm-pose-solve.py`, `tools/make-walk-recording.py` (`--left-quat`).

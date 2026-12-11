---
# SPDX-License-Identifier: MIT
type: Gotcha
title: A rejected hybrid warp after a clipped draw can collapse stereo for a frame
description: ME2's stationary hybrid path copied its one full eye into both views when a clipped pair failed validation. The wearer saw flat flashes even while the game stayed in VR presentation.
tags: [stereo, afw, headset, rendering]
status: stable
timestamp: 2026-12-11T23:27:50Z
generated: { by: codex, at: 2026-12-11T23:27:50Z }
bitten: [2026-12-05]
---

# Symptom

On Quest 3 through Virtual Desktop XR, ME2 Hybrid Stereo flashed flat while the player stood still with the pistol drawn.
Moving looked steadier. The log counted 1 successful warp, 126 rejected hybrid attempts, 126 still-head recovery
submits, and normal stereo on all 826 moving submits. The game stayed in VR presentation.

# Cause

Mode 4 asked the game to draw a clipped opposite eye before it knew whether the pair could be warped. Its rejection
path copied the full eye to both views, briefly removing binocular depth. The original Quest log did not identify the
check that failed. A later PS VR2 run with reason codes found a separate, reproducible camera mismatch. The floor lock
anchored whichever eye rendered first, so alternating that eye with the headset rolled changed the view height every
other frame.

# Check

Compare the attempted, successful and recovery submits with the head still and moving. Read `[AFW-CHECK]` and
`[AFW-CHECKS]` in a protected off-head run for the reason and requested eye. Inspect submitted eye pairs on a rejected
frame for preserved disparity. Compare against ordinary stereo at the same pose on the same runtime and resolution.

# Fix in place

ME2 and ME3 now anchor the floor lock to the eyes' common centre. The moving hybrid (mode 5) uses the current frame's
cameras. When changing the submission path, check what reaches the headset when a warp is rejected after a clipped
draw. Use a pair that preserves disparity through recovery and verify the result before the next wearer test.

# Citations

- [Research/78, first physical-headset report](../../../research/78-metric-stereo-multiview.md#first-physical-headset-report--2026-12-05).
- [Research/78, the floor lock anchored the first eye](../../../research/78-metric-stereo-multiview.md#the-floor-lock-anchored-the-first-eye).
- [The headset evidence rule](../working-rules/evidence-and-owner-time.md#verify-headset-stereo-before-accepting-a-change-to-eye-submission).

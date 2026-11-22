---
type: Workstream
title: Hands and arm IK
description: The drawn hands against the controllers on the three games - the owner's stutter while walking (fixed on main by drawing the goals in the frame the mesh is drawn in), the per-tick hands trace and audit, and what the headset still has to confirm.
tags: [arm-ik, hands, vrik, me1, me2, me3]
status: draft
timestamp: 2026-11-22T15:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-22T15:00:00Z }
---

# The owner's report (2026-11-21)

"When I'm walking and I have my hands just in front of me and I move my hands left to right, I get almost like a type of, not
ghosting, but like a little bit of stuttering on those hand movements."

# On main

- **HAND1** (031e2d32; research/84): the pose update wrote the hands' goals before the game turned the actor, so each tick of
  the pawn's turn drew the hands 0.68 cm a degree off. `ik::GoalsInNextFrame` repeats the last tick (the mesh's turn, the view's
  place and turn, `ik::NextTickShare`, `ik::NextYawTurn` from the `DesiredRotation`); a turn that ended predicts no turn.
  `mevr armik next on|off`; `mevr armik trace <s>` (`game/HandsTrace`), `tools/le2-halcyon-run/hands.ps1`, `tools/hands-audit.py`,
  `make-walk-recording.py --sweep`. Gotcha: goals-drawn-in-the-next-frames-mesh.
- Installed for the owner: the players' build 0.4.0+031e2d324a has this fix.

# Open

The headset check (notes/headset-checklist.md): the hands while walking and sweeping. Hand contact with other characters
(research/73) has never run in the game.

# Citations

- [research/84](../../../research/84-hands-while-walking.md); [the gotcha](../gotchas/goals-drawn-in-the-next-frames-mesh.md).

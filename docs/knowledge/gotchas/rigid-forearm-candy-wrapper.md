---
type: Gotcha
title: A hand turned on its forearm wrings the wrist thin (the candy wrapper): the rigid subtree carry left the twist bones behind
description: Arm IK gives the hand the controller's rotation and carries every other bone below the elbow rigidly with the forearm, so a hand turned palms up rolls entirely at the wrist joint and the skin between the forearm's twist bones and the hand collapses to a point; the roll is now spread along the twist bones (core/ik/ForearmTwist)
tags: [vrik, arm-ik, skinning, mod]
status: stable
timestamp: 2026-11-26T23:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-26T23:30:00Z }
bitten: [2026-11-26]
---

# Symptom

| wording | where |
|---|---|
| "when we twist them where we're palms up, the wrist area almost twists, and so it makes his wrist impossibly small" | the owner, in the headset, all three games (2026-11-26) |
| the forearm's skin pinched just above the hand in a snapshot with the replayed hands rolled (`make-walk-recording.py` `roll@90`) | the fake headset, `tools/le2-halcyon-run/wrist.ps1` |

# Cause

`ik::PoseArm` (Overlord's rigid subtree transfer, research/14 "How bones are written") moves every bone below the elbow rigidly
with the forearm and gives the hand bone the goal's rotation outright. ME's forearm twist bones (`<Side>ElbowTwist1` at the elbow,
`<Side>ElbowTwist2` half way, both children of `<Side>Elbow` beside the hand, the same on ME1, ME2 and ME3) therefore keep the
animation's roll while the hand takes the controller's. Linear-blend skinning between two bones a roll `a` apart shrinks the
skin toward the axis by cos(a / 2): palms up from a palm-down animation is 150-180 degrees, so the wrist's skin, weighted between
the twist bone that skins the wrist half and the hand, wrings to a point.

# Fastest check

`mevr armik twist` prints per arm the hand's angle on its forearm, the roll arm IK added and what the twist bones and the wrist
took. `mevr armik twist off` is the broken run: `TwistWrist` (the trace's column) equals `TwistAdded`. Don't judge it with level
controllers held at the eyes and rolled about the fist: that bends Shepard's wrist 90 degrees and is a deviation, not a twist.

# Fix in place

`core/ik/ForearmTwist` (called from `ik::PoseArm`): the added roll, the swing-twist of the hand's change on its forearm (a wrist
bend adds nothing; unwrapped against the last tick up to half a turn and 29 degrees, then wrapped back), turns each twist bone about the forearm by its share (`(k + 1) / n * 0.9` from the elbow), the wrist keeping the rest. The hand's
rotation, the forearm and everything on the hand are unchanged. `[Hands] forearmTwist = 0` brings the rigid forearm back. Any
new carry of a subtree under a bone whose rotation is set outright needs the same thought: which helper bones share the
rotation (research/14 "The forearm's twist").

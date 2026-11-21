---
type: Gotcha
title: The mod's bone goals are drawn through the next frame's mesh, a tick later than they were computed
description: Arm IK and the stepping feet compute their goals in the mod's tick in the mesh's component space; the next frame's pose update writes them before the game moves and turns the actor, so they are drawn through a LocalToWorld one tick on; anything that moves otherwise than the mesh in that tick (a world-fixed foot, the view that doesn't turn with the pawn, a step-up's easing) is drawn a tick's motion off.
tags: [vrik, arm-ik, bone-pose, stepping, timing]
status: stable
timestamp: 2026-11-21T18:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-21T18:00:00Z }
bitten: [2026-11-21]
---

# Symptom

Every wording it had:

- **The planted feet slide ahead along the motion** (lane STEP2, research/79 section 6.4, ME3 at 400 u/s): the drawn ankle exactly
  one tick's mesh move ahead of the stepper's foot (median 1.00 of it, 4.6 units).
- **"A little bit of stuttering" of the hands while walking, moving them left and right** (the owner, 2026-11-21; lane HAND1,
  research/84): a sawtooth on every change of the walk's direction, 0.68 cm off the controller for each degree the pawn turned in
  that tick (ME1 at 137 fps: up to 3.4 cm at a strafe's start; at 45-90 fps the same turn rate is 2-3 times as much a tick),
  1.6-2 cm while a step-up eased the mesh down under the floor-locked eye. Walking straight: none (the view rides the mesh's move).

# Cause

The mod's tick runs after `UGameEngine::Tick` (the frame just drawn). What it publishes to `engine/BonePose` is written by the
next frame's `UpdateSkelPose`, which runs **before** the game moves and turns the actor in that frame; the frame is then drawn
through the moved `LocalToWorld`. So a goal computed in component space at tick N is drawn through the mesh of tick N+1:

- a point fixed in the world (a planted foot) moves with the mesh's displacement;
- a point riding the view (a hand on its controller) is right only for what the view shares with the mesh. ME1's view follows
  the actor's move (its place hangs on the `Camera` bone), but not its turn (its axes are the controller's) nor a move the mesh
  makes on its own (UE3's step-up smoothing eases the mesh while the floor lock's eye stands).

`core/ik/GoalStep`'s camera-bone rule (`FindStep`, the vault) is another facet: the bone moving in component space between the
goals and the write.

# Fastest check

`mevr armik trace <s> <label>` (game/HandsTrace) under a replayed walk with the hands swept (`make-walk-recording.py --sweep 1.5`),
then `python tools/hands-audit.py <trace>`: the `frame` column (the goal carried by the mesh's move against where it was meant) is
0.00 standing and walking straight and grows with the pawn's turn a tick. `mevr armik next off` brings the old behaviour back for
an A/B. For feet: `python tools/steps-audit.py --ticks <steps trace>`, "along the motion (of a tick's mesh move)".

# Fix in place

Send the goals in the frame the mesh is drawn in, repeating the last tick's motion:

- feet: `ik::stepping::InNextFrame` (game/BodyBase), the world point through the predicted mesh;
- hands: `ik::GoalsInNextFrame` (core/ik/GoalStep, game/ArmIk): the mesh's turn and the view's place in the component and its own
  turn repeated, each in proportion to the next tick's expected length (`ik::NextTickShare`: a hitch's turn repeated drew the next
  frame 3.5 cm off).

Any new goal the mod computes for the writer (a held prop, a scene action's hand) must go through the same mapping, or it shows the
same tick's lag. The first tick of a turn or of a hitch stays unpredicted.

<!-- SPDX-License-Identifier: MIT -->
# First-person conversations across the trilogy

Agreed 2026-12-12. Codex owns dialogue tuning. This is the execution plan for
[T49](trilogy-plan.md) alongside the [issue register](knowledge/first-person-dialogue/open-issues.md)
and [confidence plan](scene-confidence-plan.md). The ME3 opening is the first end-to-end milestone.

## Outcome and constraints

The player can look and move naturally as Shepard while understanding who is speaking, what they
care about and what happened. Preserve the headset pose, tracked hands, physical scale, choice
timing, scripted outcomes, authored NPC gestures and formations. No forced gaze. Leave cinema as
the default. Obtain the owner's choice before introducing a new interaction or changing a default.
The approved plot setter is a fixture aid only. Identifiers belong in test routes, never in policy.

## Decision process

At entry, line change, movement, visibility change, scripted event and exit, collect a dated sample
of the current facts. Keep the current action between changes. Record the previous decision, reasons,
missing inputs, requested action and actual result. Do not interpret missing observations as passes.

1. Determine whether Shepard has a physical role here. Preserve established remote-shot, load,
   moment and seat handling. Separate a camera cut from a change of room, cast or time.
2. Identify who owns each action. An authored target, tracking path, fixed pose, formation or
   required prop constrains fallback behaviour. Separate look, turn, translation and visibility.
   A person who cannot walk can still glance. A different speaker need not trigger a restage.
3. Determine the intended addressee and point of interest from listener, gaze, stage, animation,
   camera and event timing. In ambiguous cases retain the authored action and record uncertainty.
4. Evaluate candidate locations and routes against floor support, clearance, occlusion, the
   player's likely path, travel time, animation travel and what both eyes can see. Reject impossible
   candidates before ranking. Prefer continuity and small corrections among equivalent outcomes.
5. Execute through existing game adapters. Observe progress and end conditions. Cancel stale intent
   on a new line, motion takeover or actor replacement. Release temporary state on every exit.

Use pure decisions in `core/vr` and thin observations in `ConversationWorld` and
`SequelConversationWorld`. Keep `SceneIntent`, `StageOnce`, `SceneContinuity`, `WalkGuard` and the
circle as cooperating rules. Introduce a new branch only with an observed failure, a contrasting
case that must stay unchanged, and an offline test. Reuse existing evidence before adding probes.

## Execution order

| Stage | Work and evidence | Exit check |
|---|---|---|
| 1. Attention | Build matching host and mod. Sample a free speaker, fixed actor, third-party exchange and bystander. Record target, bearing, turn, line and dwell while moving. Use ME1 staged dialogue, ME2 Lazarus or Normandy and ME3 stunt actors. | A free speaker can follow after dwell. No player-driven pivot of a held body, stolen authored target or synchronized bystander turn. Verify both sides of glance thresholds and recovery. |
| 2. Placement | Use the [on-foot Normandy procedure](../research/normandy-debrief-height.md). Capture opening to 40 s, then exit. Separate pin, camera, actual pawn XYZ, final mesh transform, feet, supporting surface and trace miss. Correlate placement and root correction with stereo frames. | Identify the first loss of support or wrong view. Reproduce the mechanism in another case or synthetic counterexample. Compare matched runs with the correction off and on, including a legal height change. |
| 3. Movement | Classify real travel, camera cheats, obstructed routes, walk-ins and departures. Reuse collision and AI movement, coordinate root motion, foot travel and visibility. Check Ashley's entrance, Wilson, a blocked doorway and squad traffic. | No new in-view jumps, slipping, crossing the player, visible disappearance or stuck exits. Track failed paths and timeouts separately. Preserve natural NPC walks. |
| 4. Coverage | Maintain a matrix by game, scene class and build. Distinguish predicted, reachable, started, first person, completed, measured, repeated and headset reviewed. Include regression counts and failure class. | Each claimed capability has a positive and negative control. Unreachable and missing records remain visible. Report per-scene counts separately from plays and frame samples. |
| 5. Director intent | Align shots with lines, changes of gaze, reactions, entrances, reveals, prop actions and location changes. Run inferred decisions offline before applying them. | A deliberate look away survives. The player can see the cause and outcome of a reveal without a forced head turn. Ambiguous shots retain the existing fallback. |
| 6. Social and environmental continuity | Inspect changes at cuts in both eyes, including light, shadows, doors, props, background people and effects. Check return to idle, attention handoffs and personal space. Coordinate with lighting and body owners. | Matched images and target timelines distinguish deliberate change from popping. No extra attention while idle or permanent state after exit. |
| 7. Embodiment | Compare standing and seated calibration, head lean, body, arms, walk boundaries and transitions. Keep authored Shepard logic independent of player motion. Present interaction options before implementing a new control. | Test standing, seated, skip, interruption and resume. No detached hands, forced body animation, unintended movement or lost progression. |
| 8. Learning | Label failures from witnessed outcomes. Compare the explicit rules against a simple baseline on held-out conversations. Only then try a random forest offline to discover interactions. | Split by scene family and map, never by frame. Report misses, false alarms, coverage and sample counts per class. Promote only explainable rules confirmed on unseen cases and in a controlled replay. |

## Integration and regression

For the ME3 elevator, walk to trial and hearing, follow the same player from arrival through return
of control. Verify visible stunt actors, body under the eyes, movement on the route, the intended
addressee and no view of a second Shepard. Check each component separately before claiming the sequence.
Retain ME1 formation and ME2 seated controls. Track comfort and frame cost separately from visual success.

For each change run the matching unit tests and predictor, compare ledger inputs and outputs, then
use `scene-check.ps1 -Plan` and the required game sets. Preserve failures across retries. Do not
rewrite baselines on a passing retry. Refresh the durable ledgers after captures, reconcile misses
and update the issue register. Use the repository run lock and backup/restore scripts for every
stretch. Stop after two failed attempts at a step and diagnose offline. Log the commit, fixture,
settings, entry conditions, observed outcome and restoration result. Keep raw assets and saves private.
Build, offline checks, live evidence, headset comfort and release acceptance are separate milestones.

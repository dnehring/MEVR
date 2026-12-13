# First-walk goal support

Use the nearby-cast report from [the director simulator](director-simulator.md)
and a private `conversation-scan --nav-graph` export with `--with-nodes` for
its persistent map. The scene reach cache already has many such graphs.

```powershell
$reach = python -I tools/scene_data.py path --game LE2 --part reach
$nav = Join-Path $reach 'nav/le2-biop_procer.jsonl'
python -I tools/scene_goal.py scratch/nearby.json --nav $nav --geometry scratch/region.jsonl.gz --out scratch/goal.json
python -I tools/scene_goal.py scratch/nearby.json --nav $nav --geometry scratch/region.jsonl.gz --score --out scratch/goal-check.json
python -I tests/SceneGoalTests.py
```

Use fresh output names. Keep reports private. The tool checks game,
scene package, node counts and geometry metadata. Verify the intended
map and package versions separately. A package scan can include unloaded
areas and omit streaming packages. Check the graph summary for missing
packages, unresolved edges and assumed joins.

## What the forecast means

For each first walk, start with the forecast cast position and requested
goal. Use all package nodes within 250 cm horizontally and 120 cm vertically
at each end, following the search bounds in `AiWalk.cpp`. Reuse the directed
floor graph in `scene-reach.py`. A shared anchor with floor edges counts,
an isolated point does not. Report the shortest route including the two
straight attachments. Treat no start anchor as unknown. Otherwise predict
early release when the goal has no anchor or no connected pair.

LE2's `SequelCircle.inc` normally supplies an exact, dynamically spawned
goal. This graph tests nearby floor support. It cannot tell whether the
actor spawned or the game accepted a path. Treat these search bounds as
an LE2 hypothesis. Other games can use the graph diagnostic only.

With matching geometry, also test the exact endpoint at chest height
using the existing 34 cm square half-width sweep. An inscribed square
with half-width 34/√2 cm and the outer square bound a circular section.
An inner hit establishes contact for that section. An outer-only hit
is ambiguous. The experimental `withEndpoint` forecast adds only inner
hits to the graph prediction. The first and last attachment sweeps are
diagnostics. They do not determine the prediction.

Only scoring reads recorded commands. Compare the first requested goal
within one centimetre per coordinate. A logged precise retry or refusal
marks early release. A direct arrival or stall means no recorded early
release. Unmapped, truncated or mismatched attempts remain unscored.
This measures the early transition independently of eventual success.

## Retrospective LE2 check, 2026-12-12

| First walk | Nearest goal node | Connected pairs | Endpoint | Recorded early release |
| --- | ---: | ---: | --- | --- |
| Introduction, Jacob | 136 cm | 10 | Clear | No |
| Oblique introduction, Jacob | 192 cm | 5 | Inner hit | Yes |
| Door, Miranda | 730 cm | 0 | Clear | Yes |
| Door, Jacob | 669 cm | 0 | Outer only | Yes |

The graph matched three of four, equal to always predicting release.
The endpoint hypothesis was added after inspecting the missed oblique
walk and matched all four. Both introduction routes shared their best
anchor. On the oblique route the last attachment touched static geometry
about 19 cm before the exact goal, inside even the 25 cm precise arrival
tolerance. This cannot establish why the AI released its goal.

Freeze both forecasts before scoring another location. Seek both a clear
goal without a local anchor and an occupied goal with a connected anchor.
Check whether the game accepts either, including the actual goal actor
and movement state. No runtime or player setting depends on these results.

Two further checks used the last pre-exit poses from the Tali introduction
and the logged exit destination. Both targets were connected and clear.
The quarian leader and Tali travelled 3.77 and 4.73 m respectively before
the game hid them out of sight. These are exit commands to a navigation
node with no arrival verdict. Keep them outside the opening-walk score.

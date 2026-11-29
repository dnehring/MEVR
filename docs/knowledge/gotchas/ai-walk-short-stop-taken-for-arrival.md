---
type: Gotcha
title: The game's AI ends a circle walk short of its place, and a short stop taken for an arrival leaves people in the way
description: ME2's MoveToGoal gives a walk up 0.8-1.1 m short when it bumps round Shepard's pawn; the sequels' circle took any stop within 0.9 m (the AI's own) or 1.6 m ("near enough") for an arrival, so walkers stood in the player's face or on the line to the speaker; where a walk ends is judged now (cw::InTheWay) and a walker in the way walks on
tags: [first-person, conversations, sequels, ai-walk]
status: stable
timestamp: 2026-11-29T05:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-29T05:30:00Z }
bitten: [2026-11-20, 2026-11-22, 2026-11-28]
---

# Symptom

| When | Wording |
|---|---|
| 2026-11-20 (lane FPC6) | Prazza's walk-up "1.4 m short after 3.9 m"; "a speaker left facing where it walked looked unfinished" (the "near enough" rule was added) |
| 2026-11-22 (lane FPC9) | "Jacob's walk ended 1.08 m short (the AI's own stop), so for one record Miranda stood in a line with the player" (`in-a-line`) |
| 2026-11-28 (lane AUD2) | Miranda's first meeting: "Jacob's circle walk ended 0.38 m from the player's eyes and between him and Miranda" (`too-close`, `speaker-hidden`); "Wilson and Jacob stood 1 m apart in the doorway, holding the player's walk after 1.61 m"; read then as "the circle's AI arrivals vary from run to run" |

# Cause

The circle's places are fine (each was reached by the other walker in another run). The squad usually comes from behind the
player, so its walks pass Shepard's pawn, which stands 0.35 m behind the drawn eyes; ME2's `SFXAI_Core.MoveToGoal` bumps round
its cylinder and then gives the walk up 0.8-1.1 m short (the goal cleared). `game/SequelCircle.inc` took the stop for an arrival
(ME2's goal walk: within `kGoalArriveUnits` 90 once the AI cleared its goal; and the "near enough" rule: within 160 after walking
most of the way), wherever that was. In a corridor the stop lands in the player's face or on the line to the speaker. The run-to-run
variance was which walker came from where and which place the plan gave it, not where the places were.

# Check

`tools\mevr-log.ps1 -Game LE2 -Tag 'conversation world'`: a `circle:` or `squad:` line `arrived 0.8x m from its place` or `walk ended
... (the AI's own stop): near enough`, then (since lane CIRC1) `came to rest ... between you and <speaker>` or `... m from your eyes`.
The records' `walk` of each person has `place`, `onward` and `inWay`; `tools/scene_audit.py`'s `too-close`, `speaker-hidden` and
`in-a-line` flag where it ended.

# Fix in place

Lane CIRC1 (2026-11-28): where each circle or squad walk ends is judged by the core's `cw::InTheWay` (nearer the drawn eyes than
`worldMoveClearM`, or within 0.7 m of the line of sight from the eyes to a speaker, between); in the way, the walker walks on with
the AI (its place again once, else `cw::AsideCandidates` with a floor and a clear line), at most three times.
`[Cinematics] worldCircleClear`, `mevr convo circle clear on|off|auto`; the broken run `mevr convo circle inway on` and ME2's canary
`walker-in-the-way`. ME1's walk counts only 25 units as an arrival but leaves a stalled walker where it got to: the same gap there,
not yet seen; bring `cw::InTheWay` to `game/ConversationWorld` in an ME1 batch with its regression set if it bites. If a walker is
still `left there`, read why on its line (three walks on, or nowhere near out of the way the floor and walls allow).

# Citations

- [research/96 section 6](../../../research/96-me2-first-person-audit.md): the cause from three runs' records, the fix and its runs.
- [docs/systems/conversations-world.md](../../systems/conversations-world.md), "The circle's walkers out of the way".
- `src/game/SequelCircle.inc` (`WalkOnOutOfTheWay`), `src/core/vr/ConversationWorld.hpp` (`InTheWay`, `AsideCandidates`),
  `tests/ConversationWorldTests.cpp` (`TestClearOfWay`).

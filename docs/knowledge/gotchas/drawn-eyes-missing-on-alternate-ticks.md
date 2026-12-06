---
type: Gotcha
title: The drawn eyes are missing on some ticks, and a rule that falls back to the pawn creeps
description: gDrawnEyes (the tick frame's headWorld) is unset on ticks where the host's view isn't valid (ME3: every other tick); the walk's clearance then judged the step at Shepard's pawn, 0.33 m behind the eyes, and walked the eyes to 0.37-0.45 m of a person while his pawn kept the 0.70 m; fall back to the held view plus the head's last offset (cw::EyesFromPlace)
tags: [first-person, conversations, walk, mod]
status: stable
timestamp: 2026-12-06T11:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-06T11:30:00Z }
bitten: [2026-12-06]
---

# Symptom

The judge's `too-close` on a scene the player walks through: ME3's refugee leader (`citund_refugee_leader_d`) 0.37-0.45 m from the
eyes in 10 of 11 plays, with `walk.guard` true and the walk summary saying "held: never". The stance records show Shepard's pawn
exactly 0.70 m (the clearance) from the person and the eyes 0.33 m ahead of it. A once-per-scene log of the clearance shows the
eye offset present (33, 4) and the person in the list at the right place, so neither is missing; only a per-step trace shows
it: `drawn none` on alternate ticks.

# Cause

`gDrawnEyes` is set each tick from `HeldFrame()`, which is empty when `vr::host_view::Latest()` isn't valid. On ME3's renderer that
happens every other game tick. `WalkEyes` (sequels) and ME1's `WalkStepFacts` gave no eye offset on those ticks, so
`cw::KeepClearAtEyes` judged the step at the pin, and each such tick let the pin step about 4 units nearer (the eyes stayed
outside the clearance only on the drawn ticks). The walk crept in two ticks at a time.

# Check

Replay the scene with stances (`tools/sequel-conversation-audit.ps1 -Game LE3 -NoPrep -Only citund_refugee_leader_d`; the key
without the `LE3:` prefix) and compare per record the eyes and Shepard's `at` against the person (`player.eyes`, the person
named `Shepard`): a pawn kept at exactly the clearance with the eyes inside it is this. A trace of `gDrawnEyes` per walk step
shows the missing ticks.

# Fix in place

`cw::EyesFromPlace` (core/vr/WalkGuard): this tick's drawn eyes, else the held view plus the head's offset from it as last drawn
(`DrawnEyesMemo`, per scene). Both adapters use it, so the clearance, the guard's drop ahead and the walk audit judge every tick
at the eyes (e3ad42e3, test `TestEyesWhenNotDrawn`). Any new per-tick rule about "where the player's eyes are" must not treat an
unset `gDrawnEyes` as "use the pawn".

# Citations

- research/120 (the block's report), phase 4 too-close.
- `src/core/vr/WalkGuard.cpp` (`EyesFromPlace`), `src/game/SequelWalk.inc` (`WalkEyes`), `src/game/ConversationWalkLe1.inc`.
- Related: [the held place is not the eyes](held-place-is-not-the-eyes.md).

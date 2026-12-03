---
type: Gotcha
title: A line says clear where a person can't pass, and the game's AI refuses a walk it has no path for, so the person stays at the door
description: A zero-extent trace misses what a pawn's cylinder meets (a static mesh within a person's width of the line, a BlockingVolume, which by UE3's defaults stops pawns and not lines); ME1's AI pops a move it can't path at once, our fallback walk then stalled on the same obstacle, and Ashley stayed at the door of Shepard's quarters; ask with a box the person's width, and take a mark no walk can make out of the player's sight.
tags: [first-person, conversations, le1, ai-walk, traces]
status: stable
timestamp: 2026-12-03T19:20:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-03T19:20:00Z }
bitten: [2026-12-02, 2026-12-03]
---

# Symptom

| wording | where |
|---|---|
| "she would enter the room and just kind of stay still at the entrance of it and not walk over to Shepard" | the owner, ME1's Ashley culmination (`NOR10_09ashley_DS2`), played 2026-12-02 |
| `convo: walk: start BioPawn_1 ... 6.98 m, method ai`, 2 s later `back in the conversation's gesture mode` and no arrival | `LE1MEVR.log`, fake-headset run 2026-12-03 11:07 |
| the move state's calls in one millisecond: `InitState`, `CanUseStack`, `LeaderCanITeleport`, `HandleTeleport`, `PopState` (no `MoveTo`) | `call trace:` lines with `[Cinematics] worldWalkLog = 1`, runs 3 and 4 |
| `the engine's walking takes the rest, 6.98 m`, then 130 u/s for 1.26 m, 7-14 u/s, `the engine's walking didn't move it 8 units in 0.75 s either; it stays here`, although `BlockerBetween` at 30 units up had said nothing stood between | run 3, 12:04 |

# Cause

Two things that each look like "the way is clear" and aren't:

- `Engine.Actor.Trace` without an `Extent` is a line. A static mesh whose edge stands within a pawn's radius of the line, or a
  BlockingVolume (UE3's default: it blocks non-zero extents, not zero-extent lines), stops a pawn and not the line. Ashley's way
  from the door clipped `StaticMeshActor_7` 1.31 m in.
- ME1's `BioSeqAct_MoveToPoint` state gives up in its first tick when it can neither reach the point straight nor find a path
  (`PointReachable` and `FindPathTo` are natives, not in a call trace): it pops the state and nothing moves. The flat game never
  notices: it teleports the person under a cut. Lifting the stage's floor-level mark to a pawn's height (it lies 81 units under her
  pawn) did not change the refusal.

# Check

With `[Cinematics] worldWalkLog = 1` the walk's call trace shows the move state popping in its first tick; the walk's gait lines
show the speed falling to under 15 u/s where the person meets the obstacle. Since the fix, the log names it: `<who>: the game's AI
didn't set off in its first second; <actor> stands in a person's way (N m on): not walked`.

# Fix in place

- `conversation_walk::BlockerBetween(..., extent)` (game/ConversationWalk): a box swept instead of a line. ME1's `AiFallBack` asks
  with 0.9 of the pawn's radius and half its half height at the pawn's centre; the sequels' walk-in carry asks the same way (its
  `SetLocation` steps don't sweep, so a line's "clear" could carry a person through a volume).
- A stage's mark no walk can make is taken once the person is out of the player's sight (`KeepForUnseen` / `TakeUnseenMark`,
  `game/ConversationWorld.cpp`, gated by `worldRestageMoves`, the conversation's owner included): `put on its mark N m away once out
  of the player's sight: its walk couldn't be made`. Never a move in view.
- Any new "is the way clear for a person" test: use the box, not the line.

# Citations

- [research/110](../../../research/110-walk-ins.md) section 8 (runs 3 and 4).
- [The AI's short stop taken for an arrival](ai-walk-short-stop-taken-for-arrival.md): the sequels' circle walk's other way to end
  in the wrong place.

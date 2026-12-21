---
type: Gotcha
title: ME3's vault and climb search for their cover slot again at the start, and lose the one the mod's ask approved
description: The mod asks the game's own tests near a cover slot (CanPerformClimb, the mantle action's CanPerformMantleSlow), gets yes, turns the pawn to the slot and calls ClimbCover or MantleCover; the action's own admission runs FindCover again at its start and takes the slot left or right of the found point, which after the turn can be nothing or the next slot, so no action begins
tags: [traversal, me3, vault, climb, cover]
status: stable
timestamp: 2026-12-21T05:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-21T05:00:00Z }
bitten: [2026-11-27, 2026-12-20]
---

# Symptom

| wording | where |
|---|---|
| `double tap: ClimbCover(CoverLink_7 slot 3) was called, but no custom action began (requested)` right after `CanPerformClimb yes` from 0.09 m | ME3, the owner's headset session, `BioD_ProEar_400`, 2026-12-20 (three times at `CoverLink_7` slots 1-3) |
| "It had a marker for climb, so it knows it should", "I was not able to climb up" | the owner, the same session |
| `MantleCover(CoverLink_10 slot 2 -> CoverLink_11 slot 4) was called, but no custom action began` six times, each right after `the pawn turned +15 deg` | ME3, `BioD_ProEar_200`, the tutorial barrier, the same session |
| `With CanPerformClimb yes, ClimbCover began no action` | lane BETA8's first run, 2026-11-27 (research/81 section 9.9.2: the anchor variant) |

# Cause

Neither `ClimbCover` nor `MantleCover` takes a slot: each is `StartCustomAction(33)` / `(31)`, whose admission finds its own.
`SFXCustomAction_PlayerMantleUp.InternalCanDoCustomAction` (each class package's script) returns TRUE at once when the action's
`MovementPath` is set; else, out of cover, it takes the slot of a valid `Pawn.Anchor` (only for a remote pawn) or, unanchored, calls
`FindCover(TRUE)` and takes `LtSlotIdx` or `RtSlotIdx` by `LtToRtPct < 0.5`, then that slot marker's `GetReachSpecTo(MantleTarget)`.
`BioPawn.CanPerformMantleSlow` (the vault's) does the same through `SetAnchor` when the anchor isn't valid. The mod's ask ran with
the head's facing; the commit then turns the pawn to the slot (`TurnPawnTo`), and FindCover's answer depends on the pawn's place
and facing, so the second search found nothing or the neighbouring slot (no `MantleTarget`, no reach spec): no action.
The 2026-11-27 variant was the anchor: the mantle's ask had anchored the pawn, and the climb's admission searches only unanchored.

# Check

The `traversal LE3: next to ...` line says the game admits it, and the commit's line says `was called, but no custom action began`
with `the pawn turned ...` just before. Since the fix the commit logs `the climb at <slot> locked on the slot's own path` or `not
locked on the slot (<why>)`; `mevr traversal status` has `climbLocks` and `climbLocksPutBack`.

# Fix in place

`game/Le3Traversal.cpp` `CommitCover` locks the move on the approved slot before the call: the climb action's `MovementPath` (and
`StartingSlot`) set to that slot's reach spec (`LockClimbOn`, the game's own `NavigationPoint.GetReachSpecTo`), the vault by the
pawn's anchor on the slot's marker; both put back if no action began, so no stale path serves a later `ClimbCover`. Never call
these moves and trust the earlier ask: give the action the slot.

# Citations

- docs/systems/input-and-movement.md "ME3's double A"; research/81 section 9.9.5.

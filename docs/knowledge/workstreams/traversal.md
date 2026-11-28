---
type: Workstream
title: Traversal
description: One traversal system for ME3's ladders, ME2's vault, ME1's mount and fall and ME3's gap jumps - the design and census (research/81, T57), the owner's decisions, and the build (lane TRV3, 2026-11-26) - ME3's ladders by a grip and a dip checked on the fake headset, ME1's observer built.
tags: [traversal, ladders, vault, me1, me2, me3]
status: draft
timestamp: 2026-11-27T22:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-22T15:00:00Z }
---

# The owner's words (2026-11-21)

"For ladders we may need to make an actual physics/collision system. Similar to vaulting ... Ensure that we maintain the build
once/reuse." "I'm curious if we need to grip the ladder and then it would do the fade transition. It just needs to feel
natural." Then "All recommendations" to D1-D11.

# On main

- **TRAV1** (ebf21fbf): research/81 (the census: ME1 no ladders, 491 mount-and-fall volumes; ME2 vault 9,036 slots; ME3 129
  campaign ladders, `SFXNav_LadderNode`), the reuse map, the design and the build order; T57;
  `tools/conversation-scan/TraversalCensus.cs`.
- The decisions D1-D11 recorded (research/81 "The owner's decisions"): climbing is grip then a dip by default (`[Traversal]
  climb = dip | paced | ride | use`), hand over hand optional; walk-in and sprint-in refused in VR; the gun holstered at the
  grip; the vault's two-handed brace an extra commit; and so on.

# Lane BETA7 (2026-11-27, offline): ME3's double A at cover

ME2's vault and climb on ME3's names (research/81 section 9.8, T33): the slot from the game's own `FindCover`, the game's tests
in ME3's order (`CanPerformClimb`, then the mantle action's `CanPerformMantleSlow`), `ClimbCover`/`MantleCover`, ME2's step and
cue; a double A next to a ladder leaves it to the grip (never both). Off by default until `tools/le2-halcyon-run/me3-crossings.ps1`
crosses the first hours' 18 places; the flip is one line (research/81 section 9.5). Not run in a game.

# Lane TRV2 (stopped by the owner 2026-11-21: "we're not diagnosing this right now")

Branch `worktree-agent-a0ed808c45824ac5c`, one WIP commit bf40e0ea: the traversal core grown (`core/vr/Traversal`),
`core/ik/HandContact` world sources, a new `game/WorldTrace`. **Unbuilt and unverified.** Step 1 (the pace seam: whether the
pawn's `CustomTimeDilation` speeds up ME3's native climb with its end still firing) was not measured; no ME3 ladder has been
loaded yet (the prologue on Earth, `BioD_ProEar_200`, is the fixture). To resume: brief `coord/brief-trv2.md`, steps 1-4 of
research/81 section 4; a later lane does steps 5-7.

# Lane TRV3 (2026-11-26): built and landed

TRV2's WIP brought onto main and built on (research/81 section 8 is the implementation guide): `game/TraversalClimb`, the one
climb driver over a per-game `climb::Adapter`; ME3's adapter in `game/Le3Traversal.cpp` (`BioWorldInfo.Ladders`,
`TryUseLadder`, `MoveStage`, `CustomTimeDilation` as the pace, the walk-in refused); ME1's observer `game/Le1Traversal.inc`.
On the fake headset (Firebase Dagger by `me3-combat.ps1`, `tools/le2-halcyon-run/ladder.ps1`): the pace seam works (the same
3 m climb 3.09 s at dilation 1, 0.53 s at 6), a replayed hand's grip on a rung climbs it under 0.45 s of black, down too.
The owner, 2026-11-27: from the landing the ladder's head and its rails 1.0 m above the landing both take a grip ("Both").
Left: `paced`'s pin and a pull seen, ME2's vault onto the adapter, ME1's mount in a game, the headset.

# Citations

- [research/81](../../../research/81-traversal-system.md); [research/73](../../../research/73-hand-contact.md); [docs/trilogy-plan.md](../../../docs/trilogy-plan.md) T57.

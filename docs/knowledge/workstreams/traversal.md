---
type: Workstream
title: Traversal
description: One traversal system for ME3's ladders, ME2's vault, ME1's mount and fall and ME3's gap jumps - the design and census on main (research/81, T57), the owner's decisions D1-D11, and the first build (lane TRV2), stopped by the owner and unbuilt.
tags: [traversal, ladders, vault, me1, me2, me3]
status: draft
timestamp: 2026-11-22T15:00:00Z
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

# Lane TRV2 (stopped by the owner 2026-11-21: "we're not diagnosing this right now")

Branch `worktree-agent-a0ed808c45824ac5c`, one WIP commit bf40e0ea: the traversal core grown (`core/vr/Traversal`),
`core/ik/HandContact` world sources, a new `game/WorldTrace`. **Unbuilt and unverified.** Step 1 (the pace seam: whether the
pawn's `CustomTimeDilation` speeds up ME3's native climb with its end still firing) was not measured; no ME3 ladder has been
loaded yet (the prologue on Earth, `BioD_ProEar_200`, is the fixture). To resume: brief `coord/brief-trv2.md`, steps 1-4 of
research/81 section 4; a later lane does steps 5-7.

# Citations

- [research/81](../../../research/81-traversal-system.md); [research/73](../../../research/73-hand-contact.md); [docs/trilogy-plan.md](../../../docs/trilogy-plan.md) T57.

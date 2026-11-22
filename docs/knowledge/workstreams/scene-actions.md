---
type: Workstream
title: Scene actions
description: Scripted hand actions the player performs themselves through one scalable core (Purgatory's knock-out drink first), the head drive behind it and the census of authored hand moments; all on main, waiting for the headset.
tags: [scene-actions, interaction, first-person, me3]
status: draft
timestamp: 2026-11-22T15:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-22T15:00:00Z }
---

# The owner's words (2026-11-20)

Purgatory: "There's no animation. We pull the drink up to our lips, all in VR. And then if it's the poisoning ... the screen
fades to black and we pass out." "This will be a part of a core rule set. For things like actions, we should try and build an
interaction system to allow this to scale." "When the glass is offered it should be placed within reach in the bar. 20s is long
enough."

# On main

- **FPC7** (12357d08): the head drive (`cw::StepHeadDrive`, "Your head drives him"); research/le2-conversations-in-world.md
  section 13.
- **CEN1** (d5993c98): the hands census, research/74 (`conversation-scan --hands-census`, `tools/hands-census.py`, ctest
  `mevr-hands-census`).
- **FPC8** (2756ce31): scene hands (`core/ik/SceneHands`), superseded by scene actions.
- **ACT1** (d4cfcb55): scene actions (`vr::scene_action`, the generated table `tools/scene-actions.py`, `game/SceneAction`),
  research/75, T54; `tools/make-action-recording.py`, `tools/le2-halcyon-run/scene-action.ps1`.
- **ACT2** (5254169f): an action ends the authored animation at once (PlayRate 1000); the glass on the bar's edge.

# Open

The headset check of the drink (notes/headset-checklist.md). More actions from the census when the owner picks them.

# Citations

- [research/75](../../../research/75-scene-actions.md); [research/74](../../../research/74-hands-census.md); [docs/trilogy-plan.md](../../../docs/trilogy-plan.md) T54.

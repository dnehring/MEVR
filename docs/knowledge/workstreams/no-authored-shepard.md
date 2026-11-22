---
type: Workstream
title: No authored Shepard in first person
description: The owner's general rule that Shepard's authored animation never plays on the first-person body, its audit and the systems that replace it (base pose, arms, legs, pose covers, knockdowns, acted-on scenes, stepping legs, seats), what is on main, and the paused seat lane SEAT2.
tags: [body, ik, seats, first-person, rule, me1, me2, me3]
status: draft
timestamp: 2026-11-22T15:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-22T15:00:00Z }
---

# The rule (the owner, 2026-11-20)

"The scene at once, it will be strange to ever have shepherds animation ever place. This is a rule", then: "my rule about
playing shepherd animations while in first person is a general rule". In first person the player's tracked body is what his
body does; where the game depends on an animation, keep its logic, not its motion (CLAUDE.md; research/76; T55).

# On main

- **AUD1** (14c95b3e): research/76, the audit of where it still plays; T55; the CLAUDE.md paragraph.
- **NAS1** (8aff684d): arms on the controllers, legs standing on all games, the look-at chain at 0, the sequels' start and stop
  steps covered.
- **NAS2** (2a57c752): the base pose on by default (`[Body] basePose = 1`, `core/ik/BasePose`); `[Body] baseMovingLegs =
  animation | base | steps` (animation, the game's walk, the default: the owner's concern about the walking cadence).
- **NAS3** (be0c4eb5): scenes acted on Shepard go to the 3D screen (`tools/acted-on-scenes.py`, `core/vr/ActedOnTable.inc`);
  knockdowns hidden (`core/vr/Knockdown`, `game/Knockdown`); ME3's roll refused.
- **STEP1/STEP2** (d60bd090, d234b624): stepping legs, a port of RenIK (MIT), off by default (`baseMovingLegs = steps`),
  research/79; the ankle fault fixed.
- **SEAT1** (2c474d57): a seat is a place (`cw::StepSeatPlace`): the view goes down once under a dip; the vault through the
  base body (ME2); research/76 section 11.
- **Bug found 2026-11-22 (CUT1, unlanded):** in ME1's first-person comm-room transmission the cutscene's animated Shepard
  stood in front of the player; fixed on CUT1's branch ([Cutscenes in first person](cutscenes-in-first-person.md)).

# Lane SEAT2 (paused by the owner 2026-11-21, unlanded)

The owner in ME1's Chora's Den: "my body didn't correspond to my head, it was using shepherds sit ... We would want to leverage
how we're sitting in the mako". Decision: one seated body for the Mako and every seat on the three games, the hips on the seat
under the player's head, legs by leg IK, arms the controllers; only the seat's height and place from the game.

Branch `worktree-agent-a042c787948d5a68a`: 8a5b120b (a seat's serial names its conversation), c0d537df (the one seated body),
afc05e2a (the runner's request switch: a gotcha), cef1fbb8 (WIP docs). **Its ME1 runs of 2026-11-21 11:40-11:54 ran on a
broken settings.ini and must be redone.** To resume: the dancer's seat at Chora's Den, Wrex at Fist's, ME1's regression set,
ME3's Purgatory floor seat, the Mako unchanged (a same-pose check), then land. Brief `coord/brief-seat2.md`.

# Headset checks waiting on the owner

The base pose, stepping legs against the game's walk, seats, the vault through the base body, knockdowns, acted-on scenes on
the 3D screen (notes/headset-checklist.md).

# Citations

- [research/76](../../../research/76-no-authored-shepard.md); [research/79](../../../research/79-stepping-legs.md); [research/47](../../../research/47-cockpit-in-game.md) "Shepard in the seat"; [docs/trilogy-plan.md](../../../docs/trilogy-plan.md) T55.

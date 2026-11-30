---
type: Gotcha
title: A held world view took its height from the hold, not the floor lock, so the eyes floated, sank or jumped in scenes
description: In a conversation or moment held in the world the floor lock stood down, so the eyes' height was whatever the hold captured (the view on foot, Shepard's head bone at a cut, a ride's carried place) plus the head's offsets, eased toward the player's height afterwards; every capture was a chance to be off, and each fix patched one capture; the held view now gets the floor lock's height every frame
tags: [first-person, conversations, floor-lock, height, mod, host]
status: stable
timestamp: 2026-11-30T14:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T14:00:00Z }
bitten: [2026-11-13, 2026-11-17, 2026-11-30]
---

# Symptom

| wording | where |
|---|---|
| "when I re kind of position, I'm not touching the ground. I'm kind of floating" | the owner at the council hearing, 2026-11-13 (research/69 item 39: the opening's head scaled about the view's pivot, 0.7 m high) |
| "my height is closer, but I'm still floating above where I should be" | the owner at the council hearing's podium, 2026-11-17 (research/69 item 44: 6-8 cm high, eased afterwards by `StepEyeHeight`) |
| "we would struggle consistently where my height would just jump up"; the null headset "was not reliably reporting the height value" | the owner, 2026-11-30, the council scenes (research/69 item 50) |
| `convo: at N s the drawn eyes are X m over the floor under Shepard, the player's Y m: the view goes up by Z m` | the old rule's easing at a scene's opening or cut |
| the audit's `eye-height` (0.3 m off for a second) | `StepAudit`, the regression set |

# Cause

The floor lock (`core/vr/FloorLock`, `plugin/FloorLock`) puts the eyes at the floor under Shepard plus the live STAGE eye only
in ordinary first person on foot (game mode 0, the first-person camera modes); a held view (mode 5 or 6) was drawn at the hold's
own height plus the head's offsets. The hold was captured several ways (the view on foot, Shepard's head bone at a cut opening or
a head-follower re-hold, a moment's carried place, a teleport under the game's fade), each with its own vertical error, and item
44's `StepEyeHeight` then eased the difference at 1 m/s and 0.3 m/s: a view that started too high rose or sank visibly, and a
change of the player's real height (a recentering, a different player than the hold's) was followed only at that speed. The
fake headset hid it until 2026-11-19: its floor sample was the null driver's still 1.7526 m whatever the replay did
(gotchas/replay-leaves-the-floor-sample-live).

# Check

- The host's measure (core `HeldWatch`, research/69 item 50): `floor lock: a held view stands at Shepard: the eyes X m over its
  floor, the player's Y m`, `floor lock: held ...: the eyes' height stepped ... in one frame`, and at the end `floor lock: the held
  view ended after ... the eyes' largest error ...`; the snapshot's `floorLock.held`, `heldMaxErrorM`, `heldJumps`.
- On the fake headset, a version 2 recording at a height that is not the null driver's (`make-walk-recording.py --stand-eye`, at
  or above 1.7526 m) and the broken run `mevr convo eyeheight old` against the rule.

# Fix in place

The held view's height is the floor lock's, every frame (research/69 item 50): the mod's adapters (`StepHeldHeight` in
game/ConversationWorld and game/SequelConversationWorld) say what the held view stands on (`vr::floor_lock::StandFor`: at
Shepard, apart from him, or nothing while seated) through the pawn sample, and the host's `Correct` applies `HeldApplies` with that
floor; the hold supplies only the place on the floor and the facing. A new way of holding the view needs no height of its own:
say the stand, never ease toward the height.

# Citations

- research/69-conversations-everywhere.md, items 39, 44 and 49.
- docs/systems/hands-and-body.md, "The body at the player's size (floor lock, body scale)".
- `src/core/vr/FloorLock.hpp` (`HeldStand`, `HeldApplies`, `HeldBaseZ`, `HeldWatch`), `src/plugin/FloorLock.cpp`,
  `src/game/Player.cpp` (`SetHeldView`, `PublishedFloorLockSample`), `src/game/ConversationWorld.cpp` (`StepHeldHeight`).

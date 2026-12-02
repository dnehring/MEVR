---
type: Gotcha
title: The host reuses one effect frame, and a field its per-frame reset forgets keeps the first frames' values
description: plugin/Vfx evaluates the effect kits into one vr::vfx::Frame each frame and empties it field by field; the arm's badges (emblemCount) were never emptied, so the first frames' places filled the nine slots and the badges hung where the arm had been when the skin came on, while the offline preview (one frame) drew them right.
tags: [rendering, vfx, preview]
status: stable
timestamp: 2026-12-02T14:15:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-02T14:15:00Z }
bitten: [2026-12-02]
---

# Symptom

| when | what it looked like |
|---|---|
| 2026-12-01 to 2026-12-02 | The biotic arm's badges (research/106 stage 4) "somewhat hovering", "sloppy", "haphazardly placed" (the owner, four rounds); in the judge's frames two badges "hang in the air beside the fist ... 2-4 cm off the armour"; with the veins off, no badge on the arm at all. The same dump in `mevr-vfx-preview` put every badge on the armour, and the first pose of a run matched the game exactly while every later pose did not. |

# Cause

`plugin/Vfx.cpp` keeps one `kit::Frame gFrame` and re-evaluates it each frame: it clears `sprites`, `trails`, `shell`, the lights,
the waves and the dash's fields one by one, then the kits append. `AppendEmblems` appends to `emblems[]` while `emblemCount` is
under nine, and nothing set the count back to 0 (since the badges came in, e4455083). The first frames after the skin came on filled
the slots; every later frame's badges were dropped. The preview evaluates a fresh `Frame` once, so it can never show it. Any new
`Frame` field with a count or a flag has the same trap.

# Check

Compare a game frame with `mevr-vfx-preview --arm <the same frame's dump>`: the preview right and the game wrong, and the first pose of
a run right and the later ones wrong, is this. The host logs each fresh choice of the badges' places (`vfx: badges placed by ... at`
in `LE1MEVR.log`): places that move with the arm while the drawn badges stay put is this.

# Fix in place

`plugin/Vfx.cpp` sets `gFrame.emblemCount = 0` before each evaluation, whatever the dash does. A new field in `vr::vfx::Frame`: add it
to that reset in the same change.

# Citations

- [research/106](../../../research/106-biotic-arm-as-asset.md) stage 4, round 3.
- `src/plugin/Vfx.cpp` (the evaluation), `src/core/vr/VfxDash.cpp` `AppendEmblems`.

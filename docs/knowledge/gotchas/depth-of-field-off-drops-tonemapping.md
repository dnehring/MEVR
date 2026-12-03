---
type: Gotcha
title: The engine's depth of field off washes the sequels' picture out (no tonemapping)
description: On ME2 (and ME3) the engine setting DepthOfField False selects the uber post-process permutation without tonemapping, so the frame comes out ungraded - flat, grey, overlit. Halcyon's upstream lost a day to it ([DOFWASH]); the mod's galaxy flow switched it off near the CIC's projector on foot and the owner saw that part of the Normandy overlit. Switch it only where the picture is covered (the map's opening), or do DoF at the post-process node.
tags: [le2, le3, engine, post-process, system-settings, depth-of-field, halcyon, galaxy-map]
status: stable
timestamp: 2026-12-03T02:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-03T02:30:00Z }
bitten: [2026-07-27, 2026-12-03]
---

# Symptom

| wording | where |
|---|---|
| "the frame ships ungraded: flat, raised blacks, no contrast" | Halcyon's ME2, 2026-07-27 (its menu's Disable DoF), `src/halcyon/le2/me2_menu.cpp` `[DOFWASH]` |
| "when I walk to part of the station it's really lightly lit, kind of overlit ... the other part matches the game experience" | the owner on ME2's Normandy CIC, 2026-12-03 (snapshot `2026-12-03_01-29-20-697` overlit, `01-30-11-445` normal) |
| `LE2 galaxy projector: depth of field off (near the CIC's projector ...)` / `on again` every few seconds | `Logs\LE2MEVR.log`, walking along the 9 m edge round the projector |

# Cause

In UE3 depth of field, motion blur and tonemapping share the uber post-process pass; `DepthOfField=False` (a `scale set`, or
GamerSettings/BIOEngine.ini's `[SystemSettings]`) picks a shader permutation that skips the tonemap. `game/DepthOfFieldHold`
sends exactly that key.

# Check

The mod's log has `depth of field off` around the time the picture went flat; `scale set DepthOfField True` by console brings
the grade back at once.

# Fix in place

ME2's galaxy flow (`game/GalaxyProjectorFlow`, 2026-12-03) turns it off only at the map's opening (needed: the map's first held
frames with it on fault the render thread, [me2-scale-set-during-load](me2-scale-set-during-load.md)) and back on foot after 3 s;
never in an area on foot. Any new use of `depth_of_field::Hold` on the sequels must keep it to moments whose picture isn't the
game's graded world. Conversation DoF (`BioPlayerController.DisableDOF`) is a different route and doesn't touch the tonemap.

# Citations

- `src/halcyon/le2/me2_menu.cpp`, `src/halcyon/le3/d3d_capture.cpp` (`[DOFWASH]` notes).
- [research/le2-galaxy-table.md](../../../research/le2-galaxy-table.md), "The owner's headset session, 2026-12-03".

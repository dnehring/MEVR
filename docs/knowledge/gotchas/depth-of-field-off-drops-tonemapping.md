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

ME2's galaxy flow (`game/GalaxyProjectorFlow`, 2026-12-03) never turns it off on foot, and keeps it on through the map while
the host's motion-blur guard protects (`HostServices::motionBlurProtected`, `flow::SetPostProcessGuarded`): the map opening's
fault with it on was the blur body's velocity bind (below), which the guard never runs. Only without the guard does it still
go off at the map's opening and back on foot after 3 s.

**What the opening's fault was** (Ghidra, 2026-12-03): `MassEffect2.exe+0x98C25D` is the D3D11 RHI's texture-parameter set,
handed a null texture. Its caller (return `0x3D262C`) binds `GSceneRenderTargets`' entry 18 (`0x161DFA8`, the array at
`0x161DE40`, 0x14 bytes an entry), the **velocity buffer**. The render targets' `InitDynamicRHI` (`0x35A350`) creates that buffer
only when motion blur is allowed, and the mod sets `MotionBlur False`, so it is null. The bind is in the post-process proxy's
blur body `0x3A9FE0` (return `0x3AA564`), which is `le2::kMotionBlurProxyRender`. ME2's motion-blur guard (2026-11-18, the day
after lane GX2 saw the fault) sends every known proxy to the no-blur body `0x3AAE40` instead. Seen on the fake headset 2026-12-03
(session `20261203-021251-914-LE2-galaxyfix`, Save 36): the map opened, held 1338 frames and closed with the depth of field on,
no fault, the guard's `0 unknown proxies`, the CIC graded on foot after.

Any new use of `depth_of_field::Hold` on the sequels must keep it to moments whose picture isn't the game's graded world.
Gameplay's depth of field and bloom are off in VR since 2026-12-10 the other way, at the post-process settings:
`game/LensEffects` zeroes their amounts in the world's and its volumes' FPostProcessSettings, which keeps the tonemapped
permutation (docs/systems/stereo-and-image.md "The game's lens effects"; same-pose on ME2's skycab chase: sharper, the grade
kept). Conversation DoF (`BioPlayerController.DisableDOF`) is a different route and doesn't touch the tonemap.

# Citations

- `src/halcyon/le2/me2_menu.cpp`, `src/halcyon/le3/d3d_capture.cpp` (`[DOFWASH]` notes).
- [research/le2-galaxy-table.md](../../../research/le2-galaxy-table.md), "The owner's headset session, 2026-12-03".

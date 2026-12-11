---
# SPDX-License-Identifier: MIT
type: Gotcha
title: Closed cockpit meshes can still have intersecting faces and protruding trim
description: Closed topology and sampled clearances passed on a Mako cockpit candidate whose interior backing crossed the visible shell and whose fitted parts still intersected.
tags: [mako, cockpit, assets, blender]
status: stable
timestamp: 2026-12-11T23:27:50Z
generated: { by: codex, at: 2026-12-11T23:27:50Z }
bitten: [2026-11-02]
---

# Symptom

The Mako cockpit candidate had display borders that poked through the shell, display UVs that did not match the
visible surfaces, and visible intersections. The owner still saw intersections after several repair passes.

# Cause

A mesh can be closed while its faces cross. The triangle-pair audit found 12,523 proper crossings in the candidate's
front, mostly involving the inward backing. It also found crossings at the windshield and rear returns. Those are
triangle-pair counts. The sampled clearance checks missed them, and bulk repair trials left defects or discarded
substantial geometry.

# Check

Run a triangle-intersection audit on each shell mesh and across fitted parts. Inspect the display boundaries and UVs
from the seated view, especially where the shell meets trim, glazing and the rear returns. Check that any intentional
hidden overlap, such as the approved rear bench insert, stays in its intended area.

# Fix in place

The v006 front candidate remains under a repair hold (`repair_required`). A rebuilt section needs its own intersection
and seated-view checks before it can clear the hold. Check in-game fit and VR appearance separately from mesh geometry.

# Citations

- Mako cockpit intersection review, `INTERSECTION_REVIEW_HOLD.md` (asset-pipeline audit, 2026-11-02).
- [The owner's cockpit asset decisions](../owner-decisions/characters-and-assets.md#cockpit-assets).

---
type: Decisions
title: The owner's decisions - characters, animation and assets
description: Hair movement, soft-tissue motion on the female bodies, generated animation through the ARDY flow, which assets may ship, and the dance stage kept as an unoffered developer tool.
tags: [decisions, owner, hair, rig, motion, assets, release]
status: living
timestamp: 2026-12-11T16:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-07T02:10:00Z }
---

# How to use this page

These are the owner's decisions, not defaults a session may retune: a change that breaks one needs the owner's new word,
recorded here with its date in the landing that builds it. The plans hold the full answers; this page says what binds and
where to read it. Two rules run through all of it: **no game art leaves the player's machine** (re-rigged meshes and rebuilt
packages are built there from our recipes), and **a new look, amount or character is shown to the owner (before/after
contact sheets at the same pose) before it becomes a default**.

# Hair and bodies

- **Hair movement** (2026-11-19, [trilogy-hair-plan.md](../../trilogy-hair-plan.md) section 8): on by default on every game
  (`[Hair] on = 1`); Miranda only for now; ME3's older rigged Miranda hair is acceptable as her hair; re-rigged meshes are
  built on the player's machine, never published; a blond-tinted highlight on her dark hair, its values picked from a
  contact sheet; the player's hands and our VRIK arms push hair (`[Hair] hands = 1`). Built as the shared core
  `core/ik/HairChain` plus per-game adapters in `game/Hair`. Ask before any further hairstyle or new interaction.
- **Soft-tissue motion on the female bodies** (2026-11-19/20, [trilogy-hair-plan.md](../../trilogy-hair-plan.md) sections 10
  and 12, [research/trilogy-jiggle.md](../../../research/trilogy-jiggle.md)): on every female character of the three games,
  at full intensity in bodysuits, casual clothes and underwear and reduced to a quarter in armour, told by the body mesh's
  name, with the owner's per-character values in `[Hair] bodyJiggle`; never on Shepard (the player's own pawn is not
  simulated in a first-person experience); club levels have their own factor (`[Hair] clubJiggle`). The rigs come from
  `tools/rig` ([README](../../../tools/rig/README.md)), built on the player's machine. Adjust a character's value when the
  owner sees one wrong; show before/after sheets for any change of look.

# Animation

- **Generated animation goes through one maintained flow** (2026-11-19): NVIDIA ARDY text-to-motion retargeted onto the
  games' skeletons runs only through `tools/motion/ardy-clip.py` (generate, skeleton, retarget, metrics, self-test). Change
  the flow only there, and update [its README](../../../tools/motion/README.md) and the self-test in the same change, never
  ad hoc. Skeleton exports are game data and stay local.
- **A library of idle stances for female characters, low priority** (2026-12-04): varied, confident idles (folded arms, a
  hand on the hip, their permutations), Miranda first, built with the ARDY flow and its arm fixes (plain prompts, the arm
  relax in the retarget, hands placed on the body's surface). What worked is in the motion README, "Arm poses". A posture
  layer was discussed and not built.

# Miranda's likeness study

- **Cover the Lazarus shuttle bay and every Normandy scene with Miranda** (2026-12-04), including optional story and
  relationship branches. The owner also asked for a private portrait scene with lighting from different angles and a
  likeness as close as possible to Yvonne Strahovski. Use matched camera and lighting for the original and candidate,
  and review a spoken line to catch unwanted changes to her expression. The supplied photograph was a review reference.
  [Research/116, Miranda face texture study](../../../research/116-dlss-super-resolution-and-foveation.md#proposed-me2-miranda-face-texture-study).

# Cockpit assets

- **The Mako concept follows the stock hull** (2026-10-31 to 2026-11-02). Fit the rear to the changing hull contour using
  the sketches and measured cross-sections. Keep the display surfaces blank for the runtime graphics. The joystick
  tilts on both axes and twists, and the throttle slides. Check the fitted borders and display UVs against the visible
  surface. [Mako cockpit system](../../systems/mako.md), [cockpit mesh gotcha](../gotchas/cockpit-mesh-intersections.md).
- **Lower glass and recessed rear benches on the +20% Mako Hollow Nose concept** (2026-11-07). The owner's "bottom glass
  section" is the hollow lower nose shell, including its underside and sidewalls. Follow the stock lower-panel boundary.
  The upper canopy has its own design, which was left open. The supplied rear bench casing is a structural insert. Follow
  and cover the side-shell contour with its curved window-side edge and recess the seat into the casing. Intentional
  overlap through the hull at the back of the casing is acceptable. Keep the supplied proportions wherever it fits as a
  rigid piece and mirror port exactly to starboard.
- **Keep the Hammerhead's original recessed roof** (November 2026). The owner asked for a display startup like the Mako
  V2 scope zoom and then asked to restore the roof. The sweep starts under the bezel with the roof and side ribs fixed.
  [T35 vehicle scope](../../trilogy-plan.md#t35-vehicles-the-mako-the-hammerhead-the-atlas-g44).

# What may ship

- **Skycab and Hammerhead cockpit profile exception** (2026-12-11). The owner said "I think for this and the hammerhead
  we'll make exceptions" after reviewing the sampled v022 dash profile. Keep the authored cockpit surfaces fitted to
  measurements or cross sections of the original vehicles. Preserve the v022 dashboard and its UVs without requiring a
  new profile solely because of the fit method. This exception is limited to those two cockpit profiles. Keep the source
  records, use the player's own exterior and retain the Hammerhead's existing local patch route. The other asset and
  release checks still apply. See [the Skycab review](../../../research/130-skycab-own-interior.md#8-passenger-portability-and-v022-provenance-review-2026-12-11).

- **The skycab's steering grips (and hub) are a model the owner generated with Tripo** (2026-12-06, corrected 2026-12-08:
  not modelled by hand). It is not game-derived, so it may ship in a players' release as our asset (Tripo models go through
  the skill `tripo-game-ready`). The owner does not model by hand: modelling work (the skycab's near-field parts) is scripted
  by the agent; never offer "the owner models it" as an option.
- **Skycab interior glass and steering grip height** (2026-12-11). The owner found the interior reflection
  jarring while driving and requested "10% of the original" after the 20% test. Apply that fraction to both
  reflection intensity and opacity on the cockpit instance. Preserve the shared cinematic material.
  The hands were "almost like 4 inches too high". Use the middle of each v022 grip for capture and hand IK
  while preserving the wheel axis and hub. See research/130 section 14.

- **The skycab ships our own interior only: no taxi shell, no bundled .NET, no package build on the player's PC**
  (2026-12-10): "The bundling/build approach with packaging .net for MEVR is not acceptable." The earlier route (a recipe
  plus a self-contained .NET builder run by MEVR Setup to rebuild the game's cabin on the player's machine, about 170 MB) is
  rejected. The game draws its own taxi (its exterior is unseen in VR); we ship only our own interior parts (dash, door card,
  hub collar, grips, flight display, a remodelled hub ring, floor overlay) as our own package attached at run time like the
  Mako cockpit, hide the game's conflicting parts at run time, and make the level edits (Liara as passenger, her cues, the
  rear seat) in the mod. Retopologising or re-texturing the game's mesh (through Tripo or otherwise) does not make it ours:
  the cabin mesh, its textures and the patched chase package never ship and are not rebuilt on the player's machine either.
  No new player-side .NET tool in a release; the rig's existing builder is a separate matter (ask before extending it).
  ([tools/cockpit/skycar/README.md](../../../tools/cockpit/skycar/README.md),
  [installer-and-release.md](../../systems/installer-and-release.md) "The moving bodies").

# Developer tools kept unoffered

- **The dance stage stays a developer tool** (2026-11-26): `tools/dance-stage` and `game/DanceStage` (`mevr dance ...`) are
  committed but in no menu, never offered to players, development builds only (the console request file). Before touching
  it, read [its README](../../../tools/dance-stage/README.md), "What went wrong on the way": its first session cost many
  crashes in the owner's headset. Never `mevr hair stream` a romance level (its scene starts; use `mevr dance stream`), never
  fire Kismet actions in one, and test a new package on the fake headset before it reaches the owner. Don't extend it unless
  the owner asks.

# Citations

- Memories (the owner's notes, kept by the sessions): hair-movement-decisions, jiggle-every-female-armor-reduced,
  maintain-ardy-motion-flow, feminine-idle-pose-library, skycar-grip-model-owners, skycab-own-interior-no-dotnet, dance-stage-tool.
- [trilogy-hair-plan.md](../../trilogy-hair-plan.md), [research/trilogy-hair.md](../../../research/trilogy-hair.md),
  [research/trilogy-jiggle.md](../../../research/trilogy-jiggle.md), [tools/motion/README.md](../../../tools/motion/README.md),
  [tools/rig/README.md](../../../tools/rig/README.md).

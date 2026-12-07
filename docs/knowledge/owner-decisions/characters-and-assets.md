---
type: Decisions
title: The owner's decisions - characters, animation and assets
description: Hair movement, soft-tissue motion on the female bodies, generated animation through the ARDY flow, which assets may ship, and the dance stage kept as an unoffered developer tool.
tags: [decisions, owner, hair, rig, motion, assets, release]
status: living
timestamp: 2026-12-07T02:10:00Z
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

# What may ship

- **The skycab's steering grips are the owner's own model** (2026-12-06): they may ship in a players' release as our asset.
  The cabin mesh, its textures and the patched chase package are the game's: rebuilt on the player's machine, never in the
  release ([tools/cockpit/skycar/README.md](../../../tools/cockpit/skycar/README.md),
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
  maintain-ardy-motion-flow, feminine-idle-pose-library, skycar-grip-model-owners, dance-stage-tool.
- [trilogy-hair-plan.md](../../trilogy-hair-plan.md), [research/trilogy-hair.md](../../../research/trilogy-hair.md),
  [research/trilogy-jiggle.md](../../../research/trilogy-jiggle.md), [tools/motion/README.md](../../../tools/motion/README.md),
  [tools/rig/README.md](../../../tools/rig/README.md).

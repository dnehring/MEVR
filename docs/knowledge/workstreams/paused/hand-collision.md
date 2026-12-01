---
type: Report
title: "Hand collision (research/104, trilogy-plan T62)"
description: "Hand collision against the drawn model and the world (research/104, trilogy-plan T62): what landed, what is open, how to resume."
tags: [paused-work, hands, collision, vrik]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# Hand collision (research/104, trilogy-plan T62)

- Session: Hand collision / research/104 session (local_id not shown to this session; ask the coordinator); Written: 2026-11-30

## Goal

The owner: "Right now my hand can go through any object and it breaks immersion. Ideally my hands would not collide with objects or also people. Right now the skeleton will block hands but the model itself is typically larger than the skeleton. This is true for things like NPC features like beasts, glutes, krogan in general, etc." Later: "With human female I found the hand would go through their breasts". Q1: "Be like half life alex. Ideally conform to the surface like a real hand would behave" (the hand stays on the surface however far the controller goes, and conforms to it).

## State

All work is committed on `main` (the shared checkout), nothing pushed (the owner pushes), no worktree, nothing uncommitted from this work. Landing commits, oldest first:

- `7d9c02bb` research/104: the plan; T62 in docs/trilogy-plan.md.
- `3074a21c` research/104: the owner's answers (Alyx-like, conforming hand); section 5.1 and step 4.
- `8d824e12` Step 0: `mevr-rig contact` (census, actors, probe), `mevr-contact-bench`, the first table.
- `da38e893` Step 0.4b/0.5 and the first fitter (`tools/rig/ContactFit.cs`): trunk regions (bust, belly, back, glute, side), six poses, props by name, tier A.
- `b97de6b6` `contact fit-all`: one shapes file per game from a package cover; fitter self-test.
- `272d8248` MEVR Setup builds the shapes with the bodies (`src/install/Bodies.cpp` BuildContact, below-normal priority, warnings only).
- `0b958e5c` `src/core/ik/ContactShapes.hpp/.cpp`: reader (`MEVRCS01` v1) and placer, tested (`tests/ContactShapesTests.cpp`).
- `2be8b2ad` `game/HandContact`: a person's fitted shapes first (body, then head), bone capsules for a model without.
- `b20a7e74` Checked on ME2: placed shapes' world bounds, palms, MEVR bodies fitted too.
- `628f6466` fit-all: ships skipped, big creatures covered to their size; ME3 27 s (was 28 min).
- `a78087da` Each hand's reach line to the world (`FillWorld`, `PushOutOfWalls`, `freeWalls`, ArmIk shoulders): the empty hand stops at surfaces too.
- `32a7fd14` notes/headset-checklist.md: the 2026-11-30 hand contact entry.

Tiers: A = capsules fitted under each character mesh's skin (`contact-shapes.bin`); B = the game's PhysicsAsset bodies (not wired in the game); C = today's per-bone capsules. Installed: nothing deployed by this work to the owner's game; MEVR Setup builds the shapes file on the player's machine. A copy of ME2's file sits at `%LOCALAPPDATA%\MEVR\rig\LE2\contact-shapes.bin`; per-game fit outputs under `%LOCALAPPDATA%\MEVR\rig\contact\` and `...\fitall\` (game data, never committed).

## Verified

- Bench (`tools/contact-bench`, `run-table.py --poses`, `fit-bench.py`): at the 95th percentile the fitted shapes sink 1.8-2.2 cm into a human, asari, krogan or turian, against 5.8-20.5 cm for today's bone capsules; bust and glute regions are in the table (research/104 section 12).
- Offline tests: `ContactShapes` parse/find/bind/place, `HandContact` `WallsAlone` (`PushOutOfWalls`), Setup's contact command line/validity/recipe (`tests/InstallTests.cpp`). Builds: build-trilogy and build-mono at the landings.
- ME2 on the fake headset (sequel-run, replay with tracked hands, `mevr contact people`): Miranda's rigged MEVR body and Jacob use tier A; a palm held on Miranda touched 1.2 cm in (the bone capsules: spine 2.9 cm in, gun held off at an oversized head capsule). Stretches `hc62` and `hc62b`, restored hash-for-hash, lock released.
- World reach lines on ME2: walking into a spaceport door held the gun hand 89 cm back and the left hand's line met it; evidence is the mod log only (eye snapshots were black, the player pressed against the door).
- Fit times: ME1 8 s, ME2 80 s, ME3 27 s.

## Not verified / known problems

- No same-pose pair "through the bust" vs "stopped at the bust" exists; the owner's headset verdict is open (notes/headset-checklist.md, hand contact entry).
- ME1 and ME3 never run in the game with the shapes (e.g. krogan).
- Not built: patch cache (0.25 s) for world walls (flicker risk), the sweep line for a fast hand onto a table top (it may tunnel), feelers, approach line, perf measurement; step 4 (Proxy, `Conform`: palm turns flat to a surface, fingers stop and drape; settings and console).
- Tier B (PhysicsAsset bodies) has no reflection rows or wiring; models with no fitted record fall back to tier C.
- Scene people who are not pawns, and other drawn components (helmets, visors, armour), are not covered.
- Props the game gives no collision (P6 shapes for static meshes): about 1% of solid-looking props on ME1, about a fifth on ME2 and ME3 (blocking volumes may cover some); needs a run-time wall sweep first.

## To resume

1. Read `research/104-hand-collision.md` (sections 5.1, 11-14 and the build order), then T62 in `docs/trilogy-plan.md`, row G59 of `docs/trilogy-parity-ledger.md`, the hand contact entry in `notes/headset-checklist.md`, and `docs/systems/hands-and-body.md` (hand contact).
2. Read `src/core/ik/HandContact.hpp/.cpp`, `src/core/ik/ContactShapes.hpp/.cpp`, `src/game/HandContact.cpp` (`FillWorld`, `BodyOf`, the shapes verb), `src/engine/BonePose.cpp` (`ApplyContact`, `freeWalls`), `src/game/ArmIk.cpp` (shoulders and the `FillWorld` call).
3. After the owner's headset verdict, make a same-pose pair on ME2: sequel-run skill, `mevr contact people`, `[HandContact] shapes` toggles the file; check the palm at the bust and glute.
4. Next change, step 3 remainder: a patch cache for world walls (0.25 s), a sweep line for the fast hand, then measure frame time (perf-measurement skill).
5. Then step 4: the `Conform` proxy hand (palm flat to the surface, fingers stop and drape), ask the owner interaction questions as options first (memory rule), keep it a shared core plus per-game adapter.
6. Run the same checks on ME1 (fake-headset-run) and ME3 (sequel-run with `-Game LE3 -RendererPreview`, fixture `citadel-gameplay`). Then regenerate the ledger (`tools/parity-ledger.py --write`) and update T62 and research/104.
7. Setup regression: `tests/InstallTests.cpp`; fitter self-test `mevr-rig contact fit --selftest` (tools/rig/README.md).

## Waiting on the owner

- Headset: does a hand still pass through a woman's bust, a krogan or a wall? (checklist entry; yes/no and where).
- Q4, props the game gives no collision: (a) leave ME1 alone, (b) sweep walls on ME2/ME3 first, then build P6 shapes only if hands still pass through (my recommendation), (c) build P6 shapes for all three now.
- Go-ahead order: step 3 remainder (patch cache, sweep) before step 4 (the conforming hand), or jump to step 4 first?

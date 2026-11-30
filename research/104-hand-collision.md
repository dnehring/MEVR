<!-- SPDX-License-Identifier: MIT -->
# 104. Real hand collision: the model's surface and the world (a plan, 2026-11-30)

**The ask.** The owner, 2026-11-30: "I want to bring in real collision for hands in the trilogy. Right now my hand can go
through any object and it breaks immersion. ... Right now the skeleton will block hands but the model itself is typically
larger than the skeleton. This is true for things like NPC features like breasts, glutes, krogan in general." Read as: the
drawn hands must not pass through objects or people, and a person stops the hand at the surface of the model the player
sees, not at a guess around its bones.

**State: a plan. Nothing here is built.** Every number below marked [measure] or [verify] is unknown until its step runs.
This note is written so a later lane can build from it step by step (section 7).

## 1. What exists, and why it falls short

Research/73 (2026-11-18, the gun 2026-11-24) built hand contact on every game: `core/ik/HandContact` (the push-out, MIT,
unit-tested), `game/HandContact` (who is near, the gun's walls), `engine/BonePose` `ApplyContact` (the writer). The owner's
design from then stands: **the drawn hand stops and slides, the controller goes on, a buzz, nobody is pushed.**

| Gap | Cause (file) | What the player sees |
|---|---|---|
| The body is bigger than its colliders | `ik::hand_contact::RadiusMeters(Part)`: one adult human's radius per part (spine 13 cm, thigh 8.5 cm...), a capsule from joint to joint (`PartsFor`, `CapsuleOf`) | The hand sinks into a chest, glutes, a krogan's hump, armour, before it stops |
| Other rigs get fewer or no capsules | `Classify` knows ME1's human bone names; other rigs' names were never checked (research/73 section 3.2) | A hand through a turian, a krogan, a creature |
| Only the body mesh counts | `Fill` reads `player::Mesh(pawn)` alone; the head is a second component (`kBioPawnHeadMesh`), a helmet a third | The skull is a guessed 10 cm capsule; a helmet or a crest is nothing |
| Only pawns count | `Fill` walks `WorldInfo.PawnList` and keeps `BioPawn`s | People who are skeletal mesh or stunt actors (the sequels' scene extras) are air [verify how many, step 0.3] |
| The free hand ignores the world | Walls come from `FillGun` only: two traces for the hand that holds a gun | Either empty hand goes through walls, tables, crates, doors |
| A wall is an endless plane on the trace's line | `Wall{point, normal, palm, gunFrom}`, pushed back toward the trace's start | A controller far past a wall pulls the drawn hand toward the face (research/73 section 5.3.1, open) |
| The hand is one sphere | `Contact::handRadius` at the palm (4.5 cm) | Fingers and the forearm pass through what the palm stops at |
| Nothing was measured against a model | no tool | Nobody knows how far off the capsules are |

Facts the design rests on (each already in the repository):

- **The game keeps no CPU copy of a mesh's vertices** (tools/rig/README.md "What the tool edits": `RigidVertices` and
  `SoftVertices` are empty, only the GPU buffer). So the mod cannot read a model's surface from memory: the shape has to come
  from the game files.
- **A tool of ours already fits a body's surface from the player's own game files, on the player's machine**:
  `tools/rig/Colliders.cs` (spheres tangent under the skin, shrunk until no vertex is inside, carried by the vertex's
  heaviest bone), run by MEVR Setup as `payload\rig\mevr-rig.exe bodies` (docs/systems/installer-and-release.md), read by the
  game through `core/ik/BodySpheres` and placed as `hand_contact::Capsule`s. Built for the hair, on the neck, chest and
  shoulders of the female bodies only. It was made for this same fault (Miranda's shoulders 9 to 13 cm from their bones where
  the guessed capsule was 7).
- **A line trace and a box trace see different worlds** (research/23 section 10.8): a zero-extent line stops on what bullets
  hit (static meshes' triangles or simple hulls, a character's physics bodies at its posed bones); a box (an extent) stops on
  what the player's cylinder hits (blocking volumes, invisible walls, pawns' cylinders). A hand must stop on what is drawn,
  so **lines only**; research/81's D7 (b) proposed a box trace and is replaced by section 4 here.
- **Every character has authored physics bodies** (the `PhysicsAsset` its line check uses, research/23): per-rig volumes made
  by BioWare, krogan and creatures included, reachable at run time. Coarser than the model, far better than a human's radii
  on a krogan, and they need no file.
- `game/WorldTrace` (`Along`, a trace that begins inside a mesh is no hit) is the shared trace; `TraceWall` in
  `game/HandContact.cpp` holds the pass-over rule (pawns, the player's own things).

## 2. The rules this plan keeps

1. The owner's contact design (research/73): the drawn hand stops and slides, the controller, the aim, the holsters and the
   gestures follow the controller, a click and a hum, nobody is pushed.
2. One collision core. Everything a hand can touch becomes `hand_contact::Capsule`s (a sphere is a capsule with both ends
   alike) or walls, pushed out by the one `PushOutHeld`. The hair, the jiggle and the gun already read the same types; they
   get the better shapes for free.
3. One module for the three games (the ledger's G59 stays "shared"); per-game differences are data (the fitted file) and
   adapter names.
4. Game data stays on the player's machine: the fitted shapes are built there from their own files, never committed or
   shipped (as the bodies are).
5. Judged by numbers first (the bench of section 6), then the fake headset, then the owner's headset.
6. Hands push hair, they don't stop at it (the owner, 2026-11-19): hair meshes are never colliders.

## 3. People: the model's own surface

Three sources, best first; a person uses the best one it has, and `mevr contact people` says which.

### 3.1 Tier A: shapes fitted to every character mesh (the fix for the owner's complaint)

**The tool: `mevr-rig contact --game LEn [--game-root <folder>] [--out <folder>] [--name regex] [--threads n]`**, a new verb in
`tools/rig` (GPL-3.0 with the tool, Legendary Explorer's library).

1. Walk every package of the game and its DLC as `Census.cs` does; take every `SkeletalMesh` export that a character wears:
   8 bones or more, and not hair (the `HIR_` meshes and `kHairStandIns`' targets). Tell copies apart by the census's key (the
   name, LOD 0's vertex count, the hash of its positions); fit each distinct mesh once.
2. Per mesh, LOD 0: each vertex's carrier is its heaviest bone through the chunk's `BoneMap` (as `Colliders.Fit`), with two
   folds: finger bones to the hand, toe bones to the foot, face bones to the head (a fixed mitt, foot and skull: fewer
   shapes, and the hand's own fingers are another matter). A soft-tissue bone (ours: `Breast*`, the glutes') carries its own
   vertices as `Colliders.Fit` does, so the shape moves with the jiggle.
3. Fit spheres under the skin on **every** carrier, by `Colliders.Fit`'s rule made general (its `Reached` filter becomes a
   parameter, its radius cap a parameter per region: 2.5 to 7 cm today, up to about 12 cm for a torso or a krogan's hump
   [the bench decides]): tangent to the skin at a vertex, radius a share of its distance to the bone's axis, shrunk until no
   vertex of the mesh is inside, inner surfaces left out, largest first, a candidate kept only further than 0.6 of the
   smaller radius from those kept. **Property that matters: no shape is ever outside the model**, so a hand never stops in
   the air; the error is only how far it sinks between spheres (3 mm between two 7 cm spheres at that spacing).
4. Merge spheres on one bone that lie on a line with radii within 10% into one capsule (limbs become two or three capsules).
5. Write one file per game, `%LOCALAPPDATA%\MEVR\rig\<GAME>\contact-shapes.bin` (`mevr-contact-shapes` version 1): an index
   (mesh name, LOD 0 vertex count, bone count, offset), and per mesh its carrier bones' names and its shapes
   `{bone u16, a[3] f32, b[3] f32, radius f32}` **in the bone's own bind frame** (game units), so the game needs no bind step.
   `mevr-rig contact --dump <mesh>` prints one as JSON; `--preview <mesh>` renders the mesh with its shapes into
   `rig\previews\` (the tool already writes previews).
6. MEVR Setup runs it after `bodies` (same payload, same "a failed build only warns" rule). Its time on the three games is
   [measure] (the `bodies` verb takes 7 to 16 s; this one opens every package: expect a minute or two a game). Setup's repair
   reruns it; the file carries a stamp of the packages' sizes and times so the mod can log `contact shapes: stale` after a
   mesh mod was installed.

**The game side** (`game/HandContact`, core in a new `core/ik/ContactShapes`, MIT, unit-tested):

1. `ContactShapes::Open(path)` maps the file; `Find(meshName, vertexCountOrZero, boneCount)` returns a mesh's record.
2. `BodyOf(mesh)` (today's per-asset cache, dropped at a new world) first asks the file by the asset's name; on a hit it
   binds each shape's bone name to the live skeleton's index (`engine::skeleton::ReadRefSkeleton`). A bone missing or a bone
   count that differs: fall to tier B, one log line.
3. Each tick, for a person in range: for **every drawn skeletal mesh component of the pawn** (the body `player::Mesh`, the
   head `kBioPawnHeadMesh`, and the other attached components that are not hidden and not hair [verify per game how a helmet,
   a visor and ME2/ME3's armour pieces attach, step 2.2]), place its shapes from that component's `SpaceBases` and
   `LocalToWorld` (the actor's draw scale is in it, so a scaled krogan's shapes scale), into the request's component space as
   today.
4. **Cull before placing**: a bone's shapes only if the bone is within 1.2 m of the player's chest (an arm and a gun's reach);
   budget [measure, step 2.5]: 8 people near, at most 0.15 ms of the game thread a tick.
5. The request's `Contact::capsules` carries them as today; `ApplyContact`, the gun, the other hand and the haptics are
   untouched. `Part` gains `Body` (a fitted shape; the heartbeat names its bone instead of a part).

### 3.2 Tier B: the game's own physics bodies (no file needed)

For a mesh the file lacks (a mod's mesh, Setup's step skipped or failed, a rig the fitter refused): read the character's
`PhysicsAsset` once per asset through the reflection layer and use its bodies as shapes on their bones.

- Fields [verify, each a row in `engine/ReflectCheck`; a failed lookup stands tier B down with a log line]:
  `Engine.SkeletalMeshComponent.PhysicsAsset`, `Engine.PhysicsAsset.BodySetup` (an array of `RB_BodySetup`),
  `Engine.RB_BodySetup.BoneName`, `Engine.KMeshProps.AggGeom` with `SphereElems` (`TM`, `Radius`), `SphylElems` (`TM`,
  `Radius`, `Length`), `BoxElems` (`TM`, `X`, `Y`, `Z`), `ConvexElems` (its box).
- A sphere and a sphyl map exactly; a box becomes a capsule along its longest side with the mean of the other two halves as
  radius; a convex element a capsule in its box the same way.
- Step 0 measures how far these sit from the model per rig; they are expected to be loose on soft parts and good on bulk.

### 3.3 Tier C: today's capsules by bone name

Kept as the last resort (no file, no physics asset), unchanged.

### 3.4 People who are not pawns

The sequels stage many scene people as skeletal mesh actors and stunt actors, which `PawnList` never lists. Step 0.3 counts
them from the game files (the skill `game-data-census`). If they matter (expected: yes on ME2 and ME3 hubs), `Fill` adds them:
a scan of the object array for live `SkeletalMeshActor` subclasses whose component is drawn, once a second (as
`game/CollarCap` scans), then the same range, tiers and placing as a pawn.

## 4. The world: lines from the hand, kept as patches

**Each hand, with or without a gun, every tick it is driven first person.** The core is a new `ik::hand_contact::WorldFeel`
(per hand; MIT; unit-tested with a fake world of planes and boxes): it says which lines to trace this tick and turns the hits
into walls for `PushOutHeld`. `game/HandContact` traces them through `game/WorldTrace` (zero extent, actors on; `TraceWall`'s
pass-over loop moves there as `AlongPassing(tracer, from, to, pass)`).

1. **The lines** (at most 4 a hand a tick, 8 in all; the gun's two of today fold into them):
   - *Reach*: from the shoulder (the upper arm bone as drawn last frame, always inside the player's own space) to the wanted
     palm plus the hand's radius. Finds what stands between the body and the hand, and a hand that starts behind a thin wall.
   - *Sweep*: from where the palm was drawn last tick to where the controller wants it now, plus the radius (skipped under
     1 cm of travel). Stops tunnelling while the hand is tracked; this is the line that makes a table top solid from above.
   - *Feelers* (two a tick, taken in turn from six: the hand's own axes both ways, from the drawn palm, the radius plus 3 cm
     long): find the surface beside a hand that slides along one wall into another, and an edge the other lines pass.
   - With a gun in the hand: the bore's line from the wrist to the muzzle plus the gun's radius (today's second trace).
2. **Passed over**: pawns and scene people that have shapes of their own (they are section 3's), the player's own things
   (`Actor.Owner` the pawn), as today. A person with no shapes at all is *not* passed over: the line then stops on their
   physics body, better than nothing.
3. **A hit becomes a patch**: `Wall` gains `extent` (a disc of 12 cm around the hit; 0 keeps today's endless plane) and
   `actor`. A hand's patches live in a small cache (8 a hand): refreshed by any line that hits within 3 cm of its plane,
   dropped 0.25 s after the last refresh or once the wanted palm is 5 cm clear of it, dropped at once if its actor moves (a
   door, a lift: those are traced again every tick they are near).
4. **The push** is the smallest translation out of every patch whose disc the hand is over (and out of the people's shapes,
   as now), sliding; never back along the line toward the shoulder. That closes research/73 section 5.3.1 by design: a
   controller pushed far through a wall leaves the hand on the wall where it met it, sliding as the controller moves.
5. **A trace that begins inside something** answers its start and is no hit (`WorldTrace`'s rule). The reach line starts at
   the shoulder for that reason.
6. **Cost** [measure, step 3.4, `tools/perf-probe.ps1` and the skill `perf-measurement`]: research/73 ran 5,184 traces in
   2,592 ticks with no effect noticed; the budget is 8 lines a tick under 0.1 ms. If the script route costs more, the
   natives are known (`UWorld::SingleLineCheck`, research/23) and go through the skill `native-code`.

**What lines cannot see, said plainly:**

- A thing thinner than the gaps between the lines (a railing, a pole) can still be passed by the hand's flank.
- **A prop with no collision at all** (decoration the game never lets a bullet hit) does not exist for any trace. Step 0.4
  counts, from the game files, how much of what is drawn near the player in a sample of levels has no line collision. If
  that share is large, section 9's P6 (shapes for static meshes from the files, as for people) is the answer; it is a larger
  piece of work and waits for that number.

## 5. The hand itself

Today one 4.5 cm sphere at the palm, with the gun's capsule rigid on it. Generalised in `core/ik/HandContact`: `PushOutHeld`
takes a small rigid set (`Proxy`: spheres and capsules in the hand bone's frame) moved by one translation.

- **Palm** 4.5 cm (today's), **fingers** 3.2 cm at the middle finger's second joint as the fingers module poses it (so a
  fist is shorter than an open hand), and the **gun's capsule** on whichever hand holds it (research/89).
- The forearm is not in the proxy: the arm is solved after the hand, and a forearm contact that moves the hand reads as
  wrong more often than right. The elbow can still pass through things; noted, not planned.
- The hand's **rotation** is untouched in this plan (the hand does not turn to lie flat). That and fingers that curl onto a
  surface are section 9's options.

## 6. Measured before built: the bench

`mevr-contact-bench` (C++, links `core/ik`, as `mevr-hair-bench` does) reads a mesh probe the tool writes
(`mevr-rig contact --probe <package> <mesh> --out <file>`: LOD 0's positions, normals, weights, the skeleton, and the mesh's
physics asset's bodies; the player's game data, local only) and, for each tier's shapes, pushes the hand's sphere at every
surface vertex from 20 cm outside along the inward normal:

- **sink**: how far below the skin the sphere's surface is when it stops (the owner's complaint);
- **air**: how far above the skin it stops (a hand stopped short);
- mean, 95th percentile and worst, per region (head, chest, belly, pelvis, upper and lower limbs, hands, feet), in the bind
  pose and in six test poses the bench skins itself (each elbow and knee at 90 degrees, the shoulders raised, a bow).

Meshes of the first table (one of each, `--name`): a human male and female body in armour and in clothes, an asari, a
turian, a krogan, a salarian, a quarian, a volus, an elcor, a hanar, a geth, a husk, a varren, on each game that has them.

**Targets for tier A** (to be confirmed against the first table): air 0 by construction; sink 95th percentile 1 cm or less
in the bind pose and 2 cm or less in the test poses; worst 3 cm outside joints. Tier C's numbers on the same meshes are the
"before" the owner gets with the first report.

## 7. The build order

Each step is its own commit with its check. Steps 0, 1 and 3.1 to 3.2 need no game and can run as two lanes at once; the
game runs are one at a time (`run-lock.ps1`, the caps of `cap-game-runs`).

**Step 0. Measure what is there (offline).**
1. `mevr-rig contact --probe` and `mevr-contact-bench` (section 6) with tier C (today's `PartsFor` on the probe's skeleton)
   and tier B (the probe's physics bodies). *Check:* the table for the meshes above; the bench's own self-test on a made
   cylinder and sphere (sink and air 0 for an exact capsule).
2. Every skeleton's bone names from `mevr-rig census --name .` against `ik::hand_contact::Classify`: which rigs tier C misses.
3. Count scene people who are not pawns, per game (the skill `game-data-census`).
4. Count drawn static meshes without line collision in ten levels a game (the same skill).
   *Result:* section 6's table and these counts written into this note; the targets confirmed or changed.

**Step 1. The fitter.**
1. `Colliders.Fit` takes its bone filter and radius caps as parameters (the hair's call unchanged: its files byte for byte
   the same, checked on the three games' `colliders\`).
2. `tools/rig/Contact.cs`: the walk, the folds, the merge, the file, `--dump`, `--preview`. *Check:* the bench's tier A
   numbers meet the targets on the first table; the tool's self-test (README) fits a made cylinder into one capsule.
3. `tools/rig/README.md` "Contact shapes"; Setup's step (`install/Bodies`), tested on the fake game only
   (docs/systems/installer-and-release.md); the time a game written here.

**Step 2. People in the game.**
1. `core/ik/ContactShapes` (the file's reader, `Find`, placing) with tests (`tests/ContactShapesTests.cpp`: a file written
   by the test, a missing bone, a wrong bone count, culling).
2. `game/HandContact`: `BodyOf` by tiers; every drawn component of a pawn; `mevr contact people` and the snapshot name each
   person's tier, components and shape count.
3. Tier B's reflection rows and reader.
4. Scene people who are not pawns (if step 0.3 says so).
5. *Check on the fake headset, each game* (the skills `fake-headset-run`, `sequel-run`): a hand replay held into a squadmate
   at chest height and at the hip (`make-walk-recording.py --hands-at`), same pose with `mevr contact tier c` and `tier a`:
   the snapshot's `movedM` and the eye snapshot of the hand on the body; on ME2 next to Miranda and Grunt (the owner's two
   cases), on ME3 next to a krogan. Frame time by `perf-probe` with 8 people near.

**Step 3. The world.**
1. `WorldFeel` and `Wall::extent` in the core with tests (a table top from above, a wall met sideways, a corner, a door
   that moves away, a hand that starts behind a wall, the far-push case of research/73 section 5.3.1).
2. `world_trace::AlongPassing`; `FillGun` becomes `FillWorld` for both hands (the gun's line one of the lines).
3. `[HandContact] world` (1), `mevr contact world on|off|auto`; the heartbeat's lines, hits, patches per hand, the first
   actors met by name (as `LogWall`).
4. *Check on the fake headset:* ME1's locked door of research/73 section 5.3 with an empty hand, a hand lowered onto a table,
   a hand swept along a wall into a corner; nothing in open space is ever a wall (30 s walking with the hands out: zero
   patches); the cost.

**Step 4. The hand's proxy** (fingers with the palm, the gun in either hand through the same path), tests in
`tests/HandContactTests.cpp`, the same replays.

**Step 5. The headset.** Lines in `notes/headset-checklist.md` (people per race, walls, tables, the far push, the hum); the
owner's verdict once. `docs/systems/hands-and-body.md` "Hand contact", the ledger's G59, the plan's T62 and research/73's
[verify] list updated in the landing of each step.

## 8. Risks and [verify]

1. **Skinning at joints**: shapes ride one bone, the skin blends two. The bench's test poses measure it; if a bent elbow or
   a shoulder misses the target, vertices near a joint get shapes on both bones.
2. **The file against the mesh in memory**: a mod that replaces a mesh after Setup ran. Guarded by the bone count and names
   at bind time, then tier B; the stamp logs it.
3. **Which components a pawn draws** differs per game (ME1's head and hair; the sequels' helmets, visors, armour pieces):
   step 2.2 lists them from a running game before choosing.
4. **Stale poses** behind the player (research/73 section 3.3): unchanged; the shapes ride whatever `SpaceBases` holds.
5. **What a line hits**: trigger volumes and effects must not be walls (research/73 section 5.3.2's check, now for both
   hands and more lines); the first-actors log is the check.
6. **Combat**: a husk at arm's length stops the gun hand as a squadmate does. Kept (today's behaviour); the muzzle held
   inside an enemy's cylinder is research/73 section 5.3.4, still open.
7. **Setup's time and the file's size** [measure]: thousands of meshes; if the file passes about 50 MB, shapes are stored
   for LOD 0 of the distinct meshes pawns can wear only (by the census of who wears what).

## 9. The owner's decisions (recommendation first; nothing player-facing changes without a yes)

- **Q1. A controller pushed far past a surface.** (a) The hand stays on the surface however far the controller goes
  (recommended; Half-Life: Alyx's rule, and section 4's push makes it stable). (b) Past about 35 cm the drawn hand fades to
  an outline at the controller. (c) Past that distance it lets go and returns to the controller.
- **Q2. Your own body.** (a) Not in this work (recommended: the holsters and the vent are reached on the body, and the
  drawn hand hanging off the controller there would hurt them). (b) The torso and thighs stop your hands too, with the
  holsters' zones left open.
- **Q3. The hand turning.** (a) Position only (this plan). (b) Later: the hand turns to lie flat on what it presses, and the
  fingers curl onto it; a step of its own after this lands, with options then.
- **Q4. Props the game gives no collision** (if step 0.4's count is large): (a) leave them; (b) P6: shapes for static meshes
  from the game files, built by Setup as the people's are.
- **Q5. Setup's extra time** for the contact shapes (expected a minute or two a game [measure]): (a) always (recommended);
  (b) an option in Setup, tier B without it.

## 10. Rejected

- **A box (extent) trace for the hand** (research/81 D7 (b)): it stops on invisible blocking volumes and pawns' cylinders
  and passes what only bullets hit.
- **The depth buffer** (the per-eye depth the renderer has): only what faces the eye, a frame late, nothing behind the
  player or out of view.
- **The game's rigid-body scene** (PhysX queries): native per game, and its shapes are the same simple hulls the line
  check already reaches.
- **Reading vertices at run time**: the game keeps none on the CPU.
- **Bigger radii per race** typed by hand: the fault again one race later; the fitted file is the rule from the data.
- **A commit of the fitted shapes**: they are the game's models in another form; built on the player's machine.

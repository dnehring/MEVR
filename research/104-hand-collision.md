<!-- SPDX-License-Identifier: MIT -->
# 104. Real hand collision: the model's surface and the world (a plan, 2026-11-30)

**The ask.** The owner, 2026-11-30: "I want to bring in real collision for hands in the trilogy. Right now my hand can go
through any object and it breaks immersion. ... Right now the skeleton will block hands but the model itself is typically
larger than the skeleton. This is true for things like NPC features like breasts, glutes, krogan in general." Read as: the
drawn hands must not pass through objects or people, and a person stops the hand at the surface of the model the player
sees, not at a guess around its bones.

**State: a plan. Nothing here is built.** Every number below marked [measure] or [verify] is unknown until its step runs.
This note is written so a later lane can build from it step by step (section 7).

**The owner's answers, 2026-11-30** (section 9 has the questions): **Q1** "Be like Half-Life: Alyx. Ideally conform to the
surface like a real hand would behave": the drawn hand stays on the surface however far the controller goes, **and conforms**:
it turns to lie on what it touches and its fingers stop at, and lie along, the surface (section 5, which Q3 pulled in from
"later"). **Q2** the recommendation: your own body is not in this work. **Q3** is Q1's. **Q4** waits for step 0.4's counts.
**Q5** the recommendation: Setup always builds the shapes.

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

Three sources; a person uses tier A if the file has their mesh, else (step 0, section 11) **tier C if the rig gets a human's
full set of capsules from its bone names, tier B for any other rig** (the physics bodies are better than the capsules on
creatures and worse on humans), and `mevr contact people` says which.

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
   - *Approach* (the conforming hand, section 5.1): from the palm along its outward normal for 8 cm, so the hand can begin
     to turn flat before it lands.
   - With a gun in the hand: the bore's line from the wrist to the muzzle plus the gun's radius (today's second trace).
   - So at most five a hand (reach, sweep, approach, one feeler, the bore), nine in all with both hands; the budget below is
     what decides.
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

### 5.1 The conforming hand (the owner's Q1 and Q3: "like Half-Life: Alyx", "like a real hand would behave")

Alyx's hand is a physical thing that rests on what it meets: it does not sink, it lies flat on a table, its fingers don't
pass through a surface, and a loose hand drapes over a rounded edge. Three parts, one core (`ik::hand_contact::Conform`, MIT,
tested offline), all driven by the one probe the push-out already has (`Probe(point) -> {clearance, normal}` over the people's
shapes and the world's patches; no trace of its own):

1. **The palm turns flat.** The palm's outward normal `p` (the fingers module's `HandAxes::palm`, in the hand bone's frame,
   turned with the goal) is turned toward the surface (`-n`) about the palm's contact point, so the palm stays where the
   push-out put it.
   - *Weight* = a smoothstep of the palm's clearance `c` (1 at 1 cm or less, 0 at 6 cm or more) times an angle gate (full when
     `p` is within 70 degrees of `-n`, fading to 0 at 110: the back of a hand pushed at a wall stays a back of a hand: the
     knuckles meet it).
   - *Limits*: at most 50 degrees of turn (`turnMaxDeg`) and 6 rad/s (`turnRateRadS`), so a hand never snaps; the roll about the
     surface's normal is the controller's (the hand points where the controller points).
   - *Approach*: because the weight starts at 6 cm, the hand has begun to settle flat before it lands, which is what a hand
     does. The distance comes from an *approach line* (one more trace per hand, along `p` for 8 cm from the palm), so it works
     for a wall the push-out has not touched yet.
2. **The fingers stop at the surface** (after the arm is solved, in the fingers' writer: `engine/BonePose`, with the capsules
   and patches in the request). For each finger the joints are capsules (0.9 cm, the thumb's 1.0); the finger's curl is the
   largest value at or under the controller's that leaves every joint clear of the probe (six bisection steps on one scalar:
   a curl is monotone in how far the joints go in, which the tests assert). A fist closing on a table top stops at its
   knuckles; a hand pressed to a chest keeps its fingers on it.
3. **The fingers lie along it, and drape** (`drape`): with the palm within 3 cm of a surface, and the controller's grip under
   0.3 (an open hand), a finger whose tip floats within 3 cm of the surface is curled until the tip touches it, at most 0.4 of
   a full curl (`drapeMaxCurl`): an open hand rests on a table, a chest, a shoulder, an edge, with the fingers following the
   shape. Off the surface it eases back over 0.2 s. Never for the thumb unless its tip is the nearest.

Rules for all three:

- **A hand that holds a gun or a rung does not turn** (the aim and the grip follow the controller; the gun hand only stops and
  slides, the palm's turn would aim the shots), nor does a hand the support grip holds. The free hand's fingers still stop, and
  a hand in a scripted scene action (T54) follows the scene's rules, not this.
- The controller, the holsters, the gestures and the aim are untouched, as in research/73. The drawn hand's turn and fingers
  are drawn only.
- The haptics are unchanged (the click on contact, the hum while pressed); the press depth is the controller's depth past
  the surface, as now.
- Settings (appended once, `[HandContact]`): `conform` 1, `turnMaxDeg` 50, `turnRateRadS` 6, `fingerStop` 1, `drape` 1,
  `drapeMaxCurl` 0.4; console `mevr contact conform|fingers|drape on|off|auto`. Default on, by the owner's word; the numbers
  are [verify] in the headset.
- **What would look wrong, to watch for** (the checks of step 4): a palm that rocks as the controller wobbles at the edge of
  the 6 cm band (hysteresis: it turns in under 6 cm and lets go past 8); a hand turned oddly at a corner where two patches
  meet (the weighted mean of the two normals, never a jump); a finger bent backward by a surface behind it (the bisection
  only ever lowers a curl below the wanted one, except drape, which only raises up to its cap).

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

**Step 0. Measure what is there (offline). Done 2026-11-30; results in sections 11 and 11.1 (0.4b was done by mesh name, not by
size and bounds: the in-game wall sweep of step 3.4 settles the rest).**
1. `mevr-rig contact --probe` and `mevr-contact-bench` (section 6) with tier C (today's `PartsFor` on the probe's skeleton)
   and tier B (the probe's physics bodies). *Check:* the table for the meshes above; the bench's own self-test on a made
   cylinder and sphere (sink and air 0 for an exact capsule).
2. Every skeleton's bone names from `mevr-rig census --name .` against `ik::hand_contact::Classify`: which rigs tier C misses.
3. Count scene people who are not pawns, per game (the skill `game-data-census`).
4. Count drawn static meshes without line collision in ten levels a game (the same skill).
   4b. Weigh the prop count by mesh size and by what a level's playable bounds hold (the actors census gives only counts).
   5. The bench's six test poses (each elbow and knee at 90 degrees, the shoulders raised, a bow: skin the vertices by their
      weights, put the shapes on the posed bones), before step 1's targets are fixed.
   *Result:* section 6's table and these counts written into this note (section 11); the targets confirmed or changed.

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

**Step 4. The hand's proxy and the conforming hand** (section 5 and 5.1).
1. `Proxy` (palm, fingertip sphere, the gun on whichever hand holds it) in `PushOutHeld`; tests in `tests/HandContactTests.cpp`.
2. `ik::hand_contact::Conform` in `core/ik/HandContact` with tests: a palm 1 cm over a table plane ends flat to within 2
   degrees; a palm facing away from it does not turn; between 70 and 110 degrees the turn fades; the turn never passes
   `turnMaxDeg` or `turnRateRadS`; the weight eases in under 6 cm and out past 8 (hysteresis); two patches at a corner give the
   mean normal; a gun hand, a rung-held hand and a support-held hand never turn; a finger's stopped curl is the largest clear
   one and never above the wanted one; drape raises a curl only inside its band and only to its cap; all of it zero when
   `conform` is 0 (the hand then is exactly step 3's).
3. The writer: the palm's turn in `ApplyContact` (before `PoseArm`); the fingers' stop and drape in the fingers' stage, with
   the probe from the request; the approach line in `FillWorld`.
4. `[HandContact]` keys, console, heartbeat (per hand: turned degrees, fingers stopped, drape), snapshot fields.
5. *Check on the fake headset:* a hand replay lowered onto a table, pressed to a wall at 45 degrees, to a squadmate's chest,
   and swept along a wall past a corner: the eye snapshots show the hand flat, the fingers on the surface and nothing through
   it; the wrist and fingers' numbers in the snapshot; the same pose with `conform off` for comparison. The gun in the hand
   against the same wall: stops, does not turn, shots as drawn (as 2026-11-24).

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

## 9. The owner's decisions (asked and answered 2026-11-30; the block at the top has the answers)

- **Q1. A controller pushed far past a surface.** **Answered: (a)** the hand stays on the surface however far the controller
  goes, "like Half-Life: Alyx", and conforms to it (section 5.1). Not taken: (b) an outline at the controller past 35 cm; (c)
  letting go.
- **Q2. Your own body.** **Answered: (a)**, not in this work (the holsters and the vent are reached on the body).
- **Q3. The hand turning.** **Answered, in Q1's words: now**, not later (section 5.1).
- **Q4. Props the game gives no collision.** **Waits for step 0.4's counts**: (a) leave them; (b) P6, shapes for static
  meshes from the game files, built by Setup as the people's are.
- **Q5. Setup's extra time** for the contact shapes (a minute or two a game [measure]). **Answered: (a)**, always.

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

## 11. Step 0 results (lane HC0, 2026-11-30, offline)

**What ran.** `mevr-rig contact census` and `actors` on all three games (4,949, 6,543 and 7,947 packages, DLC included),
`mevr-rig contact probe` per mesh, `mevr-contact-bench` (tools/contact-bench; tools/rig/README.md "Contact shapes"). The bench
walks a 4.5 cm sphere in along the outward normal of about 3,000 sampled surface points of each rig's biggest body mesh, in the
bind pose, and compares the first touch of the mesh with the first touch of the tier's shapes. **Sink** is how far deeper than
the skin the hand went before the tier stopped it, **miss** is a walk the tier never stopped within 15 cm of the skin (the hand
passes through the body); both in cm, feet left out. The mesh is a point set (vertices, edge midpoints, triangle centres), so
differences under about 4 mm are noise. Tier A (the fitted shapes) does not exist yet, so it is not in the table; the first
numbers for it come with step 1. **Not yet done: the six test poses** (a bent elbow, a raised shoulder), so the table is
the stiff bind pose, which flatters every tier at the joints.

**The table** (ALL regions but feet; mean sink / 95th percentile sink / miss, cm and %; tier C = today's capsules by bone name,
tier B = the game's own physics bodies as the physics asset names them):

| rig (biggest body mesh) | tier C today | tier B physics |
|---|---|---|
| human female, ME1 / ME2 / ME3 | 0.6 / 4.0 / 0% · 1.1 / 5.5 / 0% · 1.1 / 5.8 / 0% | 0.5 / 7.5 · 0.8 / 6.8 · 2.6 / 8.5 |
| human male, ME1 / ME2 / ME3 | 1.8 / 6.2 / 0% · 2.6 / 9.5 / 1% · 4.0 / 12.2 / 2% | 1.7 / 8.8 · 4.5 / 12.8 · 4.3 / 12.8 |
| asari (ME2, ME3) | 1.1 / 11.8 · 0.8 / 7.2 | 1.7 / 9.2 · 1.6 / 7.2 |
| **krogan** (ME1, ME2, ME3) | **9.4 / 21.8 / 51%** · **9.5 / 22.2 / 51%** · **8.1 / 20.8 / 23%** | 4.8 / 15.0 / 7% · 4.1 / 15.0 / 4% · 5.7 / 18.0 / 8% |
| **elcor** (all three) | **13.2-13.7 / 19.5 / 65-66%** | 4.2-4.6 / 17.5-18.2 / 7-8% |
| **varren** (all three) | **6.4 / 19.2 / 63%** | 2.8-3.5 / 15-20 / 3% (ME3: 78%) |
| turian | 4.4-6.8 / 15.5-18.8 / 5-11% | 2.3-5.2 / 10-13.8 / 2-3% |
| geth | 1.0-4.4 / 6.8-16 / 3-12% | 2.1-2.9 / 9-14 / 1-21% |
| salarian, quarian, drell, husk, hanar | 0.5-2.5 / 5-14 / 0-13% | 0.3-2.3 / 4.5-14 / 0-4% |

**What it says.**

1. **Your report holds, and it is the non-human rigs.** A krogan's chest, hump and pelvis are 8 to 9.5 cm deep on average and
   half the walks at it never touch a capsule at all (51% on ME1 and ME2, 23% on ME3's rig); an elcor 13.5 cm and two thirds
   missed; a varren 6.4 cm and 63% missed. The human rigs are close on average (0.6 to 4 cm) but their worst fifth is 4 to
   12 cm: on the asari the breast region alone is 5.3 cm deep on average (95th 9.8 cm), the owner's case.
2. **The game's physics bodies (tier B) are not a better tier everywhere.** They roughly halve the non-human errors (krogan 9.4
   to 4.8) but are worse than today's capsules on human bodies (ME2 human male 2.6 to 4.5, ME3 human female 1.1 to 2.6): they
   are coarse boxes. The fallback order of section 3 changes: **tier C for a rig that gets a human's full set of capsules;
   tier B for any other rig** (and for any rig where C's set is short, below). Tier A replaces both once the file exists.
3. **The bone-name census** (a rig "short" has fewer than 3 spine, a neck, a head, 2 of each arm part, 2 thighs, 2 shins):
   ME1 14 of 34 skeletons (1,173 of 2,400 character meshes), ME2 21 of 56 (1,406 of 3,430), ME3 42 of 109 (1,714 of 4,827).
   Most are head-only meshes (4 spine capsules, nothing else: the heads are their own components, section 3.1) and vehicles;
   the real gaps are the creatures, which get no arms or legs at all: ME3's Atlas, swarmers, harvesters, brutes, scions and the
   large Reaper forms, ME1's Thresher Maw and Rachni, ME2's Reaper-built units, and the Citadel crowd rigs. So the human and
   humanoid rigs (the squad, almost every NPC) are covered by today's names; the creatures need tier A or B.
4. **People who are not pawns exist, mostly as scenery.** Placed SkeletalMeshActors wearing a character mesh (counts across
   level packages, DLC copies included, so only the proportions mean anything): ME1 730, ME2 2,083, ME3 1,136; on ME3 almost all
   in the Citadel's crowd and decoration packages (40 to 44 per package), on ME2 1,225 in gameplay levels. Whether any of them
   is reachable in a scene is the run-time check of step 2.4; the count says it cannot be dismissed on ME2 and ME3. The count
   of placed "pawns" in the same census is not trustworthy (a class name ending in Pawn includes archetype-like objects) and
   is left out.
5. **Props without line collision are a large share, not a rounding error** (placed StaticMeshComponents that say
   `CollideActors = false` outright, a lower bound because a component that never mentions it takes its class default, not read
   here): ME1 11%, ME2 26%, ME3 29% of all placed meshes; in the base game's gameplay levels (BioD) ME2 15% and ME3 37%, in the art
   levels (BioA, backgrounds and set dressing) 27 to 29%. `BlockZeroExtent = false` (a mesh bullets pass) is only 0.1 to 0.6%.
   This is not yet "how many of the props near the player": it counts every placed mesh including skyboxes, grass and far
   scenery. **Q4 stays open** with this number on the owner's table: the sequels' share is big enough that P6 (shapes for static
   meshes from the game files) is likely worth its cost, and the next measure (step 0.4b) weighs the count by a mesh's size and
   by what a level's playable bounds hold.

**Changes to the plan from step 0** (applied in sections 3 and 7 above by this note): the fallback order (point 2); the head
and the crowd/scene extras confirmed as part of step 2; a step 0.4b; a step 0.5, the bench's six test poses, before step 1's
targets are fixed (the stiff bind pose is the optimistic case).

**Open from step 0.** (a) ~~The six poses (0.5)~~ done, section 11.1. (b) Whether a krogan's CTHb mesh (ME3's, 123 bones with a
hump) and HVYb (ME1/ME2's) are both representative: the table took each game's biggest mesh. (c) The physics-asset matching is by
name tokens and bone subset; for a few rigs (ME3's human female picked an HVYa asset) it is a guess, so a tier B number for one
mesh is one data point. (d) The bench ran against the sphere only; the fingers' radius (section 5) is unmeasured.

### 11.1 The trunk regions, the six poses and the props by name (2026-11-30, later)

**The owner's report on the human female (2026-11-30): "the hand would go through their breasts, so that's a percentage that
needs to be considered".** The table's per-rig number hid it: a body's torso row averaged the chest with the back and the ribs.
The bench now labels each trunk point by where it is and which way it faces (`bust`: the front of the upper torso; `belly`;
`back`; `glute`: the back of the pelvis and the top of the thigh; `side`), from the body's own frame (pelvis to head, the toes'
direction), so the regions exist on every rig whatever its bone names. Today's capsules (tier C), sink mean / 95th / worst, cm:

| rig | bust | glutes |
|---|---|---|
| human female, ME3 (armour FBDd) | 1.4 / 5.8 / 6.8 | 3.7 / 5.2 / **18.0** |
| human female, ME2 (HMF_ARM_COL) | 1.5 / 5.5 / 10.0 | 4.3 / **17.8** / 18.0 |
| human male, ME3 | 5.9 / 13.0 / 21.2 | 5.6 / 9.8 / 15.5 |
| asari, ME3 / ME2 | 1.5 / 7.8 / **19.0** · 1.8 / 6.2 / 12.0 | 2.0 / 4.0 / 4.2 · **7.9 / 18.0 / 20.5** |
| turian | 8.9-11.7 / 16-19 / 25 | 2.4-6.1 / 5-8 / 11 |
| krogan | 10-15.7 / 19-21 / 22.5 | 11-19.6 / 20-29 / 33 |
| elcor | 18.5-20 / 24-28 | 13.5-14 / 19-20 |

A hand through a breast 5.8 cm at the 95th percentile (10 cm at worst on ME2's) means into a bust that is itself about 8 cm
deep: the owner's "through". The glutes are the other soft part (18 cm: the thigh capsule is a tube, the glute stands out
behind it). Both are the shape between the bones, which no capsule per bone gives.

**The six poses** (each elbow and knee at 90 degrees, both shoulders forward 90, a bow of 45 degrees; the mesh skinned by its
weights, the tiers' shapes on the posed bones): tier C's error moves by under 1 cm from the bind pose on every rig measured
(ME3 human female 1.1 to 1.1 mean, 5.8 to 6.2 95th; krogan 20.5 to 21.0; turian 18.8 to 19.0). **The joints are not the
problem; the coverage is.** The risk 1 of section 8 is closed for tier C; tier A is checked the same way below.

**Props, by name** (`contact actors` now also writes `propnames.csv`: every static mesh's name, its components, and how many
have collision off). The off ones, grouped by a name filter (solid = chair, table, wall, pillar, rail, door, window, terminal,
console, crate, seat...; decoration = sky, light, cable, pipe, glow, grass, rock, vent...; the rest unclassified):

| | components | collision off | solid-named, off | of them |
|---|---|---|---|---|
| ME1 | 100,741 | 14% | 1% (219 of 22,985) | `Volumetric_Sphere01` alone is 5,046 of the 14,341: a light effect |
| ME2 | 283,040 | 27% | 17% (16,975 of 102,425) | `Wall_30x11_A_01` 755 of 1,555, `Pillar_Large_1x4` 597 of 1,655, railings, windows, `Desk_VI_Cover` 206 of 206 |
| ME3 | 355,043 | 30% | 21% (21,903 of 105,857) | `Wards_RailingA_01` 517 of 546, `Wall_6x6` 514 of 804, `Shuttle_Interior_Seat` 496 of 950, window clasps and glass, `GUI_Terminal02_03_STATIC` 315 of 400, `Leg_Wall_D01` 452 of 454 |

Reading it: **ME1's props are fine** (almost all its collision-less meshes are volumetric light, decals, bridges and
background; 1% of the solid-looking ones). **ME2 and ME3 have walls, pillars, railings, windows, seats and terminals with no
collision**, a fifth of the solid-looking meshes. The level may block them another way (invisible BlockingVolumes under the
floors and walls; research/23 found zero-extent lines do stop on some of those), so the number is an upper bound on what a hand
passes through; the run-time check (step 3.4: a hand swept along every wall of Omega's and the Citadel's hubs on the fake
headset, each wall of a given mesh name counted by whether the hand stops) settles how much of it. **Q4's answer from the
numbers: ME1 (a) leave them; ME2 and ME3 (b) P6, shapes from the game files for the solid-named static meshes** (a second
pass after the people's: the same fitter, a mesh without bones). That is still the owner's call, with the check above first.

**Other games' poses** (LE1, LE2 tables, same method): the numbers match ME3's. ME2's asari glutes 7.9 / 18.0 / 20.5, ME2's human
female 4.3 / 17.8 (the Collector Miranda-like mesh), ME1's human female bust 0.6 / 7.0 / 12.8 and glutes fine, the krogan
HVYb 10 / 19 / 20 for the bust. The ME1 and ME2 human female meshes are not the ME3 mesh: three rigs, one story.

## 12. Step 1: the fitter (2026-11-30)

`tools/rig/ContactFit.cs`, `mevr-rig contact fit <package> <mesh> --out <folder>` (GPL-3.0 with the tool): writes
`<mesh>.shapes.json` (bone, two points in the bone's bind frame, a radius); the bench reads it next to the probe as tier A
(`--tier a|b|c|all`; `tools/contact-bench/fit-bench.py` fits and measures a game's rigs from the first table's list). It
replaces the plan's "Colliders.Fit takes parameters" (step 1.1): the hair's fit stays byte for byte as it was; the fitter is a
sibling that shares nothing with it but the idea. **How it works:**

1. **Carriers**: each vertex's heaviest bone through the chunk's bone map; fingers fold into the wrist, toes into the ankle,
   twist bones into their parent, everything under the head bone into the head; `Breast*`, `Glute*`, `Butt*` and `Belly*`
   bones carry their own vertices (a vertex they move by 40/255).
2. **The surface** is the bench's point cloud (vertices, edge midpoints, triangle centres, about 4 mm). Normals are the
   triangles', averaged over the vertices within 1.5 cm of the same carrier, turned to face away from the carrier's axis
   (the bone through the centroid of its vertices): a mesh's winding is not trustworthy per part.
3. **The medial ball.** At a vertex `v` with outward normal `n`, the largest sphere tangent to the skin there that holds no
   point of the mesh has radius `min over points u (|u-v| > 2.5 cm) of |d|^2 / (-2 n.d)`, `d = u - v`, capped at 14 cm: exact
   for a cylinder (the limb) and a sphere. So **a shape is never outside the model by construction**; the tangent point is
   the skin itself. The ball must belong to its carrier (60% of the points around it follow that bone, else it shrinks, still
   tangent) and its centre must be nearer the carrier's axis than the vertex is.
4. **Greedy cover**: the balls from a sample of the vertices (at most 6,000), largest first; a ball is kept when its vertex is
   not yet within `Cover` (1.5 cm) of a kept shape of the same carrier, and then covers its carrier's vertices within `Cover`
   of its surface. The remaining vertices (not sampled) get their own ball, on demand. A vertex with no ball of 1.5 cm or
   more (a lip, a fingertip) is left to its neighbours.
5. **Capsules**: balls of one carrier whose centres lie on a line, radii within 25%, merge into one capsule when it still
   holds no point of the mesh (a limb becomes a few capsules, a torso stays balls).

**Results** (ME3 meshes, bind pose; tier A with `Cover` 1.5; the sink in cm, mean / 95th percentile; feet and fingers aside):

| rig | shapes | tier A | tier C today | bust (95th / worst) A vs C | glutes (95th / worst) A vs C |
|---|---|---|---|---|---|
| human female (FBDd armour) | 509 | 0.4 / 1.8 | 1.1 / 5.8 | **1.5 / 2.8** vs 5.8 / 6.8 | **2.0 / 2.2** vs 5.2 / **18.0** |
| asari | 281 | 0.5 / 2.0 | 0.8 / 7.2 | 1.2 / 3.2 vs 7.8 / 19.0 | 2.8 / 3.0 vs 4.0 / 4.2 |
| krogan | 1,043 | 0.4 / 2.2 | **8.2 / 20.5, 22% missed** | 3.2 / 4.5 vs 21.0 / 22.5 | 1.0 / 5.8 vs 29.2 / 32.8 |
| turian | 875 | 0.4 / 1.8 | 6.7 / 18.8, 11% missed | 1.5 / 4.0 vs 19.2 / 19.8 | 1.5 / 3.0 vs 8.0 / 8.0 |

With `--cover 1.0` the same rigs reach a 95th percentile of 1.2 to 2.8 cm at 800 to 1,500 shapes; with `--cover 2.0` about 2.5
to 3.8 cm at 200 to 860. In the six poses tier A's 95th percentile goes from 1.5-2.2 (bind) to 2.0-2.8 (worst pose), so the
joints cost under 1 cm. **The plan's targets (95th percentile of 1 cm in the bind pose, 2 cm in the poses, worst 3 cm outside
joints) are met on the humans' busts and glutes and missed by 0.5 to 1 cm elsewhere**; the number of shapes is the lever
(1.0 cm cover). Nothing misses: 0% on every rig.

**Air.** The bench shows tier A stopping a walk early (air) on 5 to 13% of samples, 8 to 15 cm at the 95th percentile. Looked
at (`--debug-air`): every shape that stopped one is tangent to the mesh (its nearest mesh point is its radius away) and sits
inside the body; the walks are rays at finger vertices that pass over the palm's ball (the fingers fold into the hand: one
ball for a krogan's palm) and rays that cross another part's ball. Tier C shows the same on the same rigs (11 to 15 cm). It is
the folding, not a shape in the air; the number to judge is the sink. The fingertips of an NPC are not worth a shape per
finger; if the owner finds a hand stopped short of a krogan's fingers, the fix is shapes on the fingers (Minor() in the fitter).

**What a rig costs.** About 300 to 1,000 capsules a mesh; at 28 bytes each 8 to 30 KB; at 600 distinct character meshes a game
about 5 to 20 MB (the budget of section 8's 7 was 50). At run time a bone's shapes are tested only when the bone is within 1.2 m
of the chest, so a person near costs a few hundred capsule tests, about 0.1 ms for eight people [measure in step 2.5].

**Not yet built** (next in step 1): the binary file and `mevr-rig contact` for every character mesh of a game in one go (the
census's key: name, vertex count, position hash, so copies are fitted once); MEVR Setup's step; the self-test of the README
(a made cylinder fits one capsule).

## 13. Steps 1 and 2.1 to 2.2 done; the first run in a game (2026-11-30, lane HC0)

**Built and committed** (all unit-tested or checked on the real files):

- `tools/rig/ContactFit.cs`: `contact fit` (one mesh), `contact fit-all` (a game: every character mesh of a package list, plus the
  `MEVR_*.pcc` Setup built, into one file), `contact fit --selftest` (a made cylinder fits one capsule of radius 3.99, a sphere one
  shape of 7.87). `tools/rig/contact-packages.py` writes `contact-packages-LEn.txt`, a greedy cover of every distinct character
  mesh (69, 132, 189 packages: identifiers only, committed). Times: ME1 8 s (308 meshes, 3.3 MB), ME2 80 s (582 meshes with the
  MEVR bodies, 7.1 MB). **ME3 was 1,678 s** (709 meshes, 12.8 MB) until the `slow:` lines named the cause: not characters
  at all. `GethDred_World` (a dreadnought) alone took 1,337 s, then `RPR_BOS_NKDa_MDL` (a Reaper brute, 25k vertices, 9,593
  shapes, 133 s), Alliance ships, Sovereign, the Normandy's cinematic model. Fixed the same day: a mesh over 12 m across is not
  fitted, the coverage of a big creature scales with its size (1.5 cm of a 2.2 m body, up to 6 cm of a very large one), and a
  carrier with more than 1,200 balls skips the quadratic merge. **ME3 now 27 s** (793 meshes with the MEVR bodies, 8.3 MB;
  the humans', asari's and krogan's results unchanged: 509 and 1,043 shapes, the same errors).
- `src/install/Bodies.cpp` `BuildContact`: Setup runs it after the bodies, refits after every bodies rebuild (the new meshes),
  writes `rig\<GAME>\contact-shapes.bin` through a temp file, a failure only warns (docs/systems/installer-and-release.md).
- `core/ik/ContactShapes` (reader, `Find`, `Bind`, `Place`; `tests/ContactShapesTests.cpp`: the parser's refusals, the lookup,
  the binding, the placing with a pose, a scale and the cull) and `Part::Body`. `mevr-contact-bench --shapes-file` runs the real
  file through the same code: the same numbers as the JSON route.
- `game/HandContact`: tier A first for each person (their body and their head component), else tier C; `[HandContact] shapes`,
  `mevr contact shapes on|off|auto`; `mevr contact people` prints each person's tier, the world bounds of their placed capsules
  against their pawn, and each hand's palm in the world.

**The run on ME2** (fake headset, Save 4 at the spaceport, `sequel-run`'s stretch, restored with zero differences): the file
was read in 15 ms, 582 models. Two people near: Jacob (the game's body) and **Miranda in the owner's rigged `MEVR_Miranda` body**:
both tier A with their body and head components, 241 and 224 capsules in reach of the player. Her capsules span world x -1782 to
-1695, y 21200 to 21288, z -12003 to -11853 beside her pawn at (-1746, 21240, -11909): centred on her, a metre and a half of
height (the cull at 1.2 m keeps what a hand can reach). With her brought to a palm (`mevr hair bring miranda 0 0.98`) the right
palm reported "touching the body, 1.2 cm in"; the same pose with `shapes off` (bone capsules) touched the spine 2.9 cm in with the left
hand and held the gun off at a head capsule 5.5 cm in with the right: the old head capsule (10 cm radius) is bigger than her head.
`mevr contact people` is the check; no warnings or errors in the log.

**What the run did not show** (honest): the hands in a replay are not a person's chest at a chosen height, so there is no
same-pose pair of "through the bust" against "stopped at the bust" yet; the check of the plan (step 2.5) still wants a hand
replay laid on a chest and on a hip, and a krogan (ME3), and ME1. The palm's place in the world is now printed, so a replay
can be aimed at a place.

**Open.**

1. ~~The ME3 fit's time~~ done (27 s; above). ME1 8 s, ME2 80 s, ME3 27 s: well inside Q5's minute or two.
2. Tier B (the game's physics bodies) for a rig with no record: not wired; a model Setup could not fit keeps the bone
   capsules, which are wrong on creatures. Little loses while Setup's list covers every mesh the game and its DLC had.
3. Which components a pawn draws beyond the body and the head (helmets, visors, ME2 and ME3 armour pieces): the head component
   is read by `kBioPawnHeadMesh`; the rest is step 2.2's list from a running game.
4. Scene people who are not pawns (step 2.4), then the world lines and the conforming hand (steps 3 and 4).

## 14. Step 3, first part: the reach line of each hand (2026-11-30, lane HC0)

**Built** (the smallest part of section 4 that closes the owner's "my hand goes through any object" for the empty hand):
`ik::hand_contact::PushOutOfWalls` (the free palm pushed out of the walls that hold the palm; two passes for a corner; a plane
moved out by the hand's radius; unit-tested in `tests/HandContactTests.cpp` `WallsAlone`: a table top from 3 cm under, a palm
already clear, a wall that is not the palm's, a corner, a non-unit and a zero normal, a NaN, nothing to push out of),
`Request::contact.freeWalls` (the other hand's), the writer's left-hand path (`engine/BonePose` `ApplyContact`: after the people,
the walls; the part reads `Wall`), and `game/HandContact::FillWorld` (each hand's line from its shoulder as drawn through the
wanted wrist and the hand's radius and a palm's length past it, traced like the gun's `TraceWall`; a surface met is a `Wall` for
that hand; the gun hand with a gun in the request is `FillGun`'s as before; the gun hand without a gun is now covered). `[HandContact]
walls` and `mevr contact walls on|off|auto` govern it; `mevr contact people` prints "the world:" lines and the walls count.

**Run on ME2's fake headset** (the player walked forward 13 m at the spaceport into a door, hands held out): the left hand's
reach met `SFXDoor_0` 12.2 then 24.6 cm in (normal 0 1 0, toward the player), the gun hand's arm line was held against it for
seconds (89 cm in, the hand kept 89 cm out: the whole arm and gun drawn back at the body); with `walls off` the gun and its ammo
readout are out in front through the door. Cost: one reach line a hand a tick (2 traces a tick with a gun, +1 or 2 without).

**Not yet** (honest): the patch cache (a wall remembered 0.25 s so a hand sliding along it does not flicker as the line misses),
the sweep line (a table top from above at speed), the feelers and the approach line; the conforming hand (section 5.1: the palm
turning flat, the fingers stopping and draping) is step 4 and not started; no same-pose table-top check yet (the spaceport's
crates were not reached); the `mevr contact` console has no hand-aimed check for the world, only the log's first walls
(`LogWall`). Open: whether the reach line's end (the wrist plus the radius plus 6 cm) catches the flat of a hand held just over a
table; step 3.4's headset-free check is a recording that lowers a hand onto a table top.

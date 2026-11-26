<!-- SPDX-License-Identifier: MIT -->
# 73. Hand contact with other characters

The owner, 2026-11-18 (ME2 in the headset): "I want to have my hand collide with another NPC or companion ... build out the
basics of a collision system for all of the games so that I can't have my hand go through other characters." Asked how it
should behave, they chose: **the drawn hand stops at the person's body and slides along it while the controller goes on, with
a haptic pulse on contact; nobody is pushed** (the other choices were "also nudge them" and "buzz only"). Half-Life: Alyx and
Boneworks-lite games do the same for hands against the world.

Built 2026-11-18, every game, on by default (`[HandContact] on = 1`). Not yet seen in a game or the headset ([verify] below).
Since 2026-11-24 the gun in the hand stops at people and walls too, and the free hand at the gun (section 5).

## 1. What it does

- Each mod tick in which arm IK drives the hands first person (`game/ArmIk` `Drive`, `targets.anchor == View`), the people
  near the player become capsules: every other visible `BioPawn` (`Engine.WorldInfo.PawnList`, `Engine.Pawn.NextPawn`,
  `Engine.Actor.bHidden`; the walk stops at the first dead entry, as `LivePawns` does) within `[HandContact] rangeM` (2.5 m)
  of Shepard's `Location`, nearest first, at most `maxPeople` (8). Squadmates, NPCs and enemies alike; corpses too (a body is
  solid). The player's own pawn and vehicles (not BioPawns) are left out.
- A person's capsules come from their own skeleton (`engine::skeleton::ReadRefSkeleton`, cached per mesh asset and dropped at
  a new world) by bone name (`ik::hand_contact::PartsFor`, rig-agnostic tokens through `ik::NameTokens`): the spine segments
  (radius 13 cm), the neck (6 cm) and the skull above the head bone (10 cm, 12 cm long), each collar to its shoulder (7 cm),
  upper arms (6 cm), forearms (5 cm), the hands past the wrist (4.5 cm, 9 cm long), thighs (8.5 cm) and shins (6 cm).
  Fingers, the face, props, IK and camera helpers, twist bones and the root are never colliders; a twist bone between two
  joints is passed over to its parent. ME1's human rig (and ME2's, the same: research/le2-vrik.md) gives 12 parts a side
  (tests/HandContactTests.cpp). Each tick their `SpaceBases` go to the world through their `LocalToWorld` and into arm IK's
  request in its component space (`engine::bone_pose::Request::contact`).
- The writer (`engine/BonePose` `ApplyContact`, between the gun kick and `PoseArm`, after the body scale's unscale of goals and
  capsules alike) pushes each hand's final goal out of them: a sphere of `handRadiusM` (4.5 cm) at the palm (halfway from
  the hand bone to the middle finger's knuckle as the animation holds the hand, turned with the goal's rotation; the wrist when
  the fingers module has no bones), out along the line from the nearest capsule axis, four passes for capsules that overlap
  (`ik::hand_contact::PushOut`). A hand pushed past a capsule's axis keeps the side it came from (the point it was pushed to
  last call), so pushing a hand through someone's chest leaves it on the chest's front instead of popping out of their back.
  A left hand the support grip holds on the gun moves by as much as the right (the gun is one thing).
- The controller is untouched: the aim ray, the shots, the holsters and every gesture still follow it. Only the drawn hand
  (and the gun in it) stops.
- The hand that touches buzzes (`game/HandContact` `Tick`, after holsters' tick, with the host's `hapticPulseHz`,
  `hapticContinuous`): a 25 ms click at 180 Hz on contact, then a 90 Hz hum while pressed, from 0.15 to 0.6 of full as the
  controller goes in up to two hand radii (`ik::hand_contact::PressAmplitude`), stopped on release.

## 2. Settings, logs, tools

- `[HandContact]` in `ASI\<GAME>MEVR.ini`, appended once with comments: `on` (1), `handRadiusM` (0.045), `rangeM` (2.5),
  `maxPeople` (8), `haptic` (1). Re-read once a second.
- Log `hand contact:` (the settings, and every heartbeat: who's near, capsules, each hand's touches, deepest and how far the
  hand was held off, at which part).
- Snapshot `"mod"."handContact"` (status, people, capsules, each hand's touching, depthM, movedM, part).
- Console `mevr contact [on|off|auto|people]` on all three games (`people`: each nearby pawn's parts and capsules, and each
  hand's contact now).

## 3. Not done, [verify]

1. **Nothing run in a game yet.** First check on the fake headset: a hand replay (`tools/make-walk-recording.py --hands view`)
   standing next to a squadmate, `mevr contact people` lists them with 12+ capsules a side, and a snapshot with a hand pushed
   into them shows `mod.handContact.hands[*].touching` and the drawn wrist off its controller by `movedM`.
2. **Other rigs' bone names** (turians, krogan, asari, salarians, geth, the Collectors, ME3's reapers' troops): only ME1's
   human names are tested. A rig whose names the tokens miss gets fewer (or no) capsules: `mevr contact people` shows it.
   Radii are an adult human's; a krogan's hump and an elcor are far bigger.
3. **Stale poses**: a person whose mesh hasn't been posed lately (off screen) keeps last frame's bones. Near the player they
   are on screen, but a person just behind the player may lag.
4. **Hands against the player's own body, and against the world** (walls, crates): the gun hand stops at walls since
   2026-11-24 (section 5); the free hand against walls and either hand against the player's own body are still not done.
5. **Who's in reach**: Shepard's `Location` within 2.5 m; a very tall or long pawn (the Thresher Maw, the Mako) is out of scope.
6. **Headset**: whether the hand stopping feels right (sliding along a body, no snap), whether the hum is too strong, and
   whether holding the gun into someone looks wrong. (Until section 5 only the palm stopped, and the gun with it; the barrel
   itself went through people. The shots always followed the drawn gun: game/weapon takes only the kick back out.)

## 5. The gun in the hand (2026-11-24)

The owner, 2026-11-24, on "something closer to real collisions when it comes to guns not passing through hands or passing
through NPCs", "very much leaning into Half-Life Alyx based systems", then "Let's move forward with your recommendations":
the gun stops at people and walls, the free hand stops at the gun, and the shots come from the gun as drawn. Built
2026-11-24 on every game, on by default with hand contact; unit-tested, **not yet run in a game** ([verify] below).

### 5.1 What it does

- **The gun is a capsule on the hand** (`ik::hand_contact::GunOnHand`): the bore line from the point beside the right hand
  bone (the bore's closest point to the wrist) to the muzzle, from game/weapon's grip (`weapon::Grip::barrel`, `muzzle`, in the
  hand bone's axes, unscaled) times the drawn hand bone's scale, `[HandContact] gunRadiusM` thick (2.5 cm). The stock behind
  the hand is not part of it (it rests on the player's shoulder).
- **The palm and the gun are one rigid thing** (`ik::hand_contact::PushOutHeld`): one translation moves both out of every
  person's capsules (the palm sphere as before; the gun by the closest points between its axis and the capsule's,
  `ClosestBetweenSegments`) and out of the walls, sliding along them, six passes. A barrel pushed past someone's arm keeps the
  side it came from (the last call's placed palm and gun, `Held`), as the hand does. A left hand the support grip holds moves
  with it.
- **Walls come from two traces a tick** (game/HandContact `FillGun`, `TraceWall`: `Engine.Actor.Trace` on the player's pawn,
  `bTraceActors` true so crates and doors count): the arm's line from the right upper arm bone (as drawn last frame) to the
  wrist goal, then, if that one is clear, the gun's line from the wrist to the muzzle plus the gun's radius. A pawn the line
  meets is passed over (people are the capsules), and so are the player's own things (`Actor.Owner` the pawn: the held and
  holstered weapons): the trace goes on 2 units past it, three tries at most. A trace that began inside something answers its
  start (research/79 section 6.4) and gives no wall. A hit is a `Wall`: the plane through the hit with its normal (turned
  toward the trace's start), and what the trace showed beyond it: the arm's wall holds off the palm and the whole gun
  (`palm = true`, `gunFrom = 0`); the gun's wall holds off the gun from the hit on (`gunFrom` = the hit projected on the bore,
  0..1). So a gun pointed down into a table lifts as far as its muzzle went in, and the hand beside the table is never lifted
  to the table's plane (tests/HandContactTests.cpp `GunPush`).
- **The free left hand stops at the gun** (`[HandContact] otherHand`): its palm is pushed out of the people and the gun's
  capsule (`Part::Gun`), from the gun's final place, so it rests on the barrel instead of passing through it. Not while the
  support grip holds it or blends it out (`Support::blend` > 0); after that the gun's hold-off comes back over 0.25 s
  (`kOtherHandEaseS`), so a hand let go on the foregrip doesn't jump 7 cm in a frame.
- **The shots come from the drawn gun.** game/hand_aim's barrel path reads `weapon::Current()`, the drawn muzzle with only the
  kick taken out (`bone_pose::WrittenGunKicks` pivots on the written hand, so a contact move stays in), and the sight line
  converges from it: a gun stopped at a wall or a body shoots from where it is drawn. Nothing changed for that.
- **Order in the writer** (`engine/BonePose` `ApplyContact`, after the support grip, the sight shift and the gun kick, before
  `PoseArm`): the right hand and its gun first, then the left hand against the people and the gun as it ended up.
- **Haptics:** the hand whose palm or gun touches buzzes as before (a click on contact, a hum while pressed); the left hand
  buzzes on the gun too.

### 5.2 Settings, logs, tools

- `[HandContact]` (appended once, the block now lists them): `gun` 1, `walls` 1, `otherHand` 1, `gunRadiusM` 0.025. A file
  with the section already gets the defaults without the lines.
- Console: `mevr contact gun|walls|otherhand on|off|auto` (until auto or a reload); `mevr contact` shows the gun's state,
  each hand's touch ("its gun at the wall"), and the writer's capsules, walls and whether the gun was on the hand's goal.
- Log: the settings line names the gun's parts; the heartbeat adds per hand how many touches were the gun's and at a wall
  (and the left hand's on the gun), and for the gun: ticks, traces, walls on the arm's line and the gun's, traces that began
  inside, pawns and own things passed over; the first six walls met are named (`hand contact: the gun met <actor> ...`).
- Snapshot `"mod"."handContact"`: `gun` (on, walls, otherHand, radiusM, inRequest, traces, wallsFound, status), `writer`
  (capsules, walls, gun), and each hand's `byGun`.

### 5.3 [verify]

1. **In a game: the wall, seen on ME1's fake headset (2026-11-24,** session `2026-11-24_23-49-07-gunwall`, the Citadel save before
   the Lower Markets' locked door): the pistol drawn, the hands held 0.50 m ahead (`make-walk-recording.py --hands-at
   0.09,0.10,0.50 --grip`, `--plan stand:3,forward:3,stand:60`) and Shepard walked into the door: `the gun: on: a wall in the
   gun's way (1 traces)` (the arm's line met the door), `right hand: its gun at the wall (51.4 cm in, the hand kept 51.4 cm out)`;
   the snapshot's right wrist 0.58 m off its controller, out of view, the left at its controller. In the 30 s before, with
   nothing in reach, 5,184 traces in 2,592 ticks found no wall and passed nothing over. **Open (the headset's):** a controller
   that far past a wall pulls the drawn hand back to the face; whether past some distance the gun should rather stay with the
   hand (a limit on the hold-off) is the owner's call. **Still not seen:** the gun against a person (nobody was within 2.5 m)
   and the free hand on the gun.
2. **What the traces hit**: the first-walls log names the actors; check that nothing of the player's own (the held gun, a
   holstered one, the omni-tool's effects) or a trigger volume is taken for a wall. A false wall shows as the gun pushed with
   nothing in front of it.
3. **Thin things**: a railing or a pole the bore's line misses by a centimetre isn't seen (the trace has no thickness): the
   barrel's side can still pass into its edge. A thick wall seen at a glancing angle is right.
4. **Point-blank shots**: the muzzle held at an enemy's body stays out of the body's capsules but inside its collision
   cylinder; whether the game's shot trace from there registers the hit is [verify] (it was no better before).
5. **Headset**: whether a gun that stops at a wall while the hand goes on reads as solid or as lag, and whether the left hand
   resting on the barrel gets in the way of reaching for the foregrip.

### 5.4 Next (the owner said "move forward with your recommendations": this order)

- **Done 2026-11-24: research/89** (the owner: "flip the squad powers and mirror them"; the pass is "both hands on the gun, let
  go with the gun hand", since the support grip's zone covers the handle). What was planned:
- **Either hand holds the gun, switchable** (a large step): the geometry is on the unmerged branch `left-hand-mode`
  (research/61: the gun hung on `Prop01` under the right wrist is mirrored into the left hand in the gun's plane of symmetry,
  `core/ik/HandMirror`; the holster slots, fingers and omni-tool mirrored; a left-hand calibration), 1,608 commits behind main,
  so its design and core files are re-ported, not rebased. The difference: the branch is a fixed setting that swaps everything,
  sticks included; switching mid-fight moves the gun hand's roles (fire, aim, sights, kick, the support grip on the other
  hand) while the sticks and face buttons stay where they are; either grip draws at any slot; the free hand takes the gun by
  its grip and the other lets go. **Open, the owner's:** what the left trigger, X (the power wheel), the biotics' focus and B's
  arc do while the left hand holds the gun ("the free hand casts" moves them to the free hand; or the powers stay on the left).
- **The gun as a prop** (toss, flip, catch, drop; on top of the above): our own flight (the release velocity from
  `core/ik/Throwing`'s history and the controller's turn, gravity, traces for bounces and rest), `Prop01` written to the flying
  gun (the gun is culled by its own padded box, game/ArmIk), an assisted catch by either grip within about 10 cm, the game's
  weapon left drawn (nothing fires while it flies; switches and holsters bring it back; a cinematic or a level change puts it in
  its holster); a dropped gun lies where it fell and goes back to its holster after a few seconds or 2 m away. Built 2026-11-25 and removed
  2026-11-26 on the owner's word (research/89 section 9).

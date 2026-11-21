<!-- SPDX-License-Identifier: MIT -->
# 79. Stepping legs: planted feet that step, an option for the walking legs

The owner, 2026-11-21 (research/76 Q1, held the same day): while the pawn moves, Shepard's legs below the hips play the game's
locomotion cycle, kept on purpose. **Build procedural stepping legs as an option to compare in the headset**: the feet stay
planted and step when the body has moved far enough from them, each foot lifting and landing at its new spot, the timing from
how the player (the stick or real steps) moves the body, not from an animation.

Lane STEP1, 2026-11-21. This note is the implementation guide: what we took from RenIK (section 2), the core as built (section 3),
how it sits on our skeleton (section 4), the switch and the tools (section 5), the checks (section 6), what is left (section 7).

**In one paragraph:** `[Body] baseMovingLegs = steps` (all three games; the default stays `animation`) makes the base pose's legs
(research/76 section 9) the legs while moving too, and places each foot by leg IK: `core/ik/Stepping` (pure, unit-tested,
ported from RenIK's foot placement, MIT) keeps each foot planted where it landed and runs a gait loop whose cadence comes from the
body's ground speed; `game/BodyBase` feeds it the drawn hips each tick and traces the floor under each landing; `engine/BonePose`'s
`Leg::steps` puts the ankle over that spot with the foot turned and pitched. Console `mevr body base legs steps|animation|base`,
`mevr body base steps [reset]`.

## 1. Prior art searched

| Source | Licence | What it is | Taken |
|---|---|---|---|
| **RenIK** (MMMaellon, `github.com/MMMaellon/renik`, C++ Godot module, read at `064158b3`) | MIT | a full-body VR IK with procedural foot placement: `renik_placement.cpp` (later `renik.cpp`) | the design (section 2), through the port below |
| **RenIK in GDScript** (Lyuma / V-Sekai, `github.com/V-Sekai/renik`, branch `gdscript`, read at `9d6cbc9c`) | MIT | the maintained port: `renik_placement.gd` (the placement and step logic, 1,185 lines), `renik_placement_gait.gd` (the gait parameters: forward, backward, sideways) | the code read line by line; section 2 cites its functions |
| Meta's "Dead and Buried" write-up | (an article, no code) | planted footsteps, a step only past a threshold, the stepping foot never crossing the other, a ray from the current footstep to the next | the no-crossing rule (section 3.4) |
| Final IK (commercial), AvatarPoser / AGRoL (neural) | not usable / out of scope | | nothing |

The clones are read-only, in `reference/renik-gd` and `reference/renik-cpp` (gitignored); recreate with
`git clone --depth 1 -b gdscript https://github.com/V-Sekai/renik.git reference/renik-gd` and
`git clone --depth 1 https://github.com/MMMaellon/renik.git reference/renik-cpp`.

## 2. RenIK's foot placement, as read

All in `renik_placement.gd` unless named.

### 2.1 Inputs and the ground

- `update_placement(delta)` each physics tick: the head's transform (`head_target_spatial` or the head bone), then
  `foot_place(...)`.
- `foot_place`: three ray casts. Each foot's ray starts a bit below and in front of the head (`startOffset`, from
  `center_of_balance_position` 0.5 of the spine) at that hip's offset, and ends `(spine + leg + floor_offset) * (1 +
  raycast_allowance)` below the head: **the ground under each hip**. A third ray from above the head detects lying down.
  The hits are moved up by `floor_offset` (0.05) of the leg's length. Those positions are the "ground" each foot would stand
  on now (`p_ground_pos` below).
- The head's velocity: `(head - prevHead) / delta`, its part along each ground's plane (`vector_rejection` by the normal).

### 2.2 The walk states and the step trigger

`foot_place_raycasts`, step 1, "figure out what state we're in": `FALLING` (no ray hit), `LAYING`, `STANDING`, `STEPPING`,
`BACKSTEPPING`, `STRAFING`, each with a `*_TRANSITION` state counted down by `walk_transition_progress`. A **standing** body
starts stepping (`step_direction`) when any of these holds:

1. a foot's ground velocity is above `effective_min_threshold` (`min_threshold` 0.025 scaled by the legs over `step_pace`);
2. the feet are not balanced (`is_balanced`: both on the same side of the centre: **the feet crossed**);
3. a foot is farther than `balance_threshold` (0.03, squared and times the leg length: about 0.16 m) from the ground under its hip;
4. a foot's ground changed (another collider);
5. a foot turned more than `rotation_threshold` (45 degrees) from the head's facing, or tilted that much off its ground.

`step_direction` picks the gait: strafing if the velocity is within `strafe_angle_limit` (30 degrees) of sideways, back-stepping
if it points backward, else stepping; entering one calls `initialize_loop`. A stepping body goes back to standing once both feet's
velocities are under the threshold and both feet are within the balance distance of their grounds.

### 2.3 The gait loop

- `initialize_loop`: the loop's progress set so that the foot more out of balance (or the one behind the velocity) begins.
- `loop`: one progress for both feet, `step_progress`, advanced each tick by the **stride speed** `log(1 + step_pace * |v| /
  leg)` clamped to `[min_threshold, max_threshold]` (0.025..0.05 a tick) times a gait's speed scalars; the right foot runs at
  `step_progress + 0.5`. `loop_scaling` (0 walking .. 1 at the top speed) is eased by the gait's `scaling_ease` (0.85-0.9).
- `get_loop_state`: each foot's cycle in six parts, **ground in, lift, apex in, apex out, drop, ground out**. The durations are
  `base + scalar * loop_scaling`, and the ground parts shrink to 0 as `loop_scaling` reaches 1 ("At high speeds the durations
  of parts 1 and 6 will be 0 which makes the loop an uninterrupted loop of bezier curves").
- `loop_foot`: the ground parts **stick the foot where it landed** (`stand_foot`, in its ground's frame: a moving platform
  carries it); the air parts are cubic curves between the lifted, apex and dropped feet, "Parts 5 and 2 have vertical tangents,
  2 and 3 have horizontal tangents"; the lift's height `head_distance * lift_vertical + vertical_scaling * lift_vertical_scalar`
  grows with speed; the foot lands at the ground under the hip (`grounded_foot`, `p_ground_pos`) plus a drop forward
  (`drop_horizontal_scalar`).
- The tip-toe (`tip_toe_distance_scalar`, `tip_toe_speed_scalar`, at most `tip_toe_angle_max` 60 degrees): the heel rises as the
  foot lags behind the hip and with speed; the lift, apex and drop each have an angle (`lift_angle` 90 degrees forward, `drop_angle`
  -22.5: the heel strike).
- Gaits (`renik_placement_gait.gd`, `set_default_gaits`): forward, backward and sideways sets of all of the above.

### 2.4 What RenIK does not do

- Its timing is per physics tick (the stride speed is a fraction of the loop a tick), so it depends on the physics rate.
- Its cadence is not a stride model: `log(1 + 0.015 v / L)` clamps to 0.025 a tick for any walk (about 1.5 loops a second at
  60 Hz, three steps a second, 0.47 m steps at 1.4 m/s).
- The landing is the ground under the hip at that moment: at a steady walk the stance foot is ahead of the hip only by the drop.
- Crossing is only a reason for standing feet to step (`is_balanced`); nothing stops a stepping foot from landing across the other.

## 3. The core: `core/ik/Stepping` (MIT, RenIK's copyright lines and notice kept)

`src/core/ik/Stepping.{hpp,cpp}`, tests `tests/SteppingTests.cpp` (`RunSteppingTests` in `mevr-tests`; `MEVR_STEPPING_REPORT=1`
prints the measures). World space, UE3's axes (x forward at yaw 0, y right, z up), lengths in world units; the settings are in
metres times `unitsPerMeter`.

### 3.1 The interface

- `Stepper::Step(Inputs)` each tick: `body` (the point on the floor under the hips' middle, its z the floor there), `yaw` (the
  body's facing), `rest[2]` (each foot's place standing, in the body's frame: under each hip), `legLength`, `floor` (a function:
  the floor under a point, or nullopt), `reset`.
- `Output`: per foot `at` (the sole's point, lifted while in the air), `yaw`, `pitch` (+ toe down), `raise` (how far the pitch lifts
  the ankle: the toe-off pivots about the toe, the heel strike about the heel), `phase` (planted or swing), the swing's `from`, `to`
  and progress; the `mode` (standing or stepping), the eased `speed`, the `cadence`, the swing's share, step counts per foot, resets.
- `StepLegGoal(pose, parents, leg, sole, footForward, pitch, raise, body)`: the leg's two-bone goal in the pose's space (the writer's
  component space): the ankle over the sole by its height over the lowest bone below it in this pose, the foot turned and pitched,
  the knee bending toward the foot.

### 3.2 Ported from RenIK

| RenIK | Ours |
|---|---|
| standing / stepping states with transitions | `Mode::Standing`, `Mode::Stepping`; stepping above `startMps` (0.30 m/s, eased speed), standing below `stopMps` (0.15) |
| a standing foot's reasons to step (2.2: 1, 2, 3, 5) | standing: one foot at a time steps back under its hip when it is farther than `balanceM` (0.16 m) from there, turned more than `turnDeg` (40) from the body, or across the other (`minWidthM`); the speed reason is the switch to stepping |
| `initialize_loop` | the first foot: the one farther from where it should land; a tie, the foot on the side the body moves to |
| one loop progress, the right foot half a cycle behind | `phase_`: the left lifts at whole cycles, the right at halves |
| ground parts stick the foot, air parts curve | planted: never moves; swing: `SwingAlong` (smoothstep along the line) and `SwingHeight` (a sine arch: vertical tangents at lift-off and touch-down) |
| ground time shrinking with `loop_scaling` | the swing's share of a foot's cycle from `swingWalk` 0.38 (up to `walkMps` 1.5) to `swingRun` 0.65 (from `runMps` 4.0): a run has both feet in the air for a moment |
| `scaling_ease` | the body's velocity eased at `speedEase` (10 a second) |
| lift height growing with speed | `liftM` 0.05 + `liftPerStep` 0.06 x the step's length, at most `liftMaxM` 0.20 |
| tip-toe and the drop angle | the toe-off: heel up in the last 0.12 s of the stance and early in the swing, `toeOffDeg` 20 scaled by the step (0.6 m: all of it); the heel strike: toe up `heelStrikeDeg` 8 late in the swing |

### 3.3 Changed (ours)

- **Seconds and metres**, not per-tick fractions: the loop advances `cadence / 2` cycles a second (a foot's cycle is two steps).
- **A stride model** (`StrideAt`): a step's length `stepBaseM + stepPerMps * speed` (0.30 + 0.28 v m, at most 1.5 m) for a 0.9 m
  leg, scaled by the leg; the cadence is speed over that, 1.0 to 4.5 steps a second. 1.4 m/s: 0.69 m steps, 2.03 a second (a
  person's walk); 6 m/s: 1.5 m steps, 4.0 a second.
- **The landing is predicted**: where the hip will be when the foot lands plus half the stance's travel (`v * stance / 2`), so a
  foot is under its hip at mid-stance (RenIK lands it under the hip); recomputed every tick of the swing (the body may turn or
  change speed), and the swing's time follows the loop as the speed changes (a foot lifted at a slow start keeps up).
- **Keeping up**: a planted foot left half again as far behind as the loop leaves one (or the balance distance) lifts at once if
  the other is on the ground or past half its swing (or it is near the leg's reach), and the loop takes its time from it; a planted
  foot past `maxLagM` (1.1 m) from the body puts both feet back under the hips (counted as a reset; never seen in the walks).
- **Never crossing** (Dead and Buried's rule): a foot's landing stays at least `minWidthM` (0.10 m) across from both where the
  other foot is and, if it is in the air, where it lands, in the body's frame. Sideways walking becomes a step-together gait.
- **Settling**: after a standing step, for `settleS` (0.8 s) the other foot follows past `settleM` (0.06 m) or `settleTurnDeg` (12):
  a real step brings both feet, a turn on the spot shuffles both.
- **A teleport** (the body more than `teleportM`, 1.5 m, in one tick) or a reset puts both feet under the hips.
- The floor: each landing's spot asks `floor` (the game traces it), and the planted foot keeps that height.

### 3.4 The tests (all pass)

| test | what | measured (`MEVR_STEPPING_REPORT=1`) |
|---|---|---|
| `TestWalk` 1.4 m/s | regular, alternating steps at the stride's cadence after a second; no planted foot moves; never crossed; no reset | a step every 0.494 s (expected 0.494, spread 0.006 s) |
| `TestWalk` 0.6, 3, 6 m/s | the same at a slow walk, a jog and a full run | 0.780 s, 0.380 s, 0.250 s; the planted feet within 81 units of the body at 6 m/s |
| `TestStandStill` | a still player's 1 cm head jitter: no step in 10 s | 0 steps |
| `TestStop` | a walk then standing: settled under the hips, no step after | within 6.5 units of rest |
| `TestRealStep` | the head 0.3 m to the right in 0.5 s: one step a foot, the right first; an 8 cm move: none | 1 + 1, right first; 0 |
| `TestTurnOnTheSpot` | a full turn at 90 degrees a second: both feet shuffle round, never crossing, each foot within 13 degrees of the body at the end | 13 steps (7 + 6) |
| `TestNoCrossing` | strafes at 1.2 and 2.5 m/s both ways, a diagonal and a backward walk with slow turns | 0 crossings, 0 slides |
| `TestFloor` | a walk up a 20-unit step: every planted foot on the floor under it; no floor: the body's | exact |
| `TestTeleport`, `TestSwingLifts`, `TestLegGoal` | the reset; the swing's height (5-25 units), never under the floor, the toe-off; the leg goal's height, turn and pitch | |

The walks ramp to their speed in 0.1 s, as the game's linear walk does (research/38 "Linear walking"); an instant 0 to 6 m/s left
the second foot over a metre behind.

## 4. How it sits on our skeleton

The order in `engine/BonePose`'s writer (research/76 section 9.2): the animated pose sampled, **the base pose** (`[Body] basePose`,
on by default: each grouped bone's transform in its parent's frame from the still standing frame; with `MovingLegs::Steps` the
legs' weight is 1, so the hips and legs are the base's while moving too, Root's rotation the base's, the base's lowest bone put on
the animated pose's floor), the torso (the body turned and slid under the view, lifted or lowered to the head with `crouchBody`),
the arms, then **the legs**: `Leg::steps` takes each leg's goal from `ik::stepping::StepLegGoal` and solves it with `ik::PoseArm`
on the leg chain (`ik::FindLegChain`: hip, knee, ankle), carrying the foot's bones (the toes) rigidly. Then the fingers and the
body's scale.

- **The goals' frame.** The mod computes the feet in the world in its tick and sends them in component space through this
  tick's `worldToComponent`; the next pose update writes them before the game moves the actor (the same contract as every arm
  goal, `GoalFrame`). They are in the drawn (scaled) world: the writer unscales `ankle` and `stepRaise` with the other goals.
- **The body the stepper follows** is the drawn hips' middle from the last write's `SpaceBases` (one tick old), on the floor
  traced under it; its facing is across the drawn hips (forward = right x up). So the stepper follows what the body follower
  did: the stick's walk (the pawn), the player's real steps (the slide under the view, up to `bodyMoveMaxM`), a turn of the body
  by what the spine can't take.
- **Rest**: each foot under its hip (the hips' half-width to each side). **Leg length**: the drawn hip to knee to ankle.
- **The foot's sole and the ankle's height**: the stepper's point is on the floor; `StepLegGoal` puts the ankle above it by the
  ankle's height over the lowest bone of its subtree in this pose (the base's foot standing flat), plus the pitch's raise.
- **Floor lock and body scale**: the floor is traced (`Engine.Actor.Trace` from the pawn, world and actors, pawns refused; a
  cache by 4-unit cells for a second: 1-3 traces a step), so the feet land on the floor where it is, whatever floor lock does
  to the view; the body scale is in the drawn hips and the drawn leg length.
- **What it replaces**: `Leg::planted` (standing still, `steadyIdle`, and the crouch's legs) when steps are on, since steps keep
  the feet planted standing still too. **What it leaves alone**: a held scene's `Leg::stand` (research/76 section 8.2: the legs
  stand under the player in scenes; the stepper waits). With the base off, or before the base is learned, no steps.
- **ME1, ME2, ME3**: one path (`game/ArmIk` calls `body_base::FillSteps` after the base is filled, on every game). The setting
  off by default means no change on any game.

## 5. The switch, the console, the logs

- `[Body] baseMovingLegs = animation | base | steps` in `%LOCALAPPDATA%\MEVR\settings.ini` (default `animation`; off by default,
  the owner's comparison); read every 2 s.
- Console (every game): `mevr body base legs steps|animation|base` (for the session, over the file: the console's flag; the old
  way, a settings time in the future, wrapped in the unsigned age test and the file's value came back within 2 s),
  `mevr body base steps` (the stepper's state as JSON), `mevr body base steps reset`, `mevr body base status` (its `steps` block).
- Logs: `body base: the legs step ([Body] baseMovingLegs = steps, research/79): ...` once; the heartbeat `body base: steps:
  stepping (standing|stepping), N ticks, speed, cadence, steps since the last (left, right), resets, floor traces (hit, missed,
  cached)`. Snapshot `"mod"."bodyBase"."steps"`.
- `tools/make-walk-recording.py`'s `step` segment: the head (and the hands) moved `--step-right` (0.3) and `--step-forward` (0)
  metres, level, the stick still (`--plan stand:3,step:5 --ease 0.5`): a real step.

## 6. In the game

How to run it: an open stretch (`prep.ps1`, `launch.ps1`, `load.ps1`), then

```powershell
tools\le2-halcyon-run\steps.ps1 -Holder <you> -Game LE2|LE3 [-Modes animation,steps] [-Phases walk,run,step,turn,back] [-Tag x]
# ME1, from a tools\fake-headset-session.ps1 run script: & tools\le2-halcyon-run\steps.ps1 -Game LE1 -Session $Session
python tools\skeleton-audit.py --feet <the traces>          # the script prints it per trace into the folder's feet.txt
```

It holsters first (`mevr omni holster`: the base pose learns only holstered, and the steps need the base), then per mode the
same out-and-back walks with a camera trace each, snapshots looking down, `mevr body base steps` after each. A finer look:
`mevr body base steps trace 12` beside a walk writes every tick (the body's point, the mode, the cadence, each foot and the drop);
`stepsdbg`-style reading: each foot's landing ahead of the body along the motion and its lift-off behind it.

**Reading `--feet`:** a foot is "down" while its ankle is within 3 cm of its lowest height over the pawn's (the pawn follows the
floor); "one stance at most" is the farthest the ankle got in the world from where that stance began (a planted foot: near 0);
the lift-offs per second are the steps. A toe-off's first centimetres and a low settle step count as "down", so a few centimetres
there are the heel rising, not a slide.

### 6.1 ME2 (Freedom's Progress, Save 4; session `%LOCALAPPDATA%\MEVR\sessions\20261121-023012-982-LE2-step1-le2`)

Found on the way (both fixed, commit `ed0ab7af`):

1. **The straight legs.** The base pose's standing frame has straight legs (hip 104.6 units over the floor, the leg 93 plus the ankle
   11), so a foot planted ahead of or behind the hip was out of reach and the ankle slid with the hip: 6-13 cm per stance in the first
   walk. Now the writer brings the body down by `StepDrop` (at most 0.15 m): about 4 units standing, the full 14.6 at a walk's double
   support. The knees bend while walking; the view is untouched (the head bone is hidden, the arms are solved after).
2. **The crab.** ME2's explore pawn turns toward its motion when backing up, and the body follower's "legs keep the run" turned the
   hips with it: stepped feet faced 98 degrees off the motion. With steps, the torso's legs weight is 0: the hips face the body and a
   backward walk is a backpedal.

After them (`walk1`-style traces, `steps-trace-*.csv`): a walk at 164 u/s steps at 2.09-2.12 a second, each foot landing 46-59 units
ahead of the body along the motion and lifting 46-68 behind, alternating; standing again, both feet settle under the hips in one step
each. The planted ankle moves 0.0-0.2 units in the world between ticks (the trace rows above, 2026-11-21 02:46).

The side-by-side run (`s3-025020`, `feet.txt`; each pair animation / steps):

| phase | the pawn | `animation`: one stance at most | `steps`: one stance at most | lift-offs a second (left, right), steps |
|---|---|---|---|---|
| walk out and back (stick 0.5) | 169 u/s | 29 / 70 cm | 71 (one) / 7.5 cm | 0.71, 0.64 |
| run out and back (stick 1.0) | 400 u/s | 276 / 298 cm | 9.5 / 9.3 cm | 1.17, 0.92 |
| a real step 0.3 m to the right | 0 | 26 / 24 cm, no lift-off (the base's standing legs slid with the body) | 0.8 / 0.7 cm, **one lift-off each** | |
| the right stick's turn, 3 s | 0 | 48 / 31 cm, no lift-off | 8 / 6 cm, 4 lift-offs each (the shuffle) | |
| strafes right and left (stick 0.6) | 222 u/s | 130 / 86 cm | 10 / 22 cm | 0.82, 1.00 |

The game's cycle slides its feet along the ground at every speed here (the run's animation plays slower than the pawn moves on the
fake headset's pace); the steps keep them within centimetres while down. The left foot's 71 cm in the steps walk is one stance across
the turn-around between out and back (the foot's reset at the reversal is counted as one long stance), and the run's left foot rose
to 64 cm once (the same reversal, a foot reset while the drop was at its cap). Snapshots looking down while walking
(`2026-11-21_02-54-37-*` animation, `02-55-03-*` steps): the chest and both hands on the controllers fill the lower half at 60
degrees down, the legs aren't in the picture: the look of the legs is the headset's.

### 6.2 ME3 (the Citadel hub, `John_12_Vanguard_021024_46e6e39\Save_0090` after the docking officer's position 3; renderer preview; session `%LOCALAPPDATA%\MEVR\sessions\20261121-025554-007-LE3-step1-le3`, run `m3-025952`)

| phase | `animation`: one stance at most | `steps`: one stance at most | `steps`: the ankle's highest over the floor |
|---|---|---|---|
| walk out and back (167 u/s) | 116 / 92 cm | 13 / 5.2 cm | **68** / 25 cm |
| run out and back (400 u/s) | 183 / 149 cm | 5.4 / 4.5 cm | **68 / 71** cm |
| a real step 0.3 m | 23 / 23 cm, no lift-off | 0.7 / 0.8 cm, 2 lift-offs each | 6 / 19 cm |
| the stick's turn, 3 s | 50 / 41 cm, no lift-off | 0.8 / 3.0 cm | **70 / 63** cm |
| strafes (222 u/s) | 65 / 80 cm | 2.2 / 3.5 cm | **70** / 29 cm |

The planted feet hold on ME3 too, but **the drawn ankles rise up to 70 cm off the floor during turns, runs and strafes while the
stepper's feet are on the floor** (a steps trace of the turn, `steps-trace-2026-11-21_03-1*`: every planted foot at the floor's
height, swings peaking 10 units, the drop 0-14 units). So the leg is solved toward a goal that is far from where the stepper put the
foot: the leg straight toward it (the ankles up to 101 cm from the pelvis in the run). ME2's same phases kept the ankles within 18-30 cm
of the floor. Not found in this lane; the first suspects: the component's frame between the mod's tick and the pose (ME3's mesh may
turn against the pawn while it turns, so the tick's world-to-component no longer holds at the write), or the goals' step correction
(`GoalFrame`, ME3's `Camera` anchor moving in component space). Check: log the mesh's LocalToWorld at the tick and at the write, or
send the feet in world space and convert them in the writer with the write's own LocalToWorld.

### 6.3 ME1 (`tools/fake-headset-session.ps1 -BuildDir build-trilogy`, the career's quicksave; session `%LOCALAPPDATA%\MEVR\sessions\2026-11-21_03-04-41-step1-le1`, saves 28 unchanged)

| phase | `animation`: one stance at most | `steps`: one stance at most, lift-offs |
|---|---|---|
| walk out and back (167-197 u/s) | 114 / 65 cm | 1.9 / 24.5 cm (the right's across the turn-around), 5 + 7 |
| run out and back (400 u/s) | 78 / 64 cm | 30 / 16 cm, 6 + 6; **the left ankle up to 66 cm high once** (ME3's anomaly, rarer) |
| a real step 0.3 m | 23 / 27 cm, no lift-off | **one lift-off each** (the low 6 cm step's 30 cm counts as "down" at the 3 cm mark) |
| the stick's turn | 29 / 39 cm, no lift-off | 2.8 / 3.4 cm, 5 + 6 lift-offs (the shuffle) |

**ME1 unchanged by default:** with `[Body] baseMovingLegs` absent (`animation`), `FillSteps` returns before touching the request.
The LE1 mod objects against this lane's base build (2a57c752, non-debug sections, `.chks64` left out): 148 identical, 6 differ
(`ArmIk`, `BasePose`, `BodyBase`, `BonePose`: this lane's code; `Mod`: the Request's size through BonePose.hpp; `CameraProbe`: the
trace's world columns, a tool), `Stepping` new. Host objects: identical but the build stamps (`CrashBreadcrumbs`, `Halcyon`:
`__DATE__`/`__TIME__`; `Entry`, `MainMenuSettings`: the commit). ME1's regression set was not run: no default changes on any game.

### 6.4 Lane STEP2: the high ankles found, three causes fixed (2026-11-21)

**How it was found.** Section 6.2's turn trace (`steps-trace-2026-11-21_03-03-53`) and its camera trace (`...03-03-54-turnone`)
started a second apart; joined on their own clocks they showed the drawn ankle 45-80 units off the stepper's foot, which looked
like a frame mismatch. Joined on the drawn pelvis (the stepper's body is the drawn hips' middle, so the two must agree: the offset
that puts the pelvis on the body, 1.0 s here) the ankles sit on the stepper's feet within a few units, and **the stepper's feet
themselves were 60 units up**: the landing's `toZ` exactly 60.0 over the body's floor.

1. **The floor trace began inside something** (the 70 cm ankles). `game/BodyBase`'s `TraceFloor` traces from 60 units over the
   body's floor down to 120 under it; where that start is inside a mesh, `Engine.Actor.Trace` answers its own start. On the
   Citadel it was `BioA_CitHub_Afterlife...StaticMeshCollectionActor_623` (the log line `body base: steps: a floor trace at (x, y)
   began inside <actor>`, the first five a session), beside the docking area's spot: 24-39 traces a 5 s heartbeat while walking
   there. The landing took that height, the foot stayed planted 60 units up and the leg reached for it. Fixes: a hit at the trace's
   start is no floor (the body's instead; counted, `begun inside something` in the heartbeat), and in the core a floor more than
   `stepUpM` (0.35 m) above or `stepDownM` (0.45 m) below the body's floor is refused (`Output::floorsRefused`; test
   `TestFloorRefused`, which fails without the bound: planted at 60). ME1's one 66 cm ankle in a run is the same signature.
2. **One tick late.** The steps trace now carries each drawn ankle (the last write, from the previous tick's feet, in this
   tick's world), the toe-off's raise and the mesh's origin (`lRaise, lDrawnX..Z, rRaise, rDrawnX..Z, meshX..Z`), so the leg can be
   judged per tick without a second trace (`python tools/steps-audit.py --ticks <trace>`). On ME3 the planted ankles were drawn
   ahead along the motion by **exactly one tick's mesh move** (median 1.00 of it; 4.6 units at 400 u/s): the mod computes the goals
   in its tick and the next pose update writes them before the game moves the mesh in that frame (GoalFrame's contract), right for
   the arms (they ride with the body) and wrong for feet fixed in the world. `ik::stepping::InNextFrame` (test `TestNextFrame`) sends
   the feet through the frame the mesh moves to (the last tick's displacement and turn repeated; not past 0.5 m or 20 degrees in a
   tick); after it, 0.00.
3. **Out of the leg's reach.** Every ankle still over its floor was a tick with the body down its whole 15 cm (`StepDrop`'s cap)
   and the foot 50-113 units from under its hip: a run's stance (the foot lands (1 - swing share) of a step ahead and lifts as far
   behind: 49 units at 400 u/s on a 141-unit step) and a wall slide the pawn made sideways at 325 u/s (the step-together gait left
   the trailing foot 100 units out). The base's legs stand straight, so with the 15 cm drop a foot reaches about
   `sqrt((0.99 L)^2 - (L - 15 cm)^2)` across the floor: 48 units on ME3's 93-unit leg. `Inputs::reach` (game/BodyBase computes it
   from the drawn hips' height without this write's drop, the leg and the cap; heartbeat `the leg's reach N units`) shortens the
   stride so a stance stays within 0.9 of it (`WithinReach`: the cadence rises, at most 4.5 a second) and lifts a planted foot past it
   at once (`reachLifts`). Test `TestReach`: at 400 u/s forward and 325/222 u/s sideways no planted foot past the reach (52-86 units
   without it).
4. **The double lift-off on a real step** (section 6.2): one lift-off a foot in both of this lane's runs (`m3a`, `m3c`), the swing
   5.9 cm; not reproduced after the floor fix.

**ME3 after** (session `%LOCALAPPDATA%\MEVR\sessions\20261121-033131-269-LE3-step2-le3`, run `m3c-035434`; `steps-audit.py --folder`;
per tick, the drawn ankle against the stepper's foot a tick before; "over its floor" with the ankle's standing height and the toe-off's
raise taken out; units, about cm):

| phase | planted: across, p95 / max | along the motion (of a tick's mesh move) | planted: over its floor, p95 / max | swing: over the stepper's foot, max |
|---|---|---|---|---|
| walk (167 u/s) | 0.4-0.7 / 2.0 | 0.00 | 0.0 / 3.3-4.1 | 1.1-7.0 |
| run (400 u/s) | 0.9-1.3 / 5.3-6.7 | 0.00 | 1.8-2.4 / 10.5-13.7 | 8.7-11.2 |
| a real step 0.3 m | 0 / 0 | | 0 / 0 | 0 (one lift-off a foot) |
| the stick's turn | 0 / 1.3-1.5 | | 0 / 2.2-2.5 | 1.5 |
| strafes (222 u/s) | 0.4-1.5 / 4.4-6.5 | 0.00-0.18 | 0-4.7 / 4.3-13.0 | 4.2-8.9 |

Before (`m3b-034526`, the floor fixed only): walk over its floor max 13-15, run 21, swing 12-23, along 1.00. The stance never
slides by construction (the stepper's planted feet never move; the drawn ankle follows within the numbers above). `--feet`'s
"one stance at most" disagrees (24 cm at a walk) because its stance boundary is the ankle's height over the lowest seen, which the
hips' drop and the toe-off move: read the per-tick audit first.

**ME2 and ME1 after** (the same build; ME2: Freedom's Progress, Save 4, session `20261121-045124-829-LE2-step2-le2`, run
`m2a-045352`; ME1: the career's quicksave, session `2026-11-21_04-58-58-step2-le1`, run `le1s-050010`; saves 28 unchanged):

| phase | ME2 planted: across p95 / max; over its floor max; swing max | ME1 the same |
|---|---|---|
| walk | 0.4 / 2.0-2.3; 1.1-3.2; 0-3.2 | 0.1 / 0.2-0.7; 0-0.4; 0 |
| run | 1.1-1.9 / 5.9; 10.1-11.3; 9.0-9.7 | 0.1-0.2 / 2.7-2.9; 5.0-5.5; 4.6-6.5 |
| a real step | 0 (one lift-off a foot, 5.8-5.9 cm) | 0 |
| turn | 0.1-0.3 / 0.9-1.8; 1.5-3.0; 0 | 0 |
| strafes | 1.1-2.2 / 4.1-8.0; 9.3-13.2; 9.4-10.1 | 0-0.1 / 0.5-0.7; 0-1.0; 0 |

Along the motion 0.00 everywhere (the one-tick lag gone on both). ME1's run no longer lifts an ankle (STEP1's 66 cm once: the
same floor-trace signature, not seen again). Traces begun inside something on both, now refused: ME2 an `SFXDoor` at the spaceport
(`BioD_ProFre_100SpacePort...SFXDoor_0`, the run's turn-around by a door), ME1 a `BioInert` (`BIOA_ICE20_03A_DSG...BioInert_8`,
Noveria); on ME1 that is the run's old 66 cm ankle. The reach: 49 units on ME2 and ME3, 49-51 on ME1 (the same base legs and cap). `--feet`'s "one stance at most" still shows 10-54 cm on some phases (its stance
boundary, section 6): the per-tick audit is the measure.

**The legs in snapshots.** A look 85 degrees down with the hands at the sides (`steps.ps1`'s new `look` phase, `make-walk-recording.py
--hands sides`) and a 30 cm lean forward at 80 degrees (`2026-11-21_04-00-32-029-left.png`) both show the chest from above and the
floor past it, never the legs: the eyes are over the chest, and ME3's jacket hides everything under it. A first-person snapshot
can't show them on ME3; LE1's spectator camera (research/49, `mevr spectator`, a snapshot's `-spectator.png`) is the way on ME1;
the sequels have none. ME1 (run `le1v-050440`, `mevr spectator on`, `mevr spectator follow 0.9 2.0 0.2 0.6`, the look phase in both
modes): `2026-11-21_05-04-58-558-spectator.png` (animation) and `2026-11-21_05-05-25-684-spectator.png` (steps) show Shepard
walking toward the camera, the stepped stride (one knee forward, the hips down) to the knees; the feet are under the picture's
edge. Next time: `mevr spectator follow 0.6 3.2 -0.3 -0.3` (lower, farther, looking at the knees; the script is lane STEP2's
`le1-look.ps1` pattern: spectator on, then `steps.ps1 -Game LE1 -Session $Session -Phases look`).

## 7. Left

- **The run's last centimetres** (section 6.4): a planted ankle up to 10-14 units over its floor for a few ticks at a run and a
  strafe (p95 2-5): the reach is computed from the hips a tick old, and a foot landing near the reach's edge as the body speeds up
  is briefly past it. A reach share under 0.9, or the drop's cap scaling with speed, would take the rest.
- **The hips' facing from the thighs**: the stepper's yaw is across the drawn thighs, which on ME3's base stance sits about 12
  degrees off the torso's facing; the feet's rest places turn with it. Small; a facing learned with the base pose would remove it.
- **The hips' drop** (section 6.1): up to 15 cm at a walk's double support (straight base legs). Alternatives if the headset finds it
  too crouched: a shorter stride (`stepBaseM`/`stepPerMps`), the pelvis turning with the stepping leg (a person's pelvic rotation
  adds reach), or a slightly bent standing frame for the steps.
- **The snapshots don't show the legs**: at 60 degrees down the chest and the hands fill the picture (`--hands chest`); a look down
  at 80 degrees with the hands at the sides (no controllers: Q6's arms) would.
- **`--feet`'s stance boundary** counts the first 3 cm of a toe-off and a low settle step as "down", and a reversal's reset as one
  long stance: read the per-tick trace (`mevr body base steps trace`) before trusting one number.
- Not done: held scenes (the scene's standing legs take precedence; the stepper waits), seats, ladders, the Mako; the swing's
  ground clearance against steps and stairs (only the landing is traced).
- The owner's comparison in the headset (notes/headset-checklist.md section 2).

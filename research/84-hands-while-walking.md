<!-- SPDX-License-Identifier: MIT -->
# 84. The drawn hands stutter while walking: a tick's turn, measured and predicted

The owner, 2026-11-21: "When I'm walking and I have my hands just in front of me and I move my hands left to right, I get almost
like a type of, not ghosting, but like a little bit of stuttering on those hand movements." (The game wasn't named; ME1 first.)

Lane HAND1, 2026-11-21. This note is the implementation guide: the measuring tools (section 1), what ME1 showed (section 2), the
fix (section 3), its numbers (section 4), ME2 and ME3 (section 5), frame pacing (section 6), what is left (section 7).

**In one paragraph:** the mod computes the arms' goals in its tick in the mesh's component space, and the next frame's pose update
writes them before the game moves and turns the actor. The view follows the actor's move (its place hangs on the `Camera` bone)
but not its turn (its axes are the controller's), nor the mesh's own step-up easing under the floor-locked eye. So every tick the
pawn turns, each drawn wrist is off its controller by the arc of that tick's turn about the camera bone: **0.68 cm a degree**
(Shepard's wrist about 38 cm from it), a sawtooth on every change of the walk's direction (ME1 at 137 fps: p95 1.3-1.5 cm while
walking, up to 3.4 cm; at the headset's 72-90 fps or the half rates of research/22 the same turn rate is two to four times as much
a tick). Walking straight it is 0.00 cm, the base pose makes no difference. **The fix** (`ik::GoalsInNextFrame`, core/ik/GoalStep,
applied in game/ArmIk) repeats the last tick's motion, in proportion to the next tick's expected length, and sends each goal where
it will stand against the view in the frame the mesh is drawn in, and stops a turn where the pawn's `DesiredRotation` says it
ends: p95 0.03-0.07 cm on ME1 (137 fps), 0.13-0.54 on ME2 and 0.14-1.15 on ME3 (both about 91 fps) while walking, running and
strafing, against 1.3-1.5, 3.2-8.0 and 3.2-8.3 before; the first tick of a turn (unpredictable from the tick before) stays 1.2-2
cm on ME1 and 8-10.5 cm in the sequels' runs. `mevr armik next off` is the broken run. Section 5.1 has the table.

## 1. Measuring without a person

| Tool | What it does |
|---|---|
| `mevr armik trace <s> [label]` (game/HandsTrace, every game, inert until asked) | Every mod tick a CSV row in `%LOCALAPPDATA%\MEVR\hands-trace-<stamp>[-label].csv`: the tick (`t`, `dt`), the host view's and the controllers' sample counters, the writer's last GoalStep move (`stepUnits`, `stepCorrected`), `basePose`, the mesh's place and yaw, the view's head, and per hand (`l`, `r`): `Drawn` (the wrist the writer wrote into the frame just drawn, `SpaceBases` through the mesh's `LocalToWorld` as drawn, in the view's tracking space, metres), `Goal` (the goal arm IK computed for that frame, where the controller was, in the frame it was computed in), `Carried` (what the writer was given, carried by the mesh's move since: the goal as published after the fix), `Ctl` (the controller's wrist now). |
| `python tools/make-walk-recording.py out.mevrrec --plan ... --sweep HZ[:M]` | Both hands swept left and right together, a sine of the recording's time (default 0.30 m end to end). The replay samples it by display time, so the controllers are a smooth function of the frame shown. |
| `tools/le2-halcyon-run/hands.ps1` (ME1 from a `fake-headset-session.ps1` run script with `-Game LE1 -Session $Session`; ME2/ME3 in an open stretch with `-Holder`) | Modes `base` (the base pose on, the fix on), `nobase` (base off), `nonext` (base on, the fix off); phases `stand` (6 s), `walk` (stick 0.5 out and back), `run` (stick 1.0), `strafe` (0.6 right and left), `still` (the walk with the hands still), `turn` (the right stick's turn standing, then walking while turning), each with a hands trace and a camera trace, the hands at the chest swept at `-SweepHz` (1.5), 20 degrees down; `-Perf` a frame-timing capture through the first walk. Copies the traces into the session folder and writes `audit.txt`. |
| `python tools/hands-audit.py <traces> [--rows]` | Per trace, standing, moving and "a hitch" (a moving tick past 1.6 times the usual one, and the tick after it) apart, per hand in cm: `seen` = Drawn - Goal (what the pipeline adds to the controllers' own latency; 0 in a perfect pipeline), `frame` = Carried - Goal (the view moving otherwise than the mesh between the goals and the draw, after the fix's prediction), `writer` = Drawn - Carried (reach, a GoalStep correction, contact), `latency` = Ctl - Goal (one tick of the hand's own motion plus the arm-length reach scale: a constant 9.6 cm at the chest here), `jitter` = the change of `seen` from one tick to the next. `--rows` prints the right hand per tick. |

**Reading it:** a stutter is a `seen` error that comes and goes from tick to tick (a `jitter` near its size); a constant offset has
none. To tell a turn from anything else, join `frame` with the yaw change of the mesh per tick (`meshYaw`): the error divided by
the degrees turned that tick is constant (0.65-0.68 cm a degree on ME1) if it is the turn.

## 2. ME1, before (fake headset, the career's quicksave; sessions `%LOCALAPPDATA%\MEVR\sessions\2026-11-21_16-10-07-hand1-le1`)

The fake headset ran the game unthrottled at 137 fps (7.0-7.4 ms ticks; the null driver says 90 Hz and doesn't hold the frame).

| Phase | moving: `seen` p50 / p95 / max (cm) | what it is |
|---|---|---|
| stand (hands swept) | 0.00 / 0.00 / 0.00 | |
| walk, straight stretches | 0.00 / 0.00 / 0.09 | the view rides the mesh's move exactly |
| walk, out and back | 0.00 / 1.29 / 1.68 | the turn-around: 93 ticks turning, 0.68 cm a degree |
| run | 0.01 / 1.52 / 1.96 | the turn-around, and a step-up (below) |
| strafe | 0.00 / 1.36 / 3.29 | ME1's explore pawn turns to its motion: up to 5.2 degrees a tick |
| still (hands still, walking) | 0.00 / 1.32 / 3.44 | the same: the walk, not the hands |
| base off (walk, run) | 0.00 / 1.45-1.53 / 5.32-5.37 | the same cause; the base pose plays no part |

`writer` was 0.00 everywhere (the writer draws what it is given), and GoalStep never corrected (ME1's `Camera` bone doesn't move in
component space while walking: `stepUnits` 0). Per trace, the turning ticks against the others (`frame`, cm):

| trace | turning ticks | max while turning | max otherwise | cm per degree (median) | most degrees a tick |
|---|---|---|---|---|---|
| walk | 93 | 1.68 | 0.09 | 0.68 | 2.11 |
| run | 186 | 1.95 | 1.96 (a step-up) | 0.68 | 2.88 |
| strafe | 139 | 3.29 | 0.01 | 0.65 | 5.16 |
| still | 139 | 3.44 | 0.09 | 0.68 | 5.05 |

**The step-up:** in the run's turn-around the pawn stepped up 26 units at once; the floor-locked eye went with it in that tick
(`headZ`), the mesh was eased up over the next 30 ticks (UE3's step smoothing: `meshZ` +1.6, +1.2, +1.0 ... a tick); each tick the
hands rode that tick's easing, 1.96 cm decaying to 0.5 in the tracking space's vertical.

**Leads, judged:** (1) the hands a tick late: yes, but by the pawn's turn and the mesh's own moves, not by its walk (the view rides
the walk); (2) frame pacing: not measurable on the fake headset (section 6); (3) the base pose: no difference; (4) the goal's
smoothing: there is none; the controllers' samples: 2.6% of ticks re-used the last sample and 2.6% skipped one (the game's 137 fps
against the host's publications), a separate one-frame hold (section 7).

## 3. The fix: `ik::GoalsInNextFrame` (core/ik/GoalStep, game/ArmIk)

The model, repeating the last tick (the derivation is in the source):

1. The mesh: its axes turn by `T = R R0^-1` again (`R`, `R0`: the rotation of its `LocalToWorld` this tick and the last).
2. The view's head: its place in the mesh's component space, `hc = now^-1(h)`, moves by as much again (`dc = hc - before^-1(h0)`):
   zero for a view hung on the camera bone, the easing for a floor-locked eye over an eased mesh. So it is drawn at
   `next(hc + dc)` whatever the mesh does. Its axes turn by `Rv = V V0^-1` again (the right stick's turn).
3. A goal `g` (its world `w = h + p`) goes to `next(hc + dc) + Rv p`; in the next frame's component space that is the rigid map
   `g' = hc + dc + X (g - hc)` with `X = R^-1 T^-1 Rv R`, and rotations `q' = X q`. The mesh's own displacement drops out.
4. Each repeated motion (`T`, `Rv`, `dc`) is scaled by `ik::NextTickShare(dt, expected)`: the expected tick over the last one,
   clamped 0.25-4. `expected` is game/ArmIk's average of the ticks in which a hitch counts as twice the average (so the tick after
   a 30 ms hitch is predicted as an ordinary 9 ms one: repeating the hitch's 8.1-degree turn drew that frame 3.5 cm off, the first
   version of the fix).
5. No prediction (the goals as computed) past 60 units or 20 degrees a tick (a teleport, a cut, a snap turn), on a non-rigid
   frame, or without a last tick on the same mesh (any tick that doesn't reach the controllers' publish clears it).

Where (game/ArmIk `Drive`, just before the main `Publish`): only while the controllers drive first person in the view's frame
(`Source::Controllers`, `Anchor::View`); applied to each arm's `wrist` and `rotation` and to `Request::gunShift` (rotated). Not to the
torso goal, the support grip (it is in the right hand's frame) or hand contact's capsules. Console: `mevr armik next [on|off]`
(off is the broken run; the heartbeat's arm IK line counts the predicted and refused ticks). Log once: `arm IK: the hands' goals
go into the frame the mesh is drawn in`.

Tests (`tests/GoalStepTests.cpp`, `TestNextFrame`): a pawn walking and turning 5 degrees a tick under a view that doesn't (the
drawn hand more than 3 units off without, exact with), the view's own turn with and without the pawn's, a mesh eased 1.5 units a
tick under a standing view, a hitch (a 30 ms tick of 8.1 degrees before a 9 ms tick of 2.43: repeated, more than 2 units off;
shared, exact), the limits (a teleport, a 45-degree turn, a 45-degree view turn: none), standing still (the identity). They fail
without the function's prediction.

## 4. ME1, after (session `%LOCALAPPDATA%\MEVR\sessions\2026-11-21_16-34-39-hand1-le1-share`, run `hshare`, an idle machine)

Moving ticks, right hand, cm (`seen` p95 / max; `jitter` p95); the hitch ticks apart (10-17 a trace, all under 0.8 cm):

| Phase | fix on (`base`) | fix off (`nonext`) | fix on, base off (`nobase`) |
|---|---|---|---|
| walk | 0.03 / 1.46; 0.06 | 1.27 / 1.70; 0.06 | 0.05 / 1.35; 0.08 |
| run | 0.07 / 1.90; 0.11 | 1.52 / 1.73; 0.10 | 0.07 / 1.29; 0.10 |
| strafe | 0.05 / 1.31; 0.09 | 1.42 / 1.64; 0.09 | 0.05 / 1.21; 0.09 |
| still (hands still) | 0.05 / 1.33; 0.08 | 1.32 / 1.69; 0.06 | 0.04 / 1.36; 0.07 |
| turn (walking while turning) | 0.04 / 1.25; 0.09 | 1.31 / 1.62; 0.06 | 0.05 / 1.21; 0.09 |
| stand (hands swept) | 0.00 / 0.00 | 0.00 / 0.00 | 0.00 / 0.00 |

What is left (the max column) is the first tick of each turn: the pawn turns 2-3 degrees in a tick that the tick before gives no
hint of. The first run of the fix (`2026-11-21_16-26-33-hand1-le1-fix`, a build running beside it, ticks up to 63 ms) without the
tick share had p95 0.08-0.34 but hitch ticks up to 3.6 cm and jitter up to 7 cm: the reason for step 4.

`writer` 0.00 in every phase. The saves: 28 unchanged in every session (one autosave put back in the fix run).

**ME1 unchanged but for the fix, by its compiled code** (the LE1 mod and host objects of `build-trilogy` at this lane's head
against a build of main c67d013f from the same checkout, non-debug sections with `.chks64` and `.drectve` left out, the
relocations compared too): mod 179 identical; 10 differ, of them `ArmIk`, `BonePose` (the StepStats fields), `GoalStep` and
`ReflectCheck` (the DesiredRotation row) this lane's code, `BodyBase`, `CombatStance`, `GunKick`, `HandContact` and `Vent` with every
byte identical and only the relocations' symbol order moved (GoalStep.hpp, included through BonePose.hpp, declares more), `Mod`
its `__DATE__`/`__TIME__`; `HandsTrace` new. Host: 132 identical, 4 differ (`CrashBreadcrumbs`, `Halcyon`: the build's time;
`Entry`, `MainMenuSettings`: the commit). (A build from an exported copy of the source differs in 188 objects by the path-derived
precompiled header symbol and anonymous namespaces' names: compare from the same checkout.)

**ME1's regression set** (`tools/conversation-audit.ps1 -IgnoreSlot`, build-mono; sessions `2026-11-21_16-46-14-audit` with the
fix's first version and `...-audit` of 18:00 with the final one): both 16 scenes, 2 findings (`face-off-you`: Benezia 88-89
degrees, Udina 77 at the induction: the baseline's own), 3 "regressions" (`lav70_asariscientist_dlg` faces off the eyes 13 ->
21-22 degrees; `moment_CD_LAV70_06_Liara_Intro` Shepard's head from the eyes None -> 0.1 m; `sta30_girard_dlg` looks at his body
0 -> 1): the same three as lane NAS2's run of the batch before this one (research/76 section 9.8: people's faces and heads,
run-to-run variance, not the hands). The baseline is not rewritten.

## 5. ME2 and ME3

**ME3** (the Citadel's docking airlock, John_12's Save_0090 after the docking officer's position 3, renderer preview, the weapon
holstered with `mevr omni holster`; stretch `%LOCALAPPDATA%\MEVR\sessions\20261121-170653-083-LE3-hands`, run `hl3`; 91 fps,
10.9 ms ticks: about the headset's rate). Moving ticks, right hand, `seen` p95 / max cm, the fix (steps 1-5) against the broken run:

| Phase | fix on | fix off (`nonext`) |
|---|---|---|
| walk | 0.22 / 3.98 | 3.38 / 4.20 |
| run | 1.29 / 10.26 | 8.30 / 10.50 |
| strafe | 0.72 / 4.61 | 4.55 / 5.66 |
| still (hands still) | 0.36 / 3.90 | 3.21 / 4.12 |
| turn (walking while turning) | 0.16 / 3.34 | 3.40 / 3.97 |
| stand | 0.00 / 0.00 | 0.00 / 0.00 |

ME3's pawn turns at 600 degrees a second in a run (6.6 a tick at 91 fps): 8 cm off a tick without the fix. With it the steady turn
is left 0.5 cm off (0.07 cm a degree: what the camera bone's own 0.1-0.3 units of motion a tick adds), and what remains is the
turn's first tick (12.6 cm, the GoalStep correcting a 2.8-unit camera-bone move in the same tick) and its last: the repeated
6.6 degrees where the pawn turned only the 1.1 left to its facing, 6.1-6.6 cm. **Step 6** (`ik::NextYawTurn`, below) predicts the
last tick from the pawn's `DesiredRotation`; its ME3 numbers are in section 5.1.

**ME2** (Freedom's Progress, Save 4; stretch `20261121-170102-029-LE2-hands`): 0.00 cm in every phase with and without the fix:
Save 4 loads with the heavy pistol drawn, and the combat pawn faces the view, so it never turns to its motion (`meshYaw` constant
while strafing). One writer excursion in a strafe (up to 14 cm over 0.12 s, smooth, the gun in hand: the sight's alignment assist
or the support grip [verify]) is not a stutter. The holstered run (`hands.ps1 -Holster`) is section 5.1.

**Step 6, the turn's last tick** (core/ik/GoalStep `NextYawTurn`, game/ArmIk): a pawn turns toward its `DesiredRotation` at its rate
and stops there (UE3's `physicsRotation`). game/ArmIk reads the pawn's `Rotation` and `DesiredRotation` (`Engine.Pawn.DesiredRotation`,
a ReflectCheck row on every game) and predicts the next tick's yaw as the last tick's rate times the tick share, at most what is
left, toward it (0 when nothing is left); a turn that begins (the last tick still) stays unknown. It replaces the repeated turn's
yaw (`NextFrameInput::nextYawRadians`). Test: a 6.6-degree turn that stops 1.1 short (repeated: more than 3 units off; predicted:
exact).

Step 6's first version predicted no turn whenever nothing was left to the `DesiredRotation`, which broke ME2: **ME2's pawn turns with
its DesiredRotation kept on its facing** (CombatStance's response trace: "the facing wanted +0" through a turn), so it predicted a
stop on every tick of a turn (ME2's holstered strafe 1.8-2.5 cm, run `hl2`). The rule now: nothing left is no evidence (the
repeated turn), unless something was left a tick before (the turn ended: 0).

### 5.1 The final code on all three (lane HAND1's head; moving ticks, right hand, `seen` p95 / max cm)

| Phase | ME1 fix / off | ME2 holstered fix / off | ME3 fix / off |
|---|---|---|---|
| walk | 0.03 / 1.39; 1.28 / 2.12 | 0.13 / 3.39; 3.18 / 4.16 | 0.14 / 3.95; 3.36 / 4.36 |
| run | 0.07 / 1.98; 1.51 / 1.76 | 0.54 / 7.99; 7.98 / 9.75 | 1.15 / 8.22; 8.30 / 10.24 |
| strafe | 0.05 / 1.27; 1.41 / 1.82 | 0.25 / 5.10; 4.16 / 5.14 | 0.78 / 4.60; 4.57 / 5.99 |
| still (hands still) | 0.04 / 1.35; 1.33 / 1.83 | 0.18 / 3.23; 3.74 / 3.95 | 0.38 / 4.07; 3.20 / 4.31 |
| turn (walking while turning) | 0.04 / 1.24; 1.29 / 2.02 | 0.16 / 3.04; 3.26 / 4.23 | 0.17 / 3.33; 3.50 / 4.43 |

Runs: ME1 `2026-11-21_18-27-06-hand1-le1-final` (`hf1`, 137 fps); ME2 `20261121-181435-438-LE2-hands` (`hf2`, Save 4 holstered, 92
fps); ME3 `20261121-182010-313-LE3-hands` (`hf3`, 91 fps). Every stand phase 0.00. The maxima are single ticks: a turn's first
(ME3's run 10.5 cm, ME2's 8.0: the pawn turned 6.5-7 degrees from still) and, on ME2 and ME3, the tick after a turn's end (2.2-3.9
cm; their DesiredRotation doesn't say the turn is over) and ME3's second tick of a turn (2.9-4.0: the GoalStep correction of the
first tick's camera-bone move). Between them, at the headset's rate, the hands are within 0.2 cm walking on all three.

## 6. Frame pacing (lead 2)

The fake headset can't show it: the null driver doesn't hold the frame, the game ran at 137 fps (7.26 ms median frame interval,
`perf\2026-11-21_16-11-50-handsbasewalk-probe.json`: render thread busy 2.72 ms a frame, `poses -> submit` 2.87 ms, the GPU idle
most of the frame) whatever the walk did. What the owner's headset does is in research/22's table: VR gameplay at 37-46 fps on a
72/90 Hz Quest in October (half the refresh, reprojected), 64-90 fps later sessions. Two consequences that need no new measurement:

- At a lower game rate this lane's error grows with the turn per tick: ME1's pawn turned up to 700 degrees a second here, 7.7
  degrees a tick at 90 fps (5.2 cm before the fix) and 15 at 45 fps (10 cm). The fix scales with it (the prediction is per tick).
- Under reprojection (the runtime making every other frame), the hands are part of the world image: the runtime warps them with the
  head, not with the hand. A hand moving at 1.4 m/s (this sweep's peak) moves 1.5 cm in an 11 ms frame that shows no new hand pose,
  then 3 cm in the next: a stutter of the hands alone that no change of ours removes but a game at the display's rate. Options
  (no defaults changed): the owner's own frame-rate check while walking (`tools/perf-probe.ps1` during a walk, fpsVR's records,
  `tools/fpsvr-session.py`), research/50's levers for the scene, or the runtime's motion smoothing off (research/33; not a player
  tweak to ask for, memory "no player runtime tweaks").

## 7. Left

- **The first tick of a turn** (1.2-2 cm on ME1 at 137 fps; 8-10.5 cm in ME2's and ME3's runs at 91 fps, the pawn turning 6.5-7
  degrees from still) and the sequels' tick after a turn's end (2-4 cm): the stick's new direction is known in the tick it changes,
  not before. A guess from the controller's input (the stick's direction against the pawn's facing, `Acceleration`) could predict
  the turn's start; not built (its rate per game would need measuring).
- **The controllers' samples**: 2.6% of ticks re-used the host's last controller sample, 2.6% skipped one, at 137 fps against the
  host's publications; at the headset's paced rate this is likely rarer [verify in the headset]. A hand held a frame and then
  moved two looks like a stutter too; locating the controllers for the frame being built (OpenXR allows `xrLocateSpace` from any
  thread) would remove it.
- The torso goal (body follow), the support grip and hand contact's capsules are not predicted; the trace measures only the wrists.
- ME2's drawn-gun strafe had one smooth writer excursion of 14 cm over 0.12 s (section 5) [verify: the sight assist or the support
  grip].
- In the headset: notes/headset-checklist.md section 2, "The hands while walking".

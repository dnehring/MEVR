<!-- SPDX-License-Identifier: MIT -->
# Generated animation: ARDY clips on Mass Effect skeletons

Our own animations, generated with NVIDIA's ARDY (text-to-motion) and retargeted onto the games' human skeletons. First
use: the hair and jiggle bench (docs/trilogy-hair-plan.md); later gestures, idles and motions the games lack. Started
2026-11-19 with the owner's first prompt, a hip-swaying walk on ME3's Miranda.

`ardy-clip.py` is the flow; `skeleton-export/` reads a skeleton from the player's game files. Maintain both here: every
change to the flow goes into this file and the script's self-test.

## The flow

Run with a Python that has numpy, scipy and matplotlib (the game-asset-pipeline's `I:\miniconda3\envs\py310\python.exe`).
Everything is written under `%LOCALAPPDATA%\MEVR\motion` (`MEVR_MOTION_DIR` overrides): one folder per clip, `skeletons\`
for skeletons.

```powershell
$py = 'I:\miniconda3\envs\py310\python.exe'
# 1. Generate (ARDY in WSL2, the pipeline's install; about a minute with the model's load). Deterministic per seed.
& $py tools/motion/ardy-clip.py generate --name walk-sway --seed 23 --duration 6 --prompt "a woman walks forward with a seductive, feminine walk, swaying her hips"
# 2. The target skeleton, once per body mesh (dotnet; Legendary Explorer's nightly in mod-manager\).
& $py tools/motion/ardy-clip.py skeleton --game LE3 --package BioD_CitHub_Miranda.pcc --mesh HMF_ARM_MIRa_MDL
# 3. Retarget: the clip file, a check render and the checks. Exit 1 if a bone's direction is off by more than --max-error.
& $py tools/motion/ardy-clip.py retarget --name walk-sway --skeleton HMF_ARM_MIRa_MDL --loop auto
# Where the feet are planted in the loop (loop.footfall, for the movement driver): retarget writes it; for older clips:
& $py tools/motion/ardy-clip.py phase prun-02-me2 pjog-03-me2
# Walk measures of any generated clip (also printed by generate).
& $py tools/motion/ardy-clip.py metrics --name walk-sway
# After any change to the script: the retarget on synthetic skeletons and motion, no game or GPU.
& $py tools/motion/ardy-clip.py self-test
```

A clip's folder: `<name>.npz` (ARDY's output), `generate.json` (prompt, seed, model, licence, date), `<name>.mevrclip.json`
(the clip), `<name>-check.png` (the skeleton driven by the clip beside ARDY's own joints, front and side, five frames: look
at it), `retarget.json` (frames, hips scale, worst bone direction error, loop, travel).

Generate takes `--model core|core8` (ARDY-Core-RP-20FPS-Horizon40 or Horizon8), `--duration` seconds, `--seed`, and
ARDY's `--steps` (diffusion steps) and `--cfg` (classifier-free guidance; about 3.5 holds locomotion more firmly). The WSL
side is the pipeline's (`ARDY_WSL_DISTRO`, `ARDY_DIR_WSL`, `ARDY_CONDA_ENV`, `ARDY_CONDA_SETUP`, as its
`runners/motion_runner.py`).

## How the retarget works

ARDY's Core skeleton has 27 joints (hips, four spine joints, neck, head, shoulders, arms, forearms, hands, legs, feet, toes);
its `.npz` holds each joint's world rotation (`global_rot_mats`) and position (`posed_joints`) per frame, Y up, +Z forward,
metres, 20 fps. Its rest pose has identity rotations (BVH style), so a rest bone's direction is its child's offset.

1. Axes: UE's X forward, Y right, Z up, centimetres. The right side is read from the legs (Core's right leg sits at -X).
2. Each mapped ME bone (`MAP` in the script: pelvis, the spine's four, neck, head, collars, shoulders, elbows, wrists, hips,
   knees, ankles) is swung in its rest pose so it points where Core's rest bone points (`swing`), then takes Core's world
   rotation: `Q(t) = R_core(t) * align * W_rest`. The rest poses never have to match (a T pose against an A pose). The
   trunk (lower back, chest, neck) is the exception by default: `align` is the identity there, so it keeps the skeleton's
   own rest shape and takes only Core's change from its rest ("The rest-relative trunk" below).
3. Locals from the posed parents; bones not mapped (fingers, face, twists, props, hair) keep their rest locals. Hips height
   scales by the pelvis heights; the root carries the travel.
4. Checks: every mapped bone's direction against Core's (a rest-relative trunk bone: against its own rest direction
   turned by Core's change), every frame (0.00 degrees on Miranda), and the render.

### CMU takes

ARDY does movement, not dance (2026-11-19: five dance prompts swung the hips 1.2-4.9 cm). Dances come from the CMU Graphics
Lab Motion Capture Database (http://mocap.cs.cmu.edu): a subject's `.asf` skeleton and a take's `.amc` motion (the site's
`.avi` files are previews, not motion). `import-cmu` turns a take into the same `.npz` as ARDY's (Core's 27 joints, ARDY axes,
metres; the dancer turned to face +Z, 120 fps thinned to `--fps`, default 30), so `retarget` and every option apply:

```powershell
& $py tools/motion/ardy-clip.py import-cmu --name cmu-05-10 --asf <05.asf> --amc <05_10.amc>
& $py tools/motion/ardy-clip.py retarget --name cmu-05-10 --skeleton HMF_ARM_MIRa_MDL --loop none --posture 0
```

The forward kinematics are the ASF/AMC standard (a bone's world rotation: its parent's times C M C^-1, C its `axis`, M its
`dof` angles, both extrinsic x, y, z; its end: its start plus that rotation applied to `direction` times `length`; lengths in
inches times the `:units length`). Each Core joint is the CMU bone that starts there (`CMU_MAP`); Spine3 sits half way up the
thorax; the Head point is the lower neck's end (CMU's neck is two jointed segments, and the retarget needs each pair carried
rigidly by its joint). Take 05_10 (subject 5, modern dance): 6.8 s, hips 14.7 cm of sway, every bone at 0.00 degrees. CMU asks
that work using the data credit it ("The data used in this project was obtained from mocap.cs.cmu.edu. The database was created
with funding from NSF EIA-0196217."; `generate.json` records it); takes stay local like every clip, and a clip that ships
names its source in `NOTICE.md` after its terms are checked again.

### Posture

ARDY's walks lean back from the hips with the head pushed forward (the hip-swaying walk: trunk 10 degrees back, head 4 cm
ahead of the upper chest), which reproduced exactly reads as bad posture (the owner, 2026-11-19). `--posture` (0..1, default
1) takes out that share of the pelvis, spine, neck and head's average deviation from the skeleton's own upright rest pose,
measured in the body's heading frame over the loop (`--posture-window a:b` instead: a jump's standing frames before the
take-off, not its crouch); the motion around the average stays. Straightening every bone also took the walk's style (its
arched lower back and tilted pelvis: "no longer feminine"), so `--posture-bones` sets a strength per bone:
`Pelvis=0,LowerBack=0` keeps the hips' tilt and the lower back's arch and straightens the chest, neck and head (option C of
2026-11-19: trunk 7 degrees back, the head 1.3 cm). `retarget.json` reports each bone's correction and the result,
`trunkLeanDeg` (pelvis to neck, + forward) and `headForwardCm`; her rest pose is -2.5 degrees and 1.3 cm.

### The rest-relative trunk

Much of the "bad posture" was Core's skeleton, not ARDY's motion (2026-12-04, the owner's hunch). Core's rest spine is an S
curve and ME's is nearly straight (pitch from vertical, + forward; Miranda's `HMF_ARM_MIRa_MDL`):

| segment | Miranda's rest | Core's rest |
| --- | --- | --- |
| LowerBack -> Chest | 0 | -10 (back) |
| Chest -> Chest1 | 0 | -5 |
| Chest2 -> Neck | -3.5 | +8 (forward) |
| head ahead of the upper chest | 1.6 cm | 5.8 cm |

Pointing every bone where Core's points (`--trunk direction`, every clip before 2026-12-04) gave her that curve before any
motion: the forward head of every clip was Core's rest pose (walk-sway: 5.8 cm at Core's rest, 5.6 over the walk), which
`--posture` then took out together with the walk's own arch ("no longer feminine"). `--trunk rest` (the default) leaves the
lower back, chest and neck in her own rest and gives them Core's rotation from its rest, so the motion (its lean, arch and
sway) comes over without the skeleton's curve; limbs, pelvis and head are unchanged. Re-retargeted with `--posture 0` on
`HMF_ARM_MIRa_MDL` (trunk lean pelvis to neck, + forward; head ahead of Chest2):

| clip | direction | rest |
| --- | --- | --- |
| walk-sway | -9.9 deg, 4.1 cm | -9.3 deg, 1.6 cm |
| turn-walk | -6.1, 4.6 | -5.6, 2.1 |
| run | +0.7, 6.0 | +1.2, 3.6 |
| jump-forward | -9.1, 4.5 | -8.5, 2.1 |
| jump-place (24:64) | +4.2, 10.0 | +4.7, 7.6 |

ME2's `HMF_MIR_LGTa_MDL` gives the same numbers. What is left is the motion's own: the hip-swaying walk leans back about 7
degrees past her rest (-2.5), and the run and jumps push the head forward as they move. Option C on top
(`--posture-bones Pelvis=0,LowerBack=0`) now has less to undo: walk-sway -4.6 deg, 1.4 cm (with `direction` it was -7.0,
1.3). The comparison clips are `<clip>-cmp-dir0`, `-cmp-rest0`, `-cmp-dirC`, `-cmp-restC` (walk-sway; `-cmp-me2*` on ME2's
body), playable as `mevr anim clip miranda walk-sway-cmp-rest0`. In the game (2026-12-04, ME3's Miranda outside her
apartment on the Citadel, side-on footage of `walk-sway`, `-cmp-rest0` and `-cmp-restC`): `rest0` walks pitched back with the
chest out and the head over the shoulders, the lean the owner expects of this walk; `restC` is nearly upright.

### Hip sway

`--hip-sway <factor>` (1: as generated) scales the pelvis's swing about its average (roll, twist, tilt) and the hips'
side-to-side travel about their own path; the chest and head keep their motion, the legs their directions (at large
factors the feet slide a little: hidden walking in place). The walk's hips travel 11.5 cm side to side at 1, 19.5 at 1.5,
27.6 at 2.

### Hands and feet by landmark

Directions transfer a pose's angles, not where a hand is on the body (2026-12-04, the owner: ARDY's hips are much narrower than
its shoulders, which doesn't look right on Mass Effect women). Core's hip joints stand 19 cm apart under 38 cm shoulders, a
neutral build; Miranda's 22 under 31. `--hands contact` (the default) and `--stance ardy` (the default) place them by landmark
instead, after the angle retarget:

1. **Her body's surface.** `skeletons\<mesh>.verts.csv` (tools/rig's `inspect --dump`, columns `i,x,y,z,rigid,b0,w0..b3,w3`; game
   data, local): the torso's vertices, each riding its heaviest bone's entry in `BODY_BONES` (breasts on Chest2, glutes on
   Pelvis, thigh twists on the hips). Outward normals come from the cloud (`body_normals`: the least-spread direction over 12
   neighbours, turned away from the middle of its height slice). Without the file the hands stay by direction (a printed note).
2. **ARDY's body, guessed.** The same vertices carried by ARDY's bones (each bone's rest direction aligned to Core's), the
   offsets across the body scaled from ARDY's hip spacing over hers at the pelvis to its shoulder spacing over hers at the
   shoulders (`hipsRatio`, `shouldersRatio` in retarget.json; thighs unscaled).
3. **Which hands touch.** ARDY's joints carry no surface and its hands hover, so distance alone can't tell: a hand on the hip
   hovers 14-17 cm off the guessed body, a hanging hand 9-18. A hand touches when all of these hold (each faded, multiplied):
   its palm (half way from the wrist to the hand's end) is `HAND_NEAR` 20 to `HAND_TOUCH` 16 cm off the hips, waist or lower back
   (`CONTACT_BONES`, the only surfaces searched; inside the guessed body counts as touching); its elbow is bent past
   `ELBOW_BENT` 60-80 degrees (ARDY's hanging arms bend 35-50, hands on hips and behind the back 80-100); and it comes from the
   side or behind, the surface's normal under `HAND_AHEAD` 0.4-0.7 of the body's forward (folded arms rest on the other arm in
   front). Palms within `HANDS_CLASP` 14-18 cm of each other (clasped behind the back: 11-13; crossed arms 21) move together,
   the one placed more taking the other along.
4. **Placing.** The palm goes to the same vertex on her body, `HAND_CLEAR` 3 cm out along its normal (further by ARDY's gap
   past `HAND_TOUCH` while fading in), blended in by the weight, smoothed over 5 frames. A two-bone IK (`two_bone`, the elbow
   bending toward its angle-mapped place) turns the upper arm and elbow; the hand keeps its world rotation (`set_chain`).
5. **Stance.** Each ankle's offset across the body from the hips (the pelvis's heading) is ARDY's, by the same IK on hip and knee
   (the foot's rotation kept): her wider hips no longer widen ARDY's stance (walk-sway: 12.8 cm in ARDY, 14.8 by angles), and a
   crossed fashion stance (`pose-hip-side`: the right foot left of the left, -4.5 cm) stays crossed.

The retarget prints, per hand, its frames on the body, ARDY's gap, her palm's distance off her surface by angles (- inside),
how far it moved, the IK's miss and any reach clamp, and the stance; retarget.json has them under
`postureCorrectionDeg.limbs`. On Miranda (`HMF_ARM_MIRa_MDL`, the `-level` options; clips `<pose>-lm`):

| clip | hand placed | by angles off her surface | moved |
| --- | --- | --- | --- |
| pose-hip-side | left (on the hip), 160/160 frames | +8.0 cm | 8.8 cm |
| pose-hips (both on the hips) | right 160, left 160 | +3.6, +8.2 | 7.7, 6.7 |
| pose-folded (came out hands on hips) | right 160, left 160 | +1.0, +3.6 | 5.1, 4.9 |
| pose-behind | right 160, left 160 | +2.4, +7.2 | 7.8, 11.9 |
| pose-behind-b (clasped) | both 160 (together) | +14.0 | 14.9, 14.6 |
| idle-confident | left 32 (a passing touch) | +9.1 | 3.5 |
| pose-folded-c, pose-hair, idle-flirt, idle-poise | none (crossed, raised or hanging arms) | | |

Seen side by side (her torso's vertices posed with the skeleton, front and side), the hands on the hips land on her waist instead
of hanging in the air, the hands behind the back reach her back, and hanging and crossed arms are untouched. Not yet: a hanging
hand by angles inside a wide thigh is left there, and crossed forearms aren't kept out of her chest. In the game (2026-12-04,
ME3's Miranda brought 3.2 m ahead in BioP_CitHub, eye snapshots facing and side-on, `-level` against `-lm`): the hand on the
hip of `pose-hip-side` and both of `pose-hips` rest on her waist instead of beside it; `pose-behind`'s hands reach her lower
back, and `pose-behind-b`'s clasped hands, a forearm's length behind her by angles, rest against it; the stance of `pose-hips`
narrows to ARDY's, feet nearly crossing. The owner, seeing it: the arms behind her look bizarre; held poses give way to
idles with subtle swaying and a look around (below).

### Idles: loops, hanging arms, the hand on the wrist

Idles from plain prompts (2026-12-04, `--cfg 4 --duration 12`, seed 7): `idle-sway` ("a woman stands relaxed in place, slowly
shifting her weight from one leg to the other, arms hanging loose at her sides"), `idle-glance` ("... with her arms relaxed at
her sides and calmly looks around"), `idle-hipshift` ("... resting her weight on one hip, arms relaxed, swaying gently"),
`idle-breathe` ("a person stands still breathing calmly, ..."). Only `idle-glance` has much life (inside its loop the head turns
23 degrees, the palms travel 14-20 cm, the pelvis 3 cm); the others move 1-3 cm.

- **Loops.** `--loop idle` searches 3.5-8 s (`auto` stays a stride, 0.9-2.25 s), matching pose and velocity. The found ends
  still differed by 3-17 cm (a bone's rotation times 1 m), a pop each loop: `--loop-blend` (0.75 s, default) fades the loop's
  end into the frames before its start (`blend_loop_end`, local rotations slerped; the root returns too when the clip travels
  under 10 cm, else keeps its travel), seam 0.
- **Hanging arms** (`--hang 1`, `--hang-out 3`, `--hang-fwd 0`). ARDY's hanging hands sit 9-11 cm behind the pelvis, at her
  back's surface, and 2-19 cm off her side (the owner: "an invisible rail behind her"). An arm hangs when its elbow is bent under
  `HANG_BENT` 50-65 degrees, its palm `HANG_DOWN` 0.6-0.8 arm lengths below the shoulder and it doesn't touch; its average place
  in the body's heading frame moves to beside her thigh (the thigh's middle front to back, 3 cm off her side at that height),
  each frame's swing about it kept, and it straightens `ELBOW_RELAX` half way to 0.96 of its length (little: 0-2 cm). The arm's
  IK never reaches past `IK_REACH` 0.985 of its length (no locked-straight elbow); the legs' stance IK still may.
- **The hand on the wrist.** The IK used to keep every hand's world orientation (right for a palm on the hip); a moved hanging
  arm then left the hand at ARDY's angle, bent and flared out at the wrist. A hand now follows its forearm, blended to the world
  orientation by its touch; and a hanging hand keeps `WRIST_KEEP` 0.35 of its bend off her rest wrist (ARDY's hanging wrists bend
  30-73 degrees from the forearm; now 14-31, her rest 13).
- **The trunk.** `-level` keeps the motion's whole arch, and these idles lean back 8-11 degrees pelvis to neck (her rest 2.5;
  the mapping isn't it: `--trunk direction` against `rest` differs by half a degree). `-soft` (`--posture-bones
  Pelvis=0,LowerBack=0`, option C) halves it: glance -3.9, sway -4.4, hipshift -4.9, breathe -2.8; `--posture 1` would be -2.5.

The clips: `<idle>-level` (the arch, hanging arms as ARDY's), `<idle>-soft` (option C, hanging arms and wrists placed). Footage
in the game is still to come (the first try, 2026-12-04, was stopped). `--hands direction --stance direction` gives the clips before 2026-12-04.

### Runs: ARDY's path constraint, several samples, the running loop

Without a constraint ARDY's runs run 2-2.5 s and then slow and stand, whatever the prompt says ("keeps running ... without
stopping" too; 2026-12-04, six prompts), and some drift 30-195 degrees off the line. ARDY takes kinematic constraints
(`scripts/generate.py --constraints`, `ardy/constraints.py`): `generate --path <m/s>` writes a `root2d` constraint, the root at
every frame on a straight line along +Z (her start facing; `global_root_heading` 0 = +Z, the hips' `atan2(z, -x)`), eased from
standing over `--path-ramp` 0.5 s, into `<name>/constraints.json`. The first test, "a woman runs forward at a steady pace" at
3.0 m/s, 8 s: 2.9-3.1 m/s every second after the ramp, 23 m, heading +4 degrees (unconstrained: 2.4 m/s for 2 s, then
standing). `--path 0` would hold an idle on the spot.

`--samples N` asks for N samples in one run (`<name>-00` ... each moved to its own clip folder) and ranks them by
`motion_score` (lower is better): heading drift, sideways wander, speed unevenness over the moving frames, the best loop's
distance, the pace against the asked speed. ARDY's own foot-skating clean-up (its post-processing, on by default) has
already run on every npz, which carries its `foot_contacts` too.

`--loop run` takes a 0.5-1.6 s stride inside the frames where the hips move at 60% of the clip's top speed (`moving_frames`);
the older loops took the standing end. Speeds are ARDY's metres: on Miranda the hips scale 1.26, so 3.0 m/s plays at about
3.8; in the game the rate follows her real speed anyway.

**The exact stride (`--exact`) and planted feet (`--plant`).** `exact_stride` finds the loop's period to 0.02 frames (the pose
and its next frame repeating best), resamples it onto N = round(period) steps with fps set so they last the period, and
spreads what still differs between the end and the start over the whole loop (each bone turned by j/N of its difference, the
root's height likewise) instead of blending the last frames; the clip is then the loop alone, frames 0..N. Measured on the
2026-12-04 picks: the periods came out whole frames anyway (16.00, 14.96, 13.02), so the old seam wasn't the frame rate but
ARDY's strides differing a little from one another; spread over the loop that is 0.4-0.6 degrees a bone on average (4-11 on
the worst). `plant_feet` holds each footfall still on her own legs: down where ARDY's `foot_contacts` say (2-4 frames a
footfall, too few: a running stance lasts about 5) or where the toe is within 4 cm of its lowest and under 35% of the body's
speed; one pin per footfall, the ball of the foot on the ground plane at its mid-footfall place, faded over a frame each side,
reached by two-bone IK. On prun-02, pjog-03 and ppistol-06 (both Mirandas): the feet slid 0.5-2.1 cm a frame while down,
now 0.00-0.02, the IK missing at most 1.25 cm.

| Pick (2026-12-04) | Generated | On Miranda | Loop |
|---|---|---|---|
| `prun-02` | "a woman runs forward at a steady pace", `--path 3.0`, seed 31, sample 2 | 3.3 m/s | 0.80 s |
| `pjog-03` | "a woman jogs forward lightly", `--path 2.3`, sample 3 | 2.4 m/s | 0.75 s |
| `ppistol-06` | "a woman runs forward holding a pistol in her right hand", `--path 3.0`, sample 6 (aims two-handed for 4 s, then the hands drop; the loop is in the aim) | 3.6 m/s | 0.65 s |

`retarget --name prun-02 --skeleton HMF_MIR_LGTa_MDL --clip-name prun-02-me2 --loop run --exact --plant --posture-bones
Pelvis=0,LowerBack=0 --posture 0.5` (`HMF_ARM_MIRa_MDL` and `-me3` for ME3's). The check sheet still shows the whole clip
before the loop is cut.

In the game (2026-12-04, ME2's Miranda as a squad pawn at Freedom's Progress, the fake headset, `mevr anim clip vixen <clip> 1
0 0 90` in place and `1 auto 4 90` running back and forth at the clip's pace): 21 of 21 bones written on every pose update.
In place side-on prun-02 reads as a full running stride (flight, knee drive, the arms pumping, a slight forward lean); running,
she travels with the stride. Seen there: ppistol-06's two-handed aim brings the gun to her face, since the game's weapon hangs
from her hand at the game's angle and ARDY's hands aren't posed for it, so armed runs need the game's arms (the transitions
plan's per-bone masks); the squad AI drifts her toward the player between clips; and the driver's turnarounds rotate her
whole body over a straight run (the owner: it looks like a straight run applied in a turn), so turning runs need ARDY arcs
(curved `--path`) blended by turn rate. Footage at 9 frames a second of motion (`footage.ps1 -Dilation 0.1`) is too coarse
to judge foot slide; the numbers above are from the clip.

### Arcs: turning runs (`generate --path <m/s> --curve <radius>`)

`--curve` bends the path constraint into an arc (`path_frames`: radius in metres, + to her left, - to her right; the heading
along the tangent), and `straighten` then carries every frame into the path's own frame (turned by minus the path's heading
about the path's point, laid along +Z at its distance; the raw motion stays as `<name>.raw.npz`, `generate.json` gets
`turn`: radius, degrees a second, side). The arc becomes a straight run that keeps the turn's body, so the loop finder, the
exact stride and the retarget work unchanged; the game turns the character at speed / radius. `plant_feet` gets the radius
(scaled by the hips, from `generate.json`) and holds each footfall still on the bent arc, not in the straightened frame,
where a planted foot turns with the body. The clip's `loop.turn` carries the radius (game units), degrees a second and side
for the driver. A motion's name can't hold a dot (`with_suffix` read "arc-L1.5" as "arc-L1"): `1p5`.

2026-12-04, "a woman runs (jogs) forward, curving to the left (right)", seed 41, 4 samples each, `--path 3.0` (2.3), radii 6,
3 and 1.5 m. Every pick turned at the asked rate within 1.5 degrees a second, and leans into the turn by its tightness
(the straight runs: -1.6 to +0.4); physics would give 9, 17 and 31 degrees for the run, so ARDY banks a little less:

| Pick | Trunk lean | Turn | Stride | Footfalls slid on the arc (cm a frame), planted |
|---|---|---|---|---|
| `arc-run-L6-00` / `R6-00` | +5.7 / -7.1 | 29 deg/s | 0.75 s | 1.0-1.7 -> 0.00-0.01 |
| `arc-run-L3-00` / `R3-01` | +11.7 / -12.9 | 57 deg/s | 0.64 / 0.61 s | 0.8-2.1 -> 0.00 |
| `arc-run-L1p5-02` / `R1p5-02` | +25.4 / -26.0 | 116 deg/s | 0.59 / 0.60 s | 5.2-7.3 -> 0.00-0.53 |
| `arc-jog-L6-02` / `R6-03` | +4.5 / -5.2 | 22 deg/s | 0.75 / 0.76 s | 0.7-0.8 -> 0.00 |
| `arc-jog-L3-03` / `R3-03` | +6.1 / -7.9 | 44 deg/s | 0.70 / 1.41 s (two strides) | 0.8-1.7 -> 0.00-0.01 |
| `arc-jog-L1p5-03` / `R1p5-03` | +15.6 / -17.8 | 88 deg/s | 0.70 s | 2.5-3.1 -> 0.00 |

The clips are `<pick without the sample>-me2` / `-me3` (e.g. `arc-run-L3-me2`), retargeted with `--loop run --exact --plant
--posture-bones Pelvis=0,LowerBack=0 --posture 0.5`; the IK misses at most 3.9 cm (the tight run's outer leg can't reach).
In the game: `core/ik/Clip` reads `loop.turn` (`turnRadiusUnits`, + her left; `YawPerUnit`, UE's yaw turning toward her
right, so a left arc is negative; `tests/ClipTests.cpp` runs a quarter circle the driver's way), and `mevr anim clip <who>
<arc clip> [rate] auto` runs her on round the clip's circle at its own pace, the heading turning with the distance run
(midpoint steps), the facing following it (`game/AnimDriver`: no range and no turnarounds for an arc). Checked 2026-12-05 on
ME2's Miranda at Freedom's Progress (fake headset, this branch's build): `arc-run-L1p5-me2` ran 3.16 m/s round a 1.6 m arc to
her left at 114 deg/s (generated at 116), `arc-jog-L3-me2` 2.44 m/s round 3.2 m at 43 (44), `arc-run-R3-me2` 3.26 m/s
round 3.3 m to her right at 57 (57); the slowed footage shows her banked into the turn as she circles. Blending them by a
squad member's actual speed and turn: "The movement driver" below.

### The movement driver (`mevr anim move <who> [me2 | me3] [clip ...]`)

The game's AI moves the character; the driver only shows the run that fits. Each tick (`game/AnimDriver` `TickMove`, in the
world's time: the engine's tick is real time, so the step is scaled by `WorldInfo.TimeDilation`) `ik::locomotion::Sampler`
measures her speed and curvature from the place the game put her (velocity smoothed over 0.12 s, the speed smoothed on its
own because a smoothed velocity's length shrinks in a turn, the heading's turn rate over 0.25 s; curvature = turn rate /
speed, + her left), and `ik::locomotion::Chooser` picks the clip of the set nearest it: cost = |ln(speed / pace)| / 0.25 +
|curvature - the clip's| / 0.12 per metre. Hysteresis: a new best must beat the shown clip by 0.35 and stay best 0.45 s; she
starts running once above 1.6 m/s for 0.15 s and goes back to the game's animation below 1.2 m/s held 0.25 s (a walk is
the game's). The rate is speed / pace within 0.6-1.6, so the stride matches the ground. Both are unit-tested (`tests/LocomotionTests.cpp`: circles each way, a
straight run, standing, a teleport; the switches, the dwell, a flicker between neighbours that never switches, the stop's
hold).

A switch keeps the stride: each clip records where its feet are planted (`loop.footfall`: `left` and `right`, the loop frame
of each ankle's lowest point by the height's strongest harmonic, i.e. mid-stance, and `cycles`, that harmonic: the gait cycles
in the loop; retarget writes it, `ardy-clip.py phase <clip> ...` adds it to older clips), `ik::clip::GaitPhase` turns a time
into 0..1 from the left mid-stance, and the new clip starts at `SecondsAtPhase` of the old one's phase. While it blends in
(0.4 s) `engine/ClipPose` keeps the old clip at the new one's phase, so both feet land together through the fade. Going back
to the game fades out over 0.4 s (`clip_pose::Release`) instead of snapping; a run picked up again before that blends in from
what shows. The threshold test on the toes (within 4 cm of their lowest) split footfalls where ARDY's toe wobbles; the
ankle's harmonic puts left and right half a cycle apart on every clip of the set (5.5-7.9 frames of 12-16).

The default set is the jog and the run, straight, on 6, 3 and 1.5 m arcs each way and in the directions below (`prun-02`,
`pjog-03`, `arc-{run,jog}-{L,R}{6,3,1p5}`, `dir-{run,jog}-{L,R}{45,90,135}`, `dir-{run,jog}-B180`, with `-me2` or `-me3`; a
clip that isn't there is listed as missing and left out); `mevr anim status` gives her speed, curvature, the clip shown and its
rate, and the log has a line per switch (`anim driver: move:`). Footage of it slows the world, not our clips: `footage.ps1
-SlowCommand 'set WorldInfo TimeDilation {0}'` (the AI walks in the world's time).

Checked 2026-12-05 on ME2's Miranda at Freedom's Progress (fake headset, this branch's build), Shepard running a course by a
replayed stick and Miranda following: all 14 clips loaded, every pose update written, 27 switches in about 45 s. The follow AI
moves in bursts (1.1-1.3 m/s mostly, 4.0 m/s catching up, stops between); each burst picked up (the jog, the run at rate
1.2-1.3 at 4 m/s, the 6, 3 and 1.5 m arcs on the side she turned), each stop faded back to the game's animation, each pick's
side matching her turn. Two faults, fixed after it: the start at 1.1 m/s picked on the first tick read a body setting off as
a 1 m turn (the tightest arc first), and the walking bursts showed the jog slowed to 0.6; hence the start's dwell and
the 1.6 / 1.2 m/s thresholds (not yet re-run in the game). Placement orders by console (`mevr place aim` + `release`) don't
send anyone (they go through the squad wheel, which needs a pick), and the eyes are a poor camera for a squadmate behind
Shepard: a look at her running needs a camera of its own.

### Directions: diagonals, sidesteps, backpedals (`generate --path <m/s> --path-angle <deg>`)

The follow AI moves a squadmate diagonally or sideways while she keeps facing Shepard, and the driver showed a forward run
slid that way (the owner, 2026-12-05: "like it was a forward run applied at an angle"). `--path-angle` lays the straight path
that many degrees from her facing (+ to her left: 45 a diagonal, 90 a sidestep, 135 a back-diagonal, 180 a backpedal) and
holds ARDY's heading at 0, so she runs that way facing ahead (`path_frames`; with `--curve` it is refused). `motion_score`
measures the wander across the angled path and the drift of her facing, so the best sample is the one that ran the line
without turning toward it. The retarget needs nothing new (its sway, loop, exact stride and planted feet work on the travel,
whatever its direction); the clip's direction is its loop's root travel against component space's X (`Clip::TravelDirection`,
+ to her right in UE's sense: the left diagonal reads -45).

In the game the sampler also measures the direction of travel against her facing (`Motion::direction`: the heading of her
smoothed velocity minus `Pawn.Rotation.Yaw`), and the chooser adds |direction - the clip's| / 0.35 rad (20 degrees off costs
one) and never picks a clip more than 35 degrees off: moving a way the set has no clip for shows the game's own animation (it
has strafes of its own) after the dwell, rather than a run slid sideways. Unit-tested with the rest (`TestChooserDirections`:
a diagonal picked, swinging through ahead to the other diagonal, sideways falling back to the game, a backpedal at either
sign of pi).

2026-12-05, seed 41, 4 samples each, `--path 3.0` for the run (2.6 at 135 and 180), `2.3` for the jog (2.0), prompts "a woman
runs (jogs) diagonally forward and to the left (right) while facing forward", "... sideways to the ...", "... diagonally
backward and to the ...", "... backward while facing forward". The picks (lowest score; `dir-<gait>-<L|R><deg>` and
`-B180`, retargeted as the arcs, `-me2` and `-me3`) all travel within a degree of the asked direction in the clip: the left
diagonal -45, the sidestep -90 (the jog's -91), the back-diagonal -135, the backpedal 180; the run's 90, 135 and 180 loops
hold two strides. Not yet checked in the game (the follow AI's own diagonals and sidesteps on Miranda).

### Aim stances (`mevr anim stance <who> [clip | me2 | me3] [turn deg] [twist share]`)

The owner, 2026-12-05: a squadmate's stance with the gun out "looks a little generic"; "more feminine while still operating
the weapon". ARDY's hands aren't placed for the game's weapon (`ppistol-06` brought the gun to her face), so a stance splits
the body: the clip plays the legs, the hips (Pelvis) and the lower back; the chest and all above it (arms, gun, head) keep
the rotation the game composed in component space (`core/ik/Stance` `Compose`, through `engine/ClipPose` `SetStance`), so the
gun points where the AI aims and stays in her hand while its place follows the new hips. On top, the bladed turn the prompts
didn't give: the pelvis turned `turn` degrees about up toward her right (25 by default: the left side ahead for a
right-handed shot) and the lower back `twist` of it (0.5), both faded with the clip. ME's lower back hangs off the Root, not
the pelvis, so the legs turn with the hips and the trunk only by its own share. Unit-tested (`tests/StanceTests.cpp`: the kept
chest and arm keep the game's rotation and their offset, the turned hips swing the legs round the pelvis, the lower back's turn
swings the chest's place).

Candidates (2026-12-05, `generate --path 0 --duration 8 --cfg 4 --samples 3`, seed 41; a contact sheet of hip tilt, the hips over
the feet, the stagger and the turn picked from): "a woman aims a pistol forward with her right hand, her left hand resting on
her hip, her weight on one leg" (`aim-onehand-00`: weight on one leg, the hip tilted 16 degrees, the free knee soft) became
`aim-stance-a-me2` / `-me3` (`retarget --loop idle --posture 0.5 --posture-bones Pelvis=0,LowerBack=0`; a 3.6 s loop). The deep
hip cock (`-01`, 27 degrees, a pin-up), the cross step (`-02`), the bladed two-handed (`aim-bladed-*`) and the upright poised
(`aim-poised-*`) prompts stay as alternatives; "close to her chest, elbows tucked" (the centre-axis hold) came out as wide horse
stances, "a low wide stance" as a lunge or a kneel, and the rifle samples turned round.

In the game (2026-12-05, ME2's Miranda at Freedom's Progress, the fake headset, `mevr hair bring vixen 0 2.6` then `mevr anim
stance vixen me2 [turn] [twist]`): 21 of 21 bones found, every pose update written; the gun stayed in her hand and on the
game's aim. The game's armed idle is a wide, crouched lunge whose body is turned toward the aim, away from the pawn's facing:
hips kept on the pawn's facing twisted her waist (the first take), so the turn is counted from the clip's hips laid on the game's
shoulders (`Stance::alignFrom` LeftHip-RightHip onto `alignTo` LeftShoulder-RightShoulder; `ik::stance::YawBetween`, a first
pass finds where the clip's hips lie): 19.6 degrees of alignment there, 44 with the bladed 25. The root rises from the lunge's
90 to the stance's 102 (she stands tall; her feet stay on the ground). Seen from the side she stands upright and narrow, hips
under the torso, in place of the lunge.

**Set aside** (the owner, 2026-12-05): first the upper body kept on the game's hunched armed pose over the clip's upright hips
read as "shoulders pressed ... very strange and unnatural"; then, on the verdict of the whole idea, "for shooting we won't use
ARDY, the posture just looks strange/not realistic". The squad shoots in the game's own armed animation; the `stance` verb stays
a developer tool, off unless asked for, and nothing switches it on. The last change (the spine and collars from the clip, the
chest turned onto the game's shoulders, each arm put back on the game's hand by two-bone IK from the new shoulder:
`ik::stance::Grip`, `Stance::chestBone` / `arms` / `gripAnchor`) is unit-tested (`TestGrip`) but was never seen in the game.
Don't retry a generated stance for shooting without a new idea for its realism; a feminine touch on the game's own armed pose
(a procedural hip shift or turn on its bones) is the open alternative.

ME stores bone rotations as `W_child = W_parent * L` (checked 2026-11-19 on Miranda: her rest stands with the head at 166 cm
and the feet on the floor; the conjugated reading lies on its side).

## The clip file (`mevr-clip`, version 1)

JSON: `format`, `version`, `name`, `fps`, `frames`, `skeleton` (`bones`, `parents`, the mesh it was made for), `loop`
(`start`, `end` frames: one stride whose end pose is nearest its start), `source` (generate.json), `retarget` (the map,
hips scale, worst direction error), and `clip`: per frame `root` (the Root bone's position, game units) and `local` (each
bone's local rotation, xyzw as the package stores it). Bone order is the skeleton's: a player matches by name and refuses a
skeleton whose mapped bones are missing.

`root` is the Root bone's position in component space (not its local offset: Root hangs from God, which needn't sit at the
origin; the first clip carried the local offset and sank Miranda to her hips in the game; the self-test now puts God at 90).

## Playing a clip in the game

`mevr anim clip <who> <clip> [rate] [walk m/s | auto] [range m]` (game/AnimDriver; `<clip>` a clip folder's name under the
motion folder, or a path to a `.mevrclip.json`, read again at every play): the core (`core/ik/Clip`, unit-tested in
`tests/ClipTests.cpp`) samples the loop (frames slerped; the root's straight travel taken out, its sway and bob kept), and
the stage (`engine/ClipPose`) poses the body right after the engine's own pose update and before the hair stage: the map's
bones take the clip's local rotations, Root its height and sway, every other bone (face, fingers, twists, hair) the game's
animation; the game's bone lengths stay. `auto` walks the character back and forth at the loop's own pace. `mevr anim
status` gives the pose updates, the bones found and Root before and after the clip. Today the character must be an ME3
conversation character (`SFXStuntActor`); checked 2026-11-19 with `walk-sway` on Miranda: 21 of 21 bones, written on every
update, her hair swinging 4-7 cm with the walk.

Pawns too since the same day (ME2's Miranda at Freedom's Progress: `mevr anim clip vixen walk-sway-me2 1 auto 2`). A clip is
made for one skeleton: retarget a motion once per body with `--clip-name` (`retarget --name walk-sway --clip-name
walk-sway-me2 --skeleton HMF_MIR_LGTa_MDL`). `mevr anim at <seconds>` holds a moment of the loop (snapshots of a landing).

The clips of 2026-11-19 (seed 23): `walk-sway`, `jump-place` (a 0.25 s jump, hips +-1 g at take-off and landing; play the
window `--loop 24:64`: the loop finder picks the quiet end), `jump-forward`, `run` (its best loop isn't seamless: a seam at each
wrap), `turn-walk`. Idles of 2026-12-04 (seed 23, 8 s, `--loop none`): `idle-flirt` ("a flirtatious idle stance, weight on one
hip": the weight on one leg), `idle-confident` ("shoulders back and chest out, her hand on her hip": the right hand on the hip),
`idle-poise` ("upright posture, subtly shifting her weight"). ARDY holds an idle nearly still (hips 0.6 cm of sway) and stands
every one with a deep lower-back arch (trunk -7 to -10 degrees, its own joints too), the head over the shoulders (1.6-2.2 cm).
In the game beside her own idle (ME3, outside her apartment, same spot and crop, side and front): hers stands square and
symmetric, ARDY's in contrapposto (the hips shifted, one knee bent), but with the head tipped down 18-23 degrees off her rest
(demure, in the flirt one nearly hunched). `<idle>-level` (`--posture 1 --posture-bones
Pelvis=0,LowerBack=0,Chest=0,Chest1=0,Chest2=0`: only the neck and head straightened) holds the head level like the game's
and keeps the body's stance.

Arm poses (2026-12-04, the owner: a variety of feminine, seductive idles, folded arms, a hand on the hip and the other at the
side, and their permutations). Styled prompts ("a confident woman stands with ...", seed 23, default cfg) gave the hands on the
hips whatever they asked for: `pose-hip-side` (right hand on the hip, left hanging) and `pose-hips` (both) took, but
`pose-relaxed`, `pose-folded`, `pose-behind` and `pose-hair` came out as one or both hands on the hips or both arms hanging.
Plain, action wording with `--cfg 4` took: `pose-folded-c` ("a person crosses their arms and waits, standing in place", seed 41:
arms crossed, but a wide, square stance), `pose-behind-b` ("a woman stands at attention with both hands held behind her back",
seed 7: stiff), `pose-hair-b` ("... runs her hand through her hair", seed 7: a motion, the body swaying with it),
`pose-relaxed-b` ("... both arms hanging straight down at her sides", seed 7). "a woman stands still with her arms crossed over
her chest" (seed 7) still gave hands on the hips. So: ask for the arm action plainly and get the feminine stance elsewhere.
ARDY's arms stand out 17-55 degrees with the elbows bent 35-98, and by directions alone a hand on the hip floats: measured
against her body's surface it hangs 4-8 cm off her waist (ARDY's own hands hover off its body; the earlier guess, hands inside
her hips, was from the joints only). "Hands and feet by landmark" (above) puts them on her.
`mevr-hair-bench` (tools/hair-bench) plays any of them offline for the hair or `--jiggle`.

`mevr anim clip <who> <clip> [rate] [walk] [range] [turn deg]`: `turn` faces the character that many degrees from where it
stood (90 with walk 0: walking in place side-on to the camera, the angle for judging hair); with a walk it also walks her
out of a fixed camera's view, so for footage walk in place. `mevr anim slowmo <f>` slows our motion only (the clip, the hair
simulation, the driver's walk) by f; the world's `TimeDilation` didn't reach a conversation character's pose updates.

Seamless since 2026-11-19 (the owner: the hair "re-triggers" when the animation restarts): the loop is closed (`clip::At`:
the turn and height from its last frame to its first spread over the whole loop, so the wrap has no jump), a new clip blends in
over 0.4 s from the clip before or the game's own pose (`engine/ClipPose`), and `turn` is eased at 240 degrees a second and
counted from the character's facing when it was first driven (0, 90, 180: facing the player, side-on, facing away, whatever
played before; the walk's turnarounds eased too). The hair simulation resets on a head jump past 0.5 m or a turn past 60
degrees in one step: an instant turn or pose did that.

A blend out since 2026-12-05 (`clip_pose::Release`, the movement driver's return to the game). Not yet: playing a clip once
(no loop), and a compact binary form if clips ship.

## Footage

Snapshots are 3-4 s apart, so motion can't be judged from them at full speed. `tools/footage.ps1` slows our motion (`mevr
anim slowmo`), takes snapshots at a steady interval, puts the speed back and crops the frames into a GIF timed at the
motion's real rate (each frame lasts its capture gap times the slow motion):

```powershell
# Miranda in front, then walking in place side-on (look at one snapshot first: is she in the crop?).
tools/console.ps1 "mevr hair bring miranda 0" "mevr anim clip miranda walk-sway 1 0 0 90"
tools/footage.ps1 -Frames 80 -Dilation 0.01 -Crop '0.30,0.42,0.40,0.58' -Scale 0.4 -Out miranda-walk.gif
```

`-Dilation 0.01` with the snapshots' ~3.8 s gives about 26 frames per second of motion; 80 frames take five minutes and show
two loops of the walk. The physics takes the same steps as at full speed, only spread out; the game's own animation (the
face, idle gestures) is not slowed. For an A/B, record the same again after `mevr hair off` (`auto` after). Output and
frames: `%LOCALAPPDATA%\MEVR\footage\<stamp>` (game images: local only). First run 2026-11-19, ME3's Miranda outside her
apartment (research/trilogy-hair.md "Footage").

## Licences and data

- ARDY: code Apache-2.0, Core checkpoints the NVIDIA Open Model Agreement (as read 2026-11-19: commercial use allowed, outputs
  not claimed). Its outputs are our generated content; recheck the agreement's wording before a clip ships, and list it in
  `NOTICE.md` then.
- Skeleton TSVs come from the player's game files: they stay local, never committed or shipped. A shipped clip carries only
  bone names and our rotations.
- `skeleton-export` links Legendary Explorer's library: GPL-3.0-only, like `tools/conversation-scan`.

### Portable seat take

Run `python tools/motion/ardy-clip.py seat-payload <retargeted-seat-file> <output>/SkycarPassenger.mevrclip.json`
after retargeting the existing ARDY seat-passenger take. This packaging step does not generate motion.
It preserves all 160 frames at 20 Hz and the 21 mapped rotations in each frame. The vehicle supplies the seat
anchor and the game supplies its own skeleton. Do not distribute the development JSON, TSV or source captures.
The release script checks the reviewed compact file hash. Regeneration with another take needs another review.
The driver loads the package file from ASI. A named developer clip remains an explicit console override.

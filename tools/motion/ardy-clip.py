# SPDX-License-Identifier: MIT
"""Generated animation for MEVR: NVIDIA ARDY text-to-motion, retargeted onto a Mass Effect skeleton (tools/motion/README.md).

The flow, one subcommand per step (each writes into the clip's folder, default %LOCALAPPDATA%\\MEVR\\motion\\<name>):

  generate   ARDY (in WSL2, the game-asset-pipeline's install) from a prompt and seed -> <name>.npz + generate.json
  skeleton   a skeletal mesh's reference skeleton from the player's game files (tools/motion/skeleton-export) -> <mesh>.tsv
  retarget   the .npz onto that skeleton -> <name>.mevrclip.json (the clip), <name>-check.png, retarget.json (the checks)
  metrics    walk measures of a .npz: hip sway, pelvis roll, feet crossing, pace, the best one-stride loop
  self-test  the retarget on synthetic skeletons and motion, no game or GPU (exit 1 on a failure)

Needs numpy, scipy and matplotlib (the pipeline's py310 env has them): set MEVR_MOTION_PYTHON or run it with that python.
Clips are our generated content (ARDY's outputs, NVIDIA Open Model Agreement); skeleton TSVs are the player's game data and
stay local.

Example (Miranda's ME3 body, the first clip of 2026-11-19):
  python tools/motion/ardy-clip.py generate --name walk-sway --seed 23 --duration 6 \\
      --prompt "a woman walks forward with a seductive, feminine walk, swaying her hips"
  python tools/motion/ardy-clip.py skeleton --game LE3 --package BioD_CitHub_Miranda.pcc --mesh HMF_ARM_MIRa_MDL
  python tools/motion/ardy-clip.py retarget --name walk-sway --skeleton HMF_ARM_MIRa_MDL --loop auto
"""
from __future__ import annotations

import argparse
import datetime
import json
import os
import subprocess
import sys
from pathlib import Path

FORMAT = "mevr-clip"
FORMAT_VERSION = 1
ARDY_MODELS = {"core": "ARDY-Core-RP-20FPS-Horizon40", "core40": "ARDY-Core-RP-20FPS-Horizon40", "core8": "ARDY-Core-RP-20FPS-Horizon8"}
ARDY_LICENSE = "NVIDIA Open Model Agreement (checkpoints); Apache-2.0 (code)"

# ARDY's CoreSkeleton27 (ardy/skeleton/definitions.py), pre-order: the joint index order of its .npz arrays.
CORE = [("Hips", None), ("Spine", "Hips"), ("Spine1", "Spine"), ("Spine2", "Spine1"), ("Spine3", "Spine2"), ("Neck", "Spine3"),
        ("Head", "Neck"), ("RightShoulder", "Spine3"), ("RightArm", "RightShoulder"), ("RightForeArm", "RightArm"),
        ("RightHand", "RightForeArm"), ("RightHandEnd", "RightHand"), ("RightHandThumb1", "RightHand"),
        ("LeftShoulder", "Spine3"), ("LeftArm", "LeftShoulder"), ("LeftForeArm", "LeftArm"), ("LeftHand", "LeftForeArm"),
        ("LeftHandEnd", "LeftHand"), ("LeftHandThumb1", "LeftHand"), ("RightUpLeg", "Hips"), ("RightLeg", "RightUpLeg"),
        ("RightFoot", "RightLeg"), ("RightToeBase", "RightFoot"), ("LeftUpLeg", "Hips"), ("LeftLeg", "LeftUpLeg"),
        ("LeftFoot", "LeftLeg"), ("LeftToeBase", "LeftFoot")]
CI = {name: i for i, (name, _) in enumerate(CORE)}

# The Mass Effect human skeleton (ME1-ME3 bodies share these names) driven from Core: (ME bone, Core joint, Core child that
# gives the bone's direction, ME child that gives it). Without a child the bone takes Core's rotation change only.
# Fingers, face, twist bones, props and hair keep their rest pose relative to their parents.
MAP = [
    ("Pelvis", "Hips", None, None),
    ("LowerBack", "Spine", "Spine1", "Chest"),
    ("Chest", "Spine1", "Spine2", "Chest1"),
    ("Chest1", "Spine2", "Spine3", "Chest2"),
    ("Chest2", "Spine3", "Neck", "Neck"),
    ("Neck", "Neck", "Head", "Head"),
    ("Head", "Head", None, None),
    ("RightCollar", "RightShoulder", "RightArm", "RightShoulder"),
    ("RightShoulder", "RightArm", "RightForeArm", "RightElbow"),
    ("RightElbow", "RightForeArm", "RightHand", "RightWrist"),
    ("RightWrist", "RightHand", "RightHandEnd", "RightMiddleFinger"),
    ("LeftCollar", "LeftShoulder", "LeftArm", "LeftShoulder"),
    ("LeftShoulder", "LeftArm", "LeftForeArm", "LeftElbow"),
    ("LeftElbow", "LeftForeArm", "LeftHand", "LeftWrist"),
    ("LeftWrist", "LeftHand", "LeftHandEnd", "LeftMiddleFinger"),
    ("RightHip", "RightUpLeg", "RightLeg", "RightKnee"),
    ("RightKnee", "RightLeg", "RightFoot", "RightAnkle"),
    ("RightAnkle", "RightFoot", "RightToeBase", "RightToe"),
    ("LeftHip", "LeftUpLeg", "LeftLeg", "LeftKnee"),
    ("LeftKnee", "LeftLeg", "LeftFoot", "LeftAnkle"),
    ("LeftAnkle", "LeftFoot", "LeftToeBase", "LeftToe"),
]

# The ARDY install (the game-asset-pipeline's motion lane: runners/motion_runner.py), overridable like there.
ARDY_WSL_DISTRO = os.environ.get("ARDY_WSL_DISTRO", "Ubuntu")
ARDY_DIR_WSL = os.environ.get("ARDY_DIR_WSL", "/mnt/i/ml/repos/ardy")
ARDY_CONDA_ENV = os.environ.get("ARDY_CONDA_ENV", "ardy")
ARDY_CONDA_SETUP = os.environ.get("ARDY_CONDA_SETUP", "$HOME/miniconda3/etc/profile.d/conda.sh")

REPO = Path(__file__).resolve().parents[2]
GAME_FOLDERS = {"LE1": "ME1", "LE2": "ME2", "LE3": "ME3"}


def motion_root() -> Path:
    return Path(os.environ.get("MEVR_MOTION_DIR") or Path(os.environ.get("LOCALAPPDATA", ".")) / "MEVR" / "motion")


def clip_dir(name: str) -> Path:
    d = motion_root() / name
    d.mkdir(parents=True, exist_ok=True)
    return d


def skeleton_path(mesh: str) -> Path:
    p = Path(mesh)
    if p.suffix.lower() == ".tsv" and p.exists():
        return p
    return motion_root() / "skeletons" / (mesh + ".tsv")


def to_wsl(path: Path) -> str:
    p = str(path.resolve())
    return "/mnt/" + p[0].lower() + p[2:].replace("\\", "/")


# ---- generate ----------------------------------------------------------------------------------------------------------

ARDY_FPS = 20.0  # Core's frame rate (its npz says so; the path constraint is written per frame before there is one)


def path_frames(speed, duration, ramp, radius=0.0, fps=ARDY_FPS, angle=0.0):
    """The path per frame: distance s along it (m), its ground point (x, z) and its heading (radians; 0 = +Z, positive turns
    toward +X, her left: heading = atan2 of the hips' z over -x, ARDY's motion_rep/tools.py, with the right hip at -X).
    Eases from standing to `speed` over `ramp` seconds; `radius` > 0 an arc to her left, < 0 to her right, 0 straight.
    `angle` (degrees, straight paths only): the path runs that far from her facing, + to her left (90 sideways to the left,
    180 backwards), while she keeps facing +Z (heading 0): a diagonal run, a sidestep, a backpedal."""
    import numpy as np
    if angle and radius:
        raise ValueError("a path at an angle is straight: --path-angle with --curve isn't supported")
    n = int(round(duration * fps))
    t = np.arange(n) / fps
    if ramp > 0:  # s(t) = v (t - ramp/2) after the ramp, a smooth (quadratic) start before it
        dist = np.where(t < ramp, speed * t * t / (2 * ramp), speed * (t - ramp / 2))
    else:
        dist = speed * t
    if radius == 0:
        a = np.radians(angle)
        return dist, np.stack([dist * np.sin(a), dist * np.cos(a)], axis=1), np.zeros(n)
    theta = dist / radius
    return dist, np.stack([radius * (1 - np.cos(theta)), radius * np.sin(theta)], axis=1), theta


def path_constraint(speed, duration, ramp, radius=0.0, fps=ARDY_FPS, angle=0.0):
    """ARDY's root path constraint (its constraints.py 'root2d'): the root on the ground (x, z in metres, ARDY's Y-up frame)
    at every frame along the path (path_frames), facing along it (or +Z for a path at an angle). Without one ARDY's runs run
    2-3 s and then stop whatever the prompt says, and drift off the line."""
    _, xz, heading = path_frames(speed, duration, ramp, radius, fps, angle)
    n = len(xz)
    return [{"type": "root2d", "frame_indices": list(range(n)), "root_2d": [[float(x), float(z)] for x, z in xz],
             "global_root_heading": [float(h) for h in heading]}]


def straighten(npz, speed, duration, ramp, radius):
    """A turning motion carried into its path's own frame: every frame turned by minus the path's heading about the path's
    point and laid along +Z at its distance, so an arc becomes a straight run that keeps the turn's body (the lean, the
    inside foot crossing, the head into the turn) and loops like any straight one; the game turns the character at
    speed / radius. The raw motion stays beside it as <name>.raw.npz. Feet planted in this frame slide by the turn while
    down (a foot 15 cm off the path, a quarter second down, 1 rad/s: about 4 cm)."""
    import numpy as np
    raw = npz.with_suffix(".raw.npz")
    os.replace(npz, raw)
    with np.load(raw, allow_pickle=True) as z:
        d = {k: z[k] for k in z.files}
    T = len(d["posed_joints"])
    dist, xz, heading = path_frames(speed, duration, ramp, radius, float(d["fps"]))
    dist, xz, heading = dist[:T], xz[:T], heading[:T]
    c, s_ = np.cos(heading), np.sin(heading)
    # Rotation about Y by -heading (ARDY's Y up): x' = c x - s z, z' = s x + c z turns the facing (sin h, cos h) onto +Z.
    Ry = np.zeros((T, 3, 3)); Ry[:, 0, 0] = c; Ry[:, 0, 2] = -s_; Ry[:, 1, 1] = 1; Ry[:, 2, 0] = s_; Ry[:, 2, 2] = c
    point = np.stack([xz[:, 0], np.zeros(T), xz[:, 1]], axis=1)
    along = np.stack([np.zeros(T), np.zeros(T), dist], axis=1)

    def move(p):  # positions (T, ..., 3)
        q = p - point.reshape((T,) + (1,) * (p.ndim - 2) + (3,))
        q = np.einsum("tij,t...j->t...i", Ry, q)
        return q + along.reshape((T,) + (1,) * (p.ndim - 2) + (3,))
    d["posed_joints"] = move(d["posed_joints"])
    for k in ("root_positions", "smooth_root_pos"):
        if k in d:
            d[k] = move(d[k][:, None, :])[:, 0, :]
    d["global_rot_mats"] = np.einsum("tij,tkjl->tkil", Ry, d["global_rot_mats"])
    L = d["local_rot_mats"].copy(); L[:, 0] = np.einsum("tij,tjl->til", Ry, L[:, 0]); d["local_rot_mats"] = L
    if "global_root_heading" in d:
        h = np.arctan2(d["global_root_heading"][:, 1], d["global_root_heading"][:, 0]) - heading
        d["global_root_heading"] = np.stack([np.cos(h), np.sin(h)], axis=1)
    np.savez(npz, **d)
    return {"radiusM": radius, "turnDegPerS": float(np.degrees(speed / radius)), "side": "left" if radius > 0 else "right"}


def cmd_generate(a) -> int:
    if "." in a.name:  # with_suffix and generate.py's --output read "arc-L1.5" as "arc-L1" with the extension ".5"
        print(f"a motion's name can't hold a dot ({a.name!r}: write 1p5 for 1.5)", file=sys.stderr)
        return 2
    out = clip_dir(a.name)
    stem = out / a.name
    npz = stem.with_suffix(".npz")
    samples = max(1, a.samples)
    names = [a.name] if samples == 1 else [f"{a.name}-{i:02d}" for i in range(samples)]
    if all((clip_dir(n) / (n + ".npz")).exists() for n in names) and not a.force:
        print(f"{names[0]} exists (--force regenerates)")
        return 0
    extra = (f"--diffusion_steps {a.steps} " if a.steps else "") + (f"--cfg_weight {a.cfg} " if a.cfg else "")
    path = None
    if a.path_angle and (a.curve or a.path is None):
        print("--path-angle needs --path and no --curve (a path at an angle is straight)", file=sys.stderr)
        return 2
    if a.path is not None:
        path = path_constraint(a.path, a.duration, a.path_ramp, a.curve, angle=a.path_angle)
        constraints = out / "constraints.json"
        constraints.write_text(json.dumps(path), encoding="utf-8")
        extra += f"--constraints {to_wsl(constraints)} "
    if samples > 1:
        extra += f"--num_samples {samples} "
    cmd = (f'source "{ARDY_CONDA_SETUP}" 2>/dev/null || true; cd "{ARDY_DIR_WSL}" && conda run -n {ARDY_CONDA_ENV} '
           f'python scripts/generate.py "$ARDY_PROMPT" --model {a.model} --duration {a.duration} --seed {a.seed} {extra}'
           f'--output {to_wsl(stem)}')
    env = dict(os.environ)
    env["ARDY_PROMPT"] = a.prompt  # through the environment: bash never word-splits the prompt
    env["WSLENV"] = "ARDY_PROMPT/u" + (":" + env["WSLENV"] if env.get("WSLENV") else "")
    print(f"ARDY {a.model}: {a.duration} s, seed {a.seed}, {samples} sample(s)"
          + (f", path {a.path} m/s" if path else "") + (f", curve radius {a.curve} m" if path and a.curve else "")
          + (f", {a.path_angle:+g} deg from her facing" if path and a.path_angle else "")
          + f": {a.prompt!r}")
    proc = subprocess.run(["wsl", "-d", ARDY_WSL_DISTRO, "--", "bash", "-lc", cmd], env=env, text=True,
                          capture_output=True, encoding="utf-8", errors="replace")
    # One sample: <stem>.npz; several: a folder <stem>/ holding <name>_00.npz ... (generate.py's --output), each moved to
    # its own clip folder <name>-00/ so retarget and the sheets treat them like any motion.
    made = [npz] if samples == 1 else [stem / f"{a.name}_{i:02d}.npz" for i in range(samples)]
    if proc.returncode != 0 or not all(m.exists() for m in made):
        print(proc.stdout[-1500:], proc.stderr[-1500:], sep="\n", file=sys.stderr)
        print("ARDY generation failed", file=sys.stderr)
        return 1
    meta = {"generator": "ARDY", "model": ARDY_MODELS.get(a.model, a.model), "license": ARDY_LICENSE, "prompt": a.prompt,
            "seed": a.seed, "duration": a.duration, "steps": a.steps, "cfg": a.cfg,
            "path": None if path is None else {"speed": a.path, "ramp": a.path_ramp, "curveRadiusM": a.curve,
                                               "angleDeg": a.path_angle},
            "generated": datetime.datetime.now().isoformat(timespec="seconds")}
    rc = 0
    scores = []
    for i, (n, m) in enumerate(zip(names, made)):
        dst = clip_dir(n) / (n + ".npz")
        if m != dst:
            os.replace(m, dst)
        turn = straighten(dst, a.path, a.duration, a.path_ramp, a.curve) if path and a.curve else None
        (clip_dir(n) / "generate.json").write_text(json.dumps(dict(meta, sample=i, turn=turn), indent=2), encoding="utf-8")
        print(f"-> {dst}")
        rc |= cmd_metrics(argparse.Namespace(npz=str(dst), name=None))
        scores.append((n, motion_score(dst, a.path, a.path_angle)))
    if samples > 1:
        if stem.is_dir():
            if not any(stem.iterdir()):
                stem.rmdir()
        print_scores(scores)
    return rc


def motion_score(npz, speed=None, angle=0.0):
    """How usable a generated motion is as a loop source (lower is better): heading drift, sideways wander off the
    path (a path `angle` degrees from her facing, + left, runs along (sin, cos) of it in x, z), speed unevenness over the
    moving frames (coefficient of variation), the best loop's distance, and, with a path, how far its pace is from the asked
    speed. ARDY's own foot-skating clean-up has already run on the npz."""
    import numpy as np
    d = np.load(npz, allow_pickle=True)
    P, fps = d["posed_joints"], float(d["fps"])
    hips = P[:, CI["Hips"]][:, [0, 2]]
    right = P[:, CI["RightUpLeg"]] - P[:, CI["LeftUpLeg"]]
    yaw = np.degrees(np.unwrap(np.arctan2(right[:, 2], right[:, 0])))
    mv = moving_frames(P, fps)
    v = np.r_[0.0, np.linalg.norm(np.diff(hips, axis=0), axis=1)] * fps
    k = max(1, int(fps / 2))
    vs = np.convolve(v, np.ones(k) / k, mode="same")
    sel = mv if mv is not None else np.ones(len(P), bool)
    sel[:k] = False; sel[-k:] = False
    pace = float(vs[sel].mean()) if sel.any() else 0.0
    cv = float(vs[sel].std() / max(pace, 1e-6)) if sel.any() else 0.0
    across = np.array([np.cos(np.radians(angle)), -np.sin(np.radians(angle))])
    wander = float(np.ptp(hips @ across))  # off the path's line (along +Z unless at an angle: x is sideways)
    loop = best_loop(d["local_rot_mats"], fps, LOOP_SECONDS["run" if mv is not None else "idle"], mv)
    s = {"pace": pace, "moving": float(sel.mean()), "drift": float(abs(yaw[-1] - yaw[0])), "wander": wander,
         "speedCv": cv, "loop": loop["distance"] if loop else 9.0}
    s["score"] = (s["drift"] / 10 + s["wander"] * 2 + s["speedCv"] * 4 + s["loop"] * 10
                  + (abs(pace - speed) / max(speed, 0.5) * 4 if speed else 0.0) + (1 - s["moving"]) * (2 if speed else 0))
    return s


def print_scores(scores):
    print(f"{'sample':24s} score  pace m/s  moving  drift deg  wander m  speed cv  loop")
    for n, s in sorted(scores, key=lambda x: x[1]["score"]):
        print(f"{n:24s} {s['score']:5.2f}  {s['pace']:8.2f}  {s['moving'] * 100:5.0f}%  {s['drift']:9.1f}  {s['wander']:8.2f}  "
              f"{s['speedCv']:8.2f}  {s['loop']:.3f}")


# ---- skeleton ----------------------------------------------------------------------------------------------------------

def cmd_skeleton(a) -> int:
    package = Path(a.package)
    if not package.exists():
        cooked = Path(a.game_root) / "Game" / GAME_FOLDERS[a.game] / "BioGame" / "CookedPCConsole"
        package = cooked / a.package
    if not package.exists():
        print(f"no package {package}", file=sys.stderr)
        return 1
    out = skeleton_path(a.mesh)
    out.parent.mkdir(parents=True, exist_ok=True)
    project = REPO / "tools" / "motion" / "skeleton-export"
    args = ["dotnet", "run", "--project", str(project), "-c", "Release", "--", str(package), a.mesh, str(out), "--game", a.game]
    return subprocess.run(args).returncode


# ---- the retarget ------------------------------------------------------------------------------------------------------

def load_skeleton(path: Path):
    import numpy as np
    names, parents, pos, quat = [], [], [], []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        f = line.split("\t")
        names.append(f[1]); parents.append(int(f[2]))
        pos.append([float(x) for x in f[3:6]]); quat.append([float(x) for x in f[6:10]])
    return names, np.array(parents), np.array(pos), np.array(quat)


def forward_kinematics(parents, pos, rots):
    """World (component-space) rotations and positions from local ones: W_b = W_p * L_b, P_b = P_p + W_p(t_b)."""
    import numpy as np
    n = len(parents)
    world = [None] * n
    points = np.zeros((n, 3))
    for i in range(n):
        p = parents[i]
        if p < 0:
            world[i] = rots[i]; points[i] = pos[i]
        else:
            world[i] = world[p] * rots[i]; points[i] = points[p] + world[p].apply(pos[i])
    return world, points


def swing(a, b):
    import numpy as np
    from scipy.spatial.transform import Rotation as R
    a = a / np.linalg.norm(a); b = b / np.linalg.norm(b)
    axis = np.cross(a, b); s = np.linalg.norm(axis); c = float(np.dot(a, b))
    if s < 1e-9:
        if c > 0:
            return R.identity()
        ortho = np.cross(a, [1.0, 0, 0]) if abs(a[0]) < 0.9 else np.cross(a, [0, 1.0, 0])
        return R.from_rotvec(np.pi * ortho / np.linalg.norm(ortho))
    return R.from_rotvec(axis / s * np.arctan2(s, c))


def ardy_to_ue(posed_first_frame):
    """ARDY is Y up, +Z forward, metres; UE is X forward, Y right, Z up, units (cm). The side is read from the legs."""
    import numpy as np
    right_minus_left_x = posed_first_frame[CI["RightUpLeg"], 0] - posed_first_frame[CI["LeftUpLeg"], 0]
    return np.array([[0, 0, 1.0], [1.0 if right_minus_left_x > 0 else -1.0, 0, 0], [0, 1.0, 0]])


# The posture correction (README "Posture"): these bones' average deviation from the skeleton's own rest pose (upright),
# measured in the body's heading frame over the loop, is taken out; the motion around it stays. ARDY's walks lean back from
# the hips with the head pushed forward (the owner, 2026-11-19: "the posture is bad").
POSTURE_BONES = ("Pelvis", "LowerBack", "Chest", "Chest1", "Chest2", "Neck", "Head")


def heading(rot_pelvis, rest_pelvis):
    """The body's heading at a frame: a rotation about up (Z) by the yaw of the pelvis's rest forward (+X) as posed."""
    import numpy as np
    from scipy.spatial.transform import Rotation as R
    f = (rot_pelvis * rest_pelvis.inv()).apply([1.0, 0.0, 0.0])
    return R.from_euler("z", float(np.arctan2(f[1], f[0])))


def parse_posture_bones(text):
    """'Pelvis=0,LowerBack=0.3,...' -> per-bone strengths (bones not named: 1)."""
    strengths = {b: 1.0 for b in POSTURE_BONES}
    for part in (text or "").split(","):
        if "=" in part:
            name, value = part.split("=", 1)
            name = name.strip()
            if name not in strengths:
                raise SystemExit(f"--posture-bones: {name} isn't one of {', '.join(POSTURE_BONES)}")
            strengths[name] = float(value)
    return strengths


# ---- Landmark limbs (README "Hands and feet by landmark") -----------------------------------------------------------------
# Angles alone put ARDY's hands where its own body is: broad shoulders (38 cm) over narrow hip joints (19), a neutral build;
# on a Mass Effect woman (31 over 22) a hand on the hip lands inside her. A hand near ARDY's body is placed instead at the same
# place on the skeleton's own body (its mesh's torso vertices, `<mesh>.verts.csv`, tools/rig's `inspect --dump`), with ARDY's
# clearance, by two-bone IK; the feet keep ARDY's stance across the body.

# A torso vertex rides the first of these its heaviest bone is or descends from (soft tissue, twists: their mapped parent).
BODY_BONES = ("Pelvis", "LowerBack", "Chest", "Chest1", "Chest2", "Neck", "RightHip", "LeftHip")
BODY_ALIASES = {"BreastLeft": "Chest2", "BreastRight": "Chest2", "GluteLeft": "Pelvis", "GluteRight": "Pelvis",
                "RightHipTwist1": "RightHip", "LeftHipTwist1": "LeftHip"}
# Which hands touch (README "Hands and feet by landmark"): ARDY's joints carry no surface and its hands hover (a hand on the
# hip 14-17 cm off the refitted body, hanging hands 9-18), so distance alone can't tell. A hand touches when it is near
# (NEAR..TOUCH cm off ARDY's refitted body), its elbow bent (ELBOW_BENT degrees: ARDY's hanging arms bend 35-50, hands on hips
# and behind the back 80-100), it is nearest the hips, waist or lower back (CONTACT_BONES, the only surfaces searched) and it comes to the body from
# the side or behind, not ahead (HAND_AHEAD: the cosine of its offset with the body's forward; folded hands rest on the other
# arm in front of the chest). The palm's centre then sits CLEAR off this body's surface, further by ARDY's gap beyond TOUCH
# while fading in.
HAND_NEAR, HAND_TOUCH, HAND_CLEAR = 20.0, 16.0, 3.0
ELBOW_BENT = (60.0, 80.0)
HAND_AHEAD = (0.4, 0.7)
HANDS_CLASP = (14.0, 18.0)  # cm between ARDY's palms: together (clasped behind the back: 11-13; folded arms 21), they move as one
HANG_BENT = (50.0, 65.0)  # degrees of ARDY's elbow: hanging under the first (its hanging arms bend 35-50), none past the second
HANG_DOWN = (0.6, 0.8)  # the palm this many arm lengths below the shoulder: hanging (an arm out to the side or raised is not)
WRIST_KEEP = 0.35  # of a hanging hand's bend off her rest wrist kept (ARDY's hanging wrists bend 30-73 degrees: hands flared out)
ELBOW_RELAX, HANG_STRAIGHT = 0.5, 0.96  # a hanging arm straightens that share of the way to that much of its length
IK_REACH = 0.985  # of an arm's length: its IK's farthest reach, the elbow never straighter than ~20 degrees bent
CONTACT_BONES = ("Pelvis", "LowerBack", "Chest", "RightHip", "LeftHip")
ARMS = (("Right", "RightShoulder", "RightElbow", "RightWrist", "RightMiddleFinger", "RightHand", "RightHandEnd"),
        ("Left", "LeftShoulder", "LeftElbow", "LeftWrist", "LeftMiddleFinger", "LeftHand", "LeftHandEnd"))
LEGS = (("Right", "RightHip", "RightKnee", "RightAnkle", "RightFoot"), ("Left", "LeftHip", "LeftKnee", "LeftAnkle", "LeftFoot"))


def verts_path(mesh: str) -> Path:
    return motion_root() / "skeletons" / (mesh + ".verts.csv")


def load_body(path: Path, names):
    """The torso's vertices of a tools/rig `inspect --dump` (the mesh's bind pose, game units) and the BODY_BONES bone each
    rides: (points [N,3], bone names [N]). Vertices of other bones (arms, hands, lower legs) are left out."""
    import csv
    import numpy as np
    pts, bones = [], []
    with path.open(encoding="utf-8") as f:
        for row in csv.DictReader(f):
            heavy = max(range(4), key=lambda k: float(row[f"w{k}"] or 0))
            b = row[f"b{heavy}"]
            b = BODY_ALIASES.get(b, b)
            if b in BODY_BONES and b in names:
                pts.append([float(row["x"]), float(row["y"]), float(row["z"])]); bones.append(b)
    if not pts:
        raise SystemExit(f"{path}: no torso vertices")
    return np.array(pts), bones


def body_normals(verts, neighbours=12, slice_cm=3.0):
    """Outward normals of a vertex cloud (the dump has none): each vertex's least-spread direction over its nearest
    neighbours, turned away from the middle of the vertices at its height (within slice_cm)."""
    import numpy as np
    from scipy.spatial import cKDTree
    _, near = cKDTree(verts).query(verts, k=neighbours)
    spread = verts[near] - verts[near].mean(axis=1, keepdims=True)
    normals = np.linalg.eigh(np.einsum("nki,nkj->nij", spread, spread))[1][:, :, 0]
    order = np.argsort(verts[:, 2]); z = verts[order, 2]
    lo, hi = np.searchsorted(z, verts[:, 2] - slice_cm), np.searchsorted(z, verts[:, 2] + slice_cm)
    xy = np.concatenate([[[0.0, 0.0]], np.cumsum(verts[order, :2], axis=0)])
    middle = (xy[hi] - xy[lo]) / np.maximum(hi - lo, 1)[:, None]
    away = np.concatenate([verts[:, :2] - middle, np.zeros((len(verts), 1))], axis=1)
    return normals * np.where((normals * away).sum(axis=1) < 0, -1.0, 1.0)[:, None]


def two_bone(a, b, c, target, pole, reach=1.0):
    """Two-bone IK: the joint `b` bent toward `pole` so that `c` reaches `target` (clamped to reach). Returns (b', c')."""
    import numpy as np
    l1, l2 = np.linalg.norm(b - a), np.linalg.norm(c - b)
    to = target - a
    d = float(np.clip(np.linalg.norm(to), abs(l1 - l2) + 1e-3, reach * (l1 + l2) - 1e-3))
    u = to / max(np.linalg.norm(to), 1e-9)
    v = (pole - a) - np.dot(pole - a, u) * u
    if np.linalg.norm(v) < 1e-6:
        v = (b - a) - np.dot(b - a, u) * u
    v = v / max(np.linalg.norm(v), 1e-9)
    cos_a = np.clip((l1 * l1 + d * d - l2 * l2) / (2 * l1 * d), -1, 1)
    b2 = a + l1 * (cos_a * u + np.sqrt(1 - cos_a * cos_a) * v)
    return b2, a + u * d


def set_chain(world, points, i_a, i_b, i_c, b_new, c_new):
    """Turns bones a and b (world rotations) so that b's joint and c's joint land on b_new and c_new; c keeps its world
    rotation (the hand's or foot's orientation)."""
    q1 = swing(points[i_b] - points[i_a], b_new - points[i_a])
    world[i_a] = q1 * world[i_a]
    world[i_b] = q1 * world[i_b]
    c_turned = b_new + q1.apply(points[i_c] - points[i_b])
    world[i_b] = swing(c_turned - b_new, c_new - b_new) * world[i_b]


def place_limbs(base, targets, body, stance, G, P, M, scale, names, index, rest_world, rest_points, smooth=2, hang=None):
    """The landmark pass over a retarget's first pose (`base`: per frame world rotations, locals, points, shift). Hands:
    ARDY's palm near ARDY's body (the skeleton's torso vertices refitted to ARDY's hip and shoulder widths and carried by
    ARDY's bones) goes to the same vertex of this body, out along its surface by HAND_CLEAR, faded
    in from HAND_NEAR to HAND_TOUCH, the goal smoothed over 2*smooth+1 frames, by two-bone IK (the elbow toward its angle-mapped place, the hand's
    orientation kept). Stance: each ankle's offset across the body from the hips is ARDY's (leg IK, the foot's orientation
    kept). Writes the turned upper arms, elbows, hips and knees into `targets`; returns (bones placed, report)."""
    import numpy as np
    from scipy.spatial import cKDTree
    from scipy.spatial.transform import Rotation as R, Slerp
    T = len(base)
    core_of = {me: (cj, cc, mc) for me, cj, cc, mc in MAP}
    PA = np.einsum("ij,tkj->tki", M, P) * 100.0 * scale  # ARDY's joints, UE axes, at the skeleton's size
    pelvis = index["Pelvis"]
    placed, report, weight_of, hang_of = set(), {}, {}, {}
    goals = {}
    if body is not None:
        verts, vbones = body
        vbones = np.array(vbones)
        rel = verts - rest_points[[index[b] for b in vbones]]
        normals = body_normals(verts)
        contact = np.nonzero(np.isin(vbones, CONTACT_BONES))[0]  # the surfaces a hand rests on
        core_rest = {}
        for name, par in CORE:
            core_rest[name] = (np.zeros(3) if par is None else
                               core_rest[par] + M @ (G[0, CI[par]].T @ (P[0, CI[name]] - P[0, CI[par]])) * 100.0 * scale)
        hips_ratio = (np.linalg.norm(core_rest["RightUpLeg"] - core_rest["LeftUpLeg"])
                      / np.linalg.norm(rest_points[index["RightHip"]] - rest_points[index["LeftHip"]]))
        shoulders_ratio = (np.linalg.norm(core_rest["RightArm"] - core_rest["LeftArm"])
                           / np.linalg.norm(rest_points[index["RightShoulder"]] - rest_points[index["LeftShoulder"]]))
        z0, z1 = rest_points[pelvis, 2], rest_points[index["RightShoulder"], 2]
        across = hips_ratio + (shoulders_ratio - hips_ratio) * np.clip((verts[:, 2] - z0) / (z1 - z0), 0, 1)
        across[np.isin(vbones, ["RightHip", "LeftHip"])] = 1.0  # a thigh's flesh about its own (moved) joint
        rel_ardy = rel * np.stack([np.ones(len(rel)), across, np.ones(len(rel))], axis=1)
        groups = {b: np.where(vbones == b)[0] for b in set(vbones.tolist())}
        align_dir = {}
        for b in groups:
            cj, cc, mc = core_of[b]
            core_dir = M @ (G[0, CI[cj]].T @ (P[0, CI[cc]] - P[0, CI[cj]])) if cc else None
            align_dir[b] = swing(rest_points[index[mc]] - rest_points[index[b]], core_dir) if cc else R.identity()
        report["body"] = {"vertices": int(len(verts)), "hipsRatio": float(hips_ratio), "shouldersRatio": float(shoulders_ratio)}
        raw = {s: np.zeros((T, 3)) for s, *_ in ARMS}
        weight = {s: np.zeros(T) for s, *_ in ARMS}
        palm0 = {s: np.zeros((T, 3)) for s, *_ in ARMS}
        gap_before = {s: [] for s, *_ in ARMS}
        gap_ardy = {s: np.zeros(T) for s, *_ in ARMS}
        palm_ardy = {s: np.zeros((T, 3)) for s, *_ in ARMS}
        bends = {s: np.zeros(T) for s, *_ in ARMS}
        downs = {s: np.zeros(T) for s, *_ in ARMS}  # how far below the shoulder the palm hangs, in arm lengths
        for t in range(T):
            world, _, points, _ = base[t]
            va = np.zeros_like(verts); vm = np.zeros_like(verts); ra, rm = {}, {}
            for b, ids in groups.items():
                cj = core_of[b][0]
                ra[b] = R.from_matrix(M @ G[t, CI[cj]] @ M.T) * align_dir[b]
                va[ids] = PA[t, CI[cj]] + ra[b].apply(rel_ardy[ids])
                rm[b] = world[index[b]] * rest_world[index[b]].inv()
                vm[ids] = points[index[b]] + rm[b].apply(rel[ids])
            tree, own = cKDTree(va[contact]), cKDTree(vm)
            for s, sh, el, wr, mf, hand, hand_end in ARMS:
                pa = PA[t, CI[hand]] + 0.5 * (PA[t, CI[hand_end]] - PA[t, CI[hand]])
                pm = points[index[wr]] + 0.5 * (points[index[mf]] - points[index[wr]])
                d, k = tree.query(pa)
                k = contact[k]
                gap_ardy[s][t] = d
                b = vbones[k]
                upper = PA[t, CI[hand.replace("Hand", "ForeArm")]] - PA[t, CI[hand.replace("Hand", "Arm")]]
                lower = PA[t, CI[hand]] - PA[t, CI[hand.replace("Hand", "ForeArm")]]
                bend = np.degrees(np.arccos(np.clip(np.dot(upper, lower) / np.linalg.norm(upper) / np.linalg.norm(lower), -1, 1)))
                # The surface's outward normal at the vertex, on this body; ARDY's palm inside its refitted body (it runs
                # thin) counts as touching.
                out = rm[b].apply(normals[k])
                if np.dot(pa - va[k], ra[b].apply(normals[k])) < 0:
                    d = 0.0
                ahead = np.dot(out, heading(world[pelvis], rest_world[pelvis]).apply([1.0, 0.0, 0.0]))
                w = (float(np.clip((HAND_NEAR - d) / (HAND_NEAR - HAND_TOUCH), 0.0, 1.0))
                     * float(np.clip((bend - ELBOW_BENT[0]) / (ELBOW_BENT[1] - ELBOW_BENT[0]), 0.0, 1.0))
                     * float(np.clip((HAND_AHEAD[1] - ahead) / (HAND_AHEAD[1] - HAND_AHEAD[0]), 0.0, 1.0)))
                w = w * w * (3.0 - 2.0 * w)
                goal = vm[k] + out * (HAND_CLEAR + max(0.0, d - HAND_TOUCH))
                raw[s][t], weight[s][t], palm0[s][t] = pm + w * (goal - pm), w, pm
                palm_ardy[s][t], bends[s][t] = pa, bend
                arm = PA[t, CI[hand.replace("Hand", "Arm")]]
                downs[s][t] = (arm[2] - pa[2]) / (np.linalg.norm(upper) + np.linalg.norm(lower) + 0.5 * np.linalg.norm(PA[t, CI[hand_end]] - PA[t, CI[hand]]))
                if w > 0.5:  # the angle-mapped palm's distance to this body, negative inside
                    g0, k0 = own.query(pm)
                    inside = np.dot(pm - vm[k0], rm[vbones[k0]].apply(normals[k0])) < 0
                    gap_before[s].append((-g0 if inside else g0, d))
        # Hands together in ARDY (clasped behind the back, one holding the other's wrist) move together: the one placed more
        # takes the other along by its own move, faded in from HANDS_CLASP[1] to [0] cm apart.
        apart = np.linalg.norm(palm_ardy["Right"] - palm_ardy["Left"], axis=1)
        together = np.clip((HANDS_CLASP[1] - apart) / (HANDS_CLASP[1] - HANDS_CLASP[0]), 0.0, 1.0)
        report["body"]["claspedFrames"] = int((together > 0.5).sum())
        for t in np.nonzero(together)[0]:
            lead, other = ("Right", "Left") if weight["Right"][t] >= weight["Left"][t] else ("Left", "Right")
            c = together[t]
            move = (1 - c) * (raw[other][t] - palm0[other][t]) + c * (raw[lead][t] - palm0[lead][t])
            raw[other][t] = palm0[other][t] + move
            weight[other][t] = max(weight[other][t], c * weight[lead][t])
        # Hanging arms (README "Hanging arms"): ARDY's hang back and out (palms 9-11 cm behind the pelvis, at her back's
        # surface, and 2-19 cm off her side: an invisible rail behind her). Their average place, in the body's heading frame,
        # moves to beside her thigh (`hang`: front to back at the thigh's middle + fwd, out from her side by out cm), each
        # frame's swing about it kept; faded by the elbow (straight: hanging) and away where the hand touches.
        if hang and hang.get("strength", 0) > 0:
            heads = [heading(base[t][0][pelvis], rest_world[pelvis]) for t in range(T)]
            for s, sign in (("Right", 1.0), ("Left", -1.0)):
                hw = ((1.0 - weight[s]) * np.clip((HANG_BENT[1] - bends[s]) / (HANG_BENT[1] - HANG_BENT[0]), 0.0, 1.0)
                      * np.clip((downs[s] - HANG_DOWN[0]) / (HANG_DOWN[1] - HANG_DOWN[0]), 0.0, 1.0))
                if hw.sum() < 1.0:
                    continue
                local = np.array([heads[t].inv().apply(palm0[s][t] - base[t][2][pelvis]) for t in range(T)])
                mean = (local * hw[:, None]).sum(axis=0) / hw.sum()
                # The elbow relaxed: ARDY's hanging elbows bend 35-50 degrees; the hand drops until the shoulder-to-palm
                # distance has gone ELBOW_RELAX of the way to HANG_STRAIGHT of the arm's length (place across set below).
                ish = index[s + "Shoulder"]
                shoulder = np.array([heads[t].inv().apply(base[t][2][ish] - base[t][2][pelvis]) for t in range(T)])
                shoulder = (shoulder * hw[:, None]).sum(axis=0) / hw.sum()
                arm_len = (np.linalg.norm(rest_points[index[s + "Elbow"]] - rest_points[ish])
                           + np.linalg.norm(rest_points[index[s + "Wrist"]] - rest_points[index[s + "Elbow"]])
                           + 0.5 * np.linalg.norm(rest_points[index[s + "MiddleFinger"]] - rest_points[index[s + "Wrist"]]))
                drop = 0.0
                for _ in range(2):  # the place across depends on the height (the thigh widens), the height on the place
                    height = mean[2] - drop + rest_points[pelvis, 2]
                    band = verts[(np.abs(verts[:, 2] - height) < 2.0) & (verts[:, 1] * sign > 0)]
                    if len(band) < 10:
                        break
                    side = float((band[:, 1] * sign).max())
                    middle = float(band[:, 0].min() + band[:, 0].max()) / 2.0
                    place = np.array([middle + hang.get("fwd", 0.0), sign * (side + hang.get("out", 3.0))])
                    across = np.linalg.norm(place - shoulder[:2])
                    down = shoulder[2] - mean[2]
                    now = np.hypot(across, down)
                    want = now + hang.get("relax", ELBOW_RELAX) * max(0.0, HANG_STRAIGHT * arm_len - now)
                    drop = float(np.sqrt(max(want * want - across * across, down * down)) - down)
                if len(band) < 10:
                    continue
                shift = np.array([place[0] - mean[0], place[1] - mean[1], -drop]) * hang["strength"]
                for t in range(T):
                    raw[s][t] = raw[s][t] + heads[t].apply(shift) * hw[t]
                hang_of[s] = hw
                weight[s] = np.maximum(weight[s], hw * 1e-3)  # placed (the report's contact frames count only touches)
                report[s.lower() + "Hang"] = {"fwdCm": float(mean[0] - middle), "outCm": float(sign * mean[1] - side),
                                              "movedCm": float(np.linalg.norm(shift)), "droppedCm": float(drop * hang["strength"]),
                                              "frames": int((hw > 0.5).sum())}
        for s, sh, el, wr, mf, hand, hand_end in ARMS:
            if weight[s].max() <= 0.0:
                report[s.lower() + "Hand"] = {"contactFrames": 0, "ardyGapMinCm": float(gap_ardy[s].min()),
                                              "ardyGapMedianCm": float(np.median(gap_ardy[s]))}
                continue
            kernel = np.ones(2 * smooth + 1) / (2 * smooth + 1)
            padded = np.pad(raw[s], ((smooth, smooth), (0, 0)), mode="edge")
            goals[s] = np.stack([np.convolve(padded[:, a], kernel, mode="valid") for a in range(3)], axis=1)
            placed.update((sh, el, wr)); weight_of[s] = weight[s]
            moved = np.linalg.norm(goals[s] - palm0[s], axis=1)
            g = np.array(gap_before[s]) if gap_before[s] else np.zeros((0, 2))
            report[s.lower() + "Hand"] = {
                "contactFrames": int((weight[s] > 0.5).sum()), "frames": T,
                "meanMoveCm": float(moved[weight[s] > 0.0].mean()), "maxMoveCm": float(moved.max()),
                "ardyGapCm": float(g[:, 1].mean()) if len(g) else None,
                "gapBeforeCm": float(g[:, 0].mean()) if len(g) else None,
                "ardyGapMinCm": float(gap_ardy[s].min()), "ardyGapMedianCm": float(np.median(gap_ardy[s]))}
    clamped = {s: 0 for s in ("Right", "Left")}
    stance_before, stance_after, stance_ardy = [], [], []
    after_gaps = {s: [] for s in goals}
    for t in range(T):
        world, _, points, _ = base[t]
        w2 = list(world)
        for s, sh, el, wr, mf, hand, hand_end in ARMS:
            if s not in goals:
                continue
            ish, iel, iwr = index[sh], index[el], index[wr]
            pm = points[iwr] + 0.5 * (points[index[mf]] - points[iwr])
            goal_wrist = goals[s][t] - (pm - points[iwr])
            reach = np.linalg.norm(points[iel] - points[ish]) + np.linalg.norm(points[iwr] - points[iel])
            if np.linalg.norm(goal_wrist - points[ish]) > IK_REACH * reach:
                clamped[s] += 1
            b_new, c_new = two_bone(points[ish], points[iel], points[iwr], goal_wrist, points[iel], IK_REACH)
            set_chain(w2, points, ish, iel, iwr, b_new, c_new)
            # The hand: on the body it keeps its world orientation (the palm on the hip); hanging, it follows the forearm (its
            # angle to the forearm kept, not ARDY's world angle: a hand flared out at the wrist), blended by the touch.
            follows = (w2[iel] * world[iel].inv()) * world[iwr]
            hanging = float(hang_of.get(s, np.zeros(T))[t])
            if hanging > 0:  # ARDY's hanging wrists bend 30-73 degrees: keep WRIST_KEEP of that off her rest wrist
                rest_rel = rest_world[iel].inv() * rest_world[iwr]
                rel = w2[iel].inv() * follows
                relaxed = rest_rel * R.from_rotvec((rest_rel.inv() * rel).as_rotvec() * WRIST_KEEP)
                follows = w2[iel] * Slerp([0.0, 1.0], R.concatenate([rel, relaxed]))(hanging)
            touch = float(np.clip(weight_of[s][t], 0.0, 1.0))
            w2[iwr] = Slerp([0.0, 1.0], R.concatenate([follows, world[iwr]]))(touch)
            targets[t][sh], targets[t][el], targets[t][wr] = w2[ish], w2[iel], w2[iwr]
            after_gaps[s].append(np.linalg.norm(c_new - goal_wrist))
        if stance:
            right = heading(world[pelvis], rest_world[pelvis]).apply([0.0, 1.0, 0.0])
            spacing = []
            for s, hip, knee, ankle, foot in LEGS:
                ih, ik_, ia = index[hip], index[knee], index[ankle]
                offset_ardy = np.dot(PA[t, CI[foot]] - PA[t, CI["Hips"]], right)
                offset_own = np.dot(points[ia] - points[pelvis], right)
                goal = points[ia] + right * (offset_ardy - offset_own)
                b_new, c_new = two_bone(points[ih], points[ik_], points[ia], goal, points[ik_])
                set_chain(w2, points, ih, ik_, ia, b_new, c_new)
                targets[t][hip], targets[t][knee] = w2[ih], w2[ik_]
                spacing.append((offset_ardy, offset_own, np.dot(c_new - points[pelvis], right)))
            (ar, ow, af), (al, ol, afl) = spacing
            stance_ardy.append(ar - al); stance_before.append(ow - ol); stance_after.append(af - afl)
    if stance:
        placed.update(b for _, hip, knee, _, _ in LEGS for b in (hip, knee))
        report["stance"] = {"ardyAnklesCm": float(np.mean(stance_ardy)), "beforeCm": float(np.mean(stance_before)),
                            "afterCm": float(np.mean(stance_after))}
    for s in goals:
        report[s.lower() + "Hand"]["reachClampedFrames"] = clamped[s]
        report[s.lower() + "Hand"]["ikMissCm"] = float(np.max(after_gaps[s]))
    return placed, report


# The trunk's transfer (README "The rest-relative trunk"): Core's rest skeleton is an S curve (the lower back 10 degrees
# back, the top of the chest 8 forward, the head 5.8 cm ahead of the upper chest; measured 2026-12-04), ME's nearly
# straight. "direction" swings these bones onto Core's rest directions, so every clip inherits that curve; "rest" leaves
# them in the skeleton's own rest and gives them only Core's rotation from its rest (the motion, its arch and lean kept).
TRUNK_BONES = ("LowerBack", "Chest", "Chest1", "Chest2", "Neck")


def retarget(G, P, names, parents, pos, quat, posture=1.0, window=None, strengths=None, hip_sway=1.0, trunk="direction",
             body=None, stance=False, hang=None):
    """Core world rotations G [T,27,3,3] and positions P [T,27,3] (ARDY axes) onto the skeleton. Returns (frames, world
    points per frame, worst direction error in degrees, hips scale, posture correction per bone in degrees). A frame:
    {"root": xyz, "local": [xyzw per bone]}. `posture` (0..1) takes that share of POSTURE_BONES' average deviation from rest
    out, the average over `window` (frame range, default all). `trunk`: "direction" (TRUNK_BONES point where Core's do) or
    "rest" (they keep the skeleton's rest shape and take Core's change from its rest). `body` (load_body's torso vertices):
    hands near ARDY's body go to the same place on this one; `stance`: the feet keep ARDY's across the body
    (place_limbs)."""
    if trunk not in ("direction", "rest"):
        raise SystemExit(f"--trunk: {trunk} isn't direction or rest")
    rest_relative = set(TRUNK_BONES) if trunk == "rest" else set()
    import numpy as np
    from scipy.spatial.transform import Rotation as R
    M = ardy_to_ue(P[0])
    index = {n: i for i, n in enumerate(names)}
    missing = [b for row in MAP for b in (row[0], row[3]) if b and b not in index]
    if missing or "Root" not in index:
        raise SystemExit(f"the skeleton lacks {sorted(set(missing + ([] if 'Root' in index else ['Root'])))}")
    rest_local = [R.from_quat(q) for q in quat]
    rest_world, rest_points = forward_kinematics(parents, pos, rest_local)

    def core_rest_dir(joint, child):
        # Core's rest world rotations are identity (BVH style): its rest bone direction is the child's offset.
        offset = G[0, CI[joint]].T @ (P[0, CI[child]] - P[0, CI[joint]])
        return M @ offset

    align = {me: (swing(rest_points[index[mc]] - rest_points[index[me]], core_rest_dir(cj, cc))
                  if cc and me not in rest_relative else R.identity())
             for me, cj, cc, mc in MAP}
    scale = rest_points[index["Pelvis"], 2] / (P[0, CI["Hips"], 1] * 100.0)
    T = G.shape[0]
    targets = [{me: R.from_matrix(M @ G[t, CI[cj]] @ M.T) * align[me] * rest_world[index[me]] for me, cj, cc, mc in MAP}
               for t in range(T)]
    corrections = {}
    if posture > 0:
        lo, hi = window if window else (0, T)
        rest_pelvis = rest_world[index["Pelvis"]]
        heads = [heading(targets[t]["Pelvis"], rest_pelvis) for t in range(T)]
        for b in POSTURE_BONES:
            rest_b = rest_world[index[b]]
            rel = [heads[t].inv() * targets[t][b] * rest_b.inv() for t in range(T)]  # deviation from rest, heading frame
            mean = R.concatenate(rel[lo:hi]).mean()
            fix = R.from_rotvec(-mean.as_rotvec() * posture * (strengths or {}).get(b, 1.0))
            corrections[b] = float(np.degrees(np.linalg.norm(mean.as_rotvec())))
            for t in range(T):
                targets[t][b] = heads[t] * fix * rel[t] * rest_b
    # Hip sway (README "Hip sway"): the pelvis's swing about its average (roll, twist, tilt) and the hips' side-to-side
    # travel, both scaled by `hip_sway`; the chest and head keep their own motion (their world rotations are Core's), the
    # legs their directions.
    sway_side = np.zeros(T)
    if abs(hip_sway - 1.0) > 1e-6:
        lo, hi = window if window else (0, T)
        rest_pelvis = rest_world[index["Pelvis"]]
        heads = [heading(targets[t]["Pelvis"], rest_pelvis) for t in range(T)]
        rel = [heads[t].inv() * targets[t]["Pelvis"] * rest_pelvis.inv() for t in range(T)]
        mean = R.concatenate(rel[lo:hi]).mean()
        for t in range(T):
            about_mean = (mean.inv() * rel[t]).as_rotvec() * hip_sway
            targets[t]["Pelvis"] = heads[t] * mean * R.from_rotvec(about_mean) * rest_pelvis
        # The hips' deviation from their own path (a moving average over one stride, in world space: the walk's travel,
        # drift and turns kept), projected onto each frame's side axis.
        hips = np.array([M @ P[t, CI["Hips"]] for t in range(T)]) * 100.0 * scale
        span = max(1, (hi - lo) // 2)
        path = np.array([hips[max(0, t - span):t + span + 1].mean(axis=0) for t in range(T)])
        side = np.array([heads[t].inv().apply(hips[t] - path[t])[1] for t in range(T)])
        sway_side = side * (hip_sway - 1.0)
    def pose(target, shift=None, t=0):
        """World rotations (the target's bones, the rest's from their parents), locals and points; the points moved so the
        pelvis sits on Core's hips (or by `shift`)."""
        world = [None] * len(names); local = [None] * len(names); points = np.zeros((len(names), 3))
        for i, name in enumerate(names):
            p = parents[i]
            if name in target:
                world[i] = target[name]
                local[i] = world[p].inv() * world[i] if p >= 0 else world[i]
            else:
                local[i] = rest_local[i]
                world[i] = world[p] * local[i] if p >= 0 else local[i]
            points[i] = pos[i] if p < 0 else points[p] + world[p].apply(pos[i])
        if shift is None:
            shift = (M @ P[t, CI["Hips"]]) * 100.0 * scale - points[index["Pelvis"]]
            if sway_side[t] != 0.0:
                shift = shift + heading(world[index["Pelvis"]], rest_world[index["Pelvis"]]).apply([0.0, sway_side[t], 0.0])
        return world, local, points + shift, shift

    base = [pose(targets[t], t=t) for t in range(T)]
    placed, limbs = set(), {}
    if body is not None or stance:
        placed, limbs = place_limbs(base, targets, body, stance, G, P, M, scale, names, index, rest_world, rest_points, hang=hang)
    frames, points_per_frame, posture_trace = [], [], []
    for t in range(T):
        world, local, points, shift = base[t] if not placed else pose(targets[t], base[t][3])
        points_per_frame.append(points)
        # The posture as drawn, in the body's heading frame: the trunk's lean (pelvis to neck, degrees from vertical, +
        # forward) and the head ahead of the upper chest (cm).
        head = heading(world[index["Pelvis"]], rest_world[index["Pelvis"]])
        trunk = head.inv().apply(points[index["Neck"]] - points[index["Pelvis"]])
        posture_trace.append((float(np.degrees(np.arctan2(trunk[0], trunk[2]))),
                              float(head.inv().apply(points[index["Head"]] - points[index["Chest2"]])[0])))
        # The Root bone's position in component space (not its local offset: Root hangs from God, which needn't sit at the
        # origin; a local offset here sank Miranda to her hips in the game, 2026-11-19).
        frames.append({"root": points[index["Root"]].tolist(), "local": [r.as_quat().tolist() for r in local]})
    worst = 0.0
    for t, points in enumerate(points_per_frame):
        for me, cj, cc, mc in MAP:
            if not cc or me in corrections or me in placed:
                continue  # a corrected or landmark-placed bone differs from Core's on purpose
            a = points[index[mc]] - points[index[me]]
            if me in rest_relative:  # the skeleton's own rest bone turned by Core's change from its rest
                b = (M @ G[t, CI[cj]] @ M.T) @ (rest_points[index[mc]] - rest_points[index[me]])
            else:
                b = M @ (P[t, CI[cc]] - P[t, CI[cj]])
            worst = max(worst, float(np.degrees(np.arccos(np.clip(np.dot(a, b) / np.linalg.norm(a) / np.linalg.norm(b), -1, 1)))))
    lo, hi = window if window else (0, T)
    measured = np.array(posture_trace[lo:hi])
    corrections["trunkLeanDeg"] = float(measured[:, 0].mean())
    corrections["headForwardCm"] = float(measured[:, 1].mean())
    if limbs:
        corrections["limbs"] = limbs
    return frames, points_per_frame, worst, scale, corrections


# A walk's stride; a run's (two steps at 2.5-3.5 a second); an idle's breath and weight shift.
LOOP_SECONDS = {"auto": (0.9, 2.25), "run": (0.5, 1.6), "idle": (3.5, 8.0)}


def moving_frames(posed_joints, fps, share=0.6):
    """Frames where the hips travel at `share` of the clip's top speed (smoothed over half a second), or None for a clip that
    stays in place (top speed under 0.5 m/s): ARDY's runs run 2-3 s and then stop and stand, and a loop must not take the
    standing end."""
    import numpy as np
    hips = posed_joints[:, CI["Hips"]][:, [0, 2]]
    step = np.r_[0.0, np.linalg.norm(np.diff(hips, axis=0), axis=1)] * fps
    k = max(1, int(fps / 2))
    speed = np.convolve(step, np.ones(k) / k, mode="same")
    if speed.max() < 0.5:
        return None
    return speed >= share * speed.max()


def best_loop(local_rot_mats, fps, seconds=LOOP_SECONDS["auto"], moving=None):
    """The loop (seconds long, default one stride) whose end is nearest its start: pose and, so the seam doesn't jerk, the
    pose's velocity (frame range, seconds, mean rotation-matrix distance); inside `moving` frames when given."""
    import numpy as np
    L = local_rot_mats; T = len(L)
    lo, hi = int(seconds[0] * fps), int(seconds[1] * fps)
    best = None
    for a in range(int(fps) if moving is None else 1, T - lo):
        for k in range(lo, hi + 1):
            b = a + k
            if b >= T - 1:
                break
            if moving is not None and not moving[a:b + 1].all():
                continue
            d = float(np.mean(np.linalg.norm(L[a, 1:] - L[b, 1:], axis=(1, 2))))
            d += float(np.mean(np.linalg.norm((L[a + 1, 1:] - L[a - 1, 1:]) - (L[b + 1, 1:] - L[b - 1, 1:]), axis=(1, 2))))
            if best is None or d < best[0]:
                best = (d, a, b)
    return None if best is None else {"start": best[1], "end": best[2], "seconds": (best[2] - best[1]) / fps, "distance": best[0]}


def blend_loop_end(frames, start, end, n):
    """Fades the loop's last n frames into the n before its start (each bone's local rotation slerped, the root lerped), so
    the frame at `end` is the frame at `start` (a walk keeps its travel; under 10 cm, an idle, it returns) and the motion through the seam is
    the motion into the start. Returns the seam before and after: the largest bone rotation difference times 100 cm (a
    bone's lever), a rough bound on the jump the eye sees."""
    import numpy as np
    from scipy.spatial.transform import Rotation as R, Slerp
    n = max(1, min(n, start, end - start - 1))

    def gap(fa, fb):
        ra, rb = R.from_quat(fa["local"]), R.from_quat(fb["local"])
        return float(np.max((ra.inv() * rb).magnitude())) * 100.0
    before = gap(frames[end], frames[start])
    originals = [dict(f) for f in frames[end - n:end + 1]]
    travel = np.array(originals[-1]["root"]) - np.array(frames[start]["root"])  # the start's frames moved to the end's place
    if np.linalg.norm(travel[:2]) < 10.0:
        travel = np.zeros(3)  # standing in place (an idle's drift): back to the start's place too
    for k in range(n + 1):
        w = k / n
        w = w * w * (3.0 - 2.0 * w)
        f, g = originals[k], frames[start - n + k]
        qa, qb = R.from_quat(f["local"]), R.from_quat(g["local"])
        mixed = [Slerp([0.0, 1.0], R.concatenate([qa[i], qb[i]]))(w).as_quat().tolist() for i in range(len(qa))]
        root = ((1 - w) * np.array(f["root"]) + w * (np.array(g["root"]) + travel)).tolist()
        frames[end - n + k] = {"root": root, "local": mixed}
    return {"frames": n, "beforeCm": before, "afterCm": gap(frames[end], frames[start])}


def _quats(frames):
    import numpy as np
    Q = np.array([f["local"] for f in frames], dtype=float)          # (T, bones, 4) xyzw
    for t in range(1, len(Q)):                                        # one hemisphere along time, so lerps take the short way
        flip = np.sum(Q[t] * Q[t - 1], axis=1) < 0
        Q[t, flip] *= -1
    return Q, np.array([f["root"] for f in frames], dtype=float)


def _at(Q, roots, f):
    """The pose at fractional frame f (locals nlerped between the two frames, the root lerped)."""
    import numpy as np
    i = int(np.floor(f)); i = min(max(i, 0), len(Q) - 2); w = f - i
    q = (1 - w) * Q[i] + w * Q[i + 1]
    return q / np.linalg.norm(q, axis=1, keepdims=True), (1 - w) * roots[i] + w * roots[i + 1]


def _angle(qa, qb):
    import numpy as np
    return 2.0 * np.arccos(np.clip(np.abs(np.sum(qa * qb, axis=1)), 0.0, 1.0))


def exact_stride(frames, start, end, fps, contacts=None):
    """The loop cut at its true length between frames. A stride is rarely a whole number of 20 fps frames (0.7 s = 14 frames
    only by luck), so the integer loop's last frame misses its first's phase by up to half a frame, 8 cm of a run's limbs. This
    finds the period T (frames, to 0.02) where the pose and its next frame repeat best, resamples [start, start+T] onto N =
    round(T) steps (frame N is frame 0's pose), spreads the small remainder of ARDY's own unevenness over the loop (each bone
    turned by j/N of its end-to-start difference, the root's height likewise), and sets fps so the N steps last T frames' time.
    Returns (frames 0..N, info, contacts resampled or None, fps)."""
    import numpy as np
    from scipy.spatial.transform import Rotation as R
    Q, roots = _quats(frames)
    k = end - start

    def miss(T):
        a0, _ = _at(Q, roots, start); b0, _ = _at(Q, roots, start + T)
        a1, _ = _at(Q, roots, start + 1); b1, _ = _at(Q, roots, start + T + 1)
        return float(np.mean(_angle(a0, b0)) + np.mean(_angle(a1, b1)))
    candidates = [T for T in np.arange(k - 1.5, k + 1.5001, 0.02) if 2 < T and start + T + 1 < len(Q) - 1]
    T = min(candidates, key=miss)
    N = max(2, int(round(T)))
    times = start + np.arange(N + 1) * (T / N)
    pose = [_at(Q, roots, t) for t in times]
    q = np.array([p[0] for p in pose]); r = np.array([p[1] for p in pose])
    before = float(np.degrees(np.max(_angle(q[0], q[N]))))
    integer_miss = float(np.degrees(np.max(_angle(Q[start], Q[end]))))
    rest = (R.from_quat(q[N]).inv() * R.from_quat(q[0])).as_rotvec()   # per bone: what turns frame N back onto frame 0
    dz = r[0][2] - r[N][2]
    out = []
    for j in range(N + 1):
        w = j / N
        qj = (R.from_quat(q[j]) * R.from_rotvec(rest * w)).as_quat()
        root = r[j].copy(); root[2] += w * dz
        out.append({"root": root.tolist(), "local": qj.tolist()})
    c = None
    if contacts is not None:
        C = np.asarray(contacts, dtype=float)
        idx = np.clip(times, 0, len(C) - 1)
        lo = np.floor(idx).astype(int); hi = np.minimum(lo + 1, len(C) - 1); w = (idx - lo)[:, None]
        c = (1 - w) * C[lo] + w * C[hi] > 0.5
        c[N] = c[0]
    info = {"periodFrames": float(T), "steps": N, "seconds": float(T / fps), "integerLoopMissDeg": integer_miss,
            "exactMissDeg": before, "exactMissMeanDeg": float(np.degrees(np.mean(_angle(q[0], q[N])))), "source": [int(start), float(start + T)]}
    return out, info, c, fps * N / T


def _world(names, parents, pos, frame):
    from scipy.spatial.transform import Rotation as R
    world, points = forward_kinematics(parents, pos, [R.from_quat(x) for x in frame["local"]])
    points = points + (frame["root"] - points[names.index("Root")])
    return world, points


PLANT_EASE = 1  # frames each side of a contact span over which the pin fades in and out
PLANT_HEIGHT, PLANT_SLOW = 4.0, 0.35  # our own footfall test: toe within 4 cm of its lowest, slower than 35% of the body


def plant_feet(frames, contacts, names, parents, pos, radius=0.0):
    """Holds each foot still on the ground while it is down, on this skeleton's own legs: the retarget scales the hips 1.26
    for Miranda, so a stride that didn't slide on ARDY's legs slides on hers. Down: ARDY's foot_contacts (left heel, left toe,
    right heel, right toe; 2-4 frames a footfall) or our own test (the toe within PLANT_HEIGHT of its lowest, slower than
    PLANT_SLOW of the body), one-frame gaps closed. Frames 0..N are one loop (frame N = frame 0 moved by the loop's
    travel): footfalls run round the seam. One pin per footfall: the ball of the foot (the toe joint) held where it is
    mid-footfall, on the ground plane only (the heel rolls up and the toe pushes as animated; pinning heel then toe made the
    foot jump between two targets), faded over PLANT_EASE frames each side. The leg reaches it by two-bone IK (the knee
    bending its own way, the foot keeping its world orientation). Returns the slide before and after (cm per frame while
    down) and the IK's worst miss. `radius` (game units, + to her left): the clip is a straightened arc (generate --curve),
    so a footfall is held still on the arc the game will run her along, not in the straightened frame, where a planted
    foot turns with the body (about 7 cm a footfall at 115 degrees a second)."""
    import numpy as np
    N = len(frames) - 1
    travel = np.array(frames[N]["root"]) - np.array(frames[0]["root"])
    o = np.array(frames[0]["root"], dtype=float); o[2] = 0.0
    u = travel.copy(); u[2] = 0.0; u = u / max(np.linalg.norm(u), 1e-9)
    side = np.cross(u, [0.0, 0.0, 1.0])               # her left (UE: X forward, Y right, Z up)
    k = 1.0 if radius >= 0 else -1.0

    def bend(q):  # straightened frame -> the arc: distance along u becomes the angle s / radius about the centre
        if radius == 0:
            return q
        d = q - o
        s_, lat = float(np.dot(d, u)), float(np.dot(d, side))
        th = s_ / radius
        c = o + radius * side
        w = c + (radius - lat) * (-side * np.cos(th) + u * np.sin(th))
        w[2] = q[2]
        return w

    def unbend(w):
        if radius == 0:
            return w
        c = o + radius * side
        d = w - c; d[2] = 0.0
        th = np.arctan2(k * np.dot(d, u), -k * np.dot(d, side))
        lat = radius - k * np.linalg.norm(d)
        q = o + th * radius * u + lat * side
        q[2] = w[2]
        return q
    index = {n: i for i, n in enumerate(names)}
    poses = [_world(names, parents, pos, f) for f in frames[:N]]
    legs = {"Left": ("LeftHip", "LeftKnee", "LeftAnkle", "LeftToe", 0, 1), "Right": ("RightHip", "RightKnee", "RightAnkle",
                                                                                     "RightToe", 2, 3)}

    def at(j, bone):  # the bone's place at loop frame j, any j (frames past the seam moved by the travel)
        return poses[j % N][1][index[bone]] + travel * (j // N)
    goals = {s: [None] * N for s in legs}   # per frame: (ankle goal, weight)
    report = {}
    spans_of = {}
    for s, (hip, knee, ankle, toe, heel_c, toe_c) in legs.items():
        # ARDY marks 2-4 frames a footfall (a running stance lasts about 5 at 20 fps: its labels need the foot under 0.15 m/s):
        # also down where the toe is within PLANT_HEIGHT of its lowest and moves under PLANT_SLOW of the body's speed.
        toes = np.array([at(t, toe) for t in range(N + 1)])
        height = toes[:N, 2]
        speed = np.linalg.norm((toes[1:] - toes[:-1])[:, :2], axis=1)
        body = np.linalg.norm(travel[:2]) / N
        own = (height < height.min() + PLANT_HEIGHT) & (speed < PLANT_SLOW * body)
        down = contacts[:N, heel_c] | contacts[:N, toe_c] | own
        for t in range(N):  # a one-frame gap inside a footfall is the same footfall
            if not down[t] and down[(t - 1) % N] and down[(t + 1) % N]:
                down[t] = True
        spans = []
        if down.any() and not down.all():
            j0 = int(np.argmax(~down))            # spans found from a free frame, so none is cut by the seam
            j = j0 + 1
            while j <= j0 + N:
                if down[j % N] and not down[(j - 1) % N]:
                    e = j
                    while down[(e + 1) % N] and e + 1 < j + N:
                        e += 1
                    spans.append((j, e))
                    j = e + 1
                else:
                    j += 1
        spans_of[s] = spans
        slide = []
        for j, e in spans:
            target = bend(at((j + e) // 2, toe))   # the ball of the foot, where it is mid-footfall (on the arc)
            for t in range(j - PLANT_EASE, e + PLANT_EASE + 1):
                w = 1.0 if j <= t <= e else 1.0 - ((j - t) if t < j else (t - e)) / (PLANT_EASE + 1)
                here = at(t, toe)
                goal_toe = unbend(np.array([target[0], target[1], here[2]]))  # height as animated: the heel rolls, the toe pushes
                offset = goal_toe - here
                g = at(t, ankle) + offset - travel * (t // N)
                old = goals[s][t % N]
                if old is None or w > old[1]:
                    goals[s][t % N] = (g, w)
                if j < t <= e:
                    d = bend(at(t, toe)) - bend(at(t - 1, toe))
                    slide.append(float(np.linalg.norm(d[:2])))
        report[s] = {"footfalls": len(spans), "downFrames": int(sum(e - j + 1 for j, e in spans)), "frames": N,
                     "slideBeforeCmPerFrame": float(np.mean(slide)) if slide else 0.0}
    from scipy.spatial.transform import Rotation as R
    missed = {s: [] for s in legs}
    for t in range(N):
        world, points = poses[t]
        w2 = list(world)
        changed = False
        for s, (hip, knee, ankle, toe, _, _) in legs.items():
            if goals[s][t] is None:
                continue
            g, w = goals[s][t]
            ih, ik_, ia = index[hip], index[knee], index[ankle]
            goal = points[ia] + w * (g - points[ia])
            pole = points[ik_] + (points[ik_] - 0.5 * (points[ih] + points[ia]))  # the knee keeps bending its own way
            b_new, c_new = two_bone(points[ih], points[ik_], points[ia], goal, pole)
            set_chain(w2, points, ih, ik_, ia, b_new, c_new)
            missed[s].append(float(np.linalg.norm(c_new - goal)))
            changed = True
        if not changed:
            continue
        local = [R.from_quat(x) for x in frames[t]["local"]]
        for s, (hip, knee, ankle, _, _, _) in legs.items():
            for b in (hip, knee, ankle):
                i = index[b]
                local[i] = w2[parents[i]].inv() * w2[i]
        frames[t]["local"] = [r.as_quat().tolist() for r in local]
    frames[N]["local"] = list(frames[0]["local"])
    after = [_world(names, parents, pos, f) for f in frames[:N]]

    def at_after(j, bone):
        return after[j % N][1][index[bone]] + travel * (j // N)
    for s, (hip, knee, ankle, toe, _, _) in legs.items():
        slide = []
        for j, e in spans_of[s]:
            for t in range(j + 1, e + 1):
                d = bend(at_after(t, toe)) - bend(at_after(t - 1, toe))
                slide.append(float(np.linalg.norm(d[:2])))
        report[s]["slideAfterCmPerFrame"] = float(np.mean(slide)) if slide else 0.0
        report[s]["ikMissCm"] = float(np.max(missed[s])) if missed[s] else 0.0
    return report


def footfalls(frames, start, end, names, parents, pos):
    """Where in the loop each foot is planted: per foot, the loop frame (fractional, from the loop's start, in its first gait
    cycle) where its ankle is lowest by the height's strongest harmonic (mid-stance), and `cycles`, that harmonic: the gait
    cycles the loop holds (a loop may hold two). The harmonic, not a threshold: ARDY's toe heights wobble inside a
    footfall and split it. Height alone, so it holds on a straightened arc too (bending moves the ground plane only). The
    game's movement driver switches between clips at the same point of the stride by it (loop.footfall, README 'The
    movement driver')."""
    import numpy as np
    N = end - start
    index = {n: i for i, n in enumerate(names)}
    heights = {s: np.array([_world(names, parents, pos, frames[start + t])[1][index[s + "Ankle"]][2] for t in range(N)])
               for s in ("Left", "Right")}
    spectrum = np.fft.rfft(heights["Left"] - heights["Left"].mean())
    top = min(3, len(spectrum) - 1)
    if top < 1:
        return {}
    k = int(np.argmax(np.abs(spectrum[1:top + 1]))) + 1
    out = {"cycles": k}
    for s, h in heights.items():
        f = np.fft.rfft(h - h.mean())[k]
        # h ~ |f| cos(2 pi k t / N + angle f): lowest where the argument is pi
        t = (np.pi - np.angle(f)) * N / (2 * np.pi * k)
        out[s.lower()] = round(float(t % (N / k)), 2)
    return out


def cmd_phase(a) -> int:
    """Writes loop.footfall into clips made before it was recorded (retarget writes it itself)."""
    bad = 0
    for name in (c.rstrip("/").rstrip(chr(92)) for c in a.clip):
        path = motion_root() / name / f"{name}.mevrclip.json"
        if not path.exists():
            print(f"{name}: no {path}", file=sys.stderr)
            bad += 1
            continue
        clip = json.loads(path.read_text(encoding="utf-8"))
        names = clip["skeleton"]["bones"]
        skel = motion_root() / "skeletons" / clip["skeleton"].get("file", "")
        if not skel.is_file():
            print(f"{name}: its skeleton file {skel.name} isn't in {skel.parent}", file=sys.stderr)
            bad += 1
            continue
        _, parents, pos, _ = load_skeleton(skel)
        loop = clip.get("loop") or {"start": 0, "end": clip["frames"] - 1}
        feet = footfalls(clip["clip"], loop["start"], loop["end"], names, parents, pos)
        loop["footfall"] = feet
        clip["loop"] = loop
        path.write_text(json.dumps(clip), encoding="utf-8")
        print(f"{name}: footfall {feet} of {loop['end'] - loop['start']} loop frames")
    return 1 if bad else 0


def render_check(png, names, parents, points_per_frame, P, M, scale, fps):
    import numpy as np
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    T = len(points_per_frame)
    index = {n: i for i, n in enumerate(names)}
    skip = ("Hair", "Camera", "LFIK", "RFIK", "RHIK", "LHIK", "Prop")
    face_root = index.get("headBase", -9)
    shown = [0, T // 4, T // 2, 3 * T // 4, T - 1]
    fig, axes = plt.subplots(2, len(shown), figsize=(4 * len(shown), 8))
    for k, t in enumerate(shown):
        points = points_per_frame[t]
        core = (M @ P[t].T).T * 100.0 * scale
        for row, (u, v, label) in enumerate(((1, 2, "front (Y-Z)"), (0, 2, "side (X-Z)"))):
            ax = axes[row, k]
            for i, name in enumerate(names):
                p = parents[i]
                if p < 0 or names[p] == "God" or name.startswith(skip) or "Swivel" in name or p == face_root:
                    continue
                ax.plot([points[p, u], points[i, u]], [points[p, v], points[i, v]], "-", color="#d06", lw=1.5)
            for j, (name, parent) in enumerate(CORE):
                if parent:
                    ax.plot([core[CI[parent], u], core[j, u]], [core[CI[parent], v], core[j, v]], "-", color="#09c", lw=0.8, alpha=0.7)
            c = points[index["Pelvis"]]
            ax.set_xlim(c[u] - 90, c[u] + 90); ax.set_ylim(-5, 185); ax.set_aspect("equal")
            ax.set_title(f"frame {t} ({t / fps:.2f} s) {label}", fontsize=9)
    fig.suptitle("the skeleton (magenta) driven by the clip (blue: ARDY's own joints, scaled)")
    fig.tight_layout(); fig.savefig(png, dpi=90); plt.close(fig)


def cmd_retarget(a) -> int:
    import numpy as np
    source_folder = clip_dir(a.name)
    clip_name = a.clip_name or a.name  # one motion, a clip per skeleton (walk-sway on ME3's Miranda, walk-sway-me2 on ME2's)
    folder = clip_dir(clip_name)
    npz = Path(a.npz) if a.npz else source_folder / (a.name + ".npz")
    skel = skeleton_path(a.skeleton)
    if not npz.exists() or not skel.exists():
        print(f"missing {npz if not npz.exists() else skel}", file=sys.stderr)
        return 1
    data = np.load(npz, allow_pickle=True)
    G, P, fps = data["global_rot_mats"], data["posed_joints"], float(data["fps"])
    names, parents, pos, quat = load_skeleton(skel)
    loop = None
    if a.loop in LOOP_SECONDS:
        loop = best_loop(data["local_rot_mats"], fps, LOOP_SECONDS[a.loop], moving_frames(P, fps))
    elif a.loop and a.loop != "none":
        start, end = (int(x) for x in a.loop.split(":"))
        loop = {"start": start, "end": end, "seconds": (end - start) / fps}
    window = (loop["start"], loop["end"]) if loop else None
    if a.posture_window:
        window = tuple(int(x) for x in a.posture_window.split(":"))  # a jump: its standing frames, not the crouch
    body = None
    if a.hands == "contact":
        vp = verts_path(a.skeleton)
        if vp.exists():
            body = load_body(vp, names)
        else:
            print(f"hands: no {vp.name} (tools/rig inspect --dump of the mesh into skeletons\\): hands by direction only")
    frames, points, worst, scale, corrections = retarget(G, P, names, parents, pos, quat, a.posture, window,
                                                         parse_posture_bones(a.posture_bones), a.hip_sway, a.trunk,
                                                         body, a.stance == "ardy", {"strength": a.hang, "out": a.hang_out, "fwd": a.hang_fwd})
    hands_used = "contact" if body is not None else "direction"
    seam = None
    if loop and a.exact:
        contacts = data["foot_contacts"] if "foot_contacts" in data.files else None
        frames, info, contacts, fps = exact_stride(frames, loop["start"], loop["end"], fps, contacts)
        loop = {"start": 0, "end": info["steps"], "seconds": info["seconds"], "distance": loop.get("distance"), "exact": info}
        print(f"exact stride: {info['periodFrames']:.2f} frames ({info['seconds']:.3f} s) from frame {info['source'][0]} "
              f"onto {info['steps']} steps at {fps:.2f} fps; the integer loop missed by {info['integerLoopMissDeg']:.1f} deg, "
              f"the exact one by {info['exactMissDeg']:.1f} (mean {info['exactMissMeanDeg']:.1f}; spread over the loop)")
        if a.plant and contacts is not None:
            meta_turn = None
            meta_path = source_folder / "generate.json"
            if meta_path.exists():
                meta_turn = json.loads(meta_path.read_text(encoding="utf-8")).get("turn")
            radius = meta_turn["radiusM"] * 100.0 * scale if meta_turn else 0.0
            plant = plant_feet(frames, contacts, names, parents, pos, radius)
            if meta_turn:
                loop["turn"] = {"radiusUnits": radius, "degPerS": abs(meta_turn["turnDegPerS"]), "side": meta_turn["side"]}
            loop["plant"] = plant
            for s, v in plant.items():
                print(f"plant {s}: down {v['downFrames']}/{v['frames']} frames, slide {v['slideBeforeCmPerFrame']:.2f} -> "
                      f"{v['slideAfterCmPerFrame']:.2f} cm per frame, IK miss {v['ikMissCm']:.2f} cm")
    elif loop and a.loop_blend > 0:
        seam = blend_loop_end(frames, loop["start"], loop["end"], int(round(a.loop_blend * fps)))
        print(f"loop seam: {seam['beforeCm']:.2f} cm before the blend, {seam['afterCm']:.2f} after ({seam['frames']} frames)")
        loop["blend"] = seam
    if loop:
        loop["footfall"] = footfalls(frames, loop["start"], loop["end"], names, parents, pos)
        print(f"footfall: {loop['footfall']} of {loop['end'] - loop['start']} loop frames")
    header = next((line for line in skel.read_text(encoding="utf-8").splitlines() if line.startswith("#")), "")
    meta_path = source_folder / "generate.json"
    source = json.loads(meta_path.read_text(encoding="utf-8")) if meta_path.exists() else {"npz": str(npz)}
    clip = {"format": FORMAT, "version": FORMAT_VERSION, "name": clip_name, "motion": a.name, "fps": fps, "frames": len(frames),
            "units": "game units (cm), UE axes (X forward, Y right, Z up); local rotations xyzw as the package stores them",
            "skeleton": {"file": skel.name, "header": header.lstrip("# "), "bones": names, "parents": parents.tolist()},
            "loop": loop, "source": source, "retarget": {"method": "swing-aligned rest, Core world rotation change", "trunk": a.trunk,
            "hands": hands_used, "stance": a.stance,
            "map": [list(row) for row in MAP], "hipsScale": scale, "worstDirectionDeg": worst,
            "posture": a.posture, "postureCorrectionDeg": corrections},
            "clip": frames}
    out = folder / f"{clip_name}.mevrclip.json"
    out.write_text(json.dumps(clip), encoding="utf-8")
    check = {"frames": len(frames), "fps": fps, "hipsScale": scale, "worstDirectionDeg": worst, "loop": loop, "trunk": a.trunk,
             "hands": hands_used, "stance": a.stance, "posture": a.posture, "postureCorrectionDeg": corrections,
             "travelM": float(np.linalg.norm(points[-1][names.index("Pelvis")][:2] - points[0][names.index("Pelvis")][:2]) / 100)}
    (folder / "retarget.json").write_text(json.dumps(check, indent=2), encoding="utf-8")
    png = folder / f"{clip_name}-check.png"
    render_check(png, names, parents, points, P, ardy_to_ue(P[0]), scale, fps)
    print(f"{len(frames)} frames at {fps:.0f} fps onto {len(names)} bones, hips x{scale:.3f}, worst direction error {worst:.2f} deg"
          + (f", loop {loop['start']}..{loop['end']} ({loop['seconds']:.2f} s)" if loop else ""))
    print(f"trunk {a.trunk}: trunk lean {corrections['trunkLeanDeg']:+.1f} deg (+ forward), head {corrections['headForwardCm']:+.1f} cm "
          f"ahead of Chest2")
    limbs = corrections.get("limbs", {})
    for side in ("rightHand", "leftHand"):
        h = limbs.get(side)
        if h and "meanMoveCm" in h:
            gaps = (f"ARDY {h['ardyGapCm']:.1f} cm off its body, this one's palm {h['gapBeforeCm']:+.1f} cm off its surface "
                    "by angles (- inside)" if h["ardyGapCm"] is not None else f"ARDY nearest {h['ardyGapMinCm']:.1f} cm")
            print(f"{side}: on the body {h['contactFrames']}/{h['frames']} frames ({gaps}), moved {h['meanMoveCm']:.1f} cm "
                  f"(max {h['maxMoveCm']:.1f}), IK miss {h['ikMissCm']:.2f} cm, reach clamped {h['reachClampedFrames']} frames")
        elif h is not None:
            print(f"{side}: no contact (ARDY's palm nearest {h['ardyGapMinCm']:.1f} cm, median {h['ardyGapMedianCm']:.1f}): "
                  "by direction")
    for side in ("rightHang", "leftHang"):
        if side in limbs:
            hg = limbs[side]
            print(f"{side}: hanging {hg['frames']} frames, its average {hg['fwdCm']:+.1f} cm ahead of the thigh's middle and "
                  f"{hg['outCm']:+.1f} out from her side by angles, moved {hg['movedCm']:.1f} cm (down {hg['droppedCm']:.1f})")
    if "stance" in limbs:
        st = limbs["stance"]
        print(f"stance: ankles {st['ardyAnklesCm']:.1f} cm apart in ARDY, {st['beforeCm']:.1f} by angles, {st['afterCm']:.1f} placed")
    print(f"-> {out}\n-> {png}")
    return 0 if worst < a.max_error else 1


# ---- metrics -----------------------------------------------------------------------------------------------------------

# ---- CMU motion capture (README "CMU takes") -----------------------------------------------------------------------------
# A CMU take (http://mocap.cs.cmu.edu: a subject's .asf skeleton and a take's .amc motion) turned into the same .npz the
# retarget reads (Core's 27 joints: world rotations and positions, ARDY axes and units), so every option applies.

# Each Core joint from the CMU bone that starts there (its world rotation and start point); "mid" a point half way along it,
# "end" its end. Spine3 is half way up the thorax (Core has four spine joints, CMU three segments below the neck).
CMU_MAP = {"Hips": ("root", "start"), "Spine": ("lowerback", "start"), "Spine1": ("upperback", "start"),
           "Spine2": ("thorax", "start"), "Spine3": ("thorax", "mid"), "Neck": ("lowerneck", "start"),
           "Head": ("head", "start"), "RightShoulder": ("rclavicle", "start"), "RightArm": ("rhumerus", "start"),
           "RightForeArm": ("rradius", "start"), "RightHand": ("rhand", "start"), "RightHandEnd": ("rhand", "end"),
           "RightHandThumb1": ("rthumb", "end"), "LeftShoulder": ("lclavicle", "start"), "LeftArm": ("lhumerus", "start"),
           "LeftForeArm": ("lradius", "start"), "LeftHand": ("lhand", "start"), "LeftHandEnd": ("lhand", "end"),
           "LeftHandThumb1": ("lthumb", "end"), "RightUpLeg": ("rfemur", "start"), "RightLeg": ("rtibia", "start"),
           "RightFoot": ("rfoot", "start"), "RightToeBase": ("rtoes", "start"), "LeftUpLeg": ("lfemur", "start"),
           "LeftLeg": ("ltibia", "start"), "LeftFoot": ("lfoot", "start"), "LeftToeBase": ("ltoes", "start")}


def parse_asf(text):
    """Bones (name -> direction, length, axis degrees, dof list), the hierarchy (child -> parent), the root's order, the
    length unit."""
    bones, parent, root_order, unit = {}, {}, [], 1.0
    section = None
    current = None
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith(":"):
            section = line.split()[0]
            continue
        words = line.split()
        if section == ":units" and words[0] == "length":
            unit = float(words[1])
        elif section == ":root" and words[0] == "order":
            root_order = [w.lower() for w in words[1:]]
        elif section == ":bonedata":
            if words[0] == "begin":
                current = {"dof": []}
            elif words[0] == "end":
                bones[current["name"]] = current
                current = None
            elif words[0] == "name":
                current["name"] = words[1]
            elif words[0] == "direction":
                current["direction"] = [float(x) for x in words[1:4]]
            elif words[0] == "length":
                current["length"] = float(words[1])
            elif words[0] == "axis":
                current["axis"] = [float(x) for x in words[1:4]]
            elif words[0] == "dof":
                current["dof"] = [w.lower() for w in words[1:]]
        elif section == ":hierarchy" and words[0] not in ("begin", "end"):
            for child in words[1:]:
                parent[child] = words[0]
    return bones, parent, root_order, unit


def parse_amc(text):
    """Frames: each {bone: [values]}."""
    frames, current = [], None
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or line.startswith(":"):
            continue
        words = line.split()
        if len(words) == 1 and words[0].isdigit():
            current = {}
            frames.append(current)
        elif current is not None:
            current[words[0]] = [float(x) for x in words[1:]]
    return frames


def cmd_import_cmu(a) -> int:
    import numpy as np
    from scipy.spatial.transform import Rotation as R
    asf, amc = Path(a.asf), Path(a.amc)
    bones, parent, root_order, unit = parse_asf(asf.read_text(encoding="utf-8", errors="replace"))
    takes = parse_amc(amc.read_text(encoding="utf-8", errors="replace"))
    step = max(1, int(round(a.source_fps / a.fps)))
    takes = takes[::step]
    metres = 0.0254 / unit  # CMU lengths are inches times `unit`
    # Each bone's axis rotation C (ASF "axis X Y Z XYZ": extrinsic x, y, z) and its children, parents first.
    C = {b: R.from_euler("xyz", bones[b]["axis"], degrees=True) for b in bones}
    order = []
    def visit(b):
        order.append(b)
        for child, p in parent.items():
            if p == b:
                visit(child)
    visit("root")
    T = len(takes)
    G = np.zeros((T, 27, 3, 3)); P = np.zeros((T, 27, 3))
    for t, values in enumerate(takes):
        world, start, end = {}, {}, {}
        root = dict(zip(root_order, values["root"]))
        rot = R.from_euler("xyz", [root.get("rx", 0.0), root.get("ry", 0.0), root.get("rz", 0.0)], degrees=True)
        world["root"] = rot  # the root's axis is zero in CMU's skeletons
        start["root"] = end["root"] = np.array([root.get("tx", 0.0), root.get("ty", 0.0), root.get("tz", 0.0)]) * metres
        for b in order[1:]:
            dof = dict(zip(bones[b]["dof"], values.get(b, [])))
            M = R.from_euler("xyz", [dof.get("rx", 0.0), dof.get("ry", 0.0), dof.get("rz", 0.0)], degrees=True)
            world[b] = world[parent[b]] * C[b] * M * C[b].inv()
            start[b] = end[parent[b]]
            end[b] = start[b] + world[b].apply(np.array(bones[b]["direction"]) * bones[b]["length"] * metres)
        for j, (name, _) in enumerate(CORE):
            bone, where = CMU_MAP[name]
            G[t, j] = world[bone].as_matrix()
            P[t, j] = {"start": start[bone], "end": end[bone], "mid": (start[bone] + end[bone]) / 2}[where]
        # CMU's neck is two jointed segments: the Head point the neck's direction is read to is the lower one's end (the
        # retarget needs each pair carried rigidly by its joint's rotation); the head keeps its own rotation.
        P[t, CI["Head"]] = end["lowerneck"]
    # ARDY's frame: Y up, facing +Z with the right side at -X, the first frame's hips over the origin.
    right = P[0, CI["RightUpLeg"]] - P[0, CI["LeftUpLeg"]]
    forward = np.cross([0.0, 1.0, 0.0], right)
    turn = R.from_euler("y", np.arctan2(forward[0], forward[2]), degrees=False).inv()
    origin = P[0, CI["Hips"]].copy(); origin[1] = 0.0
    for t in range(T):
        for j in range(27):
            G[t, j] = turn.as_matrix() @ G[t, j]
            P[t, j] = turn.apply(P[t, j] - origin)
    L = np.zeros_like(G)
    for j, (name, p) in enumerate(CORE):
        L[:, j] = G[:, j] if p is None else np.einsum("tji,tjk->tik", G[:, CI[p]], G[:, j])
    folder = clip_dir(a.name); folder.mkdir(parents=True, exist_ok=True)
    np.savez(folder / f"{a.name}.npz", global_rot_mats=G, posed_joints=P, local_rot_mats=L, fps=np.float64(a.source_fps / step))
    meta = {"generator": "CMU Graphics Lab Motion Capture Database", "source": "http://mocap.cs.cmu.edu",
            "files": [asf.name, amc.name], "credit": "The data used in this project was obtained from mocap.cs.cmu.edu. "
            "The database was created with funding from NSF EIA-0196217.", "license": "CMU's terms (README 'CMU takes')",
            "frames": T, "fps": a.source_fps / step, "imported": datetime.datetime.now().isoformat(timespec="seconds")}
    (folder / "generate.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
    print(f"{amc.name}: {T} frames at {a.source_fps / step:g} fps -> {folder / (a.name + '.npz')}")
    return 0


def cmd_metrics(a) -> int:
    import numpy as np
    from scipy.spatial.transform import Rotation as R
    npz = Path(a.npz) if a.npz else clip_dir(a.name) / (a.name + ".npz")
    d = np.load(npz, allow_pickle=True)
    P, G, fps = d["posed_joints"], d["global_rot_mats"], float(d["fps"])
    hips = P[:, CI["Hips"]]
    window = max(1, int(fps))
    sway = hips[:, 0] - np.convolve(hips[:, 0], np.ones(window) / window, "same")
    roll = np.degrees([R.from_matrix(g).as_euler("zyx")[0] for g in G[:, CI["Hips"]]])
    lf, rf = P[:, CI["LeftFoot"]], P[:, CI["RightFoot"]]
    crossing = float(np.mean(np.sign(lf[:, 0] - rf[:, 0]) != np.sign(lf[0, 0] - rf[0, 0])))
    speed = float(np.linalg.norm(np.diff(hips[:, [0, 2]], axis=0), axis=1).mean() * fps)
    edge = window // 2
    mv = moving_frames(P, fps)
    loop = best_loop(d["local_rot_mats"], fps, LOOP_SECONDS["run" if mv is not None else "auto"], mv)
    print(f"{npz.name}: {len(P)} frames at {fps:.0f} fps; hip sway {np.ptp(sway[edge:-edge]) * 100:.1f} cm, pelvis roll "
          f"{np.ptp(roll[edge:-edge]):.1f} deg, feet crossing {crossing * 100:.0f}% of frames, pace {speed:.2f} m/s"
          + (f"; best loop {loop['start']}..{loop['end']} ({loop['seconds']:.2f} s, distance {loop['distance']:.3f})" if loop else ""))
    return 0


# ---- self-test ---------------------------------------------------------------------------------------------------------

SEAT_TRACKS = ("Pelvis LowerBack Chest Chest1 Chest2 Neck Head "
               "RightCollar RightShoulder RightElbow RightWrist LeftCollar LeftShoulder LeftElbow LeftWrist "
               "RightHip RightKnee RightAnkle LeftHip LeftKnee LeftAnkle").split()


def portable_seat(doc):
    """Only the mapped local rotations that SeatPose reads. No reference bones, positions or file metadata."""
    import math
    if (doc.get("format") != FORMAT or doc.get("version") != 1 or
            doc.get("source", {}).get("generator") != "ARDY" or doc.get("motion") != "seat-passenger" or
            doc.get("fps") != 20 or len(doc["clip"]) != 160 or doc.get("loop") is not None):
        raise ValueError("Expected the reviewed eight-second ARDY seat take")
    names = doc["skeleton"]["bones"]
    if [row[0] for row in doc["retarget"]["map"]] != SEAT_TRACKS or len(set(names)) != len(names):
        raise ValueError("Unexpected seat mapping")
    indices = [names.index(name) for name in SEAT_TRACKS]
    frames = []
    for frame in doc["clip"]:
        rotations = [frame["local"][i] for i in indices]
        if any(len(q) != 4 or not .999 < math.hypot(*q) < 1.001 for q in rotations):
            raise ValueError("Invalid seat rotation")
        frames.append({"root": [0, 0, 0], "local": rotations})
    if any(len({tuple(f["local"][i]) for f in frames}) < 2 for i in range(len(indices))):
        raise ValueError("Unexpected constant reference track")
    return {"format": FORMAT, "version": 1, "name": "seat-passenger", "fps": 20, "frames": len(frames),
            "skeleton": {"bones": SEAT_TRACKS}, "retarget": {"map": [[n] for n in SEAT_TRACKS]}, "clip": frames}


def cmd_seat_payload(a):
    result = portable_seat(json.loads(a.source.read_text(encoding="utf-8")))
    a.output.write_text(json.dumps(result, separators=(",", ":"), allow_nan=False), encoding="utf-8")
    print(f"{a.output.name}: {len(SEAT_TRACKS)} tracks, {len(result['clip'])} frames")
    return 0


def test_seat_payload():
    names = ["discard"] + SEAT_TRACKS[::-1]
    doc = {"format": FORMAT, "version": 1, "motion": "seat-passenger", "source": {"generator": "ARDY"},
           "fps": 20, "skeleton": {"bones": names}, "retarget": {"map": [[n] for n in SEAT_TRACKS]},
           "clip": [{"local": [[(i+j)*1e-5, 0, 0, 1] for j in range(len(names))]} for i in range(160)]}
    result = portable_seat(doc)
    assert "discard" not in json.dumps(result) and "source" not in result
    assert result["clip"][37]["local"] == doc["clip"][37]["local"][1:][::-1]
    doc["clip"][0]["local"][1] = [0]*4
    try:
        portable_seat(doc)
    except ValueError:
        return
    raise AssertionError("zero quaternion accepted")



def cmd_self_test(a) -> int:
    """Synthetic Core motion onto a synthetic ME-named skeleton whose rest rotations are random and whose arms hang in an
    A pose: every aligned bone must point where Core's does (the retarget's one promise), the hips must land on Core's."""
    import numpy as np
    from scipy.spatial.transform import Rotation as R
    test_seat_payload()
    rng = np.random.default_rng(5)
    # Core rest offsets (ARDY axes: Y up, Z forward, the right side at -X), metres.
    off = {"Hips": [0, 0.95, 0], "Spine": [0, 0.1, 0], "Spine1": [0, 0.1, 0], "Spine2": [0, 0.1, 0], "Spine3": [0, 0.1, 0],
           "Neck": [0, 0.15, 0], "Head": [0, 0.1, 0], "RightShoulder": [-0.05, 0.08, 0], "RightArm": [-0.12, 0, 0],
           "RightForeArm": [-0.28, 0, 0], "RightHand": [-0.25, 0, 0], "RightHandEnd": [-0.1, 0, 0], "RightHandThumb1": [-0.03, 0, 0.03],
           "LeftShoulder": [0.05, 0.08, 0], "LeftArm": [0.12, 0, 0], "LeftForeArm": [0.28, 0, 0], "LeftHand": [0.25, 0, 0],
           "LeftHandEnd": [0.1, 0, 0], "LeftHandThumb1": [0.03, 0, 0.03], "RightUpLeg": [-0.09, -0.05, 0], "RightLeg": [0, -0.42, 0],
           "RightFoot": [0, -0.42, 0], "RightToeBase": [0, -0.05, 0.12], "LeftUpLeg": [0.09, -0.05, 0], "LeftLeg": [0, -0.42, 0],
           "LeftFoot": [0, -0.42, 0], "LeftToeBase": [0, -0.05, 0.12]}
    T = 24
    G = np.zeros((T, 27, 3, 3)); P = np.zeros((T, 27, 3))
    for t in range(T):
        for j, (name, parent) in enumerate(CORE):
            local = R.from_rotvec(rng.normal(0, 0.35, 3)) if t > 0 else R.identity()
            if parent is None:
                G[t, j] = local.as_matrix(); P[t, j] = np.array(off[name]) + [0, 0, 0.03 * t]
            else:
                pj = CI[parent]
                G[t, j] = G[t, pj] @ local.as_matrix(); P[t, j] = P[t, pj] + G[t, pj] @ np.array(off[name])
    # The ME-named skeleton: UE axes, cm, an A pose, random rest rotations (the retarget must not care).
    world_points = {"God": [0, 0, 90], "Root": [0, 0, 100], "Pelvis": [0, 0, 100], "LowerBack": [0, 0, 105], "Chest": [0, 0, 115],
                    "Chest1": [0, 0, 125], "Chest2": [0, 0, 135], "Neck": [0, 0, 150], "Head": [0, 0, 160],
                    "RightCollar": [0, 5, 145], "RightShoulder": [0, 16, 145], "RightElbow": [0, 34, 125], "RightWrist": [0, 50, 108],
                    "RightMiddleFinger": [0, 56, 102], "LeftCollar": [0, -5, 145], "LeftShoulder": [0, -16, 145],
                    "LeftElbow": [0, -34, 125], "LeftWrist": [0, -50, 108], "LeftMiddleFinger": [0, -56, 102],
                    "RightHip": [0, 10, 95], "RightKnee": [0, 10, 52], "RightAnkle": [0, 10, 9], "RightToe": [12, 10, 2],
                    "LeftHip": [0, -10, 95], "LeftKnee": [0, -10, 52], "LeftAnkle": [0, -10, 9], "LeftToe": [12, -10, 2]}
    parent_of = {"God": None, "Root": "God", "Pelvis": "Root", "LowerBack": "Root", "Chest": "LowerBack", "Chest1": "Chest",
                 "Chest2": "Chest1", "Neck": "Chest2", "Head": "Neck", "RightCollar": "Chest2", "RightShoulder": "RightCollar",
                 "RightElbow": "RightShoulder", "RightWrist": "RightElbow", "RightMiddleFinger": "RightWrist",
                 "LeftCollar": "Chest2", "LeftShoulder": "LeftCollar", "LeftElbow": "LeftShoulder", "LeftWrist": "LeftElbow",
                 "LeftMiddleFinger": "LeftWrist", "RightHip": "Pelvis", "RightKnee": "RightHip", "RightAnkle": "RightKnee",
                 "RightToe": "RightAnkle", "LeftHip": "Pelvis", "LeftKnee": "LeftHip", "LeftAnkle": "LeftKnee", "LeftToe": "LeftAnkle"}
    names = list(parent_of)
    parents = np.array([names.index(parent_of[n]) if parent_of[n] else -1 for n in names])
    world_rot = {n: R.from_rotvec(rng.normal(0, 1.0, 3)) for n in names}
    pos = np.zeros((len(names), 3)); quat = np.zeros((len(names), 4))
    for i, n in enumerate(names):
        p = parent_of[n]
        if p is None:
            pos[i] = world_points[n]; quat[i] = world_rot[n].as_quat()
        else:
            pos[i] = world_rot[p].inv().apply(np.array(world_points[n]) - world_points[p])
            quat[i] = (world_rot[p].inv() * world_rot[n]).as_quat()
    frames, points, worst, scale, _ = retarget(G, P, names, parents, pos, quat, posture=0.0)
    # The posture correction: the same motion with every spine joint leaned back a constant 20 degrees on top; corrected,
    # the posture bones' average deviation from rest in the heading frame must be gone (under a degree), the legs untouched.
    lean = R.from_euler("x", 20, degrees=True).as_matrix()  # about ARDY's X: a lean in the sagittal plane
    G2 = G.copy()
    for t in range(T):
        for j, (name, parent) in enumerate(CORE):
            if name in ("Spine", "Spine1", "Spine2", "Spine3", "Neck", "Head"):
                G2[t, j] = lean @ G2[t, j]
    corrected_frames, points2, _, _, corrections = retarget(G2, P, names, parents, pos, quat, posture=1.0)
    rest_local = [R.from_quat(q) for q in quat]
    rest_world, _ = forward_kinematics(parents, pos, rest_local)
    residual = 0.0
    # Checked on the clip's own frames: each posture bone's world rotation rebuilt from the corrected locals.
    for b in POSTURE_BONES:
        bi = names.index(b)
        devs = []
        for t in range(T):
            world = [None] * len(names)
            for i in range(len(names)):
                p = parents[i]
                lr = R.from_quat(corrected_frames[t]["local"][i])
                world[i] = world[p] * lr if p >= 0 else lr
            head = heading(world[names.index("Pelvis")], rest_world[names.index("Pelvis")])
            devs.append(head.inv() * world[bi] * rest_world[bi].inv())
        residual = max(residual, float(np.degrees(np.linalg.norm(R.concatenate(devs).mean().as_rotvec()))))
    legs_kept = max(float(np.linalg.norm(points2[t][names.index(n)] - points2[t][names.index("Pelvis")]
                                         - (points[t][names.index(n)] - points[t][names.index("Pelvis")])))
                    for t in range(T) for n in ("RightAnkle", "LeftAnkle"))
    posture_ok = residual < 1.0 and legs_kept < 0.5 and max(v for k, v in corrections.items() if k in POSTURE_BONES) > 5.0
    # Hip sway: at x2 the pelvis swings twice as far about its average; a leg's direction (hip to knee) stays Core's.
    def pelvis_swing(fr):
        worlds = []
        for t in range(T):
            world = [None] * len(names)
            for i in range(len(names)):
                p = parents[i]
                lr = R.from_quat(fr[t]["local"][i])
                world[i] = world[p] * lr if p >= 0 else lr
            worlds.append(world)
        pi = names.index("Pelvis")
        rel = [heading(w[pi], rest_world[pi]).inv() * w[pi] * rest_world[pi].inv() for w in worlds]
        mean = R.concatenate(rel).mean()
        return float(np.mean([np.linalg.norm((mean.inv() * r).as_rotvec()) for r in rel]))
    swayed, sway_points, _, _, _ = retarget(G, P, names, parents, pos, quat, posture=0.0, hip_sway=2.0)
    ratio = pelvis_swing(swayed) / pelvis_swing(frames)
    leg_turn = 0.0
    for t in range(T):
        for hip, knee in (("RightHip", "RightKnee"), ("LeftHip", "LeftKnee")):
            a = points[t][names.index(knee)] - points[t][names.index(hip)]
            b = sway_points[t][names.index(knee)] - sway_points[t][names.index(hip)]
            leg_turn = max(leg_turn, float(np.degrees(np.arccos(np.clip(np.dot(a, b) / np.linalg.norm(a) / np.linalg.norm(b), -1, 1)))))
    sway_ok = 1.6 < ratio < 2.4 and leg_turn < 0.01
    print(f"self-test: hip sway x2 swings the pelvis x{ratio:.2f} about its average, legs turned {leg_turn:.4f} deg: "
          + ("PASS" if sway_ok else "FAIL"))
    posture_ok = posture_ok and sway_ok
    # The rest-relative trunk: Core's rest spine bent into an S curve (the lower back leaning back, the top of the chest and
    # the neck forward, as Core's own); with trunk "rest" the trunk bones at Core's rest pose keep the skeleton's own rest
    # directions (within 0.01 degrees) and follow Core's change from its rest, the limbs still point where Core's do; with
    # "direction" they take the curve (over 5 degrees off rest).
    curved = dict(off)
    curved.update({"Spine1": [0, 0.098, -0.017], "Spine2": [0, 0.0996, -0.009], "Spine3": [0, 0.1, 0],
                   "Neck": [0, 0.148, 0.021], "Head": [0, 0.098, 0.017]})
    rng2 = np.random.default_rng(11)
    Gc = np.zeros((T, 27, 3, 3)); Pc = np.zeros((T, 27, 3))
    for t in range(T):
        for j, (name, parent) in enumerate(CORE):
            local = R.from_rotvec(rng2.normal(0, 0.35, 3)) if t > 0 else R.identity()
            if parent is None:
                Gc[t, j] = local.as_matrix(); Pc[t, j] = np.array(curved[name])
            else:
                pj = CI[parent]
                Gc[t, j] = Gc[t, pj] @ local.as_matrix(); Pc[t, j] = Pc[t, pj] + Gc[t, pj] @ np.array(curved[name])
    _, rest_pts = forward_kinematics(parents, pos, rest_local)

    def trunk_off_rest(pts):
        return max(float(np.degrees(np.arccos(np.clip(np.dot(u, v) / np.linalg.norm(u) / np.linalg.norm(v), -1, 1))))
                   for me, _, _, mc in MAP if me in TRUNK_BONES
                   for u, v in [(pts[names.index(mc)] - pts[names.index(me)], rest_pts[names.index(mc)] - rest_pts[names.index(me)])])
    _, rel_points, rel_worst, _, _ = retarget(Gc, Pc, names, parents, pos, quat, posture=0.0, trunk="rest")
    _, dir_points, _, _, _ = retarget(Gc, Pc, names, parents, pos, quat, posture=0.0, trunk="direction")
    rel_off, dir_off = trunk_off_rest(rel_points[0]), trunk_off_rest(dir_points[0])
    trunk_ok = rel_off < 0.01 and dir_off > 5.0 and rel_worst < 0.01
    print(f"self-test: rest-relative trunk at Core's rest {rel_off:.4f} deg off the skeleton's rest (direction mode "
          f"{dir_off:.1f}), worst direction error {rel_worst:.4f} deg: " + ("PASS" if trunk_ok else "FAIL"))
    posture_ok = posture_ok and trunk_ok
    # Hands and feet by landmark: a still Core pose with the right hand on the hip (elbow out, bent 90 degrees), the left arm
    # out to the side, onto the skeleton with a cylinder for a torso (radius 12): the right palm must end HAND_CLEAR off the
    # cylinder (within 0.5), the hand's world rotation unchanged (the IK turns the upper arm and elbow only), the left arm
    # untouched; the ankles must stand as far apart across the body as ARDY's (within 0.1).
    Ts = 6
    Gs = np.tile(np.eye(3), (Ts, 27, 1, 1)); Ps = np.zeros((Ts, 27, 3))
    up_dir, low_dir = np.array([-0.19, -0.21, 0.0]), np.array([0.16, -0.14, 0.0])
    for joint, d in (("RightArm", up_dir), ("RightForeArm", low_dir), ("RightHand", low_dir)):
        Gs[:, CI[joint]] = swing(np.array(off[CORE[CI[joint] + 1][0]]), d).as_matrix()
    for t in range(Ts):
        for j, (name, parent) in enumerate(CORE):
            Ps[t, j] = off[name] if parent is None else Ps[t, CI[parent]] + Gs[t, CI[parent]] @ np.array(off[name])
    ring = [(12 * np.cos(a), 12 * np.sin(a)) for a in np.radians(np.arange(0, 360, 6))]
    cyl = [(x, y, z) for z in np.arange(88.0, 131.0, 1.0) for x, y in ring]
    cyl_bones = ["Pelvis" if z < 105 else "LowerBack" if z < 115 else "Chest" for _, _, z in cyl]
    body = (np.array(cyl), cyl_bones)
    lm_frames, lm_points, _, _, lm_corr = retarget(Gs, Ps, names, parents, pos, quat, posture=0.0, body=body, stance=True)
    dir_frames, dir_points, _, _, _ = retarget(Gs, Ps, names, parents, pos, quat, posture=0.0)

    def worlds(fr):
        w = [None] * len(names)
        for i in range(len(names)):
            lr = R.from_quat(fr["local"][i]); w[i] = w[parents[i]] * lr if parents[i] >= 0 else lr
        return w
    ix = {n: i for i, n in enumerate(names)}
    palm = lm_points[-1][ix["RightWrist"]] + 0.5 * (lm_points[-1][ix["RightMiddleFinger"]] - lm_points[-1][ix["RightWrist"]])
    palm_gap = float(np.linalg.norm(palm[:2]) - 12.0)
    wrist_turn = max(float(np.degrees((worlds(lm_frames[t])[ix[b]].inv() * worlds(dir_frames[t])[ix[b]]).magnitude()))
                     for t in range(Ts) for b in ("RightWrist", "LeftWrist"))
    left_moved = float(np.linalg.norm(lm_points[-1][ix["LeftMiddleFinger"]] - dir_points[-1][ix["LeftMiddleFinger"]]))
    Ms = ardy_to_ue(Ps[0])
    across = heading(worlds(lm_frames[-1])[ix["Pelvis"]], rest_world[ix["Pelvis"]]).apply([0.0, 1.0, 0.0])
    ankles = float(np.dot(lm_points[-1][ix["RightAnkle"]] - lm_points[-1][ix["LeftAnkle"]], across))
    ardy_ankles = float(np.dot(Ms @ (Ps[-1, CI["RightFoot"]] - Ps[-1, CI["LeftFoot"]]), across)) * 100 * (100 / 95)
    hand = lm_corr.get("limbs", {}).get("rightHand", {})
    limbs_ok = (hand.get("contactFrames") == Ts and abs(palm_gap - HAND_CLEAR) < 0.5 and wrist_turn < 0.01
                and left_moved < 0.01 and abs(ankles - ardy_ankles) < 0.1 and hand.get("reachClampedFrames") == 0)
    print(f"self-test: landmark hand {palm_gap:.2f} cm off the body (want {HAND_CLEAR}), on it {hand.get('contactFrames')}/{Ts} "
          f"frames, hands turned {wrist_turn:.4f} deg, the free hand moved {left_moved:.4f}; ankles {ankles:.2f} cm apart "
          f"(ARDY {ardy_ankles:.2f}): " + ("PASS" if limbs_ok else "FAIL"))
    posture_ok = posture_ok and limbs_ok
    print(f"self-test: posture correction removed up to {max(corrections.values()):.1f} deg, residual {residual:.2f} deg, "
          f"ankles moved {legs_kept:.3f} units: " + ("PASS" if posture_ok else "FAIL"))
    M = ardy_to_ue(P[0])
    hips_error = max(float(np.linalg.norm(points[t][names.index("Pelvis")] - (M @ P[t, CI["Hips"]]) * 100 * scale)) for t in range(T))
    rest_ok = abs(scale - 100 / 95) < 1e-6
    # The clip's root is the Root bone's component-space position (God sits at 90 here, Root at 100 at rest).
    root_error = max(float(np.linalg.norm(np.array(frames[t]["root"]) - points[t][names.index("Root")])) for t in range(T))
    root_height_ok = abs(frames[0]["root"][2] - (points[0][names.index("Pelvis")][2])) < 1e-6
    ok = (worst < 0.01 and hips_error < 1e-6 and rest_ok and root_error < 1e-9 and root_height_ok and len(frames) == T
          and len(frames[0]["local"]) == len(names) and posture_ok)
    print(f"self-test: worst direction error {worst:.4f} deg, hips error {hips_error:.2e} units, root error {root_error:.2e}, "
          f"hips scale {scale:.4f}: "
          + ("PASS" if ok else "FAIL"))
    # The exact stride: three bones swinging with a 13.4-frame period, a little uneven (the second half 3% slower), the root
    # travelling; the period must come out at 13.4, the loop's last frame must be its first, the travel kept.
    period = 13.4
    swings = []
    for t in range(60):
        ph = 2 * np.pi * t / period
        swings.append({"root": [t * 15.0, 0.0, 100.0 + 2 * np.sin(2 * ph)],
                       "local": [R.from_rotvec([0.6 * np.sin(ph + k) * (1.0 + 0.03 * (t > 30)), 0.2 * k, 0.0]).as_quat().tolist()
                                 for k in range(3)]})
    loop_frames, info, _, fps2 = exact_stride(swings, 20, 33, 20.0)
    q0, qn = R.from_quat(loop_frames[0]["local"]), R.from_quat(loop_frames[-1]["local"])
    seam = float(np.degrees(np.max((q0.inv() * qn).magnitude())))
    travel = loop_frames[-1]["root"][0] - loop_frames[0]["root"][0]
    stride_ok = (abs(info["periodFrames"] - period) <= 0.05 and seam < 1e-6 and abs(travel - period * 15.0) < 1.0
                 and abs(fps2 - 20.0 * info["steps"] / period) < 0.2)
    print(f"self-test: exact stride period {info['periodFrames']:.2f} frames (want {period}), {info['steps']} steps at "
          f"{fps2:.2f} fps, seam {seam:.2e} deg, travel {travel:.1f} (want {period * 15.0:.1f}): " + ("PASS" if stride_ok else "FAIL"))
    ok = ok and stride_ok
    # The footfalls: two legs swinging from the hips, the left ankle lowest at loop frame 3.3, the right half a cycle later;
    # once with one cycle in a 14-frame loop, once with two in 28.
    fnames = ["Root", "LeftHip", "LeftAnkle", "LeftToe", "RightHip", "RightAnkle", "RightToe"]
    fparents = np.array([-1, 0, 1, 2, 0, 4, 5])
    fpos = np.array([[0, 0, 100], [0, -10, 0], [0, 0, -50], [12, 0, -5], [0, 10, 0], [0, 0, -50], [12, 0, -5]], dtype=float)
    feet_ok = True
    for loop_n, cycles in ((14, 1), (28, 2)):
        cyc = loop_n / cycles
        legs = []
        for t in range(loop_n + 1):
            hip = [0.6 * (1 - np.cos(2 * np.pi * (t - t0) / cyc)) for t0 in (3.3, 3.3 + cyc / 2)]
            local = [R.identity()] * len(fnames)
            local[1], local[4] = R.from_rotvec([0, hip[0], 0]), R.from_rotvec([0, hip[1], 0])
            legs.append({"root": [t * 10.0, 0.0, 100.0], "local": [q.as_quat().tolist() for q in local]})
        feet = footfalls(legs, 0, loop_n, fnames, fparents, fpos)
        good = (feet.get("cycles") == cycles and abs(feet.get("left", -9) - 3.3) < 0.15
                and abs(feet.get("right", -9) - (3.3 + cyc / 2)) < 0.15)
        print(f"self-test: footfalls in a {loop_n}-frame loop of {cycles} cycle(s): {feet} (want left 3.3, right "
              f"{3.3 + cyc / 2:.1f}): " + ("PASS" if good else "FAIL"))
        feet_ok = feet_ok and good
    ok = ok and feet_ok
    # The arc: a body facing along a left arc (radius 2 m, 3 m/s), its hips 0.2 m ahead of the path point and its head 0.1 m
    # to the inside; straightened it must face +Z everywhere, stand on the +Z line at its distance, and keep the lean.
    import tempfile
    T = 60
    dist, xz, hd = path_frames(3.0, T / ARDY_FPS, 0.5, 2.0)
    fwd = np.stack([np.sin(hd), np.zeros(T), np.cos(hd)], axis=1)
    left = np.stack([np.cos(hd), np.zeros(T), -np.sin(hd)], axis=1)
    base = np.stack([xz[:, 0], np.ones(T), xz[:, 1]], axis=1)
    pj = np.repeat(base[:, None, :], len(CORE), axis=1)
    pj[:, CI["Hips"]] += 0.2 * fwd
    pj[:, CI["Head"]] += 0.1 * left
    yaw = R.from_rotvec(np.stack([np.zeros(T), hd, np.zeros(T)], axis=1)).as_matrix()
    gr = np.repeat(yaw[:, None], len(CORE), axis=1)
    with tempfile.TemporaryDirectory() as tmp:
        f = Path(tmp) / "arc.npz"
        np.savez(f, posed_joints=pj, global_rot_mats=gr, local_rot_mats=gr.copy(), root_positions=pj[:, CI["Hips"]],
                 fps=np.array(ARDY_FPS))
        turn = straighten(f, 3.0, T / ARDY_FPS, 0.5, 2.0)
        with np.load(f) as z:
            sd = {k: z[k] for k in z.files}
        hips, head = sd["posed_joints"][:, CI["Hips"]], sd["posed_joints"][:, CI["Head"]]
        line = float(np.max(np.abs(hips[:, 0])))
        ahead = float(np.max(np.abs(hips[:, 2] - (dist + 0.2))))
        lean = float(np.max(np.abs(head[:, 0] - 0.1)))
        facing = float(np.degrees(np.max(R.from_matrix(sd["global_rot_mats"][:, 0]).magnitude())))
        raw_kept = f.with_suffix(".raw.npz").exists()
    arc_ok = line < 1e-9 and ahead < 1e-9 and lean < 1e-9 and facing < 1e-6 and raw_kept and abs(turn["turnDegPerS"] - 85.94) < 0.01
    print(f"self-test: arc straightened: off the line {line:.1e} m, along {ahead:.1e}, the lean kept to {lean:.1e}, facing "
          f"{facing:.1e} deg, {turn['turnDegPerS']:.2f} deg/s to her {turn['side']}: " + ("PASS" if arc_ok else "FAIL"))
    ok = ok and arc_ok
    return 0 if ok else 1


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    g = sub.add_parser("generate"); g.add_argument("--name", required=True); g.add_argument("--prompt", required=True)
    g.add_argument("--seed", type=int, default=23); g.add_argument("--duration", type=float, default=6.0)
    g.add_argument("--model", default="core"); g.add_argument("--steps", default=""); g.add_argument("--cfg", default="")
    g.add_argument("--force", action="store_true")
    g.add_argument("--samples", type=int, default=1, help="several samples in one run (<name>-00, -01 ... each its own "
                   "folder), scored and ranked for a loop (straight, even pace, a close loop)")
    g.add_argument("--path", type=float, help="m/s: ARDY's root path constraint, a straight line along her start facing at "
                   "this speed for the whole duration (0: stay on the spot); without it runs stop after 2-3 s")
    g.add_argument("--path-ramp", type=float, default=0.5, help="seconds from standing to the path's speed")
    g.add_argument("--path-angle", type=float, default=0.0, help="with --path, straight: the path runs this many degrees "
                   "from her facing (+ to her left: 45 a diagonal, 90 a sidestep, 180 a backpedal) while she keeps facing "
                   "ahead; the game's movement driver picks by it (README 'Directions')")
    g.add_argument("--curve", type=float, default=0.0, help="with --path: an arc of this radius (m; + to her left, - to her "
                   "right); the motion is then straightened into the path's frame (<name>.raw.npz keeps it as generated)")
    s = sub.add_parser("skeleton"); s.add_argument("--package", required=True); s.add_argument("--mesh", required=True)
    s.add_argument("--game", default="LE3", choices=["LE1", "LE2", "LE3"])
    s.add_argument("--game-root", default=r"C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition")
    r = sub.add_parser("retarget"); r.add_argument("--name", required=True); r.add_argument("--skeleton", required=True)
    r.add_argument("--npz"); r.add_argument("--loop", default="auto", help="auto (a stride) | run (0.5-1.6 s) | idle (3.5-8 s) | none | <start>:<end> (frames; a jump: its window)")
    r.add_argument("--loop-blend", type=float, default=0.75, help="seconds: the loop's end fades into the frames before its "
                   "start, so it repeats without a jump (0: off)")
    r.add_argument("--exact", action="store_true", help="cut the loop at its true length between frames and resample it "
                   "(a stride is rarely a whole number of frames); the clip is then the loop alone, frames 0..N")
    r.add_argument("--plant", action="store_true", help="with --exact: hold each foot still while ARDY's foot contacts say "
                   "it is down, on this skeleton's legs (two-bone IK)")
    r.add_argument("--clip-name", help="the clip's name and folder (default the motion's): one motion onto several skeletons")
    r.add_argument("--max-error", type=float, default=0.5, help="fail above this worst bone direction error (degrees)")
    r.add_argument("--posture", type=float, default=1.0, help="0..1: take this share of the pelvis, spine, neck and head's "
                   "average lean (from the skeleton's upright rest, over the loop) out; 0 keeps ARDY's (README 'Posture')")
    r.add_argument("--posture-bones", help="per-bone strengths, e.g. 'Pelvis=0,LowerBack=0' keeps the walk's own pelvis "
                   "tilt and lower-back arch (its style) and straightens the rest (bones not named: 1)")
    r.add_argument("--hip-sway", type=float, default=1.0, help="scale the pelvis's swing about its average and the hips' "
                   "side-to-side travel (1: as generated; README 'Hip sway')")
    r.add_argument("--trunk", default="rest", choices=["direction", "rest"], help="the spine and neck: 'rest' (default) "
                   "keeps the skeleton's own upright rest and gives them Core's motion from its rest; 'direction' points them "
                   "where Core's bones point, Core's rest S curve and forward head along (the clips before 2026-12-04; README "
                   "'The rest-relative trunk')")
    r.add_argument("--hands", default="contact", choices=["contact", "direction"], help="'contact' (default): a hand near "
                   "ARDY's body goes to the same place on the skeleton's own body (skeletons\\<mesh>.verts.csv; without it, "
                   "direction); 'direction': the arms point where ARDY's do (README 'Hands and feet by landmark')")
    r.add_argument("--hang", type=float, default=1.0, help="0..1: move that share of a hanging arm's average place (ARDY's "
                   "hang back and out) to beside her thigh, its swing kept (needs the verts file; README 'Hanging arms')")
    r.add_argument("--hang-out", type=float, default=3.0, help="cm a hanging palm sits out from her side (default 3)")
    r.add_argument("--hang-fwd", type=float, default=0.0, help="cm a hanging palm sits ahead of the thigh's middle (- behind)")
    r.add_argument("--stance", default="ardy", choices=["ardy", "direction"], help="'ardy' (default): the ankles keep "
                   "ARDY's spacing across the body; 'direction': the legs point where ARDY's do (her wider hips widen it)")
    r.add_argument("--posture-window", help="<start>:<end> frames the posture is measured over (default the loop; a jump: "
                   "its standing frames before the take-off)")
    m = sub.add_parser("metrics"); m.add_argument("--name"); m.add_argument("--npz")
    c = sub.add_parser("import-cmu"); c.add_argument("--name", required=True); c.add_argument("--asf", required=True)
    c.add_argument("--amc", required=True); c.add_argument("--fps", type=float, default=30.0)
    c.add_argument("--source-fps", type=float, default=120.0)
    ph = sub.add_parser("phase", help="write loop.footfall (where each foot lands in the loop) into existing clips")
    ph.add_argument("clip", nargs="+")
    seat = sub.add_parser("seat-payload")
    seat.add_argument("source", type=Path)
    seat.add_argument("output", type=Path)
    sub.add_parser("self-test")
    a = ap.parse_args(argv)
    return {"generate": cmd_generate, "skeleton": cmd_skeleton, "retarget": cmd_retarget, "metrics": cmd_metrics,
            "import-cmu": cmd_import_cmu, "phase": cmd_phase, "seat-payload": cmd_seat_payload, "self-test": cmd_self_test}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())

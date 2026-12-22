# SPDX-License-Identifier: MIT
"""Writes a synthetic .mevrrec (src/core/vr/PoseRecording.hpp v1, v2 with --stand-eye; see tools/mevrrec.py) of a player standing still in the
room and walking Shepard with the left stick: forward, strafing right, backing up, strafing left, then standing, each for
`segment` seconds, in a loop. The head looks ahead (or turned --yaw degrees in the room, as after turning in place) and
can look down (--pitch) so the eye snapshots show the legs; both hands are held in front of the chest (--hands view: up in
front of the eyes, inside the view, so every eye snapshot shows Shepard's drawn hands where the controllers are: the audit's
check of the body's place, research/69 "Seeing the body in the audit"). For the legs
keeping the run (research/29 "The legs keep the run"): replay it with its inputs on the fake headset,

    python tools/make-walk-recording.py out.mevrrec [segment] [hz] [--yaw DEG] [--pitch DEG] [--eye-height M] [--stick S] [--grip]
        [--plan forward:14,stand:600] [--hands chest|view|sides] [--hand-yaw DEG] [--fire EVERY[:HOLD]] [--crouch-drop M]
        [--lean-drop M] [--lean-forward M] [--reach-drop M] [--reach-forward M] [--reach-hand AHEAD,DOWN]
        [--stand-eye M] [--ease S] [--step-right M] [--step-forward M]
        [--tracking both|left|right|none] [--sweep HZ[:M]] [--hands-at SIDE,DOWN,AHEAD]
    tools/replay.ps1 -Path out.mevrrec -Loop -Inputs

segment: seconds per stick direction (default 3). --yaw: the head (and the hands) turned DEG degrees right in the room.
--pitch: the head pitched DEG degrees (+ up; -60 shows the legs). --eye-height: the head's height in tracking space
(default 0 relative to the recentered head). The eyes' height over the floor follows the replayed head (since
2026-11-19, research/le2-vrik.md "The replay STAGE-eye gap"): without --stand-eye the live floor sample (the null headset's
STAGE height, 1.7526 m) moved by the replayed head's height over the live head's; --stand-eye M writes a v2 recording whose
frames carry their own floor sample, M standing plus the head's drop (the owner's calibrated standEyeM, so a posture check
runs at the owner's real height and thresholds). --ease: each segment's head and hand offsets (a crouch, lean, reach)
blended in over S seconds from the one before (smoothstep; default 0: a step, as before). --stick: the stick's deflection (default 0.9, a run: above the
game's 0.70). --grip: the right grip held all the way (a gun drawn with `mevr weapon pistol` stays in the hand). --plan: the
segments by name and seconds instead of the loop of five (forward, strafe right, back, strafe left, stand): `stand:600` is a
player standing with tracked hands (an audit run's hands, tools/conversation-audit.ps1); `forward:14,stand:600` one who walks
with a scripted walk and keeps the stick pushed through its cut (the council hearing, research/69 "The body that stayed at the
mark"). --hands: chest (default, 0.35 m under the eyes and 0.30 m ahead: below a 45-degree view) or view (0.08 m under
the eyes, 0.25 m ahead and 0.09 m to each side: 0.28 m from the eyes, inside [Hands] reachNearFaceM's 0.30, so the drawn hands
sit on the controllers unscaled by the arm-length calibration; the wrists, 7 cm behind the grips, 24 degrees down and 27 to
the side), or sides (0.62 m under the eyes, 0.24 m to each side, 0.02 m ahead: the arms down at the sides, out of a look
straight down at the feet; the stepping legs' snapshots, research/79 section 6.4). At 0.40 m ahead the hands were reach-scaled 0.16 m low, cut off at the snapshot's bottom edge (2026-11-13).
A `look@YAW@PITCH[@RIGHT@UP@AHEAD]` part turns the head alone (degrees, + right and up) and moves it (metres) with the hands
where they are (a mounted gun's drift with the head moving, research/le3-mounted-guns.md section 16).
--sweep HZ[:M]: both hands swept left and right together at HZ, M metres end to end (default 0.30), along the head's flat
right axis, a sine of the recording's time (the hands' stutter while walking, research/84). A plan with `sweep` segments
(`lat@..+rat@..+lgrip+grip+sweep:60`) sweeps only in those, each from its own start (a mounted gun's drift check,
research/le3-mounted-guns.md section 16).
A `roll@DEG` part rolls both hands DEG degrees about the head's flat ahead axis (the forearm's, held out in front), the right
hand clockwise seen from behind and the left mirrored, so + turns both palms up (supination: 90 from the neutral thumb-up grip
is palm up) and - palms down; `rollsweep@AMP@HZ` rolls them -AMP..+AMP as a sine from the segment's start; `rollto@DEG`
eases them from the roll the segment before ended at to DEG over the segment (a real wrist never turns 170 degrees in a tick). --hand-pitch DEG
tilts both controllers' fronts up as a real hand holds them (about 45: an owner's recording, 2026-10-23). The forearm's twist,
research/14 "The forearm's twist": `--hands chest --hand-pitch 45 --pitch -30 --plan
stand:2,roll@0:3,rollto@90:2,roll@90:3,rollto@-80:3,roll@-80:3,rollto@0:2,rollsweep@100@0.25:12`.
--left-quat X,Y,Z,W: the left controller (grip and aim) held at exactly this orientation (tracking space, xyzw) throughout, in place
of --hand-pitch and the rolls: a pose solved from the drawn arm, e.g. the wrist straight in line with the forearm (the biotic arm's
test poses, research/106 stage 4).
--tracking: which controllers have valid grip/aim poses (default both); none clears the recording's controller-active
flag while retaining the recorded head. The current replay adapter forces active=true while replaying, so none tests
invalid grips/aims; stop replay to test genuinely inactive controllers on the null headset. Use without replay -Inputs
to test loss/reacquisition without recorded gameplay button input.
--hand-yaw: the right controller (grip and aim) turned DEG degrees right of where the body faces, the head still ahead: hand
aim's check (shots follow the controller, not the view; research/le2-vrik.md "Hand aim"). --fire: the right trigger pulled all
the way for HOLD seconds (default 0.15) every EVERY seconds, from 2 s on (shots; replay with -Inputs). A plan's `crouch`
segment holds the stick still with the head (and the hands) --crouch-drop metres lower (default 0.6: below [Hands]
crouchBelow's 0.75 of a 1.65 m standing eye height), the physical crouch's check (research/23 section 7):
`--plan stand:8,crouch:4,stand:8`. A `step` segment moves the head (and the hands) --step-right metres to the right (default
0.3) and --step-forward metres ahead (default 0), level, the stick still: a real step in the room (with --ease, taken over that
time; the stepping legs' check, research/79: `--plan stand:3,step:5 --ease 0.5`). `crouch@M` squats M metres and `step@R@F`
steps R right and F ahead for that segment alone, and the head's parts add up: `stand:3,step@0@0.5:2,step@0@0.5+crouch@0.45:4`
steps half a metre toward a cover slot and squats there, `stand:3,step@0@0.5+crouch@0.45:4 --ease 1` does both at once (a
real knee bend with a step: the scripted cover's check, research/23 section 10). A `lean` segment holds the head (and the hands) --lean-drop metres lower (default 0.17)
and --lean-forward metres ahead (default 0.35): a reach toward someone, not a crouch (research/23 "A lean is not a crouch").
A `reach` segment is the owner's reach toward someone (the one that crouched Shepard before [Hands] crouchMinDropM and
crouchLeanRatio, 2026-11-18): the head --reach-drop metres lower (default 0.18) and --reach-forward ahead (default 0.33), the
left hand moving with it, the right hand stretched out to a person's chest, --reach-hand AHEAD,DOWN metres from the standing
eyes (default 0.80,0.48), pointing ahead 10 degrees down.
The plan also accepts `l3` (the left stick click: the crouch toggle on foot), `back-button` (left menu with left grip, mapped to pad Back), `start-button` (left menu alone:
pad Start, the game's own pause menu), `r3` (right stick click), `x` (the left primary: pad X; ME3's system map binds
Exit to it), `y` (the left secondary: pad Y; the sequels' reload on foot, game/Reload) and `b` (the right secondary: pad B;
ME3's orbit backs out with it). For ME2/ME3's existing Back double-tap recenter use
`--plan stand:2,back-button:0.12,stand:0.12,back-button:0.12,stand:12 --live-head` with replay `-Inputs`.
A segment may join several with `+` (the stick of the one that moves it, every button of each): `forward+lt:3` holds the
left trigger while pushing forward, `lt`/`rt` hold the left/right trigger alone (ME3's galaxy map scans with LT), and
`stick@DEG` (or `stick@DEG@MAG`) pushes the left stick DEG degrees clockwise from forward at MAG (default 1) times --stick:
`stick@90+rt:1.5` is the stick to the right with the right trigger held (tools/le2-halcyon-run/galaxy-steps.ps1 steers the
galaxy map's ship so). Three more parts for a fight (tools/walk-to.ps1, tools/le2-halcyon-run/smoke-owner-save.ps1): `grip` holds
the right grip for that segment (a gun drawn by a holster stays in the hand; a segment without it lets go, unlike --grip, which
holds it throughout), `turn@X[@Y]` pushes the right stick X, Y (-1..1: the game's own turn, [Comfort] turn = game) and `aim@YAW@PITCH`
points the right controller YAW degrees right of and PITCH degrees above where the head faces (the hand aims, the head stays):
`stand+grip+aim@20@15+rt:0.3` fires once at something 20 degrees right and 15 up. For the left hand: `lgrip` holds the left
grip for that segment, and `lat@X@Y@Z` puts the left hand at a tracking-space point (a holster's centre as a snapshot's
`mod.holsters` gives it): `stand:2,lat@-0.2@-0.8@0.1:1,lat@-0.2@-0.8@0.1+lgrip:20` is a left-hand draw at that slot (research/89).
`rat@X@Y@Z` does the same for the right hand (a mounted gun's handles from `mevr mountgun status`'s `handlesTracking`, with `grip`
and `lgrip` squeezing them and `rt` firing: research/le3-mounted-guns.md section 8).

ME1's double-tap uses `r3` instead. These are actual mapped inputs, not a direct recenter
request; native button side effects still apply. `--live-head` leaves head tracking to
the runtime (only controller poses/inputs are replayed), so recenter's base-space query
cannot mistake a head-relative recorded pose for an absolute head pose. Use an owned,
backed-up test fixture. ME3's first Back-transition trial currently faults in native
post-processing before recenter completes (research/le3-recenter-transition-failure.md);
this recording capability is not acceptance of that gameplay route.

A headset's eyes and a player's head (research/124, "The fake headset made closer"): --eye-fovs L,R,U,D,L,R,U,D (degrees,
the left eye's left, right, up, down then the right eye's, replayed with replay.ps1 -Fovs; a PS VR2:
-61.5,43.4,53,-53,-43.4,61.5,53,-53) and --ipd M (default 0.064; the PS VR2 session of 2026-12-06: 0.059).
--look-around YAW[:PITCH[:SWAY]]: the head moves the way a player's does, on top of the plan, the hands staying with the
body: it looks left and right up to about YAW degrees and up and down up to PITCH (default YAW / 3), three slow sines each
that never repeat within minutes (deterministic: two runs replay the same head), sways SWAY metres (default 0.08) left,
right, ahead and back in the room, and bobs 2 cm at a step's rate while the left stick moves. Halcyon's moveFollowsHead
walks where the head looks, so a run with it drifts with the looks, as a player's does."""
import math
import struct
import sys
import time

MAGIC = b"MEVRREC\0"
HEADER = struct.Struct("<8sIIIIq")
POSE = "7f"
FRAME = struct.Struct("<qI" + (POSE + "4f") * 2 + ("I4f" + POSE + POSE) * 2)
# Version 2 (--stand-eye): each frame then ends with its floor sample, u32 flags (bit 0 valid, bits 1-2 the source: 1 STAGE)
# and f32 the eyes' height over the floor.
FLOOR = struct.Struct("<If")
FLOOR_STAGE = 1 | (1 << 1)

# The left stick per segment (x right, y forward).
SEGMENTS = [("forward", 0.0, 1.0), ("strafe right", 1.0, 0.0), ("back", 0.0, -1.0), ("strafe left", -1.0, 0.0),
            ("stand", 0.0, 0.0)]
# Plan-only segments (not in the default loop): the head lowered, the stick still.
EXTRA = [("crouch", 0.0, 0.0), ("step", 0.0, 0.0), ("lean", 0.0, 0.0), ("reach", 0.0, 0.0), ("a", 0.0, 0.0), ("sprint", 0.0, 1.0),
         ("back-button", 0.0, 0.0), ("start-button", 0.0, 0.0), ("r3", 0.0, 0.0), ("l3", 0.0, 0.0), ("x", 0.0, 0.0),
         ("b", 0.0, 0.0), ("y", 0.0, 0.0)]


def head_orientation(yaw_deg, pitch_deg):
    """xyzw: turned yaw (+ right) about +Y, then pitched (+ up) about the turned +X (OpenXR: -Z ahead)."""
    y, p = math.radians(-yaw_deg) / 2.0, math.radians(pitch_deg) / 2.0
    qy = (0.0, math.sin(y), 0.0, math.cos(y))
    qp = (math.sin(p), 0.0, 0.0, math.cos(p))
    return (qy[3] * qp[0] + qy[0] * qp[3] + qy[1] * qp[2] - qy[2] * qp[1],
            qy[3] * qp[1] - qy[0] * qp[2] + qy[1] * qp[3] + qy[2] * qp[0],
            qy[3] * qp[2] + qy[0] * qp[1] - qy[1] * qp[0] + qy[2] * qp[3],
            qy[3] * qp[3] - qy[0] * qp[0] - qy[1] * qp[1] - qy[2] * qp[2])


def option(name, default):
    return float(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


def nlerp(a, b, w):
    """Normalized lerp of two xyzw quaternions along the shorter arc."""
    if sum(x * y for x, y in zip(a, b)) < 0:
        b = tuple(-x for x in b)
    q = tuple(x + (y - x) * w for x, y in zip(a, b))
    n = math.sqrt(sum(x * x for x in q))
    return tuple(x / n for x in q) if n > 1e-9 else a


def qmul(a, b):
    """xyzw Hamilton product: b first, then a."""
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def rolled(pose, degrees, axis):
    """An xyzw+xyz pose turned `degrees` about the tracking-space `axis` (unit) through its own place: + clockwise seen from
    behind, looking along the axis."""
    h = math.radians(degrees) / 2.0
    s = math.sin(h)
    return (*qmul((axis[0] * s, axis[1] * s, axis[2] * s, math.cos(h)), pose[:4]), *pose[4:])


def smoothstep(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3.0 - 2.0 * x)


def main():
    yaw = option("--yaw", 0.0)
    pitch = option("--pitch", 0.0)
    eye_h = option("--eye-height", 0.0)
    stick = option("--stick", 0.9)
    grip = 1.0 if "--grip" in sys.argv else 0.0
    live_head = "--live-head" in sys.argv
    tracking = sys.argv[sys.argv.index("--tracking") + 1] if "--tracking" in sys.argv else "both"
    if tracking not in ("both", "left", "right", "none"):
        print("--tracking both|left|right|none")
        return 2
    hands = sys.argv[sys.argv.index("--hands") + 1] if "--hands" in sys.argv else "chest"
    # --hands-at SIDE,DOWN,AHEAD: both hands at these metres from the eyes instead (a gun held close at the chest: the
    # culling check of 2026-11-23, gotchas/culling-camera-ahead-of-the-eye).
    hands_at = tuple(float(v) for v in sys.argv[sys.argv.index("--hands-at") + 1].split(",")) if "--hands-at" in sys.argv else None
    hand_yaw = option("--hand-yaw", 0.0)
    hand_pitch = option("--hand-pitch", 0.0)
    fire_text = sys.argv[sys.argv.index("--fire") + 1] if "--fire" in sys.argv else ""
    fire_every = float(fire_text.split(":")[0]) if fire_text else 0.0
    fire_hold = float(fire_text.split(":")[1]) if ":" in fire_text else 0.15
    crouch_drop = option("--crouch-drop", 0.6)
    lean_drop = option("--lean-drop", 0.17)
    lean_forward = option("--lean-forward", 0.35)
    reach_drop = option("--reach-drop", 0.18)
    reach_forward = option("--reach-forward", 0.33)
    reach_hand_text = sys.argv[sys.argv.index("--reach-hand") + 1] if "--reach-hand" in sys.argv else "0.80,0.48"
    reach_hand_ahead, reach_hand_down = (float(v) for v in reach_hand_text.split(","))
    stand_eye = option("--stand-eye", 0.0)
    ease = option("--ease", 0.0)
    step_right = option("--step-right", 0.3)
    step_forward = option("--step-forward", 0.0)
    if hands not in ("chest", "view", "sides"):
        print("--hands chest|view|sides")
        return 2
    taken = {i + 1 for i, a in enumerate(sys.argv) if a in ("--yaw", "--pitch", "--eye-height", "--stick", "--plan", "--hands", "--hand-yaw", "--fire",
                                                             "--crouch-drop", "--lean-drop", "--lean-forward", "--tracking",
                                                             "--reach-drop", "--reach-forward", "--reach-hand", "--stand-eye", "--ease",
                                                             "--step-right", "--step-forward", "--sweep", "--hands-at",
                                                             "--left-quat", "--eye-fovs", "--ipd", "--look-around")}
    left_quat = tuple(float(v) for v in sys.argv[sys.argv.index("--left-quat") + 1].split(",")) if "--left-quat" in sys.argv else None
    if left_quat is not None:
        norm = math.sqrt(sum(v * v for v in left_quat)) if len(left_quat) == 4 else 0.0
        if norm < 1e-6:
            print("--left-quat X,Y,Z,W")
            return 2
        left_quat = tuple(v / norm for v in left_quat)
    sweep_text = sys.argv[sys.argv.index("--sweep") + 1] if "--sweep" in sys.argv else ""
    sweep_hz = float(sweep_text.split(":")[0]) if sweep_text else 0.0
    sweep_m = float(sweep_text.split(":")[1]) if ":" in sweep_text else 0.30
    args = [a for i, a in enumerate(sys.argv) if i > 0 and not a.startswith("--") and i not in taken]
    if not args:
        print(__doc__)
        return 2
    out = args[0]
    segment = float(args[1]) if len(args) > 1 else 3.0
    hz = float(args[2]) if len(args) > 2 else 90.0
    ipd = option("--ipd", 0.064)
    fov = (-0.785, 0.785, 0.785, -0.785)  # left, right, up, down (radians)
    eye_fovs = (fov, fov)
    if "--eye-fovs" in sys.argv:
        deg = [float(v) for v in sys.argv[sys.argv.index("--eye-fovs") + 1].split(",")]
        if len(deg) != 8:
            print("--eye-fovs takes 8 numbers: the left eye's left, right, up, down, then the right eye's")
            return 2
        eye_fovs = (tuple(math.radians(v) for v in deg[:4]), tuple(math.radians(v) for v in deg[4:]))
    look_text = sys.argv[sys.argv.index("--look-around") + 1] if "--look-around" in sys.argv else ""
    look_fields = [float(v) for v in look_text.split(":")] if look_text else []
    look_yaw = look_fields[0] if look_fields else 0.0
    look_pitch = look_fields[1] if len(look_fields) > 1 else look_yaw / 3.0
    look_sway = look_fields[2] if len(look_fields) > 2 else 0.08

    def looking(t, moving):
        """The look-around's head at `t`: yaw and pitch (degrees), then right, up, ahead (metres)."""
        def waves(parts):
            return sum(a * math.sin(2.0 * math.pi * f * t + p) for a, f, p in parts)
        dyaw = look_yaw * waves(((0.6, 0.071, 0.0), (0.3, 0.23, 1.1), (0.1, 0.61, 2.3)))
        dpitch = look_pitch * waves(((0.7, 0.097, 0.4), (0.3, 0.37, 2.0)))
        dright = look_sway * waves(((0.7, 0.053, 0.7), (0.3, 0.19, 2.9)))
        dahead = look_sway * waves(((0.6, 0.043, 1.9), (0.4, 0.17, 0.3)))
        dup = 0.02 * math.sin(2.0 * math.pi * 1.8 * t) if moving else 0.0
        return dyaw, dpitch, dright, dup, dahead

    head = head_orientation(yaw, pitch)
    hand_q = head_orientation(yaw, 0.0)  # pointing where the body faces
    c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    right = (c, 0.0, s)       # the head's right, laid flat (tracking: +X right, -Z ahead)
    ahead = (s, 0.0, -c)

    def at(r, u, f):
        return (r * right[0] + f * ahead[0], eye_h + u, r * right[2] + f * ahead[2])

    eyes = [(*head, side * ipd / 2 * right[0], eye_h, side * ipd / 2 * right[2]) for side in (-1, 1)]
    side_m, down, ahead_m = {"view": (0.09, 0.08, 0.25), "sides": (0.24, 0.62, 0.02)}.get(hands, (0.15, 0.35, 0.30))
    if hands_at is not None:
        side_m, down, ahead_m = hands_at
    left_hand = (*head_orientation(yaw, hand_pitch), *at(-side_m, -down, ahead_m))
    right_hand = (*head_orientation(yaw + hand_yaw, hand_pitch), *at(side_m, -down, ahead_m))
    # A reach's right hand: stretched out to a person's chest, from the standing eyes (not moved with the head).
    reach_hand = (*head_orientation(yaw + hand_yaw, -10.0), *at(side_m, -reach_hand_down, reach_hand_ahead))
    valid = (1 << 4) | (1 << 5)  # gripValid, aimValid
    by_name = {name: (name, sx, sy) for name, sx, sy in SEGMENTS + EXTRA + [("lt", 0.0, 0.0), ("rt", 0.0, 0.0)]}

    def segment_of(text):
        """'forward+lt' or 'stick@45@0.5+a': the name as given, the stick of the part that moves it."""
        sx = sy = 0.0
        for part in text.strip().split("+"):
            if part.startswith(("turn@", "aim@", "lat@", "rat@", "look@", "roll@", "rollsweep@", "rollto@", "crouch@", "step@")) or part in ("grip", "lgrip", "sweep"):
                continue  # the hands' parts (frame by frame below), never the left stick
            if part.startswith("stick@"):
                fields = part.split("@")
                angle = math.radians(float(fields[1]))
                mag = float(fields[2]) if len(fields) > 2 else 1.0
                sx, sy = math.sin(angle) * mag, math.cos(angle) * mag
            else:
                _, px, py = by_name[part]
                if px or py:
                    sx, sy = px, py
        return (text.strip(), sx, sy)

    if "--plan" in sys.argv:
        plan_text = sys.argv[sys.argv.index("--plan") + 1]
        steps = [(segment_of(name), float(seconds)) for name, seconds in (part.rsplit(":", 1) for part in plan_text.split(","))]
    else:
        steps = [(seg, segment) for seg in SEGMENTS]
    def offsets(parts):
        """A segment's head offset (metres down as a negative dy, df ahead, dr right) and its reach weight (the right hand out).
        The parts add up: `step+crouch` is a real step toward something and a squat there (the scripted cover's check, research/23
        section 10); `crouch@M` squats M metres instead of --crouch-drop, `step@RIGHT@FORWARD` steps that far instead of
        --step-right/--step-forward."""
        dy = df = dr = w = 0.0
        for part in parts:
            name, _, rest = part.partition("@")
            fields = [float(v) for v in rest.split("@")] if rest else []
            if name == "crouch":
                dy -= fields[0] if fields else crouch_drop
            elif name == "step":
                dr += fields[0] if fields else step_right
                df += fields[1] if len(fields) > 1 else (0.0 if fields else step_forward)
            elif name == "lean":
                dy -= lean_drop
                df += lean_forward
            elif name == "reach":
                dy -= reach_drop
                df += reach_forward
                w = 1.0
        return dy, df, w, dr

    sweep_segments = any("sweep" in seg[0].split("+") for seg, _ in steps) if "--plan" in sys.argv else False

    def roll_at(parts, since, start):
        """A segment's wrist roll (degrees) `since` seconds in, from `start` (the roll the segment before ended at); None: none."""
        for part in parts:
            if part.startswith("roll@"):
                return float(part.split("@")[1])
            if part.startswith("rollsweep@"):
                fields = part.split("@")
                return float(fields[1]) * math.sin(2.0 * math.pi * float(fields[2]) * since)
            if part.startswith("rollto@"):  # eased from where the last segment left it over this segment
                return start + (float(part.split("@")[1]) - start) * smoothstep(since / max(roll_lengths[0], 1e-6))
        return None

    roll_ends = []  # the roll each segment ends at (rollto@ starts from the one before)
    for seg, seconds in steps:
        roll_lengths = [seconds]
        end = roll_at(set(seg[0].split("+")), seconds, roll_ends[-1] if roll_ends else 0.0)
        roll_ends.append(end if end is not None else 0.0)
    frames = []  # the segment of each frame, its index in the plan and the seconds since it began
    for k, (seg, seconds) in enumerate(steps):
        frames += [(seg, k, j / hz) for j in range(int(seconds * hz))]
    n = len(frames)
    floor_payload = stand_eye > 0.0
    frame_size = FRAME.size + (FLOOR.size if floor_payload else 0)
    with open(out, "wb") as f:
        f.write(HEADER.pack(MAGIC, 2 if floor_payload else 1, HEADER.size, frame_size, 0, int(time.time() * 1000)))
        for i in range(n):
            t = i / hz
            (name, sx, sy), k, since = frames[i]
            parts = set(name.split("+"))
            trigger = 1.0 if (fire_every > 0 and t >= 2.0 and (t - 2.0) % fire_every < fire_hold) or "rt" in parts else 0.0
            dy, df, w, dr = offsets(parts)
            if ease > 0.0 and k > 0 and since < ease:  # blended in from the segment before
                py, pf, pw, pr = offsets(set(steps[k - 1][0][0].split("+")))
                s = smoothstep(since / ease)
                dy, df, w, dr = py + (dy - py) * s, pf + (df - pf) * s, pw + (w - pw) * s, pr + (dr - pr) * s

            def lowered(pose):  # xyzw then xyz: the position's y lowered by dy, moved df ahead and dr right (a lean, a reach, a step)
                return (*pose[:4], pose[4] + df * ahead[0] + dr * right[0], pose[5] + dy, pose[6] + df * ahead[2] + dr * right[2])

            seg_grip = grip if grip else (1.0 if "grip" in parts else 0.0)
            turn_x = turn_y = 0.0
            hand = right_hand
            for part in parts:
                if part.startswith("turn@"):
                    turn_x, turn_y = ([max(-1.0, min(1.0, float(v))) for v in part.split("@")[1:3]] + [0.0])[:2]
                elif part.startswith("aim@"):
                    fields = part.split("@")
                    aim_pitch = float(fields[2]) if len(fields) > 2 else 0.0
                    hand = (*head_orientation(yaw + hand_yaw + float(fields[1]), aim_pitch), *right_hand[4:])
            e0, e1, lh, rh = lowered(eyes[0]), lowered(eyes[1]), lowered(left_hand), lowered(hand)
            look_part = next((p for p in parts if p.startswith("look@")), None)
            if look_part is not None or look_text:
                # look@: the head alone turned and moved, the hands where they are (a mounted gun's drift); --look-around adds a
                # player's own head motion on top, from where the plan's offsets (a step, a crouch) put the head.
                fields = ([float(v) for v in look_part.split("@")[1:]] + [0.0] * 5)[:5] if look_part else [0.0] * 5
                if look_text:
                    natural = looking(t, abs(sx) + abs(sy) > 0.0)
                    fields = [a + b for a, b in zip(fields, natural)]
                    fields[2], fields[3], fields[4] = fields[2] + dr, fields[3] + dy, fields[4] + df
                dyaw, dpitch, dright, dup, dahead = fields
                q = head_orientation(yaw + dyaw, pitch + dpitch)
                # (cyaw/syaw: the names cy/sy here once overwrote the stick's sy, so a look@ segment's stick went wrong)
                cyaw, syaw = math.cos(math.radians(yaw + dyaw)), math.sin(math.radians(yaw + dyaw))
                centre = at(dright, dup, dahead)
                e0, e1 = ((*q, centre[0] + side * ipd / 2 * cyaw, centre[1], centre[2] + side * ipd / 2 * syaw) for side in (-1, 1))
            for part in parts:
                if part.startswith("lat@"):  # the left hand at a tracking-space point (a holster's centre from a snapshot)
                    x, y, z = (float(v) for v in part.split("@")[1:4])
                    lh = (*lh[:4], x, y, z)
                elif part.startswith("rat@"):  # the right hand at a tracking-space point (a mounted gun's handle)
                    x, y, z = (float(v) for v in part.split("@")[1:4])
                    rh = (*rh[:4], x, y, z)
            # A plan with `sweep` segments sweeps only in those, each from its own start (a mounted gun's drift check, research/
            # le3-mounted-guns.md section 16); else the whole recording.
            sweep_now = sweep_hz > 0.0 and ("sweep" in parts or not sweep_segments)
            if sweep_now:  # both hands swept left and right together (research/84: the stutter while walking)
                dx = 0.5 * sweep_m * math.sin(2.0 * math.pi * sweep_hz * (since if sweep_segments else t))
                lh = (*lh[:4], lh[4] + dx * right[0], lh[5], lh[6] + dx * right[2])
                rh = (*rh[:4], rh[4] + dx * right[0], rh[5], rh[6] + dx * right[2])
            # The wrists rolled (+ palms up): the right hand clockwise seen from behind, the left mirrored.
            roll_lengths = [steps[k][1]]
            roll = roll_at(parts, since, roll_ends[k - 1] if k > 0 else 0.0)
            if roll is not None:
                rh = rolled(rh, roll, ahead)
                lh = rolled(lh, -roll, ahead)
            if left_quat is not None:  # the left controller at its solved orientation
                lh = (*left_quat, *lh[4:])
            if w > 0.0:  # the right hand out toward the person
                rh = (*nlerp(rh[:4], reach_hand[:4], w), *(a + (b - a) * w for a, b in zip(rh[4:], reach_hand[4:])))
            flags = (0 if live_head else 1) | (0 if tracking == "none" else 2)
            f.write(FRAME.pack(int(t * 1e9), flags, *e0, *eye_fovs[0], *e1, *eye_fovs[1],
                               (valid if tracking in ("both", "left") else 0) | (8 if parts & {"back-button", "start-button"} else 0) | (2 if "x" in parts else 0)
                               | (1 if "l3" in parts else 0) | (4 if "y" in parts else 0),
                               1.0 if "lt" in parts else 0.0,
                               1.0 if parts & {"back-button", "lgrip"} else 0.0, sx * stick, sy * stick, *lh, *lh,
                               (valid if tracking in ("both", "right") else 0) | (2 if parts & {"a", "sprint"} else 0) | (1 if "r3" in parts else 0) | (4 if "b" in parts else 0),
                               trigger, seg_grip, turn_x, turn_y, *rh, *rh))
            if floor_payload:  # the eyes over the floor: standing plus this frame's drop
                f.write(FLOOR.pack(FLOOR_STAGE, stand_eye + dy))
    starts = [sum(seconds for _, seconds in steps[:k]) for k in range(len(steps))]
    plan = ", ".join(f"{seg[0]} {start:g}-{start + seconds:g} s" for (seg, seconds), start in zip(steps, starts))
    print(f"{out}: {n} frames at {hz:g} Hz: {plan}; head yaw {yaw:g}, pitch {pitch:g}, stick {stick:g}, hands {hands}"
          f"; tracking {tracking}{', live runtime head' if live_head else ''}{', right grip held' if grip else ''}{f', right hand turned {hand_yaw:g}' if hand_yaw else ''}"
          f"{f', trigger {fire_hold:g} s every {fire_every:g} s' if fire_every else ''}"
          f"{f', eyes {stand_eye:g} m over the floor standing (v2 floor samples)' if floor_payload else ''}"
          f"{f', segments eased in over {ease:g} s' if ease > 0 else ''}"
          f"{f', hands swept {sweep_m:g} m at {sweep_hz:g} Hz' if sweep_hz > 0 else ''}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

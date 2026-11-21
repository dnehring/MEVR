# SPDX-License-Identifier: MIT
"""Writes a synthetic .mevrrec (src/core/vr/PoseRecording.hpp v1, see tools/mevrrec.py) for a scene action (research/75-scene-actions.md):
a standing player whose right hand reaches for a prop, squeezes the grip there, brings it to the mouth tipped toward the face, holds
it, lowers it and lets go. For checking the drink on the fake headset with `tools/replay.ps1 -Path <file> -Inputs` (the grip and B are
inputs).

Usage: python tools/make-action-recording.py out.mevrrec --prop X,Y,Z [--mouth X,Y,Z] [options]
  --prop X,Y,Z     where the prop stands in tracking space (metres, OpenXR axes: +X right, +Y up, -Z forward): the game's
                   `mevr action where` prints it (the fake headset's head is at the origin)
  --mouth X,Y,Z    where the mouth is (default: `where`'s value, else 0,-0.08,-0.02)
  --reach-at S     the reach starts (2.0 s); it takes 1.2 s, the grip closes 0.3 s after the hand arrives
  --lift S         how long the lift to the mouth takes (1.2 s)
  --hold S         how long the glass stays at the mouth (1.5 s)
  --tilt DEG       how far the hand tips the glass toward the face at the mouth (40)
  --release S      after the hold the hand lowers this long and lets go there (1.0 s)
  --mode M         drink (the above), reach (reach and squeeze, then stand holding: the put-back test lets go after --hold),
                   none (the hands at the chest, never squeezing: the timeout test)
  --b-at S         the right controller's B held 0.2 s at that time (the cancel test)
  --seconds S      the recording's length (30); the last pose holds to the end
  --yaw DEG        the head (and the resting hands) turned this far to the right (negative: left), all through: to face the
                   prop for snapshots (the game's `mevr action where` prints the prop's place; atan2 of its X over -Z is its yaw)
  --pitch DEG      the head looks this far down, except while the glass is lifted to the mouth and held there (eased in and
                   out over 0.4 s): to see the prop on the bar and the hand on it
The right controller's grip pose is the hand; its aim pose 5 cm ahead. The left hand rests at the chest. The head looks ahead
(turned by --yaw, down by --pitch)."""
import argparse
import math
import struct
import time

MAGIC = b"MEVRREC\0"
HEADER = struct.Struct("<8sIIIIq")
POSE = "7f"
FRAME = struct.Struct("<qI" + (POSE + "4f") * 2 + ("I4f" + POSE + POSE) * 2)
IDENTITY = (0.0, 0.0, 0.0, 1.0)
REST_RIGHT = (0.18, -0.45, -0.25)
REST_LEFT = (-0.18, -0.45, -0.25)


def vec(text):
    parts = [float(p) for p in text.split(',')]
    if len(parts) != 3:
        raise argparse.ArgumentTypeError('X,Y,Z')
    return tuple(parts)


def lerp(a, b, f):
    return tuple(x + (y - x) * f for x, y in zip(a, b))


def smooth(f):
    f = min(max(f, 0.0), 1.0)
    return f * f * (3.0 - 2.0 * f)


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def yaw_quat(right_deg):
    """About +Y: turned right by right_deg (OpenXR: +Y up, -Z forward)."""
    h = -math.radians(right_deg) / 2.0
    return (0.0, math.sin(h), 0.0, math.cos(h))


def pitch_quat(down_deg):
    """About the head's +X: looking down by down_deg."""
    h = -math.radians(down_deg) / 2.0
    return (math.sin(h), 0.0, 0.0, math.cos(h))


def turn(v, right_deg):
    """A point about the origin's vertical, turned right by right_deg."""
    t = -math.radians(right_deg)
    return (v[0] * math.cos(t) + v[2] * math.sin(t), v[1], -v[0] * math.sin(t) + v[2] * math.cos(t))


def tilt_quat(deg):
    """About +X: the hand's +Y (the glass's up) toward +Z, back toward the face (x, y, z, w)."""
    h = math.radians(deg) / 2.0
    return (math.sin(h), 0.0, 0.0, math.cos(h))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('out')
    p.add_argument('--prop', type=vec, required=True)
    p.add_argument('--mouth', type=vec, default=(0.0, -0.08, -0.02))
    p.add_argument('--reach-at', type=float, default=2.0)
    p.add_argument('--lift', type=float, default=1.2)
    p.add_argument('--hold', type=float, default=1.5)
    p.add_argument('--tilt', type=float, default=40.0)
    p.add_argument('--release', type=float, default=1.0)
    p.add_argument('--mode', choices=('drink', 'reach', 'none'), default='drink')
    p.add_argument('--b-at', type=float, default=-1.0)
    p.add_argument('--seconds', type=float, default=30.0)
    p.add_argument('--yaw', type=float, default=0.0)
    p.add_argument('--pitch', type=float, default=0.0)
    a = p.parse_args()

    hz = 90
    n = int(a.seconds * hz)
    # The glass held a little ahead of the mouth (its rim at the lips), the hand under and in front of it.
    fwd = turn((0.0, 0.0, -0.07), a.yaw)
    at_mouth = (a.mouth[0] + fwd[0], a.mouth[1] - 0.03, a.mouth[2] + fwd[2])
    rest_right = turn(REST_RIGHT, a.yaw)
    rest_left = turn(REST_LEFT, a.yaw)
    yq = yaw_quat(a.yaw)
    t_reach = a.reach_at
    t_arrive = t_reach + 1.2
    t_grip = t_arrive + 0.3
    t_lift = t_grip + 0.4
    t_mouth = t_lift + a.lift
    t_lower = t_mouth + a.hold
    t_down = t_lower + a.release
    fov = (-0.785, 0.785, 0.785, -0.785)
    ipd = 0.064
    frames = []
    for i in range(n):
        t = i / hz
        right, q, squeeze = rest_right, IDENTITY, 0.0
        if a.mode != 'none':
            if t >= t_reach:
                right = lerp(rest_right, a.prop, smooth((t - t_reach) / 1.2))
            if t >= t_grip:
                squeeze = min(1.0, (t - t_grip) / 0.1)
            if a.mode == 'drink':
                if t >= t_lift:
                    f = smooth((t - t_lift) / max(a.lift, 0.01))
                    right = lerp(a.prop, at_mouth, f)
                    q = tilt_quat(a.tilt * f)
                if t >= t_lower:
                    f = smooth((t - t_lower) / max(a.release, 0.01))
                    right = lerp(at_mouth, a.prop, f)
                    q = tilt_quat(a.tilt * (1.0 - f))
                if t >= t_down:
                    squeeze = 0.0
            elif a.mode == 'reach' and t >= t_lift + a.hold:
                squeeze = 0.0  # let go where it was taken (the put-back)
        b_down = a.b_at >= 0.0 and 0.0 <= t - a.b_at < 0.2
        # The head: turned by --yaw; down by --pitch, level while the glass is lifted and at the mouth.
        down = a.pitch
        if a.mode == 'drink' and a.pitch != 0.0:
            level = smooth((t - (t_lift - 0.2)) / 0.4) * (1.0 - smooth((t - t_lower) / 0.4))
            down = a.pitch * (1.0 - level)
        hq = qmul(yq, pitch_quat(down))
        eyes = []
        for side in (-1, 1):
            off = turn((side * ipd / 2, 0.0, 0.0), a.yaw)
            eyes.append((*hq, *off))
        q = qmul(yq, q)
        aim = turn((0.0, 0.0, -0.05), a.yaw)
        right_grip = (*q, *right)
        right_aim = (*q, right[0] + aim[0], right[1], right[2] + aim[2])
        left_grip = (*yq, *rest_left)
        left_aim = (*yq, rest_left[0] + aim[0], rest_left[1], rest_left[2] + aim[2])
        buttons = (1 << 4) | (1 << 5)  # gripValid, aimValid
        frames.append(FRAME.pack(int(t * 1e9), 3, *eyes[0], *fov, *eyes[1], *fov,
                                 buttons, 0.0, 0.0, 0.0, 0.0, *left_grip, *left_aim,
                                 buttons | ((1 << 2) if b_down else 0), 0.0, squeeze, 0.0, 0.0, *right_grip, *right_aim))
    with open(a.out, 'wb') as f:
        f.write(HEADER.pack(MAGIC, 1, HEADER.size, FRAME.size, 0, int(time.time() * 1000)))
        for fr in frames:
            f.write(fr)
    print(f'{a.out}: {n} frames, {a.seconds:g} s; mode {a.mode}; head {a.yaw:g} deg right, {a.pitch:g} deg down; the right hand reaches {a.prop} from {t_reach:g} s, grips at '
          f'{t_grip:.1f} s' + (f', at the mouth {at_mouth} tilted {a.tilt:g} deg {t_mouth:.1f}-{t_lower:.1f} s, lets go at {t_down:.1f} s'
                               if a.mode == 'drink' else '') + (f'; B at {a.b_at:g} s' if a.b_at >= 0 else ''))


if __name__ == '__main__':
    main()

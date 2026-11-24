# SPDX-License-Identifier: MIT
"""Writes a .mevrrec of the biotic gestures (research/88 section 10), each in turn with rests between: lift, push, pull, slam,
shield, fist push, fist lift, fist pull, fist slam, then the open lift again without the trigger (must not cast). The left hand
makes them with the left trigger held from 0.5 s before each motion (the focus), the grip held through the fist layer's; the
right hand rests at the chest. Each motion is about 1.3 s after its segment starts (the script prints where each begins).
The format is tools/make-walk-recording.py's v1 frame. Poses: recentered LOCAL space, head at the origin looking -Z.

    python tools/make-biotics-recording.py out.mevrrec [hz]
    tools/replay.ps1 -Path out.mevrrec -Inputs          (with Biotics equipped: tools/biotics-check-le1.ps1 does it all on ME1)
"""
import math
import struct
import sys
import time

MAGIC = b"MEVRREC\0"
HEADER = struct.Struct("<8sIIIIq")
POSE = "7f"
FRAME = struct.Struct("<qI" + (POSE + "4f") * 2 + ("I4f" + POSE + POSE) * 2)

S45 = math.sin(math.pi / 4)
NEUTRAL = (0.0, 0.0, 0.0, 1.0)           # the left palm (+X) facing right
PALM_UP = (0.0, 0.0, S45, S45)           # +X -> +Y
PALM_DOWN = (0.0, 0.0, -S45, S45)        # +X -> -Y

REST = (-0.15, -0.35, -0.30)             # x right, y up, z (negative ahead)
LOW = (-0.15, -0.58, -0.30)
RAISED = (-0.15, -0.12, -0.30)
HIGH = (-0.15, -0.02, -0.38)
SLAMMED = (-0.15, -0.55, -0.38)
OUT = (-0.15, -0.25, -0.58)
IN = (-0.15, -0.25, -0.20)
PUSHED = (-0.15, -0.30, -0.62)
SHIELD = (0.0, -0.28, -0.14)


def smooth(a, b, w):
    w = min(max(w, 0.0), 1.0)
    w = w * w * (3 - 2 * w)
    return tuple(x + (y - x) * w for x, y in zip(a, b))


def nlerp(a, b, w):
    w = min(max(w, 0.0), 1.0)
    if sum(x * y for x, y in zip(a, b)) < 0:
        b = tuple(-x for x in b)
    q = tuple(x + (y - x) * w for x, y in zip(a, b))
    n = math.sqrt(sum(x * x for x in q))
    return tuple(x / n for x in q)


def gesture(name, start, end, start_q, end_q, fast_s, trigger=True, grip=0.0):
    """Rest -> start (slow, 0.7 s), hold 0.5 s (trigger pulled from the hold's start), start -> end in fast_s, hold 0.4 s,
    trigger off, end -> rest slowly (1.6 s). Returns (keys, length)."""
    keys = []  # (t, pos, quat, trigger, grip)
    t = 0.0
    keys.append((t, REST, NEUTRAL, 0.0, 0.0))
    t += 0.7
    keys.append((t, start, start_q, 0.0, 0.0))
    t += 0.05
    keys.append((t, start, start_q, 1.0 if trigger else 0.0, grip))
    t += 0.5
    keys.append((t, start, start_q, 1.0 if trigger else 0.0, grip))
    t += fast_s
    keys.append((t, end, end_q, 1.0 if trigger else 0.0, grip))
    t += 0.4
    keys.append((t, end, end_q, 1.0 if trigger else 0.0, grip))
    t += 0.05
    keys.append((t, end, end_q, 0.0, 0.0))
    t += 1.6
    keys.append((t, REST, NEUTRAL, 0.0, 0.0))
    t += 0.8
    keys.append((t, REST, NEUTRAL, 0.0, 0.0))
    return name, keys, t


def shield():
    keys = [(0.0, REST, NEUTRAL, 0.0, 0.0), (1.0, SHIELD, NEUTRAL, 0.0, 0.0), (1.4, SHIELD, NEUTRAL, 0.0, 0.0),
            (1.45, SHIELD, NEUTRAL, 0.0, 1.0), (1.8, SHIELD, NEUTRAL, 0.0, 1.0), (1.85, SHIELD, NEUTRAL, 0.0, 0.0),
            (3.0, REST, NEUTRAL, 0.0, 0.0), (3.8, REST, NEUTRAL, 0.0, 0.0)]
    return "shield", keys, 3.8


PLAN = [
    ("rest", [(0.0, REST, NEUTRAL, 0.0, 0.0), (3.0, REST, NEUTRAL, 0.0, 0.0)], 3.0),
    gesture("lift", LOW, RAISED, PALM_UP, PALM_UP, 0.30),
    gesture("push", REST, PUSHED, NEUTRAL, NEUTRAL, 0.15),
    gesture("pull", OUT, IN, NEUTRAL, NEUTRAL, 0.20),
    gesture("slam", HIGH, SLAMMED, PALM_DOWN, PALM_DOWN, 0.25),
    shield(),
    gesture("fistpush", REST, PUSHED, NEUTRAL, NEUTRAL, 0.15, grip=1.0),
    gesture("fistlift", LOW, RAISED, NEUTRAL, NEUTRAL, 0.30, grip=1.0),
    gesture("fistpull", OUT, IN, NEUTRAL, NEUTRAL, 0.20, grip=1.0),
    gesture("fistslam", HIGH, SLAMMED, NEUTRAL, NEUTRAL, 0.25, grip=1.0),
    gesture("lift-no-trigger", LOW, RAISED, PALM_UP, PALM_UP, 0.30, trigger=False),
    ("rest", [(0.0, REST, NEUTRAL, 0.0, 0.0), (3.0, REST, NEUTRAL, 0.0, 0.0)], 3.0),
]


def sample(keys, t):
    for (t0, p0, q0, tr0, g0), (t1, p1, q1, tr1, g1) in zip(keys, keys[1:]):
        if t0 <= t <= t1:
            w = (t - t0) / (t1 - t0) if t1 > t0 else 1.0
            # Fast segments (under 0.4 s) linear, so the speed is even; slow ones eased.
            pos = smooth(p0, p1, w) if t1 - t0 >= 0.4 else tuple(x + (y - x) * w for x, y in zip(p0, p1))
            return pos, nlerp(q0, q1, w), tr1 if t >= t1 - 1e-9 else tr0, g1 if t >= t1 - 1e-9 else g0
    _, p, q, tr, g = keys[-1]
    return p, q, tr, g


def main():
    out = sys.argv[1]
    hz = float(sys.argv[2]) if len(sys.argv) > 2 else 90.0
    ipd = 0.064
    fov = (-0.785, 0.785, 0.785, -0.785)
    head = (0.0, 0.0, 0.0, 1.0)
    right_hand = (0.0, 0.0, 0.0, 1.0, 0.15, -0.35, -0.30)
    valid = (1 << 4) | (1 << 5)
    total = sum(length for _, _, length in PLAN)
    starts = []
    with open(out, "wb") as f:
        f.write(HEADER.pack(MAGIC, 1, HEADER.size, FRAME.size, 0, int(time.time() * 1000)))
        base = 0.0
        for name, keys, length in PLAN:
            starts.append((name, base))
            n = int(length * hz)
            for j in range(n):
                t = j / hz
                pos, q, trig, grip = sample(keys, t)
                lh = (*q, *pos)
                tt = base + t
                f.write(FRAME.pack(int(tt * 1e9), 1 | 2, *head, -ipd / 2, 0.0, 0.0, *fov, *head, ipd / 2, 0.0, 0.0, *fov,
                                   valid, trig, grip, 0.0, 0.0, *lh, *lh,
                                   valid, 0.0, 0.0, 0.0, 0.0, *right_hand, *right_hand))
            base += n / hz
    print(f"{out}: {total:.1f} s: " + ", ".join(f"{n} at {s:.1f} s" for n, s in starts))


if __name__ == "__main__":
    main()

# SPDX-License-Identifier: MIT
"""ME3's heavy weapon as loot for the test loop's replay (game/HeavyLoot; docs/systems/weapons.md "ME3's heavy weapon as
loot"): both hands go over the shoulders and squeeze (the back grab draws the heavy weapon), the right hand keeps it and the
left lets go; the right hand goes back over its shoulder and lets go there (on the back); both hands draw it again; the right
hand swings it forward and down and lets go in front of the chest (it falls); then the right hand reaches down in front, where
it fell, and squeezes (picked up), comes back up holding it and lets go over its shoulder (on the back again).

    python tools/make-heavy-loot-recording.py out.mevrrec [--eye M] [--pickup-forward M] [--pickup-down M]

--eye: the standing eye height the slots scale with (default 1.7526, the fake headset's head height). --pickup-forward and
--pickup-down: where the right hand reaches for the dropped weapon, from the eyes (default 0.45 m ahead, 1.45 m down). The
head stays level at the origin, as the other generators' does. Replay with: tools\\replay.ps1 -Path out.mevrrec -Inputs.
Prints the timeline (the seconds each step happens at) for the check to judge against."""
import struct
import sys
import time

MAGIC = b"MEVRREC\0"
HEADER = struct.Struct("<8sIIIIq")
POSE = "7f"
FRAME = struct.Struct("<qI" + (POSE + "4f") * 2 + ("I4f" + POSE + POSE) * 2)
VALID = (1 << 4) | (1 << 5)  # gripValid, aimValid
REFERENCE_EYE = 1.65         # core/ik/BodySlots kReferenceEyeHeight
SHOULDER = (0.18, -0.08, -0.20)  # right, up, forward from the eyes (DefaultLayout's shoulderRight)


def option(name, default):
    return float(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


def smooth(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3.0 - 2.0 * x)


def lerp(a, b, w):
    return tuple(x + (y - x) * w for x, y in zip(a, b))


def path(t, keys):
    """keys: [(time, position)], held before the first and after the last, eased between."""
    if t <= keys[0][0]:
        return keys[0][1]
    for (t0, p0), (t1, p1) in zip(keys, keys[1:]):
        if t <= t1:
            return lerp(p0, p1, smooth((t - t0) / (t1 - t0)) if t1 > t0 else 1.0)
    return keys[-1][1]


def main():
    valued = ("--eye", "--pickup-forward", "--pickup-down")
    taken = {i + 1 for i, a in enumerate(sys.argv) if a in valued}
    args = [a for i, a in enumerate(sys.argv) if i > 0 and not a.startswith("--") and i not in taken]
    if len(args) != 1:
        print(__doc__)
        return 2
    out = args[0]
    eye = option("--eye", 1.7526)
    scale = min(max(eye / REFERENCE_EYE, 0.7), 1.3)
    r, u, f = (v * scale for v in SHOULDER)
    back_right = (r, u, -f)    # OpenXR LOCAL: +X right, +Y up, -Z forward (the shoulder slot is behind: +Z)
    back_left = (-r, u, -f)
    chest_right = (0.15, -0.35, -0.30)
    chest_left = (-0.15, -0.35, -0.30)
    swing = (0.18, -0.30, -0.55)  # the drop: forward and down from the chest, let go while moving
    low = (0.12, -option("--pickup-down", 1.45), -option("--pickup-forward", 0.45))

    # The steps (seconds).
    T = {
        "draw1": 3.2,      # both grips at the back
        "left1": 3.8,      # the left lets go
        "stow": 8.0,       # the right lets go at its shoulder
        "draw2": 11.2,
        "left2": 11.8,
        "drop": 15.0,      # the right lets go mid-swing
        "pickup": 19.5,    # the right squeezes down in front
        "stow2": 24.0,     # ...and lets go at its shoulder
    }
    length = T["stow2"] + 3.0
    right_keys = [
        (1.5, chest_right), (2.7, back_right),           # to the back
        (4.2, back_right), (5.2, chest_right),           # drawn, held in front
        (6.8, chest_right), (7.7, back_right),           # back over the shoulder
        (8.5, back_right), (9.3, chest_right),
        (10.2, chest_right), (10.9, back_right),         # the second draw
        (12.2, back_right), (13.2, chest_right),
        (14.6, chest_right), (15.15, swing),             # the swing; the grip opens at 15.0
        (16.2, swing), (16.8, chest_right),
        (17.4, chest_right), (19.0, low),                # down to where it fell
        (20.2, low), (21.5, chest_right),
        (22.6, chest_right), (23.6, back_right),         # on the back
        (24.6, back_right), (25.6, chest_right),
    ]
    left_keys = [
        (1.5, chest_left), (2.7, back_left),
        (4.0, back_left), (5.0, chest_left),
        (10.2, chest_left), (10.9, back_left),
        (12.0, back_left), (13.0, chest_left),
    ]

    def right_squeeze(t):
        return 1.0 if (T["draw1"] <= t < T["stow"]) or (T["draw2"] <= t < T["drop"]) or (T["pickup"] <= t < T["stow2"]) else 0.0

    def left_squeeze(t):
        return 1.0 if (T["draw1"] <= t < T["left1"]) or (T["draw2"] <= t < T["left2"]) else 0.0

    hz = 90.0
    ipd = 0.064
    fov = (-0.785, 0.785, 0.785, -0.785)
    q = (0.0, 0.0, 0.0, 1.0)
    eyes = [(*q, side * ipd / 2, 0.0, 0.0) for side in (-1, 1)]
    n = int(length * hz)
    with open(out, "wb") as fh:
        fh.write(HEADER.pack(MAGIC, 1, HEADER.size, FRAME.size, 0, int(time.time() * 1000)))
        for i in range(n):
            t = i / hz
            left = (*q, *path(t, left_keys))
            right = (*q, *path(t, right_keys))
            fh.write(FRAME.pack(int(t * 1e9), 3, *eyes[0], *fov, *eyes[1], *fov,
                                VALID, 0.0, left_squeeze(t), 0.0, 0.0, *left, *left,
                                VALID, 0.0, right_squeeze(t), 0.0, 0.0, *right, *right))
    print(f"{out}: {n} frames at {hz:g} Hz ({length:g} s); back zones at ({back_right[0]:+.2f}, {back_right[1]:+.2f}, "
          f"{back_right[2]:+.2f}) m from the eyes; the pick up at ({low[0]:+.2f}, {low[1]:+.2f}, {low[2]:+.2f})")
    print("timeline: " + ", ".join(f"{k} {v:g} s" for k, v in T.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())

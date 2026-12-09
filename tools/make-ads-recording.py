# SPDX-License-Identifier: MIT
"""Writes a synthetic .mevrrec (src/core/vr/PoseRecording.hpp v1, see tools/mevrrec.py): a standing player holding a long gun
at the eye for N seconds (ADS: the right aim pose ahead of the right eye along -Z, the left hand on the foregrip), with a slow
head sway so Umbra and the blur see motion. For the scope-capture A/B on the fake headset (research/39, research/35 "Measuring
without a person"). Usage: python tools/make-ads-recording.py out.mevrrec [seconds] [hz] [eye height m] [hand drop m]
[fire every s] [fire hold s] (the right trigger pulled for `hold` seconds every `every` seconds from 3 s on, for the gun kick,
research/24 section 8; 0, the default: never); then `tools/console.ps1 "mevr weapon sniper"`,
`tools/replay.ps1 -Path out.mevrrec -Loop -Inputs`, `tools/measure-levers.ps1 -Section Sights -Key scopeCapture -Values 0,1`.
Flags (anywhere after the positionals): --no-support: the left hand low at the side, its grip open (a pistol in one hand);
--no-grip: the right grip open (a game where the grip isn't the holsters' yet: ME2's and ME3's right grip is the pad's RB);
--zoom-in-at S: the right stick flicked forward for 0.15 s at S seconds (each loop), the scope's step to its next zoom under ADS;
--grip-pitch DEG: the right grip pose tipped up DEG degrees about its own +X (the aim pose stays level), as a real hand holds a
controller whose gun frame sits DEG below the grip (research/126: the fixed grip's or a calibrated stance's pitch), so the gun as
drawn points ahead instead of DEG degrees low."""
import math
import struct
import sys
import time

MAGIC = b"MEVRREC\0"
HEADER = struct.Struct("<8sIIIIq")
POSE = "7f"
FRAME = struct.Struct("<qI" + (POSE + "4f") * 2 + ("I4f" + POSE + POSE) * 2)


def quat_yaw_pitch(yaw, pitch):
    # xyzw; yaw about +Y, pitch about +X (OpenXR: -Z forward, +Y up)
    cy, sy = math.cos(yaw / 2), math.sin(yaw / 2)
    cp, sp = math.cos(pitch / 2), math.sin(pitch / 2)
    # q = qyaw * qpitch
    return (cy * sp, sy * cp, -sy * sp, cy * cp)


def quat_multiply(a, b):
    # xyzw, a then b in a's frame (a * b)
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)
def main():
    no_support = "--no-support" in sys.argv
    no_grip = "--no-grip" in sys.argv
    zoom_in_at = -1.0
    if "--zoom-in-at" in sys.argv:
        at = sys.argv.index("--zoom-in-at")
        zoom_in_at = float(sys.argv[at + 1])
        del sys.argv[at:at + 2]
    grip_pitch = 0.0
    if "--grip-pitch" in sys.argv:
        at = sys.argv.index("--grip-pitch")
        grip_pitch = math.radians(float(sys.argv[at + 1]))
        del sys.argv[at:at + 2]
    sys.argv = [a for a in sys.argv if a not in ("--no-support", "--no-grip")]
    out = sys.argv[1]
    seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 30.0
    hz = float(sys.argv[3]) if len(sys.argv) > 3 else 90.0
    # The head's height in tracking space: 1.65 for a standing player's recording; 0 on the fake headset, whose null driver
    # recentres with the head at the origin (else the view and the hands float 1.65 m above Shepard: 2026-11-04).
    eye_h = float(sys.argv[4]) if len(sys.argv) > 4 else 1.65
    # How far below the right eye the aim pose is: the sniper's bore runs about 10 cm above it (the grip's measured muzzle),
    # so 0.15 puts the eye 5 cm over the bore, on the sight line (ADS's corridor wants the eye above the bore).
    drop = float(sys.argv[5]) if len(sys.argv) > 5 else 0.015
    # Shots (research/24 section 8): the right trigger pulled for fire_hold s every fire_every s once the support grip holds.
    fire_every = float(sys.argv[6]) if len(sys.argv) > 6 else 0.0
    fire_hold = float(sys.argv[7]) if len(sys.argv) > 7 else 0.1
    ipd = 0.064
    fov = (-0.785, 0.785, 0.785, -0.785)  # left, right, up, down (radians)
    frames = []
    n = int(seconds * hz)
    for i in range(n):
        t = i / hz
        yaw = math.radians(3.0) * math.sin(2 * math.pi * t / 8.0)
        pitch = math.radians(1.0) * math.sin(2 * math.pi * t / 5.0)
        q = quat_yaw_pitch(yaw, pitch)
        # forward and right in the world for this head
        fx, fz = -math.sin(yaw), -math.cos(yaw)
        rx, rz = math.cos(yaw), -math.sin(yaw)
        hx, hy, hz_ = 0.0, eye_h, 0.0
        eyes = []
        for side in (-1, 1):
            ex, ey, ez = hx + side * ipd / 2 * rx, hy, hz_ + side * ipd / 2 * rz
            eyes.append((q[0], q[1], q[2], q[3], ex, ey, ez))
        # right aim pose: 0.30 m ahead of the RIGHT eye, 1.5 cm below, pointing forward (the sniper's eyepiece near the eye)
        ax = hx + ipd / 2 * rx + 0.30 * fx
        az = hz_ + ipd / 2 * rz + 0.30 * fz
        ay = hy - drop
        right_aim = (q[0], q[1], q[2], q[3], ax, ay, az)
        gq = quat_multiply(q, (math.sin(grip_pitch / 2), 0.0, 0.0, math.cos(grip_pitch / 2)))  # tipped up about its own +X
        right_grip = (gq[0], gq[1], gq[2], gq[3], ax, ay - 0.06, az)
        # left hand on the foregrip 0.25 m further along the barrel
        lx, lz = ax + 0.25 * fx, az + 0.25 * fz
        left_aim = (q[0], q[1], q[2], q[3], lx, ay - 0.02, lz)
        left_grip = (q[0], q[1], q[2], q[3], lx, ay - 0.07, lz)
        buttons = (1 << 4) | (1 << 5)  # gripValid, aimValid
        left_sq = 1.0 if t > 2.0 else 0.0  # the support grip after 2 s
        right_sq = 1.0  # the right grip holds the gun
        if no_support:
            left_sq = 0.0
            left_grip = (q[0], q[1], q[2], q[3], hx - 0.25 * rx, hy - 0.60, hz_ - 0.25 * rz)
            left_aim = left_grip
        if no_grip:
            right_sq = 0.0
        right_stick_y = 0.9 if zoom_in_at >= 0.0 and zoom_in_at <= t < zoom_in_at + 0.15 else 0.0
        right_trigger = 1.0 if fire_every > 0.0 and t > 3.0 and (t - 3.0) % fire_every < fire_hold else 0.0
        frame = FRAME.pack(int(t * 1e9), 3,
                           *eyes[0], *fov, *eyes[1], *fov,
                           buttons, 0.0, left_sq, 0.0, 0.0, *left_grip, *left_aim,
                           buttons, right_trigger, right_sq, 0.0, right_stick_y, *right_grip, *right_aim)
        frames.append(frame)
    header = HEADER.pack(MAGIC, 1, HEADER.size, FRAME.size, 0, int(time.time() * 1000))
    with open(out, "wb") as f:
        f.write(header)
        for fr in frames:
            f.write(fr)
    print(f"{out}: {n} frames, {seconds} s at {hz} Hz")


if __name__ == "__main__":
    main()

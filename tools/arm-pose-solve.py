# SPDX-License-Identifier: MIT
"""The drawn left wrist in a biotic-arm skin dump, measured, and the left controller solved so the wrist is straight.

A test pose's controller held at a guessed angle bends the drawn hand off the forearm the arm IK gives it (2026-12-02: 100 to 170
degrees in every scripted pose; the owner: "the angle of the hand is complete bent"). The dump (`mevr armfx shell dump <file>`,
MEVRSK01 with the arm's back marks, research/106 stage 4) holds the posed shell in tracking space; the forearm's line runs from its
points at along 0.15-0.45 to 0.80-0.97, the hand's from 1.02-1.10 to 1.22-1.40 (no finger points), the backs from the points the
rest pose marks as the arm's back.

    python tools/arm-pose-solve.py measure <dump> ...
        flexion (+ the hand bent back toward its back), deviation (+ toward the thumb), twist (the hand's back about the forearm
        from the forearm's own back near the wrist, + toward the thumb), degrees; and how much the wrist's top faces the eye
        (the recentred head at the origin)
    python tools/arm-pose-solve.py solve <dump> <recording.mevrrec> keep|top|palm
        prints X,Y,Z,W: the recording's left grip turned so the drawn hand runs on the forearm's line (the least turn) and, for
        `top`, on about the forearm until the back of the hand faces the eye (`palm`: the palm). Give it to tools/make-walk-recording.py
        --left-quat, replay, dump again: two steps take every pose under 1.5 degrees (the IK moves the elbow a little).
"""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mevrrec  # noqa: E402


def sub(a, b): return [a[i] - b[i] for i in range(3)]
def add(a, b): return [a[i] + b[i] for i in range(3)]
def mul(a, k): return [x * k for x in a]
def dot(a, b): return sum(a[i] * b[i] for i in range(3))
def cross(a, b): return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def unit(a):
    n = math.sqrt(dot(a, a))
    return mul(a, 1.0 / n) if n > 1e-9 else a


def mean(ps): return mul([sum(p[i] for p in ps) for i in range(3)], 1.0 / len(ps))


def load(path):
    """The dump's surface points: position, normal, part, the arm's back mark (-1..1), along."""
    data = open(path, 'rb').read()
    if data[:8] != b'MEVRSK01':
        raise SystemExit(f'{path}: not a skin dump')
    header, = struct.unpack_from('<I', data, 8)
    at = 12 + header
    size, count = struct.unpack_from('<II', data, at)
    at += 8
    points = []
    for i in range(count):
        o = at + i * size
        x, y, z, nx, ny, nz = struct.unpack_from('<6f', data, o)
        kind = data[o + 24]
        back = struct.unpack_from('<b', data, o + 25)[0]
        along, = struct.unpack_from('<f', data, o + 28)
        if kind & 64:  # a line's vertex
            continue
        points.append({'p': [x, y, z], 'n': [nx, ny, nz], 'part': kind & 7, 'd': back / 127.0, 'a': along})
    return points


def band(points, lo, hi): return [q for q in points if lo <= q['a'] <= hi and q['part'] != 2]


def back_of(qs, axis):
    d = [0.0, 0.0, 0.0]
    for q in qs:
        d = add(d, mul(q['n'], max(0.0, q['d'] - 0.3)))
    return unit(sub(d, mul(axis, dot(d, axis))))


def lines(points):
    forearm = unit(sub(mean([q['p'] for q in band(points, 0.80, 0.97)]), mean([q['p'] for q in band(points, 0.15, 0.45)])))
    hand = unit(sub(mean([q['p'] for q in band(points, 1.22, 1.40)]), mean([q['p'] for q in band(points, 1.02, 1.10)])))
    return forearm, hand


def measure(path):
    points = load(path)
    F, H = lines(points)
    Bf, Bh = back_of(band(points, 0.75, 0.97), F), back_of(band(points, 1.05, 1.35), F)
    T = unit(cross(F, Bf))
    flex = math.degrees(math.atan2(dot(H, Bf), dot(H, F)))
    dev = math.degrees(math.atan2(dot(H, T), dot(H, F)))
    twist = math.degrees(math.atan2(dot(cross(Bf, Bh), F), dot(Bf, Bh)))
    wrist = mean([q['p'] for q in band(points, 0.92, 1.02)])
    return flex, dev, twist, dot(Bf, unit(mul(wrist, -1.0)))


def axis_angle(axis, angle):
    s = math.sin(angle / 2.0)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(angle / 2.0))


def qmul(a, b):  # b first, then a
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def rotate(q, v):
    u = q[:3]
    t = mul(cross(u, v), 2.0)
    return add(add(v, mul(t, q[3])), cross(u, t))


def solve(path, recording, mode):
    _, frames = mevrrec.read(recording)
    q = tuple(frames[0]['left.grip'][:4])
    points = load(path)
    F, H = lines(points)
    d = [0.0, 0.0, 0.0]
    for p in band(points, 1.05, 1.35):
        d = add(d, mul(p['n'], max(0.0, p['d'] - 0.3)))
    Bh = unit(d)
    c = max(-1.0, min(1.0, dot(H, F)))
    ax = cross(H, F)
    r1 = axis_angle(unit(ax), math.acos(c)) if math.sqrt(dot(ax, ax)) > 1e-6 else (0.0, 0.0, 0.0, 1.0)
    r2 = (0.0, 0.0, 0.0, 1.0)
    if mode in ('top', 'palm'):
        Bh1 = rotate(r1, Bh)
        Bh1 = unit(sub(Bh1, mul(F, dot(Bh1, F))))
        to = mul(mean([p['p'] for p in band(points, 0.92, 1.02)]), -1.0)
        want = unit(sub(to, mul(F, dot(to, F))))
        if mode == 'palm':  # the palm toward the eye: the back away from it
            want = mul(want, -1.0)
        r2 = axis_angle(F, math.atan2(dot(cross(Bh1, want), F), dot(Bh1, want)))
    return qmul(r2, qmul(r1, q)), math.degrees(math.acos(c))


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == 'measure':
        for path in sys.argv[2:]:
            flex, dev, twist, seen = measure(path)
            print(f'{os.path.basename(path)}: flexion {flex:+.1f}, deviation {dev:+.1f}, twist {twist:+.1f} degrees; '
                  f'the wrist\'s top faces the eye {seen:.2f}')
        return 0
    if len(sys.argv) == 5 and sys.argv[1] == 'solve' and sys.argv[4] in ('keep', 'top', 'palm'):
        q, bend = solve(sys.argv[2], sys.argv[3], sys.argv[4])
        sys.stderr.write(f'bent {bend:.1f} degrees off the forearm\n')
        print('%.6f,%.6f,%.6f,%.6f' % q)
        return 0
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main())

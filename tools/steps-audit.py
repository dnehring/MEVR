# SPDX-License-Identifier: MIT
"""The stepping legs' audit (research/79 section 6.4): the drawn ankles (a `mevr camera trace`) against the stepper's feet (a
`mevr body base steps trace` started beside it), so a planted foot the leg didn't reach, or a foot the stepper put somewhere
wrong, shows as numbers instead of a guess.

    python tools/steps-audit.py <camera-trace.csv> <steps-trace.csv> [--offset S] [--rows]
    python tools/steps-audit.py --folder <steps.ps1 output folder>    (pairs each stepped phase's two traces from its steps.txt)
    python tools/steps-audit.py --ticks <steps-trace.csv>             (a trace with the drawn ankles: per tick, no pairing)

The two traces start up to a second apart: the offset (steps trace time = camera trace time - offset) is found by the best fit
of the drawn pelvis over the stepper's body (the drawn hips' middle), unless given. Per foot it prints:

- planted: how far the drawn ankle sits from the stepper's foot across the floor (median, 95th percentile, max) and how far above
  the foot's floor beyond its standing height (the ankle over the sole while planted, the median: max and the 95th percentile);
- swing: the drawn ankle's highest over the floor against the stepper's swing apex there;
- the stepper's own: the highest planted foot over the body's floor (a floor traced wrong), lift-offs, steps.

The criteria of research/79 section 6.4: planted within 5 cm above its floor (the ankle's own standing height taken out), the
swing within the gait's apex plus 5 cm.
"""
import csv
import math
import os
import re
import statistics
import sys


def read(path):
    with open(path, encoding='utf-8-sig') as f:
        return list(csv.DictReader(f))


def f(row, key):
    return float(row[key])


def pair_rows(cam, st, offset):
    """Each camera row with the steps row at (cam t - offset), or None outside it."""
    out = []
    j = 0
    times = [f(s, 't') for s in st]
    for r in cam:
        t = f(r, 't') - offset
        if t < times[0] or t > times[-1]:
            continue
        while j + 1 < len(times) and times[j + 1] <= t:
            j += 1
        out.append((r, st[j]))
    return out


def pelvis_error(pairs):
    """The drawn pelvis against the stepper's body (the drawn hips' middle a tick old), across the floor: both follow the body."""
    errs = [math.hypot(f(r, 'wPelvisX') - f(s, 'bodyX'), f(r, 'wPelvisY') - f(s, 'bodyY')) for r, s in pairs]
    return sum(errs) / len(errs) if len(errs) >= 50 else float('inf')


def best_offset(cam, st):
    """The steps trace starts after the camera trace (steps.ps1 asks for it second), within about a second and a half."""
    best = (float('inf'), 0.0)
    for i in range(-50, 251, 2):
        off = i / 100.0
        e = pelvis_error(pair_rows(cam, st, off))
        if e < best[0]:
            best = (e, off)
    centre = best[1]
    for i in range(-20, 21):
        off = centre + i / 1000.0
        e = pelvis_error(pair_rows(cam, st, off))
        if e < best[0]:
            best = (e, off)
    return best[1]


def pct(values, q):
    if not values:
        return float('nan')
    v = sorted(values)
    return v[min(len(v) - 1, int(q * (len(v) - 1) + 0.5))]


def audit(cam_path, st_path, offset=None, rows=False, label=None):
    cam = read(cam_path)
    st = read(st_path)
    if offset is None:
        offset = best_offset(cam, st)
    pairs = pair_rows(cam, st, offset)
    print(f"== {label or os.path.basename(cam_path)} against {os.path.basename(st_path)}: offset {offset:.3f} s (the pelvis "
          f"{pelvis_error(pairs):.1f} u from the stepper's body on average), {len(pairs)} rows")
    result = {}
    for side, p in (('Left', 'l'), ('Right', 'r')):
        across, heights, swing_hi, apex = [], [], [], []
        stepper_high = 0.0
        for r, s in pairs:
            ax, ay, az = (f(r, 'w' + side + 'Ankle' + c) for c in 'XYZ')
            fx, fy, fz = (f(s, p + c) for c in 'XYZ')
            body_z = f(s, 'bodyZ')
            if s[p + 'Phase'] == 'planted':
                across.append(math.hypot(ax - fx, ay - fy))
                heights.append(az - fz)
                stepper_high = max(stepper_high, fz - body_z)
            else:
                floor = min(f(s, p + 'ToZ'), body_z)
                swing_hi.append(az - floor)
                apex.append(fz - floor)
        stand = statistics.median(heights) if heights else 0.0
        over = [h - stand for h in heights]
        result[side] = {
            'acrossMedian': statistics.median(across) if across else float('nan'),
            'acrossP95': pct(across, 0.95), 'acrossMax': max(across) if across else float('nan'),
            'stand': stand, 'overP95': pct(over, 0.95), 'overMax': max(over) if over else float('nan'),
            'swingMax': (max(swing_hi) - stand) if swing_hi else float('nan'), 'apexMax': max(apex) if apex else float('nan'),
            'stepperHigh': stepper_high,
        }
        r_ = result[side]
        print(f"   {side:5} planted: across {r_['acrossMedian'] / 100:.3f} / {r_['acrossP95'] / 100:.3f} / {r_['acrossMax'] / 100:.3f} m "
              f"(median, p95, max); above its floor beyond standing ({stand:.1f} u) p95 {r_['overP95']:.1f} u, max {r_['overMax']:.1f} u | "
              f"swing: the ankle up to {r_['swingMax']:.1f} u over the floor, the stepper's apex {r_['apexMax']:.1f} u | "
              f"the stepper's highest planted foot over the body's floor {stepper_high:.1f} u")
    last = st[-1]
    print(f"   steps {last['steps']}, resets {last['resets']}")
    if rows:
        for r, s in pairs[::6]:
            print(f"   {f(r, 't'):6.3f} {s['mode'][:4]} " + ' '.join(
                f"{side[0]} {s[p + 'Phase'][:2]} d=({f(r, 'w' + side + 'AnkleX') - f(s, p + 'X'):6.1f},"
                f"{f(r, 'w' + side + 'AnkleY') - f(s, p + 'Y'):6.1f},{f(r, 'w' + side + 'AnkleZ') - f(s, p + 'Z'):6.1f})"
                for side, p in (('Left', 'l'), ('Right', 'r'))))
    return result


def ticks(st_path, label=None):
    """A steps trace with the drawn ankles (lDrawnX..., research/79 section 6.4): each tick's drawn ankle (the last write,
    from the previous tick's feet) against the previous tick's foot, no second trace needed. Returns the worst numbers."""
    rows = read(st_path)
    if 'lDrawnX' not in rows[0]:
        return None
    stand = {}
    res = {s: {'across': [], 'along': [], 'vert': [], 'swing': []} for s in 'lr'}
    for i in range(2, len(rows)):
        p, r = rows[i - 1], rows[i]
        dt = f(r, 't') - f(p, 't')
        if dt <= 0:
            continue
        mvx, mvy = (f(r, 'meshX') - f(p, 'meshX')) / dt, (f(r, 'meshY') - f(p, 'meshY')) / dt
        sp = math.hypot(mvx, mvy)
        for s in 'lr':
            dx, dy = f(r, s + 'DrawnX') - f(p, s + 'X'), f(r, s + 'DrawnY') - f(p, s + 'Y')
            dz = f(r, s + 'DrawnZ') - f(p, s + 'Z') - f(p, s + 'Raise')
            if p[s + 'Phase'] == 'planted':
                if r[s + 'Phase'] == 'planted':
                    stand.setdefault(s, []).append(dz)
                res[s]['across'].append(math.hypot(dx, dy))
                if sp > 50:
                    res[s]['along'].append((dx * mvx + dy * mvy) / sp / (sp * dt))
                res[s]['vert'].append(dz)
            else:
                res[s]['swing'].append(dz)
    print(f"== {label or os.path.basename(st_path)} (per tick: the drawn ankle against the stepper's foot a tick before)")
    worst = {}
    for s, name in (('l', 'Left'), ('r', 'Right')):
        a = res[s]
        base = statistics.median(stand.get(s, [0.0]))
        over = [v - base for v in a['vert']]
        swing = [v - base for v in a['swing']]
        along = statistics.median(a['along']) if a['along'] else float('nan')
        print(f"   {name:5} planted: across p95 {pct(a['across'], 0.95):.1f} max {max(a['across'], default=float('nan')):.1f} u, along the "
              f"motion {along:.2f} of the mesh's move a tick; over its floor (standing height {base:.1f} u and the toe-off out) "
              f"p95 {pct(over, 0.95):.1f} max {max(over, default=float('nan')):.1f} u | swing: over the stepper's foot p95 "
              f"{pct(swing, 0.95):.1f} max {max(swing, default=float('nan')):.1f} u")
        worst[s] = (pct(a['across'], 0.95), max(over, default=0.0), max(swing, default=0.0))
    last = rows[-1]
    print(f"   steps {last['steps']}, resets {last['resets']}")
    return worst


def folder(path):
    """steps.ps1's journal names each stepped phase's camera trace and steps trace."""
    journal = open(os.path.join(path, 'steps.txt'), encoding='utf-8-sig').read()
    cams = re.findall(r'camera: tracing \d+ s to (.+?camera-trace-[^\s)]+\.csv)', journal)
    steps = re.findall(r'tracing the steps to (.+?steps-trace-[^\s)]+\.csv)', journal)
    stepped = [c for c in cams if re.search(r'steps(walk|run|step|turn|back|look)\.csv$', os.path.basename(c))]
    for c, s in zip(stepped, steps):
        if ticks(s, label=os.path.basename(c)) is None:
            audit(c, s, label=os.path.basename(c))


def main():
    args = sys.argv[1:]
    if not args or args[0] in ('-h', '--help'):
        print(__doc__)
        return 2
    if args[0] == '--folder':
        folder(args[1])
        return 0
    if args[0] == '--ticks':
        ticks(args[1])
        return 0
    offset = float(args[args.index('--offset') + 1]) if '--offset' in args else None
    audit(args[0], args[1], offset, '--rows' in args)
    return 0


if __name__ == '__main__':
    sys.exit(main())

# SPDX-License-Identifier: MIT
"""The skeleton audit (research/72): what the game's animation does to Shepard's skeleton that our body, arms or view don't
account for. Reads the CSVs `mevr camera trace <seconds> <label>` writes (game/CameraProbe: each mod tick the pawn, the
game camera and 14 bones in the mesh component's space) and prints, per trace:

  - the game camera against the pawn (place and rotation, peak-to-peak): a sway of the view itself;
  - Root in the mesh's space (LE1's Root sits at hip height and carries the whole body): the body follower puts it under
    the view, so its motion comes back as feet sliding under a player standing still (research/72 "The idle sway");
  - every other bone against Root: motion the follower doesn't remove (the spine's lean and bob reach the shoulders, and
    with the hands on the controllers, the arms).

Anything over --flag cm (default 3) is marked. Without paths, the newest --last labelled traces.

`--still` (research/76 section 3.4, the base pose's measure): the trace was taken with the player's head and hands still (a
replayed still recording, `tools/make-walk-recording.py --plan stand:30 --hands chest`), so any motion of a drawn bone against
the drawn head (the torso solve puts it on the head's pivot) is authored by definition. Each bone's largest move against Head
over the stretch (the extent of its offset, all three axes), against the thresholds: under 0.5 cm for the chest, collars and
neck, under 1 cm for the hips and feet (standing). With the pawn moving (over 5 u/s), the legs are the game's cycle by design
(research/76 Q1, held by the owner on 2026-11-21) and only the upper body is judged. Exit status 1 if any judged bone is over.

    python tools/skeleton-audit.py [trace.csv ...] [--last 6] [--flag 3] [--still]
"""
import argparse
import csv
import glob
import math
import os

BONES = ['Pelvis', 'LowerBack', 'Chest2', 'Neck', 'Head', 'LeftCollar', 'RightCollar', 'LeftHip', 'RightHip', 'LeftAnkle',
         'RightAnkle', 'Camera']


def number(row, key):
    value = row.get(key, '')
    return float(value) if value not in ('', None) else None


def peak(values):
    v = [x for x in values if x is not None]
    return (max(v) - min(v)) if len(v) > 2 else float('nan')


def label_of(path):
    name = os.path.basename(path)[:-4]
    parts = name.split('-')
    # camera-trace-YYYY-MM-DD_hh-mm-ss[-label]
    return parts[7] if len(parts) > 7 else 'trace'


def summarise(path, flag):
    rows = [r for r in csv.DictReader(open(path, newline='')) if r.get('onFoot') == '1']
    if len(rows) < 10:
        print(f'{os.path.basename(path)}: {len(rows)} rows on foot: skipped')
        return
    span = float(rows[-1]['t']) - float(rows[0]['t'])
    speed = max(math.hypot(number(r, 'velX'), number(r, 'velY')) for r in rows)
    forward, side, up = [], [], []
    for r in rows:
        yaw = number(r, 'pawnYaw') * math.pi / 32768.0
        dx, dy = number(r, 'camX') - number(r, 'pawnX'), number(r, 'camY') - number(r, 'pawnY')
        forward.append(dx * math.cos(yaw) + dy * math.sin(yaw))
        side.append(-dx * math.sin(yaw) + dy * math.cos(yaw))
        up.append(number(r, 'camZ') - number(r, 'pawnZ'))
    deg = 360.0 / 65536.0
    print(f'== {label_of(path)}: {span:.1f} s, the pawn up to {speed:.0f} u/s')
    moving = speed > 5.0
    print(f'   game camera against the pawn, p-p: forward {peak(forward):.1f} side {peak(side):.1f} up {peak(up):.1f} cm; '
          f'pitch {peak([number(r, "camPitch") for r in rows]) * deg:.1f} yaw {peak([number(r, "camYaw") for r in rows]) * deg:.1f} '
          f'roll {peak([number(r, "camRoll") for r in rows]) * deg:.1f} deg'
          + ('  (moving: the camera\'s update lags the pawn\'s, read the bones)' if moving else ''))
    print(f'   Root in the mesh\'s space, p-p: X {peak([number(r, "RootX") for r in rows]):.1f} '
          f'Y {peak([number(r, "RootY") for r in rows]):.1f} Z {peak([number(r, "RootZ") for r in rows]):.1f} cm')
    print('   against Root, p-p cm:       X      Y      Z')
    for bone in BONES:
        values = []
        for axis in 'XYZ':
            rel = [(number(r, bone + axis) - number(r, 'Root' + axis))
                   if number(r, bone + axis) is not None and number(r, 'Root' + axis) is not None else None for r in rows]
            values.append(peak(rel))
        mark = f'  <-- over {flag:g} cm' if any(v > flag for v in values if not math.isnan(v)) else ''
        print(f'   {bone:12s}           {values[0]:6.1f} {values[1]:6.1f} {values[2]:6.1f}{mark}')


UPPER = {'LowerBack': 0.5, 'Chest2': 0.5, 'Neck': 0.5, 'LeftCollar': 0.5, 'RightCollar': 0.5}
LOWER = {'Pelvis': 1.0, 'LeftHip': 1.0, 'RightHip': 1.0, 'LeftAnkle': 1.0, 'RightAnkle': 1.0}


def still(path):
    """The still-player measure: True if every judged bone stays within its threshold against the drawn head."""
    rows = [r for r in csv.DictReader(open(path, newline='')) if r.get('onFoot') == '1']
    if len(rows) < 10:
        print(f'{os.path.basename(path)}: {len(rows)} rows on foot: skipped')
        return True
    speed = max(math.hypot(number(r, 'velX'), number(r, 'velY')) for r in rows)
    moving = speed > 5.0
    judged = dict(UPPER)
    if not moving:
        judged.update(LOWER)
    print(f'== {label_of(path)} (still player): {len(rows)} rows, the pawn up to {speed:.0f} u/s'
          + (": moving, the legs are the game's cycle (not judged)" if moving else ''))
    ok = True
    for bone in BONES:
        if bone in ('Head', 'Camera'):
            continue
        extents = []
        for axis in 'XYZ':
            rel = [(number(r, bone + axis) - number(r, 'Head' + axis))
                   if number(r, bone + axis) is not None and number(r, 'Head' + axis) is not None else None for r in rows]
            extents.append(peak(rel))
        if any(math.isnan(e) for e in extents):
            print(f'   {bone:12s} not traced')
            continue
        move = math.sqrt(sum(e * e for e in extents))
        limit = judged.get(bone)
        verdict = '' if limit is None else ('  ok' if move <= limit else f'  OVER {limit:g} cm: authored motion')
        ok = ok and (limit is None or move <= limit)
        print(f'   {bone:12s} against Head {move:6.2f} cm{verdict}')
    print(f'   verdict: {"no authored motion" if ok else "AUTHORED MOTION"}')
    return ok


def feet(path, low_cm=3.0):
    """The feet in the world (research/79, the stepping legs): each drawn ankle carried by the pawn's place and yaw (the mesh
    component turns with the pawn; a constant offset between them doesn't change speeds on a straight walk). A foot is down while
    its ankle is within `low_cm` of its lowest height in the trace; its slide is how far it moves in the world while down (the
    planted foot's slide), its steps the times it lifts off, and its lag the farthest it gets from the pelvis across the floor."""
    rows = [r for r in csv.DictReader(open(path, newline='')) if r.get('onFoot') == '1']
    if len(rows) < 10:
        print(f'{os.path.basename(path)}: {len(rows)} rows on foot: skipped')
        return
    speed = max(math.hypot(number(r, 'velX'), number(r, 'velY')) for r in rows)
    span = float(rows[-1]['t']) - float(rows[0]['t'])
    print(f'== {label_of(path)} (feet in the world): {span:.1f} s, the pawn up to {speed:.0f} u/s')

    def world(r, bone):
        # The trace's own world columns (game/CameraProbe since research/79), else the pawn's place and yaw (a guess: the mesh
        # may be turned against the pawn).
        if number(r, 'w' + bone + 'X') is not None:
            return (number(r, 'w' + bone + 'X'), number(r, 'w' + bone + 'Y'), number(r, 'w' + bone + 'Z'))
        x, y, z = number(r, bone + 'X'), number(r, bone + 'Y'), number(r, bone + 'Z')
        if x is None or y is None or z is None:
            return None
        yaw = number(r, 'pawnYaw') * math.pi / 32768.0
        c, s = math.cos(yaw), math.sin(yaw)
        return (number(r, 'pawnX') + x * c - y * s, number(r, 'pawnY') + x * s + y * c, number(r, 'pawnZ') + z)

    for bone in ('LeftAnkle', 'RightAnkle'):
        points = [(float(r['t']), world(r, bone), world(r, 'Pelvis'), number(r, 'pawnZ')) for r in rows]
        points = [p for p in points if p[1] is not None and p[2] is not None]
        if len(points) < 10:
            print(f'   {bone:10s} not traced')
            continue
        # Down: the ankle within low_cm of its lowest height over the pawn's (the pawn follows the floor up and down a slope).
        lowest = min(p[1][2] - p[3] for p in points)
        down = [p[1][2] - p[3] - lowest <= low_cm for p in points]
        slide, slid_time, lifts, worst = 0.0, 0.0, 0, 0.0
        run_start = None
        for i in range(1, len(points)):
            if down[i] and down[i - 1]:
                step = math.hypot(points[i][1][0] - points[i - 1][1][0], points[i][1][1] - points[i - 1][1][1])
                slide += step
                slid_time += points[i][0] - points[i - 1][0]
                if run_start is None:
                    run_start = points[i - 1][1]
                worst = max(worst, math.hypot(points[i][1][0] - run_start[0], points[i][1][1] - run_start[1]))
            else:
                run_start = None
            if down[i - 1] and not down[i]:
                lifts += 1
        lag = max(math.hypot(p[1][0] - p[2][0], p[1][1] - p[2][1]) for p in points)
        rise = max(p[1][2] - p[3] for p in points) - lowest
        rate = slide / slid_time if slid_time > 0 else 0.0
        print(f'   {bone:10s} down {sum(down) / len(down) * 100:3.0f}% of the trace, slid {slide:6.1f} cm while down ({rate:5.1f} cm/s; '
              f'one stance at most {worst:5.1f} cm), {lifts} lift-offs ({lifts / span:4.2f}/s), up to {rise:4.1f} cm high, '
              f'at most {lag:5.1f} cm from the pelvis across the floor')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('paths', nargs='*')
    parser.add_argument('--last', type=int, default=6)
    parser.add_argument('--flag', type=float, default=3.0)
    parser.add_argument('--still', action='store_true', help="judge a still player's trace (research/76 section 3.4)")
    parser.add_argument('--feet', action='store_true', help='the feet in the world: slide while down, lift-offs, lag (research/79)')
    args = parser.parse_args()
    paths = args.paths or sorted(glob.glob(os.path.expandvars(r'%LOCALAPPDATA%\MEVR\camera-trace-*-*-*_*-*-*-*.csv')))[-args.last:]
    if args.feet:
        for path in paths:
            feet(path)
        return
    if args.still:
        results = [still(path) for path in paths]
        raise SystemExit(0 if all(results) else 1)
    for path in paths:
        summarise(path, args.flag)


if __name__ == '__main__':
    main()

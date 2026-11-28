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
With `--arms` too (a cast under a replayed still pair of hands, research/76 section 14): the shoulders, elbows and wrists
against Head (1 cm), each one's farthest from the first row and when, and each arm segment's largest turn in degrees.

    python tools/skeleton-audit.py [trace.csv ...] [--last 6] [--flag 3] [--still [--arms]]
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
# `--arms` (research/76 section 14, lane BETA10: a cast's motion on the arms): with both controllers still, the shoulders, elbows
# and wrists are arm IK's and the base's, so they don't move against the head either (game/CameraProbe traces them since then).
ARMS = {'LeftShoulder': 1.0, 'RightShoulder': 1.0, 'LeftElbow': 1.0, 'RightElbow': 1.0, 'LeftWrist': 1.0, 'RightWrist': 1.0}
ARM_SEGMENTS = [('left upper arm', 'LeftShoulder', 'LeftElbow'), ('left forearm', 'LeftElbow', 'LeftWrist'),
                ('right upper arm', 'RightShoulder', 'RightElbow'), ('right forearm', 'RightElbow', 'RightWrist')]


def angle_deg(a, b):
    la = math.sqrt(sum(x * x for x in a))
    lb = math.sqrt(sum(x * x for x in b))
    if la < 1e-6 or lb < 1e-6:
        return float('nan')
    c = max(-1.0, min(1.0, sum(x * y for x, y in zip(a, b)) / (la * lb)))
    return math.degrees(math.acos(c))


def freezes(rows, min_s=3.0):
    """The game's pauses in a trace (`mevr powerwheel freeze`: the audit's frozen moments): runs of rows whose head, camera and
    wrists don't move at all, at least `min_s` of real time. A list of (start, end) times."""
    keys = [tuple(number(r, b + a) for b in ('Head', 'Camera', 'RightWrist', 'LeftWrist') for a in 'XYZ') for r in rows]
    out, begin = [], None
    for i in range(1, len(rows)):
        same = all(x is not None and y is not None and abs(x - y) < 1e-3 for x, y in zip(keys[i], keys[i - 1]))
        if same and begin is None:
            begin = i - 1
        if (not same or i == len(rows) - 1) and begin is not None:
            end = i - 1 if not same else i
            if float(rows[end]['t']) - float(rows[begin]['t']) >= min_s:
                out.append((float(rows[begin]['t']), float(rows[end]['t'])))
            begin = None
    return out


def still(path, arms=False, until=None, cast=False):
    """The still-player measure: True if every judged bone stays within its threshold against the drawn head."""
    rows = [r for r in csv.DictReader(open(path, newline='')) if r.get('onFoot') == '1']
    if until is not None and rows:
        start = float(rows[0]['t'])
        rows = [r for r in rows if float(r['t']) - start <= until]
    if cast and rows:
        # The cast: from 1 s before the first frozen moment to 2 s after the last (the audit freezes 0.2 .. 1.1 s after it).
        frozen = freezes(rows)
        if not frozen:
            print(f'{os.path.basename(path)}: no frozen moments: no cast window')
            return True
        lo, hi = frozen[0][0] - 1.0, frozen[-1][1] + 2.0
        start = float(rows[0]['t'])
        rows = [r for r in rows if lo <= float(r['t']) <= hi]
        print(f'   (the cast window: {len(frozen)} frozen moments, {lo - start:.1f} .. {hi - start:.1f} s into the trace)')
    if len(rows) < 10:
        print(f'{os.path.basename(path)}: {len(rows)} rows on foot: skipped')
        return True
    speed = max(math.hypot(number(r, 'velX'), number(r, 'velY')) for r in rows)
    moving = speed > 5.0
    judged = dict(UPPER)
    if not moving:
        judged.update(LOWER)
    bones = list(BONES)
    if arms:
        judged.update(ARMS)
        bones += list(ARMS)
    print(f'== {label_of(path)} (still player): {len(rows)} rows, the pawn up to {speed:.0f} u/s'
          + (": moving, the legs are the game's cycle (not judged)" if moving else ''))
    ok = True
    t0 = float(rows[0]['t'])
    for bone in bones:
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
        when = ''
        if arms:
            # The farthest it gets from where it was in the first row, and when (seconds into the trace).
            def offset(r):
                v = [(number(r, bone + a), number(r, 'Head' + a)) for a in 'XYZ']
                return None if any(p is None or h is None for p, h in v) else [p - h for p, h in v]
            offsets = [(float(r['t']), offset(r)) for r in rows]
            offsets = [(t, o) for t, o in offsets if o is not None]
            first = offsets[0][1]
            far, at = 0.0, t0
            for t, o in offsets:
                d = math.sqrt(sum((x - f) ** 2 for x, f in zip(o, first)))
                if d > far:
                    far, at = d, t
            when = f' (at most {far:5.2f} cm from the first row, {at - t0:5.2f} s in)'
        print(f'   {bone:12s} against Head {move:6.2f} cm{verdict}{when}')
    if arms and number(rows[0], 'CameraX') is not None and number(rows[0], 'GodX') is not None:
        # The Camera bone against God: the sequels' game camera hangs on it (SFXCameraMode HookName Camera), so an authored move of
        # it moves the player's view (ME2's casts: 1.4 m back, research/76 section 14).
        offsets = [(float(r['t']), [number(r, 'Camera' + a) - number(r, 'God' + a) for a in 'XYZ']) for r in rows
                   if all(number(r, 'Camera' + a) is not None and number(r, 'God' + a) is not None for a in 'XYZ')]
        first = offsets[0][1]
        far, at = 0.0, t0
        for t, o in offsets:
            dist = math.sqrt(sum((x - f) ** 2 for x, f in zip(o, first)))
            if dist > far:
                far, at = dist, t
        verdict = '  ok' if far <= 1.0 else '  OVER 1 cm: the view moved by the animation'
        ok = ok and far <= 1.0
        print(f'   Camera bone against God: at most {far:6.2f} cm from the first row ({at - t0:5.2f} s in){verdict}')
    if arms and number(rows[0], 'Prop01X') is not None and number(rows[0], 'RightWristX') is not None:
        # The gun's bone against the right wrist: the gun in the hand (ME3's casts carried it off the hand and across the view).
        offsets = [(float(r['t']), [number(r, 'Prop01' + a) - number(r, 'RightWrist' + a) for a in 'XYZ']) for r in rows
                   if all(number(r, 'Prop01' + a) is not None and number(r, 'RightWrist' + a) is not None for a in 'XYZ')]
        first = offsets[0][1]
        far, at = 0.0, t0
        for t, o in offsets:
            dist = math.sqrt(sum((x - f) ** 2 for x, f in zip(o, first)))
            if dist > far:
                far, at = dist, t
        verdict = '  ok' if far <= 1.0 else '  OVER 1 cm: the gun moved in the hand'
        ok = ok and far <= 1.0
        print(f'   Prop01 (the gun) against the right wrist: at most {far:6.2f} cm from the first row ({at - t0:5.2f} s in){verdict}')
    if arms:
        for name, a, b in ARM_SEGMENTS:
            if number(rows[0], a + 'X') is None or number(rows[0], b + 'X') is None:
                print(f'   {name:16s} not traced')
                continue
            first = [number(rows[0], b + x) - number(rows[0], a + x) for x in 'XYZ']
            worst, at = 0.0, t0
            for r in rows:
                if any(number(r, b + x) is None or number(r, a + x) is None for x in 'XYZ'):
                    continue
                v = [number(r, b + x) - number(r, a + x) for x in 'XYZ']
                d = angle_deg(first, v)
                if not math.isnan(d) and d > worst:
                    worst, at = d, float(r['t'])
            print(f'   {name:16s} turned at most {worst:5.1f} deg from the first row ({at - t0:5.2f} s in)')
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
    parser.add_argument('--arms', action='store_true', help='with --still: the shoulders, elbows and wrists judged too, and the '
                        "arms' segments' turn (both controllers still; research/76 section 14)")
    parser.add_argument('--until', type=float, default=None, help='with --still: only the first this many seconds of each trace')
    parser.add_argument('--cast', action='store_true', help='with --still: only the cast (tools/power-vfx-audit.ps1 traces: from 1 s '
                        'before its first frozen moment to 2 s after its last)')
    args = parser.parse_args()
    paths = args.paths or sorted(glob.glob(os.path.expandvars(r'%LOCALAPPDATA%\MEVR\camera-trace-*-*-*_*-*-*-*.csv')))[-args.last:]
    if args.feet:
        for path in paths:
            feet(path)
        return
    if args.still:
        results = [still(path, args.arms, args.until, args.cast) for path in paths]
        raise SystemExit(0 if all(results) else 1)
    for path in paths:
        summarise(path, args.flag)


if __name__ == '__main__':
    main()

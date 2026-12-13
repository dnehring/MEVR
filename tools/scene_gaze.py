# SPDX-License-Identifier: MIT
"""Separate target direction from head response in one stance take or matched observations.

    python -I tools/scene_gaze.py <opening.json> <tick.json> ... [--out private.json]

    python -I tools/scene_gaze.py cinema.json --world world.json [--out private.json]

The second form takes two single-observation exports from scene_observer.py.
Missing axes stay unknown. These are samples, not durations or pupil directions.
Angles are in degrees. A negative pitch difference means below the reference.
"""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import sys

if __name__ == '__main__':
    sys.path.insert(0, str(Path(__file__).resolve().parent))
import scene_audit as audit
import scene_observer as observer


def direction(origin, target):
    x, y, z = (b - a for a, b in zip(origin, target, strict=True))
    if not all(map(math.isfinite, (x, y, z))) or not (x or y or z):
        return None
    yaw = math.degrees(math.atan2(y, x)) if x or y else None
    return yaw, math.degrees(math.atan2(z, math.hypot(x, y)))


def separation(a, b):
    """Great-circle angle. At a pole the yaw is immaterial."""
    u, v = map(math.radians, (a[1], b[1]))
    delta = math.radians((a[0] or 0) - (b[0] or 0))
    dot = math.sin(u)*math.sin(v) + math.cos(u)*math.cos(v)*math.cos(delta)
    return round(math.degrees(math.acos(max(-1, min(1, dot)))), 2)


def geometry(head, face, eyes, aim):
    """Reconstruct from rounded stance coordinates. Keep engine measurements alongside."""
    to_eyes = direction(head, eyes)
    if to_eyes is None:
        return None
    yaw, pitch = face['yaw'], face['pitch']
    if not all(map(math.isfinite, (yaw, pitch))) or abs(pitch) > 90:
        raise ValueError('Invalid face rotation')
    to_aim = direction(head, aim) if aim else None
    return dict(
        facePitch=pitch, eyesPitch=round(to_eyes[1], 2),
        faceMinusEyesYaw=round((yaw - to_eyes[0] + 180) % 360 - 180, 2)
        if to_eyes[0] is not None and abs(pitch) != 90 else None,
        # Minimum error if only the face yaw changed, keeping head position fixed.
        yawOnlyFloor=round(abs(pitch - to_eyes[1]), 2),
        faceToEyes=separation((yaw, pitch), to_eyes),
        faceToAim=separation((yaw, pitch), to_aim) if to_aim else None,
        aimToEyes=separation(to_aim, to_eyes) if to_aim else None,
        faceMinusAimPitch=round(pitch - to_aim[1], 2) if to_aim else None,
        aimMinusEyesPitch=round(to_aim[1] - to_eyes[1], 2) if to_aim else None,
        recordedFaceToEyes=face.get('toYouDeg'), recordedAxesToAim=face.get('axesToAimDeg'))


def diagnose(records):
    """One take only so axis exclusions cannot leak between plays."""
    if not records:
        raise ValueError('Expected at least one stance')
    first = records[0]
    skipped, samples = Counter(), []
    previous = None
    for st, settled in zip(records, audit.settled_flags(records)):
        if any(st.get(k) != first.get(k) for k in ('game', 'conversation', 'number')) or (
                previous and (st['seconds'] < previous['seconds'] or previous['tag'] == 'end'
                              or st['tag'] == 'opening')):
            raise ValueError('Expected one chronological take')
        cut = (previous and previous.get('cut') is not None and st.get('cut') is not None
               and st['cut'] != previous['cut'])
        previous = st
        eyes = st['player'].get('eyes')
        for p in st['people']:
            if p.get('shepard'):
                continue
            face = p.get('face') or {}
            if cut or st['tag'] == 'end':
                skipped['transition'] += 1
            elif not eyes or not st['player'].get('eyesDrawn'):
                skipped['noDrawnEyes'] += 1
            elif p.get('hidden') or not p.get('inSight') or (p.get('drawnAgoS') or 0) >= audit.UNDRAWN_S:
                skipped['notVisible'] += 1
            elif audit.lying(p) or not audit.owed_look(st, p):
                skipped['notOwed'] += 1
            elif not p.get('head') or face.get('yaw') is None or face.get('pitch') is None:
                skipped['noPose'] += 1
            elif audit.face_axis_unknown(p.get('id') or p['name'], records):
                skipped['unknownAxis'] += 1
            else:
                look = p['gameLook']
                angles = geometry(p['head'], face, eyes, look.get('aim'))
                if angles is None:
                    skipped['undefinedDirection'] += 1
                    continue
                samples.append(dict(seconds=st['seconds'], entry=st.get('entry'), settled=settled,
                                    who=p.get('id') or p['name'], role=p.get('role'),
                                    holdsPose=audit.holds_pose(p), target=look['target'],
                                    rank=look.get('rank'), **angles))
    return dict(game=first['game'], conversation=first['conversation'], records=len(records),
                skipped=dict(skipped), samples=samples)


def observed(person, eyes=None):
    """Only a sampled head axis can establish facing. Root yaw and head position cannot."""
    axis, head, aim = (person.get(k) for k in ('faceForward', 'worldHead', 'aim'))
    forward = direction((0, 0, 0), axis) if axis else None
    to_aim = direction(head, aim) if head and aim else None
    to_eyes = direction(head, eyes) if head and eyes else None
    def angle(a, b):
        return separation(a, b) if a and b else None
    return forward, dict(rank=person.get('lookRank'), aimKnown=to_aim is not None,
                         facePitch=forward[1] if forward else None,
                         faceToAim=angle(forward, to_aim), faceToPriorEyes=angle(forward, to_eyes),
                         aimToPriorEyes=angle(to_aim, to_eyes))


def compare(cinema, world):
    """Compare non-hidden actors in held samples. No visibility or owed-look verdict."""
    report = observer.pair(cinema, world)  # validates scene, modes, route and actor identities
    for entry, left, right in zip(report['entries'], observer.windows(cinema), observer.windows(world)):
        x, y = observer.actors(left), observer.actors(right)
        held = {f['ms'] - right[0]['ms']: f for f in right if f['held']}
        for tag, actor in entry['actors'].items():
            if tag == 'player':
                continue
            samples = actor['gaze'] = []
            # Same monotone, one-use match as scene_observer.pair, retaining the frame times.
            j = 0
            for t, a in x[tag]:
                if j == len(y[tag]):
                    break
                while j+1 < len(y[tag]) and abs(y[tag][j+1][0]-t) < abs(y[tag][j][0]-t):
                    j += 1
                u, b = y[tag][j]
                if abs(t-u) > 100:
                    continue
                j += 1
                if u not in held or a.get('hidden') or b.get('hidden'):
                    continue
                f, c = observed(a)
                g, w = observed(b, held[u].get('eyes'))
                samples.append(dict(cinemaEntryMs=t, worldEntryMs=u, cinema=c, world=w,
                                    rootYawDelta=(b['yaw'] - a['yaw'] + 180) % 360 - 180,
                                    faceDelta=separation(f, g) if f and g else None))
            actor['pairedAxes'] = sum(s['faceDelta'] is not None for s in samples)
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inputs', type=Path, nargs='+')
    parser.add_argument('--world', type=Path)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    if args.world and len(args.inputs) != 1:
        parser.error('--world requires exactly one cinema export')
    inputs = [json.loads(path.read_bytes()) for path in args.inputs]
    report = compare(inputs[0], json.loads(args.world.read_bytes())) if args.world else diagnose(inputs)
    text = json.dumps(report, indent=2, allow_nan=False)
    if args.out:
        with args.out.open('x', encoding='utf-8') as output:
            output.write(text + '\n')
    else:
        print(text)

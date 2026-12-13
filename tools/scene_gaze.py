# SPDX-License-Identifier: MIT
"""Separate target direction from head response in one stance take or matched observations.

    python -I tools/scene_gaze.py <opening.json> <tick.json> ... [--out private.json]

    python -I tools/scene_gaze.py cinema.json --world world.json [--out private.json] [--view report.html]

The second form takes two single-observation exports from scene_observer.py.
Missing axes stay unknown. These are samples, not durations or pupil directions.
Angles are in degrees. A negative pitch difference means below the reference.
"""
import argparse
from collections import Counter
from html import escape
import json
import math
import statistics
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
    return forward, dict(rank=person.get('lookRank'), target=person.get('look'), aimKnown=to_aim is not None,
                         facePitch=forward[1] if forward else None,
                         faceToAim=angle(forward, to_aim), faceToPriorEyes=angle(forward, to_eyes),
                         aimToPriorEyes=angle(to_aim, to_eyes))


def transfer(face, root_delta, head, eyes, error):
    """How would the cinema head direction fare on the world body, at this same eye point?"""
    ray = direction(head, eyes) if head and eyes else None
    if not face or not ray or error is None:
        return None
    yaw, pitch = face
    projected = (yaw + root_delta if yaw is not None else None, pitch)
    baseline = separation(projected, ray)
    return dict(cinemaOnWorldDeg=baseline, gainDeg=round(baseline-error, 2))


def target_gaps(samples):
    """Bound a sampled loss by the same live target on both sides, within one entry."""
    anchor = None
    absent = []
    gaps = []
    previous = None
    for row in samples:
        t = row['worldEntryMs']
        target = row['world']['target']
        # At 100 ms cadence, avoid bridging hidden actors and dropped samples.
        if previous is not None and t-previous > 200:
            anchor, absent = None, []
        previous = t
        if target == -1:
            if anchor:
                absent.append(row)
            continue
        if absent and anchor['world']['target'] == target:
            gaps.append(dict(lastPresentMs=anchor['worldEntryMs'], firstMissingMs=absent[0]['worldEntryMs'],
                             lastMissingMs=absent[-1]['worldEntryMs'], returnedMs=t,
                             ranks=sorted({s['world']['rank'] for s in absent if s['world']['rank'] is not None}),
                             aimSamples=sum(s['world']['aimKnown'] for s in absent), samples=len(absent)))
        anchor, absent = (row if target is not None else None), []
    return gaps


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
                delta = (b['yaw'] - a['yaw'] + 180) % 360 - 180
                proxy = transfer(f, delta, b.get('worldHead'), held[u].get('eyes'), w['faceToPriorEyes'])
                samples.append(dict(cinemaEntryMs=t, worldEntryMs=u, cinema=c, world=w,
                                    rootYawDelta=delta, transfer=proxy,
                                    faceDelta=separation(f, g) if f and g else None))
            actor['pairedAxes'] = sum(s['faceDelta'] is not None for s in samples)
            actor['targetGaps'] = target_gaps(samples)
            gains = [s['transfer']['gainDeg'] for s in samples if s['transfer']]
            actor['eyeComparisons'] = len(gains)
            actor['medianGainDeg'] = round(statistics.median(gains), 2) if gains else None
    return report


def review(report):
    """Compare only matched samples. Gaps in measured directions stay blank."""
    page = ['''<!doctype html><meta charset="utf-8"><title>Dialogue head direction</title>
<style>body{background:#102033;color:#e1edf6;max-width:940px;margin:4vw auto;padding:12px;
font:16px/1.6 system-ui}h2{margin:2em 0 0}svg{width:100%;background:#0a1726}
text{fill:#aabfd1;font-size:13px}small{color:#aabfd1}b{margin-right:18px}</style>
<h1>Head direction in dialogue</h1>''',
            escape(report['game']+' · '+report['scene']),
            '<p>Each dot is a matched sample. Both directions are measured against the same '
            'first-person eye position. Cinema uses the recorded head direction rotated with '
            'the body and projected from the first-person head position. Lower angles mean '
            'closer alignment. These angles cannot establish who should receive a look.</p>']
    for entry in report['entries']:
        for tag,actor in entry['actors'].items():
            if 'gaze' not in actor:
                continue
            page.append(f'<h2>Entry {entry["entry"]} · {escape(tag)}</h2>')
            rows = [r for r in actor['gaze'] if r['transfer']]
            if not rows:
                page.append('No paired head axes with measured eyes.')
                continue
            page.append(f'<p>{len(rows)} comparisons · median reduction in error '
                        f'{actor["medianGainDeg"]:+.1f}°</p>')
            series = [('Cinema projection','#f5bb6b',lambda r:r['transfer']['cinemaOnWorldDeg']),
                      ('First person','#58d8cc',lambda r:r['world']['faceToPriorEyes']),
                      ('Aim point','#c7a5ff',lambda r:r['world']['aimToPriorEyes'])]
            page.extend(f'<b style="color:{color}">{label}</b>' for label,color,_ in series)
            end = max(1,rows[-1]['worldEntryMs'])
            top = max(30,30*math.ceil(max(value(r) or 0 for _,_,value in series for r in rows)/30))
            page.append('<svg viewBox="0 0 900 245">')
            for y in (0,1,2):
                pos = 210-y*95
                page.append(f'<text x="3" y="{pos+4}">{top*y/2:g}°</text>'
                            f'<path stroke="#34495d" d="M48 {pos}H880"/>')
            for i in range(6):
                page.append(f'<text text-anchor="middle" x="{48+i*166}" y="235">{end*i/5000:.1f}s</text>')
            for label,color,value in series:
                for r in rows:
                    angle = value(r)
                    if angle is not None:
                        ms = r['worldEntryMs']
                        page.append(f'<circle cx="{48+830*ms/end:.2f}" cy="{210-190*angle/top:.2f}" '
                                    f'r="2.6" fill="{color}"><title>{label} · {ms} ms · {angle}°</title></circle>')
            page.append('</svg><small>Seconds since entry began · hover for sample values</small>')
            for gap in actor['targetGaps']:
                ranks = ', '.join(map(str,gap['ranks'])) or 'unknown'
                page.append(f'<p>Target absent from {gap["firstMissingMs"]/1000:.2f} s through '
                            f'{gap["lastMissingMs"]/1000:.2f} s · same target seen again at '
                            f'{gap["returnedMs"]/1000:.2f} s · rank {escape(ranks)} · '
                            f'aim readable in {gap["aimSamples"]}/{gap["samples"]} samples</p>')
    return '\n'.join(page)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inputs', type=Path, nargs='+')
    parser.add_argument('--world', type=Path)
    parser.add_argument('--out', type=Path)
    parser.add_argument('--view', type=Path, help='private paired head-direction chart')
    args = parser.parse_args()
    if args.view and not args.world:
        parser.error('--view requires --world')
    if args.world and len(args.inputs) != 1:
        parser.error('--world requires exactly one cinema export')
    inputs = [json.loads(path.read_bytes()) for path in args.inputs]
    report = compare(inputs[0], json.loads(args.world.read_bytes())) if args.world else diagnose(inputs)
    text = json.dumps(report, indent=2, allow_nan=False)
    if args.view:
        with args.view.open('x', encoding='utf-8') as output:
            output.write(review(report))
    if args.out:
        with args.out.open('x', encoding='utf-8') as output:
            output.write(text + '\n')
    else:
        print(text)

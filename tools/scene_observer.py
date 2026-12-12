# SPDX-License-Identifier: MIT
"""Extract a single private observer recording or compare matched entry windows."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import statistics


def interventions(text, frames):
    """Bracket existing diagnostics by observer samples. Preserve raw evidence and ordering."""
    rows = []
    index = -1
    active = False
    for line in text.splitlines():
        if 'director observer: ' in line:
            active = True
        elif 'director end: ' in line:
            break
        elif 'director sample: ' in line:
            index += 1
        elif active and 'ai walk: ' in line:
            detail = line.split('ai walk: ',1)[1]
            retry = re.match(r"(.+)'s goal cleared by the AI at once([:;])", detail)
            end = re.match(r"(.+) (arrived|stalled) \(", detail)
            goal = re.search(r" walks [\d.]+ m to \((-?\d+), (-?\d+), (-?\d+)\) with the game's AI", line)
            if goal or retry or end:
                if goal:
                    event = dict(kind='walk goal', actor=detail.split(' walks ',1)[0], at=list(map(int,goal.groups())))
                elif retry:
                    event = dict(kind='retry' if retry[2]==':' else 'refused', actor=retry[1])
                else:
                    event = dict(kind=end[2], actor=end[1])
                rows.append(dict(**event, detail=detail, afterMs=frames[index]['ms'] if index >= 0 else None,
                                 beforeMs=frames[index+1]['ms'] if index+1 < len(frames) else None))
        elif active and 'conversation world: ' in line:
            detail = line.split('conversation world: ', 1)[1]
            match = re.match(r'(squad|circle|stage once|re-stage): |conversation \d+: (opening|the scene\'s place for Shepard rests) ', detail)
            if match:
                rows.append(dict(kind=match[1] or match[2], detail=detail,
                                 afterMs=frames[index]['ms'] if index >= 0 else None,
                                 beforeMs=frames[index+1]['ms'] if index+1 < len(frames) else None))
    return rows


def extract(text):
    records = [m.groups() for line in text.splitlines()
               if (m := re.search(r'director (observer|sample|end): (.*)$', line))]
    if len(records) < 4 or records[0][0] != 'observer' or records[-1][0] != 'end':
        raise ValueError('Need a complete observer log with multiple samples')
    start = re.fullmatch(r'conversation 1 \((.+)\) begins: (cinema|world) (LE[123])', records[0][1])
    if not start or any(k != 'sample' for k, _ in records[1:-1]):
        raise ValueError('Expected one observation per log')
    name, mode, game = start.groups()
    count, reason = records[-1][1].split()
    if reason not in ('exit', 'window') or int(count) != len(records)-2:
        raise ValueError('Incomplete or invalid observation: '+reason)
    frames = [json.loads(row) for _, row in records[1:-1]]
    foot = [json.loads(line.split('director foot: ', 1)[1]) for line in text.splitlines() if 'director foot: ' in line]
    if len(foot) > 1 or (foot and mode != 'world'):
        raise ValueError('Unexpected on-foot snapshot')
    people, lines = {}, []
    last = frames[-1]['ms']
    for i, frame in enumerate(frames):
        ms = frame['ms']
        if frame['frame'] != i or (ms <= frames[i-1]['ms'] if i else ms != 0):
            raise ValueError('Missing or unordered samples')
        if mode == 'cinema' and (frame['held'] is not False or frame['source'] is not False):
            raise ValueError('MEVR intervention in cinema recording')
        t = (ms-last)/1000
        entry = frame['entry']
        if entry >= 0 and (not lines or entry != lines[-1]['entry']):
            lines.append(dict(scene=1, entry=entry, t=t))
        seen = set()
        for actor in frame['people']:
            key = actor['id']
            person = people.setdefault(key, dict(scene=1, tag=actor['tag'], rows=[]))
            if key < 0 or key in seen or person['tag'] != actor['tag']:
                raise ValueError('Unstable actor identity')
            seen.add(key)
            person['rows'].append([t, *actor['at'], actor['yaw'], *(
                actor['pelvis'] or [None]*3), *(actor['head'] or [None]*3), entry])
    if not lines or not people or (mode == 'world' and not any(f['held'] for f in frames)):
        raise ValueError('Missing dialogue, people or actual world placement')
    notes = interventions(text, frames)
    if mode == 'cinema' and notes:
        raise ValueError('World staging diagnostics in cinema window')
    identity = [records, foot] if foot else records
    return dict(kind='mevr-scene-trail', version=2, game=game, ended=1,
                scenes=[dict(scene=1, conversation=name)], lines=lines, people=list(people.values()),
                columns='t x y z yaw pelvisX pelvisY pelvisZ headX headY headZ entry'.split(),
                observation=dict(mode=mode, end=reason, frames=frames, interventions=notes, foot=foot[0] if foot else None,
                                 maxGapMs=max(b['ms']-a['ms'] for a,b in zip(frames,frames[1:])),
                                 digest=hashlib.sha256(json.dumps(identity).encode()).hexdigest()))


def windows(trail):
    spans = []
    for frame in trail['observation']['frames']:
        if frame['entry'] < 0:
            continue
        if not spans or spans[-1][0]['entry'] != frame['entry']:
            spans.append([])
        spans[-1].append(frame)
    return spans


def actors(span):
    result = {}
    ids = {}
    for frame in span:
        for actor in frame['people']:
            tag = actor['tag'].casefold()
            if not tag or tag == 'none':
                continue
            if ids.setdefault(tag, actor['id']) != actor['id']:
                raise ValueError('Ambiguous tag '+tag)
            result.setdefault(tag, []).append((frame['ms']-span[0]['ms'], actor))
    return result


def pair(cinema, world):
    if (cinema['game'], cinema['scenes']) != (world['game'], world['scenes']) or [
            x['observation']['mode'] for x in (cinema, world)] != ['cinema', 'world']:
        raise ValueError('Expected cinema and world for the same scene')
    left, right = windows(cinema), windows(world)
    checks = []
    for a,b in zip(left,right):
        if a[0]['entry'] != b[0]['entry']:
            raise ValueError('Divergent dialogue routes')
        row = dict(entry=a[0]['entry'], onsetDeltaMs=b[0]['ms']-a[0]['ms'],
                   heldFrames=sum(f['held'] for f in b), actors={})
        x,y = actors(a),actors(b)
        row['unmatched'] = sorted(x.keys() ^ y.keys())
        for tag in sorted(x.keys() & y.keys()):
            # One-to-one nearest samples within one nominal tick, never across entries.
            matches = []
            j = 0
            for t, point in x[tag]:
                if j == len(y[tag]):
                    break
                while j+1 < len(y[tag]) and abs(y[tag][j+1][0]-t) < abs(y[tag][j][0]-t):
                    j += 1
                if abs(y[tag][j][0]-t) <= 100:
                    matches.append((point, y[tag][j][1]))
                    j += 1
            if matches:
                positions = [(p['at'], q['at']) for p,q in matches]
                gaps = [math.dist(p,q) for p,q in positions]
                heads = [math.dist(p['worldHead'],q['worldHead']) for p,q in matches
                         if p.get('worldHead') and q.get('worldHead') and not (p.get('hidden') or q.get('hidden'))]
                row['actors'][tag] = dict(samples=len(gaps), medianCm=round(statistics.median(gaps),2),
                    maxCm=round(max(gaps),2), cinemaStart=positions[0][0], worldStart=positions[0][1],
                    cinemaEnd=positions[-1][0], worldEnd=positions[-1][1], headSamples=len(heads),
                    medianHeadCm=round(statistics.median(heads),2) if heads else None,
                    cinemaNetCm=round(math.dist(positions[0][0], positions[-1][0]),2),
                    worldNetCm=round(math.dist(positions[0][1], positions[-1][1]),2))
        checks.append(row)
    if not any(c['heldFrames'] and c['actors'] for c in checks):
        raise ValueError('No shared held window')
    return dict(game=cinema['game'], scene=cinema['scenes'][0]['conversation'], entries=checks,
                unmatchedTail=[len(left)-len(checks),len(right)-len(checks)],
                sources=[{k:v for k,v in t['observation'].items() if k != 'frames'} for t in (cinema,world)])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--world', type=Path, help='compare this world log against the first cinema log')
    parser.add_argument('--view', type=Path, help='write a private side-by-side HTML review with --world')
    parser.add_argument('--formation', type=Path, help='overlay a matching scene_formation.py forecast')
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    result = extract(args.log.read_text(encoding='utf-8-sig', errors='replace'))
    if args.view and not args.world:
        parser.error('--view needs --world')
    if args.formation and not args.view:
        parser.error('--formation needs --view')
    if args.world:
        left = result
        right = extract(args.world.read_text(encoding='utf-8-sig', errors='replace'))
        result = pair(left, right)
        if args.view:
            forecast = json.loads(args.formation.read_bytes()) if args.formation else None
            if forecast and [forecast[k] for k in ('cinema','world')] != [s['digest'] for s in result['sources']]:
                parser.error('Forecast belongs to different recordings')
            data = json.dumps([result, windows(left), windows(right), forecast], allow_nan=False).replace('<', r'\u003c')
            template = Path(__file__).with_name('scene_observer.html').read_text(encoding='utf8')
            with args.view.open('x', encoding='utf8') as view:
                view.write(template.replace('/*DATA*/', data))
    payload = json.dumps(result, allow_nan=False, indent=2)
    with args.out.open('x', encoding='utf8') as out:
        out.write(payload)

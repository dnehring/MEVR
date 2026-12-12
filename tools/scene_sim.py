# SPDX-License-Identifier: MIT
"""Compile a private director timeline, replay deterministic takes, or replay pre-decision logs."""
import argparse
import bisect
import collections
import hashlib
import json
import math
from pathlib import Path
import re
import statistics
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scene_director as director
from scene_motion import one, transition_curve


def encode(value):
    return json.dumps(value, allow_nan=False, separators=(',', ':'))


def native(exe, takes):
    data = ''.join(encode(take)+'\n' for take in takes)
    proc = subprocess.run([str(exe.resolve()), '--director'], input=data, text=True,
                          capture_output=True, timeout=120)
    if proc.returncode:
        raise ValueError(proc.stderr or 'Native replay failed')
    results = [json.loads(line) for line in proc.stdout.splitlines()]
    if len(results) != len(takes):
        raise ValueError('Incomplete native replay')
    return results


def route(graph, path):
    """Validate edges. No claim about whether plot conditions permit this path."""
    allowed = graph['starting']
    for i, token in enumerate(path):
        reply = i % 2 == 1
        nodes = graph['replies' if reply else 'entries']
        if not re.fullmatch(('R' if reply else 'E')+r'\d+', token):
            raise ValueError('Expected alternating E and R indices')
        index = int(token[1:])
        if index >= len(nodes) or index not in allowed:
            raise ValueError('Unlinked path at '+token)
        node = nodes[index]
        yield token, node
        allowed = node['entries' if reply else 'replies']


def compile_scene(game, name, poses, scans, path, wait, calibration=None, aliases=None):
    name = name.removeprefix('BioConversation ').casefold()
    graphs, lines = [], collections.defaultdict(list)
    for row in director.records(poses, ['conversation', 'line']):
        if row.get('game') != game:
            continue
        if row['kind'] == 'conversation' and row['name'].casefold() == name:
            graphs.append(row)
        if row['kind'] == 'line' and row['conversation'].casefold() == name:
            lines[row['node']].append(row)
    graph = one(graphs, 'conversation')
    stage = director.stage_for(name, scans, game)
    tags = ['player', 'owner']+[s.casefold() for s in graph['speakers']]
    if len(set(tags)) != len(tags):
        raise ValueError('Ambiguous cast')
    def tag(index):
        return tags[index+2] if type(index) is int and -2 <= index < len(tags)-2 else ''
    initial = {}
    for i, actor in enumerate(tags, 1):
        node = stage.get('node'+str(i))
        if node and node.get('at') and node.get('yaw') is not None:
            initial[actor] = dict(x=node['at'][0], y=node['at'][1], yaw=node['yaw'], free=False)
    events, spans, issues, curves = [], [], [], []
    calibrated = {}
    bindings = {}
    if calibration is not None:
        expected = [int(s[1:]) for s, _ in route(graph, path) if s.startswith('E')]
        trail = json.loads(calibration.read_bytes())
        recorded, samples = bind_trail(game, name, expected, tags, trail, aliases or {})
        for actor, rows in samples.items():
            first = next((r for r in rows if r['entry'] == expected[0] and
                          0 <= r['t']-recorded[0]['t'] <= .15), None)
            if first and actor in initial:
                initial[actor].update(x=first['x'], y=first['y'], yaw=first['yaw'])
                bindings[actor] = 'first recorded pawn sample'
        # An observed gap can replace a duration only across a silent auto edge.
        for i, (a, b) in enumerate(zip(recorded[:len(expected)-1], recorded[1:])):
            reply = graph['replies'][int(path[i*2+1][1:])]
            if (reply['type'] == 'REPLY_AUTOCONTINUE' and not lines.get(reply.get('exportId'))):
                calibrated[i*2] = round(b['t']-a['t'], 6)
    clock = 0.0
    def emit(t, kind, **fields):
        outside = kind not in ('choice','auto') and not 0 <= t < duration
        if outside:
            issues.append(f'{token}: {kind} outside line at {t}')
        events.append(dict(t=round(clock+t, 6), kind=kind, line=token, outside=outside, **fields))
    # Collect the small set of referenced transition clips in a single pass.
    nodes = list(route(graph, path))
    wanted = {(k['transSet'].casefold(), k['trans'].casefold()) for _, node in nodes
              for line in lines.get(node.get('exportId'), []) for track in line['gestures']
              for k in track['keys'] if k.get('transSet') and k.get('trans')}
    animations = [r for r in director.records(poses, ['anim']) if r.get('game') == game
                  and (r['set'].casefold(), r['seq'].casefold()) in wanted] if wanted else []
    for index, (token, node) in enumerate(nodes):
        duration = 0.0
        reply = token.startswith('R')
        auto = node.get('type') == 'REPLY_AUTOCONTINUE'
        if reply and not auto:
            emit(0, 'choice', wait=wait)
            if wait:
                spans.append(dict(start=clock, end=clock+wait, line='wheel', speaker='', listener='', protected={}))
            clock = round(clock+wait, 6)
        matches = lines.get(node.get('exportId'), [])
        if auto and not matches:
            emit(0, 'auto')
            continue
        line = one(matches, 'line for '+token)
        duration = calibrated.get(index, line['length'])
        if not math.isfinite(duration) or duration <= 0:
            raise ValueError('Missing duration at '+token)
        speaker = 'player' if reply else tag(node.get('speaker'))
        listener = '' if reply else tag(node.get('listener'))
        if not listener:
            issues.append(token+': unresolved listener')
        def resolve(actor):
            actor = (actor or '').casefold()
            return {'speaker': speaker, 'listener': listener}.get(actor, actor)
        protected = {}
        emit(0, 'line', duration=duration, authoredDuration=line['length'], speaker=speaker, listener=listener)
        desc = director.describe(line, stage)
        for camera in desc['cameras']:
            if camera['t'] is not None:
                emit(camera['t'], 'camera', value=camera)
        for t in desc['cuts']:
            emit(t, 'shot')
        for mark in desc['placements']:
            actor = resolve(mark['actor'])
            location = stage.get((mark['node'] or '').casefold())
            data = {}
            if location and location.get('at'):
                data.update(x=location['at'][0], y=location['at'][1])
                if mark['yaw'] is not None and location.get('yaw') is not None:
                    data['yaw'] = math.remainder(location['yaw']+mark['yaw'], 360)
            else:
                issues.append(token+': unresolved mark '+str(mark['node']))
            emit(mark['t'], 'mark', actor=actor, node=mark['node'], **data)
            if 0 <= mark['t'] < duration:
                protected[actor] = True
        for track in line['gestures']:
            if track.get('disabled'):
                continue
            actor = resolve(track.get('actor'))
            if track.get('startPose'):
                emit(0, 'pose', actor=actor, pose=track['startPose'])
            keys = [k for k in track['keys'] if not k.get('invalid') and k.get('weight', 1) > 0]
            for k in keys:
                emit(k['t'], 'animation', actor=actor, key=k)
                if not 0 <= k['t'] < duration:
                    continue
                protected[actor] = True
                if k.get('trans') and len(keys) == 1:
                    try:
                        clip = transition_curve(k, animations)
                        if clip['curve'][-1][0] > duration:
                            issues.append(f'{token} {actor}: curve truncated at line end')
                        curves.append(dict(actor=actor, line=token, start=clock, end=clock+duration, **clip))
                    except ValueError as error:
                        issues.append(f'{token} {actor}: {error}')
                else:
                    issues.append(f'{token} {actor}: event only')
        spans.append(dict(start=clock, end=round(clock+duration, 6), line=token, speaker=speaker, listener=listener,
                          protected=protected))
        clock = spans[-1]['end']
    if not spans:
        raise ValueError('No timed entries')
    return dict(schema=1, game=game, conversation=name, path=path, seconds=clock, initial=initial,
                calibration=dict(source=calibration.name, sha256=hashlib.sha256(calibration.read_bytes()).hexdigest(),
                                 mode=trail.get('observation', {}).get('mode', 'legacy'),
                                 capture=trail.get('observation', {}).get('digest'),
                                 spans=calibrated, bindings=bindings) if calibration else None,
                unbound=sorted(set(tags)-initial.keys()), events=sorted(events, key=lambda e: e['t']),
                spans=spans, curves=curves, issues=issues)


def sample(points, t):
    times = [p[0] for p in points]
    j = bisect.bisect_right(times, t)
    if j == 0 or j == len(times):
        return points[0 if j == 0 else -1][1:]
    a, b = points[j-1:j+1]
    return [x+(y-x)*(t-a[0])/(b[0]-a[0]) for x, y in zip(a[1:], b[1:])]


def take(scene, cast, path, hz, cinema=False):
    if not path or any(len(p) != 3 or not all(math.isfinite(v) for v in p) for p in path) or any(
            a[0] >= b[0] for a, b in zip(path, path[1:])):
        raise ValueError('Use increasing [seconds, dx cm, dy cm] waypoints')
    origin = cast['player']
    ticks = []
    events = iter(scene['events'])
    event = next(events, None)
    spans = iter(scene['spans'])
    span = next(spans)
    for frame in range(math.ceil(scene['seconds']*hz)):
        t = round(frame/hz, 9)
        if t >= scene['seconds']:
            break
        while t >= span['end']:
            span = next(spans)
        marks = []
        while event and event['t'] <= t:
            if (event['kind'] == 'mark' and event.get('actor') in cast and (cinema or event['actor'] != 'player')
                    and 'x' in event and not event.get('outside')):
                marks.append(event)
            event = next(events, None)
        dx, dy = sample(path, t)
        height = {}
        for clip in scene['curves']:
            local = t-clip['start']
            if t < clip['end'] and clip['curve'][0][0] <= local <= clip['curve'][-1][0]:
                height[clip['actor']] = round(sample(clip['curve'], local)[0], 2)
        ticks.append(dict(t=t, x=origin['x']+dx, y=origin['y']+dy, marks=marks, pelvisZ=height,
                          **{k: span[k] for k in ('line','speaker','listener','protected')}))
    return dict(cast=cast, ticks=ticks)


def original_marks(inputs):
    """Only authored placements. No attention solver or first-person overrides."""
    people = {name: dict(x=p['x'], y=p['y'], yaw=p['yaw']) for name,p in inputs['cast'].items()}
    for tick in inputs['ticks']:
        for mark in tick['marks']:
            people[mark['actor']].update({k:mark[k] for k in ('x','y','yaw') if k in mark})
        tick.update(x=people['player']['x'], y=people['player']['y'])
        yield {name:dict(p, role='authored', began=False, look=False) for name,p in people.items()}


def replay(scene, exe, paths, cast, hz, stage_once=False):
    if scene.get('schema') != 1 or not 1 <= hz <= 120 or not paths or 'player' not in cast:
        raise ValueError('Need schema 1, a player origin, paths and a 1–120 Hz clock')
    cinema = (scene.get('calibration') or {}).get('mode') == 'cinema'
    if cinema and (stage_once or paths != {'still': [[0,0,0]]} or cast != scene['initial']):
        raise ValueError('Cinema baseline requires recorded opening, authored marks and no user path')
    takes = [take(scene, cast, path, hz, cinema) for path in paths.values()]
    for item in takes:
        item['stageOnce'] = stage_once
    results = [original_marks(takes[0])] if cinema else native(exe, takes)
    runs = {}
    for name, inputs, frames in zip(paths, takes, results, strict=True):
        rows = []
        for tick, actors in zip(inputs['ticks'], frames, strict=True):
            rows.append(dict(t=round(tick['t'], 6), line=tick['line'], player=[tick['x'], tick['y']],
                             actors=actors, pelvisZ=tick['pelvisZ']))
        runs[name] = dict(frames=rows, turns=sum(a['began'] for r in rows for a in r['actors'].values()))
    return dict(scene=scene, cast=cast, hz=hz, paths=paths, runs=runs, stageOnce=stage_once)


def bind_trail(game, conversation, expected, actors, trail, aliases):
    if set(aliases)-set(actors) or 'player' in aliases:
        raise ValueError('Invalid actor alias')
    if trail.get('kind') != 'mevr-scene-trail' or trail.get('version') != 2 or trail.get('game') != game:
        raise ValueError('Expected a same-game v2 scene trail')
    serial = trail['ended']
    name = one((r['conversation'] for r in trail['scenes'] if r['scene'] == serial), 'ended scene')
    if name.removeprefix('BioConversation ').casefold() != conversation:
        raise ValueError('Different conversation')
    lines = [r for r in trail['lines'] if r['scene'] == serial]
    actual = [r['entry'] for r in lines]
    start = one((i for i in range(len(lines)) if actual[i:i+len(expected)] == expected), 'entry sequence')
    if any(b['t'] <= a['t'] for a,b in zip(lines, lines[1:])):
        raise ValueError('Unordered recorded lines')
    cast = {}
    for actor in actors:
        if actor == 'player' and trail.get('observation', {}).get('mode') != 'cinema':
            continue
        tag = aliases.get(actor, actor)
        people = [p for p in trail['people'] if p['scene'] == serial and (p.get('tag') or '').casefold() == tag]
        if people:
            person = one(people, 'recorded actor')
            cast[actor] = [dict(zip(trail['columns'], row, strict=True)) for row in person['rows']]
    if not (cast.keys()-{'player'}) or set(aliases)-cast.keys() or len({aliases.get(actor, actor) for actor in cast}) != len(cast):
        raise ValueError('Missing or ambiguous cast binding')
    return lines[start:start+len(expected)+1], cast


def compare(report, trail, aliases):
    """Measure line onset drift and same-line residuals without shifting authored key times."""
    scene = report['scene']
    calibration = scene.get('calibration') or {}
    observed = trail.get('observation', {})
    if (calibration or observed) and (calibration.get('mode', 'legacy') != observed.get('mode', 'legacy')):
        raise ValueError('Different calibration and comparison modes. Use scene_observer.py for paired differences.')
    if calibration.get('capture') and calibration['capture'] == observed.get('digest'):
        raise ValueError('Cannot score against the calibration recording')
    spans = [s for s in scene['spans'] if s['line'].startswith('E')]
    expected = [int(s['line'][1:]) for s in spans]
    lines, cast = bind_trail(scene['game'], scene['conversation'], expected, report['cast'], trail, aliases)
    checks = []
    for i, span in enumerate(spans):
        onset = lines[i]['t']
        stop = lines[i+1]['t'] if i+1 < len(lines) else .001
        observed = onset-lines[0]['t']
        check = dict(line=span['line'], observedStart=round(observed, 3), predictedStart=span['start'],
                     driftS=round(span['start']-observed, 3), actors={})
        for actor, rows in cast.items():
            paired = [(r, r['t']-onset) for r in rows if onset <= r['t'] < stop and r['entry'] == expected[i]
                      and r['t']-onset < span['end']-span['start']]
            clip = [c for c in scene['curves'] if c['actor'] == actor and c['start'] == span['start']]
            error = []
            if len(clip) == 1:
                curve = clip[0]['curve']
                error = [abs(sample(curve,t)[0]-r['pelvisZ']) for r,t in paired if curve[0][0] <= t <= curve[-1][0]
                         and r.get('pelvisZ') is not None]
            distances = []
            # Compare the first take once. Cinema tracks Shepard's authored marks too.
            frames = next(iter(report['runs'].values()))['frames']
            for r,t in paired:
                f = frames[min(len(frames)-1, round((span['start']+t)*report['hz']))]
                if f['line'] == span['line']:
                    a = f['actors'][actor]
                    distances.append(math.hypot(a['x']-r['x'], a['y']-r['y']))
            check['actors'][actor] = dict(xySamples=len(distances), pelvisSamples=len(error),
                medianXYCm=round(statistics.median(distances), 2) if distances else None,
                maxXYCm=round(max(distances), 2) if distances else None,
                pelvisMaeCm=round(statistics.mean(error), 2) if error else None)
        checks.append(check)
    return checks


def placements(exe, rows, vary):
    """Hold every measured field constant except the named counterfactual."""
    inputs = []
    groups = []
    for row in rows:
        base = row['placement']
        cases = [('recorded', row)]
        if vary:
            changes = {key: not base[key] for key in ('local','recentBlack','floor','sight','guarded')}
            changes['people'] = 0 if base['people'] else 1
            cases.extend((key, dict(row, placement={**base, key:value})) for key,value in changes.items())
        groups.append(cases)
        inputs.extend(r for _,r in cases)
    results = iter(native(exe, inputs))
    reports = []
    for cases in groups:
        report = dict(inputs=cases[0][1], decisions=next(results), alternatives=[])
        for key, row in cases[1:]:
            report['alternatives'].append(dict(changed=key, value=row['placement'][key], decisions=next(results)))
        reports.append(report)
    return reports


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='mode', required=True)
    build = sub.add_parser('compile')
    build.add_argument('--game', choices=('LE1','LE2','LE3'), required=True)
    build.add_argument('--scene', required=True)
    build.add_argument('--poses', type=Path, required=True)
    build.add_argument('--scans', type=Path, nargs='+', required=True)
    build.add_argument('--path', nargs='+', required=True)
    build.add_argument('--wait', type=float, default=0, help='synthetic wheel wait, seconds')
    build.add_argument('--calibrate', type=Path, help='one scene trail for opening geometry and silent auto timing')
    build.add_argument('--baseline', action='store_true', help='require a cinema observer calibration')
    build.add_argument('--alias', nargs=2, action='append', default=[], metavar=('ROLE','TAG'))
    play = sub.add_parser('replay')
    play.add_argument('scene', type=Path)
    play.add_argument('--hz', type=int, default=30)
    play.add_argument('--trail', type=Path, action='append', default=[])
    play.add_argument('--alias', nargs=2, action='append', default=[], metavar=('ROLE','TAG'))
    play.add_argument('--cast', type=Path, help='explicit origin and actor bindings instead of node order')
    play.add_argument('--stage-once', action='store_true', help='use native restage decisions with an unobstructed stage')
    play.add_argument('--paths', type=Path, help='named world XY offsets in cm over time')
    capture = sub.add_parser('placements')
    capture.add_argument('log', type=Path)
    capture.add_argument('--vary', action='store_true', help='also probe one changed input at a time')
    for cmd in (build, play, capture):
        cmd.add_argument('--out', required=True, type=Path)
        if cmd != build:
            cmd.add_argument('--exe', type=Path, default=Path('build-trilogy/Release/mevr-scene-predict.exe'))
    a = parser.parse_args()
    if a.mode == 'compile':
        if not math.isfinite(a.wait) or a.wait < 0:
            parser.error('Invalid wait')
        aliases = {role.casefold():tag.casefold() for role,tag in a.alias}
        if len(aliases) != len(a.alias) or (aliases and not a.calibrate):
            parser.error('Supply unique aliases with --calibrate')
        scene = compile_scene(a.game, a.scene, a.poses, a.scans, a.path, a.wait, a.calibrate, aliases)
        if a.baseline and (scene.get('calibration') or {}).get('mode') != 'cinema':
            parser.error('--baseline requires --calibrate with a cinema observation')
        with a.out.open('x', encoding='utf8') as f:
            f.write(encode(scene))
        print(a.scene, round(scene['seconds'], 3), 's,', len(scene['events']), 'events,',
              len(scene['curves']), 'curves, unbound', scene['unbound'])
    elif a.mode == 'placements':
        rows = [json.loads(l.split('director input: ', 1)[1]) for l in a.log.read_text(
            encoding='utf-8-sig', errors='replace').splitlines() if 'director input: ' in l]
        if not rows:
            parser.error('No pre-decision inputs')
        reports = placements(a.exe, rows, a.vary)
        with a.out.open('x', encoding='utf8') as f:
            f.write(encode(reports))
        print(len(rows), 'recorded requests,', sum(len(r['alternatives']) for r in reports), 'synthetic alternatives')
    else:
        scene = json.loads(a.scene.read_bytes())
        cast = json.loads(a.cast.read_bytes()) if a.cast else scene['initial']
        paths = json.loads(a.paths.read_bytes()) if a.paths else {'still': [[0,0,0]]}
        report = replay(scene, a.exe, paths, cast, a.hz, a.stage_once)
        report['bindings'] = 'explicit' if a.cast else ('calibrated and inferred' if scene.get('calibration') else 'inferred node order')
        digests = {hashlib.sha256(f.read_bytes()).hexdigest() for f in a.trail}
        if len(digests) != len(a.trail) or (scene.get('calibration') or {}).get('sha256') in digests:
            parser.error('Use distinct comparison trails separate from calibration')
        aliases = {role.casefold():tag.casefold() for role, tag in a.alias}
        if len(aliases) != len(a.alias) or set(aliases)-cast.keys():
            parser.error('Unknown or duplicate alias')
        report['checks'] = [dict(source=f.name, lines=compare(report, json.loads(f.read_bytes()), aliases)) for f in a.trail]
        payload = encode(report)
        template = Path(__file__).with_name('scene_sim.html').read_text(encoding='utf8')
        a.out.mkdir(parents=True, exist_ok=False)
        (a.out/'replay.json').write_text(payload, encoding='utf8')
        (a.out/'index.html').write_text(template.replace('/*REPLAY*/', payload.replace('<', r'\u003c')), encoding='utf8')
        print({k: (len(v['frames']), v['turns']) for k,v in report['runs'].items()})


if __name__ == '__main__':
    main()

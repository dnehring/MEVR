# SPDX-License-Identifier: MIT
"""Private, offline perspective and plan views of recorded dialogue."""
from collections import Counter
import json
import math
from pathlib import Path

import scene_audit as audit
import scene_director as director


def point(v):
    return isinstance(v, (list, tuple)) and len(v) == 3 and all(
        isinstance(x, (int, float)) and math.isfinite(x) for x in v)


def identity(p):
    return p.get('id') or p.get('name')


def project(head, eyes, yaw, scale, hfov):
    """UE horizontal axes, level view. Coordinates start at the upper left."""
    x, y, up = [(a-b)/scale for a, b in zip(head, eyes)]
    c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    depth, right = x*c+y*s, y*c-x*s
    actor = dict(depth=round(depth, 4), right=round(right, 4), up=round(up, 4),
                 distance=round(math.hypot(x, y, up), 3),
                 bearing=round(math.degrees(math.atan2(right, depth)), 2), box=None)
    if depth <= .1:
        return actor
    k = .5/(depth*math.tan(math.radians(hfov/2)))
    u, v = .5+right*k, .5-up*k*16/9
    # Head and upper torso proxies. Keep depth and height separate from pawn origins.
    actor['box'] = [round(n, 6) for n in (u, v, .10*k, .13*k*16/9)]
    actor['torso'] = [round(n, 6) for n in (u, v+.40*k*16/9, .23*k, .27*k*16/9)]
    return actor


def framing(focus, cast):
    if focus is None:
        return 'unknown', None
    if not focus['box']:
        return ('behind' if focus['depth'] <= 0 else 'near_plane'), None
    u, v, w, h = focus['box']
    if not (0 <= u <= 1 and 0 <= v <= 1):
        return 'off_frame', None
    for p in sorted(cast, key=lambda item: item['depth']):
        if p is focus or not p['box'] or p['depth'] >= focus['depth']:
            continue
        for x, y, a, b in (p['box'], p['torso']):
            if abs(x-u) <= a and abs(y-v) <= b:
                return 'overlap', p['id']
    if min(u, 1-u) < w or min(v, 1-v) < h:
        return 'clipped', None
    return 'framed', None


def subject(st):
    people = st['people']
    sp = [p for p in people if p.get('role') == 'speaker']
    li = [p for p in people if p.get('role') == 'listener']
    if len(sp) != 1 or len(li) != 1:
        return None
    actor = li[0] if sp[0].get('shepard') else sp[0]
    if actor.get('shepard') or actor.get('hidden') or audit.lying(actor):
        return None
    return actor


def frame(st, actor, hfov, shift=(0, 0), unturned=False):
    player = st.get('player') or {}
    eyes, yaw = player.get('eyes'), player.get('yaw')
    scale = st.get('unitsPerMeter', 100)
    if (not point(eyes) or not isinstance(yaw, (int, float)) or not math.isfinite(yaw)
            or not isinstance(scale, (int, float)) or not math.isfinite(scale) or scale <= 0
            or (unturned and player.get('turnedDeg') is None)):
        return dict(state='unknown', cast=[], reason='camera')
    if unturned:
        yaw -= player['turnedDeg']
    eye = [eyes[0]+scale*shift[0], eyes[1]+scale*shift[1], eyes[2]]
    cast, focus, missing = [], None, 0
    ids = Counter(identity(p) for p in st['people'])
    for p in st['people']:
        if p.get('shepard') or p.get('hidden') or audit.lying(p):
            continue
        if not point(p.get('head')) or not identity(p) or ids[identity(p)] != 1:
            missing += 1
            continue
        a = project(p['head'], eye, yaw, scale, hfov)
        a.update(id=identity(p), name=p.get('name') or identity(p), role=p.get('role'),
                 inSight=p.get('inSight'), faceOff=(p.get('face') or {}).get('toYouDeg'))
        if point(p.get('at')):
            a['rangeM'] = round(math.dist(eye[:2], p['at'][:2])/scale, 3)
        cast.append(a)
        if actor is p:
            focus = a
    state, blocker = framing(focus, cast)
    if focus and focus['distance'] > audit.FACE_REACH_UNITS/100:
        state, blocker = 'remote', None
    target = ((actor or {}).get('gameLook') or {}).get('target')
    matches = [p for p in cast if target and target in (p['id'], p['name']) and p is not focus]
    target_state = 'unknown'
    if actor and audit.meant_for_you(actor):
        target_state = 'player'
    elif len(matches) == 1:
        target_state = framing(matches[0], cast)[0] if matches[0]['distance'] <= audit.FACE_REACH_UNITS/100 else 'remote'
    nearest = min((math.dist(eye[:2], p['at'][:2])/scale for p in st['people']
                   if not p.get('shepard') and not p.get('hidden') and point(p.get('at'))
                   and not audit.lying(p)), default=None)
    return dict(state=state, targetState=target_state, blocker=blocker, cast=cast, missingHeads=missing, nearestM=nearest,
                recordedSight=focus['inSight'] if focus else None,
                focus=focus['id'] if focus else None, distanceM=focus['distance'] if focus else None,
                bearing=focus['bearing'] if focus else None, rangeM=focus.get('rangeM') if focus else None)


def sight_limit(game, actor):
    """Current InHeadView limits under the level-yaw assumption. No collision trace."""
    if actor['distance'] > 12:
        return 'range'
    depth = actor['depth']
    if depth <= .05:
        return 'depth'
    if abs(actor['right']) > .70*depth:
        return 'horizontal'
    ratio = {'LE1': 1, 'LE2': 9/16, 'LE3': 2216/3072}.get(game)
    if ratio and abs(actor['up']) > .70*depth*ratio:
        return 'vertical'
    return 'unexplained'


def comparable(r):
    return r['settled'] and all(r.get(k) not in (None, 'unknown', 'remote') for k in ('state', 'left', 'right'))


def score_views(frames, keys):
    """Hold denominators fixed for any later candidate comparison."""
    common = [r for r in frames if comparable(r)]
    pairs = [r for r in common if all(v.get('targetState') not in (None, 'unknown', 'remote', 'player')
             for v in (r, r['alternatives']['left'], r['alternatives']['right']))]
    scores = {}
    for key in keys:
        def at(r):
            return r if key == 'state' else r['alternatives'].get(key, {})
        ranges = [at(r)['nearestM'] for r in frames if at(r).get('nearestM') is not None]
        scores[key] = dict(framed=sum(at(r)['state'] == 'framed' for r in common),
                           bothFramed=sum(at(r)['state'] == at(r)['targetState'] == 'framed' for r in pairs),
                           gained=sum(at(r)['state'] == 'framed' and r['state'] != 'framed' for r in common),
                           lost=sum(at(r)['state'] != 'framed' and r['state'] == 'framed' for r in common),
                           nearestM=round(min(ranges), 3) if ranges else None,
                           closeSamples=sum(d < .5 for d in ranges))
    return len(common), len(pairs), scores


def continuity(records, frames, stages):
    """Context for existing audit flags. Never downgrade a finding based on track metadata."""
    events = []

    def cast(st):
        return st['people'] + (st.get('others') or [])

    def add(i, actor, kind, observed, detail):
        st = records[i]
        prev = records[i-1] if i else None
        linked = bool(prev and 0 < st['seconds'] - prev['seconds'] <= 3
                      and prev.get('cut') == st.get('cut') and st.get('tag') not in ('begin', 'after-dip', 'moment-begin'))
        key = actor.get('id') if actor else None
        matches = [p for p in cast(st) if key and p.get('id') == key]
        earlier = [p for p in cast(prev) if key and p.get('id') == key] if linked else []
        stable = len(earlier) == 1 and (len(matches) == 1 or (kind in ('missing', 'identity_gap') and not matches))
        timing = 'sample' if observed == st['seconds'] else 'unresolved'
        if (stable and len(matches) == 1 and isinstance(observed, (float, int))
                and prev['seconds'] < observed < st['seconds'] and prev.get('entry') == st.get('entry')
                and earlier[0].get('role') == matches[0].get('role')
                and not earlier[0].get('hidden') and not matches[0].get('hidden')):
            timing = 'bracketed'
        stage = stages[frames[i]['stage']]
        cues = []
        if (kind == 'turn' and stable and observed == st['seconds'] and stage['subject'] == key
                and stage.get('match') == 'entry' and stage['role'] == 'speaker'):
            cues = stage.get('cues', [])
        events.append(dict(index=i, before=i-1 if linked else None, seconds=st['seconds'], observed=observed,
                           actor=key, kind=kind, detail=detail, entry=st.get('entry'),
                           previousEntry=prev.get('entry') if linked else None,
                           role=actor.get('role') if actor else None, cues=cues,
                           timing=timing, comparable=stable and timing != 'unresolved' and st.get('entry') is not None
                           and prev.get('entry') is not None))

    # The motion counter is cumulative. Only its first event has a timestamp and actor.
    for st, _, who in audit.motion_findings(records):
        motion = st['motion']
        detail = motion.get('poseJumpWhat') or 'unknown'
        actors = [p for p in cast(st) if who and who in (p.get('name'), p.get('id'))]
        add(next(i for i, sample in enumerate(records) if sample is st),
            actors[0] if len(actors) == 1 else None, 'turn' if detail.startswith('yaw ') else 'pose',
            motion.get('poseJumpAtS'), detail)
    for i, (prev, st) in enumerate(zip(records, records[1:]), 1):
        for actor in audit.vanished_in_view(prev, st):
            kind, detail = 'missing', 'Object not found in next sample'
            if any(identity(p) == identity(actor) and p.get('hidden') for p in cast(st)):
                kind, detail = 'hidden', 'Hidden flag set'
            elif actor.get('id') and actor.get('name') and point(actor.get('at')):
                # A participant can move to the less detailed bystander list at the end
                # of a scene. Flag loss of identity without asserting it is the same pawn.
                named = [p for p in cast(st) if p.get('name') == actor['name']]
                if (len(named) == 1 and not named[0].get('id') and not named[0].get('hidden')
                        and named[0].get('at') == actor['at']
                        and sum(p.get('name') == actor['name'] for p in cast(prev)) == 1):
                    kind, detail = 'identity_gap', 'Same name and position without an object ID'
            add(i, actor, kind, st['seconds'], detail)
    return sorted(events, key=lambda e: e['index'])


def evaluate(records, lines, hfov=90):
    """Never bridge a cut, target handoff, entry boundary or sampling gap."""
    frames, stages = [], []
    previous = lower = None
    yaw = records[0]['player'].get('yaw') if records else None
    for i, (st, settled) in enumerate(zip(records, audit.settled_flags(records))):
        actor = subject(st)
        entry, t = st.get('entry'), st['seconds']
        roles = tuple(sorted((p.get('role'), identity(p) or '') for p in st['people']
                             if p.get('role') in ('speaker', 'listener')))
        target = ((actor or {}).get('gameLook') or {}).get('target')
        key = (entry, st.get('cut'), roles, target)
        gap = i == 0 or not 0 < t-records[i-1]['seconds'] <= 3
        if gap:
            lower = None
        elif records[i-1].get('entry') != entry:
            lower = records[i-1]['seconds'] if records[i-1].get('entry') is not None else None
        if gap or key != previous or st.get('tag') in ('begin', 'after-dip', 'moment-begin'):
            stages.append(dict(first=i, entry=entry, cut=st.get('cut'), target=target,
                               role=actor.get('role') if actor else None, subject=identity(actor) if actor else None))
        stage = stages[-1]
        stage['last'] = i
        stage['lineUpperS'] = t-lower if lower is not None else None
        row = frame(st, actor, hfov)
        sight = row.get('recordedSight')
        row['comparison'] = 'unrated'
        if settled and isinstance(sight, bool) and row['state'] in ('framed', 'behind', 'off_frame', 'overlap'):
            if row['state'] == 'framed':
                row['comparison'] = 'both_positive' if sight else 'projection_only'
                if not sight:
                    focus = next(p for p in row['cast'] if p['id'] == row['focus'])
                    row['sightLimit'] = sight_limit(st.get('game', 'LE1'), focus)
            else:
                row['comparison'] = 'record_only' if sight else 'both_negative'
        row.update(seconds=t, settled=settled, stage=len(stages)-1, entry=entry, alternatives={},
                   target=target, unturned=frame(st, actor, hfov, unturned=True)['state'])
        # Compare the same cast from fixed world offsets, never rotate toward a speaker.
        if isinstance(yaw, (int, float)) and math.isfinite(yaw):
            angle = math.radians(yaw)
            for name, offset in [('left', -.4), ('right', .4)]:
                alt = frame(st, actor, hfov, (-offset*math.sin(angle), offset*math.cos(angle)))
                row[name] = alt['state']
                row[name+'NearestM'] = alt.get('nearestM')
                row['alternatives'][name] = alt
        frames.append(row)
        previous = key
    for stage in stages:
        start, stop = stage['first'], stage['last']+1
        segment = frames[start:stop]
        stage.update(start=segment[0]['seconds'], end=segment[-1]['seconds'])
        line = lines.get(stage['entry'])
        if line and stage['role'] == 'speaker':
            speakers = [subject(r) for r in records[start:stop]]
            listener = next(p for p in records[start]['people'] if p.get('role') == 'listener')
            match = director.classify(dict(actor=1, peer=0 if listener.get('shepard') else 2, role='speaker'),
                                      stage['entry'], lines)
            stage['match'] = match['match']
            if all(speakers) and match['match'] == 'entry':
                stage['cues'] = director.speaker_window(line, [dict(owner=p.get('owner'), lineUpperS=stage['lineUpperS'])
                                                               for p in speakers])['cues']
        # Compare only common settled samples. Do not count missing observations as wins.
        valid = [r for r in segment if comparable(r)]
        stage['comparable'] = len(valid)
        stage['framed'] = {k: sum(r[k] == 'framed' for r in valid) for k in ('state', 'left', 'right')}
        stage['repeat'] = sorted({a['state'] for a, b in zip(segment, segment[1:])
                                  if a['settled'] and b['settled'] and a['state'] == b['state']
                                  and a['state'] not in ('framed', 'unknown', 'remote')})
    count, pairs, scores = score_views(frames, ('state', 'left', 'right'))
    return dict(hfov=hfov, frames=frames, stages=stages, comparable=count, pairs=pairs, scores=scores,
                continuity=continuity(records, frames, stages),
                sightComparison=Counter(r['comparison'] for r in frames),
                projectionOnlyLimits=Counter(r['sightLimit'] for r in frames if 'sightLimit' in r),
                states=Counter(r['state'] for r in frames),
                repeats=Counter(k for s in stages for k in s['repeat']))


def render(path, report):
    template = Path(__file__).with_name('scene-view.html').read_text(encoding='utf8')
    encoded = json.dumps(report, allow_nan=False).replace('<', '\\u003c')
    page = template.replace('/*DATA*/', encoded)
    if not path.exists():
        with path.open('x', encoding='utf8') as f:
            f.write(page)
    elif path.read_text(encoding='utf8') != page:
        raise ValueError('View changed. Use a new output directory.')
    return path

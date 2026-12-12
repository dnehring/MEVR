# SPDX-License-Identifier: MIT
"""Compare zero-time stage keys with recorded Shepard transforms, offline only."""
import math

import scene_view as view


def is_player(event):
    return (event.get('actor') or '').casefold() == 'player'


def mark(track):
    """A node at the start of a line is ambiguous until witnessed in a play."""
    events = [e for e in track['placements'] if is_player(e)]
    gestures = [e for e in track['gestures'] if is_player(e)]
    if any(e.get('snap') or max(e.get('clipExcursionCm', {}).values(), default=0) >= 30 for e in gestures):
        return 'animation', None
    if not events:
        return 'none', None
    if any(e.get('t') is None for e in events):
        return 'unknown_time', None
    if any(e['t'] != 0 for e in events) or len(events) != 1:
        return 'timed_or_multiple', None
    if not events[0].get('node'):
        return 'facing_only', None
    if gestures or 'paired_animation' in track['cues']:
        return 'coupled_action', None
    return 'initial', (events[0]['node'].casefold(), events[0].get('yaw'))


def witness(records, first, last):
    """The last requested point can persist. A stationary eye alone proves nothing."""
    if first == 0 or last == len(records)-1:
        return dict(reason='unbracketed')
    samples = records[first-1:last+2]
    if any(not 0 < b['seconds']-a['seconds'] <= 3 or a.get('cut') != b.get('cut')
           for a, b in zip(samples, samples[1:])):
        return dict(reason='gap_or_cut')
    pawns = [[p for p in r['people'] if p.get('shepard')] for r in samples]
    if any(len(ps) != 1 for ps in pawns):
        return dict(reason='missing_pawn')
    actors = [ps[0] for ps in pawns]
    if not actors[0].get('id') or any(a.get('id') != actors[0]['id'] or not view.point(a.get('at'))
                                      or a.get('yaw') is None for a in actors):
        return dict(reason='unverified_pawn')
    if any(r.get('unitsPerMeter') != 100 for r in samples):
        return dict(reason='scale')
    travel = max(math.dist(a['at'], actors[0]['at']) for a in actors)
    turn = max(abs(math.remainder(a['yaw']-actors[0]['yaw'], 360)) for a in actors)
    result = dict(travelCm=round(travel, 2), turnDeg=round(turn, 2))
    if travel > 5 or turn > 5:
        return dict(result, reason='pawn_change')
    players = [r['player'] for r in samples]
    origin = players[0].get('boundary')
    wanted = players[1].get('sceneWants')
    if 'sceneWants' not in players[0] or not view.point(origin) or not view.point(wanted):
        return dict(result, reason='missing_request')
    if any(not view.point(p.get('boundary')) or math.dist(origin, p['boundary']) > 5 for p in players):
        return dict(result, reason='boundary_change')
    if any(not view.point(p.get('sceneWants')) or math.dist(wanted, p['sceneWants']) > 5 for p in players[1:]):
        return dict(result, reason='request_change')
    gap = math.dist(wanted[:2], origin[:2])
    result['boundaryGapCm'] = round(gap, 2)
    if gap > 5:
        return dict(result, reason='different_mark')
    prior = players[0].get('sceneWants')
    if prior is not None and (not view.point(prior) or math.dist(prior, wanted) > 5):
        return dict(result, reason='request_change')
    return dict(result, reason='stable', newRequest=prior is None)


def evidence(records, lines, report):
    """Merge gaze-only changes within one reply before checking the outgoing edge."""
    spans = []
    for stage in report['stages']:
        key = (stage['entry'], stage['role'], stage['subject'], stage['cut'])
        if spans and key == spans[-1]['key'] and 0 < stage['start']-spans[-1]['end'] <= 3:
            spans[-1].update(last=stage['last'], end=stage['end'])
        else:
            spans.append(dict(key=key, first=stage['first'], last=stage['last'], end=stage['end']))
    events = []
    for i, span in enumerate(spans):
        entry, role, _, _ = span['key']
        line = lines.get(entry)
        if not line or not role:
            continue
        first, last = span['first'], span['last']
        event = dict(entry=entry, first=first, last=last, reply=role == 'listener')
        if role == 'listener':
            nxt = spans[i+1] if i+1 < len(spans) else None
            edges = []
            if nxt and nxt['key'][1] == 'speaker' and 0 < records[nxt['first']]['seconds']-span['end'] <= 3:
                edges = [r for r in line.get('replies', []) if nxt['key'][0] in r.get('next', [])]
            if len(edges) != 1 or not edges[0].get('track'):
                events.append(dict(event, kind='unknown_reply'))
                continue
            line = edges[0]['track']
            event['replyIndex'] = edges[0]['index']
            if set(line['cues']) - {'shot_change', 'performance', 'authored_facing'}:
                events.append(dict(event, kind='reply_action'))
                continue
        kind, signature = mark(line)
        if kind == 'none':
            continue
        event.update(kind=kind, signature=signature)
        if kind == 'initial':
            event.update(witness(records, first, last))
        events.append(event)
    # Require a fresh request and its identical repetition on another line.
    repeated = (len(events) >= 2 and all(e.get('reason') == 'stable' for e in events)
                and len({e['signature'] for e in events}) == 1
                and len({(e['entry'], e.get('replyIndex')) for e in events}) > 1
                and events[0]['newRequest'] and not any(e['newRequest'] for e in events[1:]))
    if repeated:
        # No unseen resets, branch cuts or later changes in the requested position.
        tail = records[events[0]['first']:]
        wanted = tail[0]['player']['sceneWants']
        repeated = all(r.get('tag') not in ('begin', 'after-dip', 'moment-begin')
                       and view.point(r['player'].get('sceneWants'))
                       and math.dist(r['player']['sceneWants'], wanted) <= 5
                       and r.get('cut') == tail[0].get('cut') for r in tail)
        repeated &= all(0 < b['seconds']-a['seconds'] <= 3 for a, b in zip(tail, tail[1:]))
    return dict(repeatedSetup=bool(repeated), events=events)

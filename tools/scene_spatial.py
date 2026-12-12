# SPDX-License-Identifier: MIT
"""Compare offline alternatives at a recorded beat. No game commands or model calls."""
import hashlib
import json
import math
import subprocess

import scene_audit as audit


def observation(st, p, settled):
    """Private geometry for the native predictor. Never merged into model inputs."""
    at, head = p.get('at'), p.get('head')
    others = [q for q in st['people'] if q is not p and not q.get('shepard')
              and q.get('at') and not q.get('hidden') and not audit.lying(q)]
    player = st['player']
    return dict(eyes=player['eyes'], at=at, headAbove=head[2]-at[2] if head and at else None,
                walks=p.get('walks'), yaw=p.get('yaw'), owner=p.get('owner', True),
                composed=bool(st.get('staged') or (st.get('authored') or {}).get('kept')),
                viewYaw=player['yaw'], playerYaw=player['yaw'] - (player.get('turnedDeg') or 0), settled=settled,
                playerDirected=audit.meant_for_you(p), cut=st.get('cut'),
                elsewhere=audit.addresses_another(st, p), fixed=audit.holds_pose(p),
                moving=(p.get('walk') or {}).get('phase') not in (None, 'arrived'),
                bodyTarget=(p.get('gameLook') or {}).get('target') == 'Shepard',
                gap=player.get('bodyFromEyesM'), others=[q['at'] for q in others],
                identities=[q.get('id') or q['name'] for q in others], seconds=st['seconds'],
                scale=st.get('unitsPerMeter', 100))


def predict(exe, groups):
    frames = [frame for group in groups for frame in group]
    if not frames:
        return
    data = ''.join(json.dumps({k: v for k, v in f.items() if k not in ('facts', 'identities')},
                             allow_nan=False)+'\n' for f in frames)
    proc = subprocess.run([str(exe), '--spatial'], input=data, capture_output=True, text=True, check=True)
    for frame, line in zip(frames, proc.stdout.splitlines(), strict=True):
        frame['facts'] = json.loads(line)


def clearance(start, end, p):
    """Minimum planar separation from the entire approach, in centimetres."""
    dx, dy = end[0]-start[0], end[1]-start[1]
    u = ((p[0]-start[0])*dx + (p[1]-start[1])*dy) / max(1e-9, dx*dx+dy*dy)
    u = min(1, max(0, u))
    return math.hypot(p[0]-start[0]-u*dx, p[1]-start[1]-u*dy)


def swept_distance(a, b, c, d):
    """Conservatively intersect both path segments, even if traversed at different times."""
    def side(p, q, r):
        return (q[0]-p[0])*(r[1]-p[1]) - (q[1]-p[1])*(r[0]-p[0])
    if side(a, b, c)*side(a, b, d) < 0 and side(c, d, a)*side(c, d, b) < 0:
        return 0
    return min(clearance(a, b, c), clearance(a, b, d), clearance(c, d, a), clearance(c, d, b))


def planar_pair(f, end):
    """Sensitivity probe only. Shift 3.2 cm each way along the recorded view's right axis."""
    yaw = math.radians(f.get('viewYaw', f['playerYaw']))
    eyes = f['eyes']
    result = []
    for offset in (-3.2, 3.2):
        eye = [eyes[0]-offset*math.sin(yaw), eyes[1]+offset*math.cos(yaw), eyes[2]]
        result.append(audit.blocked([eye, end]+f['others'], 0, 1) is not None)
    return result


def path_rejection(start, end, frames, seconds):
    # An optimistic straight-line test at 1.4 m/s. Never certifies an AI route.
    if math.dist(start[:2], end[:2]) > seconds * 140:
        return 'travel_time'
    for before, after in zip(frames, frames[1:]):
        if swept_distance(start, end, before['eyes'], after['eyes']) < min(70, math.dist(start[:2], before['eyes'][:2])) - 1e-6:
            return 'player_path'
        previous = dict(zip(before['identities'], before['others']))
        current = dict(zip(after['identities'], after['others']))
        if previous.keys() != current.keys() or len(previous) != len(before['others']) or len(current) != len(after['others']):
            return 'cast_changed'
        if any(swept_distance(start, end, previous[k], current[k]) < 75 for k in current):
            return 'occupied_path'
    for f in frames:
        eye = f['eyes']
        if math.dist(end[:2], eye[:2]) < 95 or math.dist(end[:2], eye[:2]) > 400:
            return 'distance'
        if clearance(start, end, eye) < min(70, math.dist(start[:2], eye[:2])) - 1e-6:
            return 'player_path'
        if any(clearance(start, end, q) < 75 for q in f['others']):
            return 'occupied_path'
        if audit.blocked([eye, end]+f['others'], 0, 1) is not None:
            return 'still_blocked'
        if any(planar_pair(f, end)):
            return 'offset_sightline'
        if any(audit.blocked([eye, q, end], 0, 1) is not None for q in f['others']):
            return 'new_occlusion'
    return None


def face_windows(samples, frames):
    """Only continuous off-axis time while a look is owed counts toward dwell."""
    windows = []
    first = None
    for i, (row, f) in enumerate(zip(samples, frames, strict=True)):
        owed = f['facts']['owed'] and f['playerDirected'] and not f['elsewhere'] and row[5] == 0 and not row[6]
        if first is not None and (not owed or f['cut'] != frames[i-1]['cut'] or not f['settled']
                                  or not 0 < row[0] - samples[i-1][0] <= 3):
            first = None
        if not owed or not f['settled'] or row[4] is None:
            first = None
            continue
        if row[4] <= audit.FACE_OFF_DEG:
            if first is not None and windows and windows[-1]['first'] == first:
                windows[-1]['recovered'] = True
            first = None
            continue
        if first is None:
            first = i
        elif row[0] - samples[first][0] >= audit.AVERSION_S:
            if windows and windows[-1]['first'] == first:
                windows[-1]['last'] = i
            else:
                windows.append(dict(first=first, last=i, recovered=False))
    return windows


def rank(beat, intent, decision, frames):
    """Minimize residual confirmed defects, then intervention. Hold on uncertainty."""
    facts = [f['facts'] for f in frames]
    known = bool(facts) and all(x['known'] and f['scale'] == 100 for x, f in zip(facts, frames))
    span = frames[-1]['seconds'] - frames[0]['seconds'] if frames else 0
    reasons = []
    if not known or len(frames) < 2 or span < 1:
        reasons.append('insufficient_geometry_or_dwell')
    if intent['match'] != 'entry':
        reasons.append('unconfirmed_track')
    if beat['peer'] != 0 or beat['actor'] <= 0 or decision['label'] == 'protect':
        reasons.append('protected_focus')
    if any(f['composed'] for f in frames):
        reasons.append('authored_formation')
    if any(f['moving'] for f in frames):
        reasons.append('active_walk')
    if any(not f['settled'] for f in frames) or len({f['cut'] for f in frames}) > 1:
        reasons.append('transition')
    if any(f['elsewhere'] for f in frames) or any(row[5] != 0 or row[6] for row in beat['samples']):
        reasons.append('uncertain_target')
    cues = set(intent.get('speakerWindow', intent)['cues'])
    if cues & {'paired_animation', 'travel_with_placement', 'pose_snap'}:
        reasons.append('authored_action')
    if decision['reason'] in ('discontinuous', 'missing_face', 'ambiguous_role', 'remote'):
        reasons.append('unreliable_attention')
    defects = set()
    behind = [i for i, f in enumerate(frames) if f['facts'].get('behind')]
    qualifying = [i for i in behind if frames[i]['settled'] and frames[i]['playerDirected']
                  and not frames[i]['elsewhere'] and beat['role'] == 'speaker']
    if any(b == a+1 and frames[a]['cut'] == frames[b]['cut'] for a, b in zip(qualifying, qualifying[1:])):
        defects.add('speaker_behind')
    exempt = known and all(not x['owed'] for x in facts)
    diverted = decision['label'] == 'diverted'
    windows = face_windows(beat['samples'], frames) if known and diverted else []
    misses = [w for w in windows if not w['recovered']]
    outside = known and diverted and all(not f['owed'] or s[4] <= audit.FACE_OFF_DEG
                                          for f, s in zip(facts, beat['samples']))
    if misses or (diverted and not known):
        defects.add('face')
    elif diverted and not outside:
        reasons.append('recovered' if windows else 'insufficient_continuous_attention')
    if known and len(frames) >= 2 and span >= 1:
        if not exempt and all(f['bodyTarget'] and f['gap'] is not None and f['gap'] >= audit.LOOK_AWAY_M for f in frames):
            defects.add('wrong_target')
        if all(x['near'] for x in facts):
            defects.add('personal_space')
        if beat['role'] == 'speaker' and all(x['blocked'] for x in facts):
            defects.add('occlusion')
    if not defects:
        reasons.append('no_sustained_defect')
    choices = []

    def offer(action, resolves=(), veto=(), **details):
        blocked = list(dict.fromkeys([*reasons, *veto])) if action != 'preserve' else []
        residual = sorted(defects if blocked else defects.difference(resolves))
        choices.append(dict(action=action, veto=blocked, residual=residual,
                            score=None if blocked else [len(residual), len(choices)], **details))

    offer('preserve')
    held = not known or any(x['mobility'] != 'standing' for x in facts)
    attention = [] if known and all(x['owed'] for x in facts) else ['outside_attention']
    offer('eye_target', ['wrong_target'], attention + ([] if 'wrong_target' in defects else ['no_sustained_target_error']))
    affected = [facts[i] for w in misses for i in range(w['first'], w['last']+1)]
    head = max((x.get('headResidual', 180) for x in affected), default=180)
    face = [] if 'face' in defects else ['no_face_defect']
    if 'performance' in cues:
        face.append('authored_performance')
    if 'wrong_target' in defects:
        face.append('resolve_target_first')
    offer('head', ['face'], face + (['neck_reach'] if head > audit.FACE_OFF_DEG else []),
          predictedMaxOffDeg=head, intervals=misses)
    body = ['held_pose'] if held else []
    if cues & {'authored_facing', 'placement_key', 'clip_travel'}:
        body.append('director_controls_body')
    turn = list(body)
    if not known or not all(x['turnAllowed'] for x in facts):
        turn.append('turn_gate')
    turns = [x.get('turnDeg', 0) for x in facts]
    if turns and min(turns) < 0 < max(turns):
        turn.append('direction_reversal')
    degrees = max(map(abs, turns), default=0)
    if any(1 + degrees / 60 > frames[w['last']]['seconds'] - frames[w['first']]['seconds'] for w in misses):
        turn.append('turn_time')
    residual = max((x.get('turnResidual', 180) for x in facts), default=180)
    if residual > audit.FACE_OFF_DEG:
        turn.append('turn_insufficient')
    offer('body', ['face'], attention + face + turn, predictedMaxOffDeg=residual, maxTurnDeg=degrees)
    walk = list(body)
    if 'performance' in cues:
        walk.append('authored_performance')
    if any(f['owner'] is not False for f in frames):
        walk.append('owner_stays')
    if not defects.intersection({'personal_space', 'occlusion'}):
        walk.append('no_position_defect')
    if known and any(math.dist(f['at'][:2], frames[0]['at'][:2]) > 30 for f in frames):
        walk.append('actor_in_motion')
    tested, site = {}, None
    if not (reasons or walk):
        for end in facts[0]['sites']:
            why = path_rejection(frames[0]['at'], end, frames, span)
            if why is None:
                site = end
                break
            tested[why] = tested.get(why, 0)+1
        if site is None:
            walk.append('no_clear_site')
    # Even a clear projection needs live floor, wall, navigation and stereo checks.
    offer('reposition', ['personal_space', 'occlusion'], walk + ['requires_live_route'],
          provisionalSite=site, rejectedSites=tested)
    offer('cinema', (), ['presence_policy_only'])
    best = min((c for c in choices if c['score'] is not None), key=lambda c: c['score'])
    if best['action'] != 'preserve':
        status = 'forecast_correction'
    elif site is not None:
        status = 'verify_route'
    elif defects:
        status = 'unresolved'
    elif exempt or outside or 'recovered' in reasons or decision['label'] == 'protect':
        status = 'protected'
    elif decision['label'] == 'unknown' or set(reasons) - {'no_sustained_defect'}:
        status = 'insufficient_evidence'
    else:
        status = 'no_detected_defect'
    start_key = move_key = None
    pair = None
    if 'occlusion' in defects or site is not None:
        start = frames[0]
        pair = [planar_pair(f, f['at']) for f in frames]
        start_key = hashlib.sha256(json.dumps([start['at'], start['eyes']]).encode()).hexdigest()
        if site is not None:
            move_key = hashlib.sha256(json.dumps([start_key, site]).encode()).hexdigest()
    return dict(start=beat['start'], span=round(span, 2), decision=best['action'], attentionExempt=exempt,
                startKey=start_key, moveKey=move_key, offsetBlocked=pair,
                behindSamples=behind, directedBehindSamples=qualifying, faceWindows=windows, outsideOnly=outside,
                status=status, residual=best['residual'], rawAttention=decision['label'],
                defects=sorted(defects), constraints=reasons, choices=choices,
                provisional=site is not None, held=held if known else None)


def displaced_target_control(beat, intent, decision, frames, observed):
    """Change only the target and body gap after computing facts from the recorded cast.
    No time, line, angle, placement, pose or motion changes. Never modify a source frame.
    """
    if decision['label'] != 'aligned' or observed['defects'] or intent['match'] != 'entry':
        return None
    changed = [dict(f, bodyTarget=True, gap=audit.LOOK_AWAY_M + .1) for f in frames]
    candidate = rank(beat, intent, decision, changed)
    return dict(injected='body_target_60cm', decision=candidate['decision'],
                status=candidate['status'], veto=candidate['choices'][1]['veto'])

# SPDX-License-Identifier: MIT
"""Offline search over constant opening offsets. No runtime commands."""
from collections import Counter
import math

import scene_audit as audit
import scene_marks as marks
import scene_spatial as spatial
import scene_view as view


GRID_CM = (-40, -20, 0, 20, 40)
PLAYER_MARGIN = .95
CAST_MARGIN = .75


def visible(st):
    return [p for p in st['people'] if not p.get('shepard') and not p.get('hidden') and not audit.lying(p)]


def restrictions(records, lines, report, actor, evidence=None):
    """Reject moving a track whose ownership, timing or geometry is uncertain."""
    reasons = set()
    confirmed = evidence['events'] if actor is None and evidence and evidence['repeatedSetup'] else []
    line_samples, reply_samples = set(), set()
    for e in confirmed:
        indices = range(e['first'], e['last']+1)
        if e['reply']:
            reply_samples.update(indices)
            # The entry index stays on the preceding line during Shepard's reply.
            # Do not apply the same witnessed key to both tracks.
            previous = e['first']-1
            if previous in line_samples and records[previous].get('entry') == e['entry']:
                line_samples.update(indices)
        else:
            line_samples.update(indices)
    for i, (st, row) in enumerate(zip(records, report['frames'], strict=True)):
        line = lines.get(st.get('entry'))
        stage = report['stages'][row['stage']]
        if not line or stage.get('match') == 'role_conflict':
            reasons.add('unverified_entry')
        if st.get('staged') or (st.get('authored') or {}).get('kept'):
            reasons.add('kept_formation')
        if st.get('opening') == 'moment' or st.get('walkAlong') or st['player'].get('detached'):
            reasons.add('scripted_path')
        if row['state'] in ('remote', 'unknown') or row.get('missingHeads'):
            reasons.add('missing_geometry')
        if any(not view.point(p.get('at')) for p in visible(st)):
            reasons.add('missing_origin')
        if not line:
            continue
        if stage.get('role') == 'listener' and i not in reply_samples:
            # The active reply is not necessarily the entry's own performance.
            replies = line.get('replies', [])
            following = stage['last']+1
            if following < len(records) and 0 < records[following]['seconds']-stage['end'] <= 3:
                edges = [r for r in replies if records[following].get('entry') in r.get('next', [])]
                if len(edges) == 1 and report['stages'][report['frames'][following]['stage']]['role'] == 'speaker':
                    replies = edges
            if not replies or any(not r.get('track') for r in replies):
                reasons.add('unverified_reply')
            elif any(set(r['track']['cues']) - ({'shot_change'} if actor else {'shot_change', 'performance'}) or
                     any(actor is not None or (e.get('actor') or '').casefold() == 'player'
                         for e in r['track']['placements']) for r in replies):
                reasons.add('authored_reply')
        if 'paired_animation' in line['cues']:
            reasons.add('paired_action')
        if actor is None:
            # Translation preserves all cast tracks but can break a player mark.
            if i in line_samples:
                continue
            for e in line['placements'] + line['gestures']:
                if (e.get('actor') or '').casefold() != 'player':
                    continue
                if (e.get('node') or e.get('yaw') is not None or e.get('snap')
                        or max(e.get('clipExcursionCm', {}).values(), default=0) >= 30):
                    reasons.add('authored_player_mark')
            continue
        people = [p for p in visible(st) if view.identity(p) == actor]
        if len(people) != 1:
            reasons.add('cast_changed')
            continue
        p = people[0]
        if p.get('owner') is not False or p.get('walks') is not True or audit.holds_pose(p):
            reasons.add('fixed_actor')
        if i and view.point(p.get('at')):
            prior = next((q for q in visible(records[i-1]) if view.identity(q) == actor), None)
            if prior and view.point(prior.get('at')) and math.dist(prior['at'], p['at']) > .30*st.get('unitsPerMeter', 100):
                reasons.add('actor_in_motion')
        if (p.get('walk') or {}).get('phase') not in (None, 'arrived'):
            reasons.add('active_walk')
        if p.get('role') == 'speaker' and stage.get('match') == 'entry':
            cues = stage['cues']
        else:
            # Without a unique binding, the line may control this actor.
            cues = line['cues']
        if set(cues) - {'shot_change'}:
            reasons.add('authored_actor')
    return sorted(reasons)


def offset_record(st, actor, shift):
    """Copy just the affected observations. Keep yaw, eyes height and timing unchanged."""
    scale = st.get('unitsPerMeter', 100)

    def translate(v):
        return [v[0]+shift[0]*scale, v[1]+shift[1]*scale, v[2]]

    if actor is None:
        return dict(st, player=dict(st['player'], eyes=translate(st['player']['eyes'])))
    return dict(st, people=[dict(p, at=translate(p['at']), head=translate(p['head']))
                            if view.identity(p) == actor else p for p in st['people']])


def relative_paths(st, actor):
    scale = st.get('unitsPerMeter', 100)
    points = {view.identity(p): p['at'] for p in visible(st)}
    points[None] = st['player']['eyes']
    origin = points.pop(actor)
    return {k: ((v[0]-origin[0])/scale, (v[1]-origin[1])/scale) for k, v in points.items()}


def personal_space(paths, actor, shift):
    """Compare synchronous closest approaches, including between recorded poses."""
    previous = {}
    for i, current in enumerate(paths):
        for key, v in current.items():
            u = previous.get(key, v)
            before = spatial.clearance(u, v, (0, 0))
            after = spatial.clearance(u, v, shift)
            margin = PLAYER_MARGIN if actor is None or key is None else CAST_MARGIN
            if after < min(before, margin)-1e-6:
                return i
        previous = current
    return None


def glance_lost(st, shifted):
    for p, q in zip(st['people'], shifted['people'], strict=True):
        if p.get('hidden') or p.get('shepard') or not audit.meant_for_you(p) or not view.point(p.get('at')):
            continue
        if audit.lying(p):
            continue
        if p.get('yaw') is None and (audit.holds_pose(p) or p.get('role') == 'bystander'):
            return True
        if audit.owed_look(st, p) and not audit.owed_look(shifted, q):
            return True
    return False


def losses(before, after):
    if after['state'] in ('remote', 'unknown'):
        return 'lost_evidence'
    if before['state'] == 'framed' and after['state'] != 'framed':
        return 'lost_subject'
    if before.get('targetState') == 'framed' and after.get('targetState') != 'framed':
        return 'lost_target'
    if after['state'] in ('overlap', 'behind', 'near_plane') and after['state'] != before['state']:
        return 'new_obstruction'
    if before['state'] == 'clipped' and after['state'] not in ('framed', 'clipped'):
        return 'lost_partial_view'
    return None


def evaluate_candidate(records, report, actor, shift, sample_views):
    changed, gains, pairs = [], set(), set()
    for i, (st, before) in enumerate(zip(records, report['frames'], strict=True)):
        alt = offset_record(st, actor, shift)
        if glance_lost(st, alt):
            return dict(veto='lost_glance', sample=i)
        row = view.frame(alt, view.subject(alt), report['hfov'])
        why = losses(before, row)
        if why:
            return dict(veto=why, sample=i)
        changed.append(row)
        if not view.comparable(before) or row['state'] != 'framed':
            continue
        if before['state'] != 'framed' and before['unturned'] == 'framed':
            continue
        if before['state'] != 'framed':
            gains.add(i)
        if row['targetState'] == 'framed' and (before['state'], before['targetState']) != ('framed', 'framed'):
            pairs.add(i)
    stages = report['stages']
    improved = [j for j, s in enumerate(stages)
                if any((i in gains and i+1 in gains) or (i in pairs and i+1 in pairs)
                       for i in range(s['first'], s['last']))]
    if not improved:
        return dict(veto='no_sustained_gain')
    # Re-evaluate at adjacent fields of view. A win cannot cost a previously framed speaker.
    stable = set(improved)
    for hfov, baseline in sample_views.items():
        positive, pair_positive = set(), set()
        for i, (st, before) in enumerate(zip(records, baseline, strict=True)):
            alt = offset_record(st, actor, shift)
            row = view.frame(alt, view.subject(alt), hfov)
            if losses(before, row):
                return dict(veto='sensitive_loss', sample=i, fov=hfov)
            if i in gains and row['state'] == 'framed' and before['state'] != 'framed':
                positive.add(i)
            if i in pairs and row['state'] == row['targetState'] == 'framed' and (
                    before['state'], before['targetState']) != ('framed', 'framed'):
                pair_positive.add(i)
        stable &= {j for j in improved if any(
            (i in positive and i+1 in positive) or (i in pair_positive and i+1 in pair_positive)
            for i in range(stages[j]['first'], stages[j]['last']))}
        if not stable:
            return dict(veto='sensitive_gain', fov=hfov)
    return dict(veto=None, stages=sorted(stable), gained=len(gains), pairGained=len(pairs),
                nearestM=round(min(r['nearestM'] for r in changed), 3))


def optimize(records, lines, report):
    """Attach a ranked diagnostic to a projection. Never mutate source records."""
    options, blocked = [], []
    evidence = marks.evidence(records, lines, report)
    yaw = records[0]['player'].get('yaw')
    actors = sorted({r['focus'] for r in report['frames'] if r.get('focus')})
    hfov = report['hfov']
    checks = {f: [view.frame(st, view.subject(st), f) for st in records]
              for f in (hfov-10, hfov+10) if 0 < f < 180}
    for actor in [None, *actors]:
        reasons = restrictions(records, lines, report, actor, evidence)
        if reasons:
            blocked.append(dict(actor=actor, reasons=reasons))
            # Keep a diagnostic observer comparison even on a protected stage.
            # Never simulate moving a fixed actor or fill in missing geometry.
            if actor is not None or 'missing_geometry' in reasons or 'missing_origin' in reasons:
                continue
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        paths = [relative_paths(st, actor) for st in records]
        for forward in GRID_CM:
            for right in GRID_CM:
                if not forward and not right:
                    continue
                shift = ((forward*c-right*s)/100, (forward*s+right*c)/100)
                collision = personal_space(paths, actor, shift)
                result = evaluate_candidate(records, report, actor, shift, checks)
                constraints = list(reasons)
                if collision is not None:
                    constraints.append('personal_space')
                if result['veto']:
                    constraints.append(result['veto'])
                options.append(dict(actor=actor, forwardCm=forward, rightCm=right, shift=shift,
                                    constraints=constraints, clearanceFailure=collision, **result))
    ranked = sorted((a for a in options if not a['veto']),
                    key=lambda a: (len(a['constraints']), -len(a['stages']), -a['gained'], -a['pairGained'],
                                   math.hypot(a['forwardCm'], a['rightCm']), -a['nearestM']))
    eligible = [a for a in ranked if not a['constraints']]
    winner = eligible[0] if eligible else None
    preview = ranked[0] if ranked else None
    if preview:
        for st, row in zip(records, report['frames'], strict=True):
            alt = offset_record(st, preview['actor'], preview['shift'])
            row['alternatives']['candidate'] = view.frame(alt, view.subject(alt), hfov)
        _, _, score = view.score_views(report['frames'], ('candidate',))
        report['scores'].update(score)
        for stage in report['stages']:
            segment = report['frames'][stage['first']:stage['last']+1]
            stage['framed']['candidate'] = sum(r['alternatives']['candidate']['state'] == 'framed'
                                               for r in segment if view.comparable(r))
    return dict(outcome='investigate' if winner else 'preserve', best=winner, preview=preview, tested=len(options),
                marks=evidence,
                eligible=len(eligible), blocked=blocked, checks=list(checks),
                rejected=Counter(reason for o in options for reason in o['constraints']), candidates=options)

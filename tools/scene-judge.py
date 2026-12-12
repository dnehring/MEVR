# SPDX-License-Identifier: MIT
"""Offline beat extraction and opt-in blind evaluation of dialogue attention.
See docs/scene-judge.md. Only numeric summaries and fixed categories leave the machine.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
import math
import os
from pathlib import Path
import random
import re
import sys
import urllib.error
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scene_audit as audit
import scene_director as director
import scene_spatial as spatial
import scene_view as view
import scene_position as position

# Standard USD / million tokens. Reserve at the more expensive cache-write rate.
PRICES = {'gpt-6-luna': (0.10, 0.50), 'gpt-6.1-terra': (1, 5)}
LABELS = ['aligned', 'diverted', 'protect', 'unknown']
REASONS = ['face_tracks', 'sustained_offset', 'other_target', 'brief_glance',
           'missing_data', 'conflict', 'remote']
PROMPT = """Judge observed attention in VR. Each numbered beat is one continuous interaction.
The NPC is speaking or listening. Actor 0 is the player. Positions are metres relative
to player eyes. Each sample is [elapsed_s,forward,right,up,face_error_deg_to_player,
target,faces_another,nearest_other_actor_m]. Null means unavailable. Target -1 is
unresolved, 0 is player, positive is another actor. Never invent dialogue or intent.
Judge each beat independently. Protect a clear third-party exchange or nonplayer focus.
A player exchange with clear eye contact or brief aversion returning to contact is aligned.
Flag diverted only for sustained large face error across repeated observations over
at least 5 seconds with consistent player target and no competing focus.
If evidence is missing, conflicting or remote, use unknown. Do not prescribe a turn.
Return one result per beat in order. Cite zero-based first and last sample indices
supporting the decision. Use only the supplied categories."""
SCHEMA = dict(type='object', additionalProperties=False, required=['beats'], properties={
    'beats': dict(type='array', items=dict(type='object', additionalProperties=False,
        required=['id', 'label', 'reason', 'first', 'last'], properties={
            'id': dict(type='integer'), 'label': dict(type='string', enum=LABELS),
            'reason': dict(type='string', enum=REASONS),
            'first': dict(type='integer'), 'last': dict(type='integer')}))})


def sample(st, person, cast, start):
    player = st['player']
    eyes, at = player['eyes'], person['at']
    scale = st.get('unitsPerMeter') or 100
    yaw = math.radians(player['yaw'])
    x, y, z = [(b - a) / scale for a, b in zip(eyes, at)]
    target = (person.get('gameLook') or {}).get('target')
    near = [math.dist(at, p['at']) / scale for p in st['people']
            if p is not person and not p.get('shepard') and p.get('at') and not p.get('hidden')]
    angle = (person.get('face') or {}).get('toYouDeg')
    return [round(st['seconds'] - start, 2), round(x*math.cos(yaw)+y*math.sin(yaw), 2),
            round(y*math.cos(yaw)-x*math.sin(yaw), 2), round(z, 2),
            round(angle) if angle is not None else None,
            0 if audit.meant_for_you(person) else cast.get(target, -1),
            bool(person['addressesAnother']) if 'addressesAnother' in person else None,
            round(min(near), 2) if near else None]


def extract(records, entries=None, geometry=None):
    cast, ids, beats = {}, {}, []
    for st in records:
        for p in st['people']:
            token = p.get('id') or p['name']
            actor = 0 if p.get('shepard') else ids.setdefault(token, len(ids) + 1)
            for alias in (token, p.get('name')):
                if alias:
                    cast[alias] = actor if cast.get(alias, actor) == actor else -1
    unreliable = {token for token in ids if audit.face_axis_unknown(token, records)}
    previous, last = None, 0
    settled = audit.settled_flags(records) if geometry is not None else None
    lower = None
    for index, st in enumerate(records):
        if index and geometry is not None:
            prior = records[index-1]
            if not 0 < st['seconds'] - prior['seconds'] <= POLICY['maxGapS']:
                lower = None
            elif prior.get('entry') != st.get('entry'):
                lower = prior['seconds'] if prior.get('entry') is not None else None
        speaker = [p for p in st['people'] if p.get('role') == 'speaker']
        listener = [p for p in st['people'] if p.get('role') == 'listener']
        if len(speaker) != 1 or len(listener) != 1 or not st['player'].get('eyes') or st['player'].get('yaw') is None:
            previous = None
            continue
        a, b = speaker[0], listener[0]
        if a.get('shepard'):
            a, b = b, a
        if (a.get('hidden') or not a.get('at') or a.get('shepard') or b.get('hidden')
                or audit.lying(a) or (a.get('id') or a['name']) in unreliable):
            previous = None
            continue
        actor, peer = [cast[p.get('id') or p['name']] for p in (a, b)]
        key = (st.get('entry'), actor, peer, a['role'])
        t = st['seconds']
        if previous != key or not 0 <= t - last <= 3 or len(beats[-1]['samples']) >= 16:
            beats.append(dict(actor=actor, peer=peer, role=a['role'], start=round(t, 2), samples=[]))
            if entries is not None:
                entries.append(st.get('entry'))
            if geometry is not None:
                geometry.append([])
        beats[-1]['samples'].append(sample(st, a, cast, beats[-1]['start']))
        if geometry is not None:
            frame = spatial.observation(st, a, settled[index])
            frame['lineUpperS'] = t - lower if lower is not None else None
            geometry[-1].append(frame)
        previous, last = key, t
    return beats


POLICY = dict(version='attention-1', faceDeg=audit.FACE_OFF_DEG,
              durationS=audit.AVERSION_S, maxGapS=3, rangeM=audit.FACE_REACH_UNITS / 100)


def decide(b):
    """Fixed decision tree. Never consume a model vote or mutate the observations."""
    rows = b['samples']

    def result(label, reason, first=0, last=None):
        return dict(label=label, reason=reason, first=first if rows else None,
                    last=(len(rows)-1 if last is None else last) if rows else None)

    if not rows:
        return result('unknown', 'empty')
    if b['peer'] < 0 or b['actor'] <= 0 or b['actor'] == b['peer']:
        return result('unknown', 'ambiguous_role')
    for i, s in enumerate(rows):
        if (not all(isinstance(x, (float, int)) and math.isfinite(x) for x in s[:4])
                or (i and not 0 <= s[0] - rows[i-1][0] <= POLICY['maxGapS'])):
            return result('unknown', 'discontinuous', max(i-1, 0), i)
        if s[5] == b['actor']:
            return result('unknown', 'self_target', i, i)
    if b['peer'] > 0:
        return result('protect', 'other_participant')
    if all(s[6] or (s[5] is not None and s[5] > 0) for s in rows):
        return result('protect', 'other_focus')
    for i, s in enumerate(rows):
        if s[5] is None or s[5] < 0:
            return result('unknown', 'missing_target', i, i)
        if s[5] != 0 or s[6]:
            return result('unknown', 'target_change')
        if s[4] is None or not 0 <= s[4] <= 180:
            return result('unknown', 'missing_face', i, i)
        if math.hypot(*s[1:3]) > POLICY['rangeM']:
            return result('unknown', 'remote', i, i)
    # Preserve a sustained miss even if the actor later re-establishes contact.
    onset = None
    for i, s in enumerate(rows):
        if s[4] <= POLICY['faceDeg']:
            onset = None
        elif onset is None:
            onset = i
        elif s[0] - rows[onset][0] >= POLICY['durationS']:
            return result('diverted', 'sustained_offset', onset, i)
    if onset is None:
        return result('aligned', 'contact_at_end')
    return result('unknown', 'short_offset', onset)


def local(b):
    return decide(b)['label']


def write_decisions(folder, beats):
    """Persist the authoritative evaluation before any optional network request."""
    raw = json.dumps(beats, sort_keys=True, allow_nan=False).encode()
    data = dict(policy=POLICY, evidenceSHA256=hashlib.sha256(raw).hexdigest(),
                status='measured' if beats else 'insufficient_evidence',
                timeline=[dict(beat=i, start=b['start'], actor=b['actor'], **decide(b))
                          for i, b in enumerate(beats)])
    return save_snapshot(folder, data, 'decisions')


def save_snapshot(folder, data, kind):
    encoded = json.dumps(data, sort_keys=True, indent=2, allow_nan=False).encode()
    digest = hashlib.sha256(encoded).hexdigest()
    path = folder / (digest + '.' + kind + '.json')
    if path.exists():
        if path.read_bytes() != encoded:
            raise ValueError('Decision file integrity mismatch')
    else:
        with path.open('xb') as f:
            f.write(encoded)
    return path


def controls():
    cases = []
    def add(expected, angles, target=0, peer=0, other=False, distance=2):
        samples = [[2*i, distance, 0, 0, angle, target, other, 1.5] for i, angle in enumerate(angles)]
        cases.append((dict(actor=1, peer=peer, role='speaker', start=0, samples=samples), expected))
    add('diverted', [84, 87, 88, 89])
    add('protect', [84, 87, 88, 89], 2, 2, True)
    add('aligned', [9, 68, 9])
    add('unknown', [None, None], -1)
    add('aligned', [12, 9, 11, 10])
    add('unknown', [90])
    add('protect', [90, 95, 85, 88], 2, 0, True)
    add('unknown', [86, 82, 87, 81], distance=60)
    random.Random(173).shuffle(cases)
    return list(zip(*cases))


def payload(model, beats, effort='none'):
    body = dict(model=model, store=False, reasoning={'effort': effort},
                max_output_tokens=640 if effort == 'none' else 8192,
                instructions=PROMPT, input=json.dumps([dict(b, id=i) for i, b in enumerate(beats)],
                                                       separators=(',', ':'), allow_nan=False),
                text={'format': dict(type='json_schema', name='attention', strict=True, schema=SCHEMA)})
    if any('cues' in b for b in beats):
        body['instructions'] += (' Cues describe authored events somewhere on the entry, '
                                 'without exact synchronization to samples. A cut or gesture '
                                 'alone cannot establish who should receive a look.')
    return json.dumps(body, sort_keys=True, allow_nan=False).encode()


def validate(rows, beats):
    if len(rows) != len(beats):
        raise ValueError('incomplete verdict count')
    for i, (r, b) in enumerate(zip(rows, beats)):
        if (r['id'] != i or r['label'] not in LABELS or r['reason'] not in REASONS or
                not 0 <= r['first'] <= r['last'] < len(b['samples'])):
            raise ValueError('invalid verdict or sample reference')
    return rows


def reconcile(beat, votes):
    """No majority vote can turn missing evidence into a pass."""
    baseline = local(beat)
    if not votes:
        return 'offline'
    if baseline == 'unknown' or any(r['label'] != baseline for r in votes):
        return 'review'
    for r in votes:
        cited = beat['samples'][r['first']:r['last']+1]
        if baseline == 'diverted' and (cited[-1][0] - cited[0][0] < audit.AVERSION_S or
                                       r['reason'] != 'sustained_offset'):
            return 'review'
        if baseline == 'aligned' and (r['reason'] not in ('face_tracks', 'brief_glance')
                                      or not any(s[4] <= audit.FACE_OFF_DEG for s in cited)):
            return 'review'
        if baseline == 'protect' and r['reason'] != 'other_target':
            return 'review'
    return baseline


def summarize(beats, votes):
    return [dict(beat=i, start=b['start'], end=round(b['start']+b['samples'][-1][0], 2),
                 local=local(b), votes=votes[i], decision=local(b),
                 advisory=reconcile(b, list(votes[i].values())))
            for i, b in enumerate(beats)]


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def request(body):
    key = os.environ.get('OPENAI_API_KEY')
    if not key and os.environ.get('MEVR_JUDGE_ENV'):
        for line in Path(os.environ['MEVR_JUDGE_ENV']).read_text(encoding='utf-8-sig').splitlines():
            m = re.fullmatch(r"""\s*OPENAI_API_KEY\s*=\s*["']?([a-zA-Z0-9_-]+)["']?\s*""", line)
            if m:
                key = m[1]
                break
    if not key:
        raise SystemExit('Set OPENAI_API_KEY or MEVR_JUDGE_ENV pointing to a local environment file')
    req = urllib.request.Request('https://api.openai.com/v1/responses', data=body,
        headers={'Authorization': 'Bearer '+key, 'Content-Type': 'application/json'})
    try:
        with urllib.request.build_opener(NoRedirect).open(req, timeout=60) as response:
            result = json.load(response)
    except urllib.error.HTTPError as e:
        raise SystemExit(f'OpenAI HTTP {e.code}, stopped without retry') from None
    except OSError:
        raise SystemExit('Network failure, stopped without retry') from None
    if result['status'] != 'completed':
        raise ValueError('incomplete response')
    text = next(c['text'] for m in result['output'] if m['type'] == 'message'
                for c in m['content'] if c['type'] == 'output_text')
    usage = result['usage']
    return dict(rows=json.loads(text)['beats'], model=result['model'],
                reasoningTokens=(usage.get('output_tokens_details') or {}).get('reasoning_tokens'),
                input=usage['input_tokens'], output=usage['output_tokens'])


def evaluate(beats, model, cache, budget, effort='none'):
    body = payload(model, beats, effort)
    digest = hashlib.sha256(body).hexdigest()
    path = cache / (digest + '.json')
    if path.exists():
        result = json.loads(path.read_text())
        validate(result['rows'], beats)
        return result, 0
    price, out = PRICES[model]
    reserve = ((len(body)+1024)*price*1.25 + json.loads(body)['max_output_tokens']*out)/1e6
    if reserve > budget or len(body) > 32000:
        raise SystemExit('Request exceeds remaining budget or size limit')
    result = request(body)
    validate(result['rows'], beats)
    cost = (result['input']*price*1.25 + result['output']*out)/1e6
    if cost > reserve:
        raise SystemExit('Usage exceeded local estimate, stopping')
    with path.open('x', encoding='utf8') as f:
        json.dump(result, f)
    return result, cost


def isolated(beat, intent):
    """Stable per-beat API evidence, independent of absolute time and unrelated actors."""
    ids = {-1: -1, 0: 0}

    def alias(actor):
        return ids.setdefault(actor, len(ids)-1)

    actor, peer = alias(beat['actor']), alias(beat['peer'])
    rows = [s[:5] + [alias(s[5])] + s[6:] for s in beat['samples']]
    return dict(actor=actor, peer=peer, role=beat['role'], start=0, samples=rows, cues=intent['cues'])


def plan_routes(beats, entries, lines, qa_percent=0):
    plan = []
    for i, (beat, entry) in enumerate(zip(beats, entries, strict=True)):
        next_entry = None
        if beat['role'] == 'listener' and i+1 < len(beats):
            following = beats[i+1]
            gap = following['start'] - beat['start'] - beat['samples'][-1][0]
            if following['role'] == 'speaker' and 0 <= gap <= POLICY['maxGapS']:
                next_entry = entries[i+1]
        intent = director.classify(beat, entry, lines, next_entry)
        intent['category'] = director.category(intent)
        route = director.route(beat, decide(beat), intent)
        if (qa_percent and route in ('local_pass', 'preserve') and intent['match'] == 'entry'
                and all(s[4] is not None and s[5] is not None and s[5] >= 0 for s in beat['samples'])):
            raw = json.dumps(isolated(beat, intent), sort_keys=True).encode()
            if int(hashlib.sha256(raw).hexdigest(), 16) % 100 < qa_percent:
                route = 'sample'
        plan.append(dict(beat=i, route=route, **intent))
    return plan


def inventory(folder, since, out=None):
    latest = defaultdict(dict)
    records = []
    for f in sorted(folder.glob('*.json')):
        if f.name[:10] >= since:
            records.append(dict(json.loads(f.read_text(encoding='utf-8-sig')), _file=f.name))
    for play in sorted(audit.group(records).values(), key=lambda g: g[0]['_file']):
        if play[-1].get('player', {}).get('eyes'):
            latest[play[0].get('game', 'LE1')][audit.scene_key(play)] = play
    result, manifest = {}, {}
    if out:
        out.mkdir(parents=True, exist_ok=True)
    for game, scenes in latest.items():
        beats = [extract(play) for play in scenes.values()]
        if out:
            manifest[game] = {play[0]['_file']: write_decisions(out, bs).name
                              for play, bs in zip(scenes.values(), beats)}
        result[game] = dict(scenes=len(scenes), measurable=sum(map(bool, beats)),
                            decisions=Counter(local(b) for bs in beats for b in bs))
    if out:
        result['manifest'] = save_snapshot(out, dict(since=since, plays=manifest), 'manifest').name
    return result


def rank_candidates(exe, beats, plan, geometry, lines, controls=False):
    spatial.predict(exe, geometry)
    results = []
    for beat, intent, frames in zip(beats, plan, geometry, strict=True):
        decision = decide(beat)
        line = lines.get(intent['entry'])
        if intent['match'] == 'entry' and line:
            intent['speakerWindow'] = director.speaker_window(line, frames)
        row = spatial.rank(beat, intent, decision, frames)
        if controls:
            row['control'] = spatial.displaced_target_control(beat, intent, decision, frames, row)
        preserved = row['attentionExempt'] or row['outsideOnly'] or 'recovered' in row['constraints']
        if preserved and intent['route'] in ('calibration_only', 'local_finding'):
            intent['preSpatialRoute'] = intent['route']
            intent['route'] = 'preserve'
        if intent['route'] == 'calibration_only' and any(reason in row['constraints'] for reason in
                ('authored_formation', 'active_walk', 'authored_action', 'insufficient_geometry_or_dwell')):
            intent['preSpatialRoute'] = intent['route']
            intent['route'] = 'local_review'
        results.append(row)
    return results


def routing_sweep(plays, poses, scans, qa_percent, predictor=None, controls=False, hfov=None, optimize=False):
    """Offline only. Keep plays separate even when they share the same conversation."""
    by_scene, rows = {}, []
    for play in plays:
        name = play[-1]['conversation']
        if name not in by_scene:
            by_scene[name] = director.authored(name, poses, scans)
        entries = []
        geometry = [] if predictor else None
        beats = extract(play, entries, geometry)
        plan = plan_routes(beats, entries, by_scene[name], qa_percent)
        rows.append(dict(source=play[0]['_file'], plan=plan))
        if hfov is not None:
            projection = view.evaluate(play, by_scene[name], hfov)
            if optimize:
                projection['optimization'] = position.optimize(play, by_scene[name], projection)
            projection.pop('frames')
            rows[-1]['view'] = projection
        if predictor:
            rows[-1]['spatial'] = rank_candidates(predictor, beats, plan, geometry, by_scene[name], controls)
    return dict(plays=len(rows), routes=Counter(p['route'] for row in rows for p in row['plan']),
                matches=Counter(p['match'] for row in rows for p in row['plan']), records=rows)


def review_indices(plan, model, votes, calibrate):
    selected = []
    for i, intent in enumerate(plan):
        if model == 'gpt-6-luna' and intent['route'] == 'sample':
            selected.append(i)
        elif calibrate and intent['route'] == 'calibration_only':
            if model == 'gpt-6-luna' or votes[i]['gpt-6-luna']['label'] == 'unknown':
                selected.append(i)
    return selected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--scene', help='Local filename fragment. Omit for blinded controls.')
    parser.add_argument('--view2d', action='store_true', help='Offline perspective and plan view of recorded actors')
    parser.add_argument('--optimize', action='store_true', help='Search for a single stable placement across the play')
    parser.add_argument('--horizontal-fov', type=float, help='Reference horizontal field of view in degrees, default 90')
    parser.add_argument('--spatial', type=Path, metavar='PREDICTOR', help='Rank offline candidates with mevr-scene-predict')
    parser.add_argument('--spatial-controls', action='store_true', help='Offline sweep only, inject a displaced gaze target')
    parser.add_argument('--sweep-since', help='Offline routing over matching plays since YYYY-MM-DD')
    parser.add_argument('--poses', type=Path, action='append', default=[], help='Private pose census JSONL')
    parser.add_argument('--scans', type=Path, action='append', default=[], help='Plain scan file or directory')
    parser.add_argument('--qa-percent', type=int, default=0, help='Stable optional audit sample, 0 to 100')
    parser.add_argument('--escalate', action='store_true', help='Allow Terra after unresolved Luna consults')
    parser.add_argument('--inventory-since', metavar='YYYY-MM-DD', help='Offline coverage across latest recorded plays')
    parser.add_argument('--stances', type=Path, default=Path(os.environ.get('LOCALAPPDATA', '.'))/'MEVR/stances')
    parser.add_argument('--play', type=int, default=-1, help='Chronological index, default latest')
    parser.add_argument('--out', type=Path)
    parser.add_argument('--model', action='append', choices=list(PRICES), default=[],
                        help='Explicit benchmark of every beat, bypassing selective routing')
    parser.add_argument('--effort', choices=['none', 'high'], default='none')
    parser.add_argument('--cascade', action='store_true', help='Review explicitly selected calibration or QA beats')
    parser.add_argument('--calibrate-targets', action='store_true', help='Benchmark ambiguous target switches')
    parser.add_argument('--budget-usd', type=float, default=0)
    args = parser.parse_args()
    if args.optimize and not (args.view2d and args.poses):
        parser.error('--optimize requires --view2d and --poses')
    if args.horizontal_fov is not None and (not args.view2d or not 0 < args.horizontal_fov < 180):
        parser.error('--horizontal-fov requires --view2d and a value between 0 and 180')
    if args.view2d and (not args.scene or args.model or args.cascade):
        parser.error('--view2d needs a recorded scene and runs offline only')
    hfov = (args.horizontal_fov or 90) if args.view2d else None
    if args.spatial and not (args.scene and args.poses):
        parser.error('--spatial needs a recorded scene and --poses')
    if args.spatial_controls and not (args.spatial and args.sweep_since):
        parser.error('--spatial-controls requires --spatial and --sweep-since')
    if (args.poses or args.scans or args.qa_percent or args.cascade or args.sweep_since) and not args.scene:
        parser.error('Selective review and director tracks require a recorded scene')
    if args.sweep_since and (args.cascade or args.model):
        parser.error('Routing sweeps are offline only')
    if args.cascade and not args.poses:
        parser.error('Selective review needs --poses to establish authored context')
    if args.calibrate_targets and not args.cascade:
        parser.error('--calibrate-targets requires --cascade')
    if not 0 <= args.qa_percent <= 100 or (args.escalate and not args.calibrate_targets):
        parser.error('Use 0 to 100 for sampling and --calibrate-targets for escalation')
    if args.inventory_since:
        if args.model or args.cascade or args.scene:
            parser.error('Inventory is a separate offline operation')
        print(json.dumps(inventory(args.stances, args.inventory_since, args.out), indent=2))
        return
    if not args.out:
        parser.error('Supply a private --out directory')
    if not 0 <= args.budget_usd <= 1:
        parser.error('Use a finite budget up to $1 per run')
    if args.model and args.cascade:
        parser.error('Choose --cascade or explicit models')
    if args.scene:
        records = []
        if not re.fullmatch('[a-zA-Z0-9_-]+', args.scene):
            parser.error('Use a simple filename fragment')
        for f in sorted(args.stances.glob('*'+args.scene+'*.json')):
            if args.sweep_since and f.name[:10] < args.sweep_since:
                continue
            r = json.loads(f.read_text(encoding='utf-8-sig'))
            r['_file'] = f.name
            records.append(r)
        plays = sorted(audit.group(records).values(), key=lambda g: g[0]['_file'])
        if not plays or not -len(plays) <= args.play < len(plays):
            parser.error('No matching play')
        if args.sweep_since:
            summary = routing_sweep(plays, args.poses, args.scans, args.qa_percent, args.spatial, args.spatial_controls,
                                    hfov, args.optimize)
            if args.optimize:
                searches = [r['view']['optimization'] for r in summary['records']]
                summary['placements'] = dict(outcomes=Counter(o['outcome'] for o in searches),
                                             repeatedSetup=sum(o['marks']['repeatedSetup'] for o in searches),
                                             tested=sum(o['tested'] for o in searches),
                                             untested=sum(not o['tested'] for o in searches),
                                             rejectedPreviews=sum(bool(o['preview'] and not o['best']) for o in searches))
                print('placements', dict(summary['placements']))
            if args.view2d:
                summary['views'] = dict(plays=len(plays), stages=sum(len(r['view']['stages']) for r in summary['records']))
                for key in ('states', 'repeats', 'sightComparison', 'projectionOnlyLimits'):
                    summary[key] = sum((r['view'][key] for r in summary['records']), Counter())
                    print(key, dict(summary[key]))
            args.out.mkdir(parents=True, exist_ok=True)
            print('plays', summary['plays'], 'routes', dict(summary['routes']), 'matches', dict(summary['matches']))
            if args.spatial:
                rows = [r for play in summary['records'] for r in play['spatial']]
                summary['outcomes'] = Counter(r['status'] for r in rows)
                summary['distinctMoves'] = len({r['moveKey'] for r in rows if r['provisional']})
                summary['distinctOcclusionStarts'] = len({r['startKey'] for r in rows if 'occlusion' in r['defects']})
                print('spatial', dict(summary['outcomes']))
                if args.spatial_controls:
                    summary['injected'] = Counter(r['control']['decision'] for r in rows if r['control'])
                    print('injected', dict(summary['injected']))
            print(save_snapshot(args.out, summary, 'routes'))
            return
        play = plays[args.play]
        source = play[0]['_file']
        entries = []
        geometry = [] if args.spatial else None
        beats, expected = extract(play, entries, geometry), None
        print(source, len(play), 'records,', len(beats), 'beats')
        if not beats:
            print('Insufficient evidence. No model calls.')
    else:
        source = 'controls'
        beats, expected = controls()
    baseline = [local(b) for b in beats]
    args.out.mkdir(parents=True, exist_ok=True)
    decisions = write_decisions(args.out, beats)
    print('deterministic evaluation', decisions)
    report = dict(source=source, beats=beats, expected=expected, local=baseline,
                  calibrateTargets=args.calibrate_targets, qaPercent=args.qa_percent,
                  decisions=decisions.name, effort=args.effort, models={})
    if args.scene:
        lines = director.authored(play[-1]['conversation'], args.poses, args.scans)
        if args.view2d:
            projection = dict(source=source, conversation=play[-1]['conversation'], **view.evaluate(play, lines, hfov))
            if args.optimize:
                result = position.optimize(play, lines, projection)
                projection['optimization'] = result
                print('placement', result['outcome'], result['tested'], 'tested', result['best'])
            snapshot = save_snapshot(args.out, projection, 'view')
            print('view', snapshot)
            print('timeline', view.render(snapshot.with_suffix('.html'), projection))
        if args.poses and not lines:
            print('Warning: no unambiguous authored tracks matched this conversation.')
        plan = plan_routes(beats, entries, lines, args.qa_percent)
        report['director'] = dict(plan=plan, lines=lines)
        if args.spatial:
            report['spatial'] = rank_candidates(args.spatial, beats, plan, geometry, lines)
            print('candidates', dict(Counter(r['decision'] for r in report['spatial'])))
            print(save_snapshot(args.out, dict(source=source, decisions=decisions.name,
                                                spatial=report['spatial']), 'spatial'))
        print('routes', dict(Counter(r['route'] for r in plan)))
        print('director', save_snapshot(args.out, dict(source=source, decisions=decisions.name,
                                                       plan=plan, lines=lines), 'director'))
    print('local', baseline)
    if expected:
        print('expected', expected)
    cache = args.out/'cache'
    cache.mkdir(exist_ok=True)
    spent = 0
    votes = [{} for _ in beats]
    models = list(dict.fromkeys(args.model))
    if args.cascade:
        models = ['gpt-6-luna']
        if args.escalate:
            models.append('gpt-6.1-terra')
    for model in models:
        indices = list(range(len(beats)))
        if args.cascade:
            indices = review_indices(plan, model, votes, args.calibrate_targets)
        results = []
        size = 1 if args.cascade else 8
        for offset in range(0, len(indices), size):
            batch = indices[offset:offset+size]
            evidence = [isolated(beats[i], plan[i]) if args.cascade else beats[i] for i in batch]
            result, cost = evaluate(evidence, model, cache, args.budget_usd-spent, args.effort)
            spent += cost
            result['cached'] = cost == 0
            result['indices'] = batch
            results.append(result)
            for i, row in zip(batch, result['rows']):
                votes[i][model] = {k: row[k] for k in ('label', 'reason', 'first', 'last')}
        labels = [r['label'] for result in results for r in result['rows']]
        reference = expected or baseline
        print(model, labels, 'matches', sum(a == reference[i] for i, a in zip(indices, labels)), '/', len(labels),
              'cumulative USD upper estimate', round(spent, 6))
        report['models'][model] = results
    report['newCostUpperEstimateUSD'] = spent
    report['timeline'] = summarize(beats, votes)
    if report['models']:
        print('review beats', [r['beat'] for r in report['timeline'] if r['advisory'] == 'review'])
    mode = 'cascade' if args.cascade else '+'.join(report['models']) or 'local'
    if args.effort != 'none':
        mode += '.' + args.effort
    stem = source+'.'+mode
    path = args.out/(stem+'.report.json')
    version = 1
    while path.exists():
        version += 1
        path = args.out/(stem+f'.{version}.report.json')
    with path.open('x', encoding='utf8') as f:
        json.dump(report, f, indent=2)
    print(path)


if __name__ == '__main__':
    main()

# SPDX-License-Identifier: MIT
"""Why the offline scene ledger misses what the game shows (research/117-offline-gap.md).

Reads a scene-ledger run's folder (scenes.jsonl: the predictor's inputs; ledger.jsonl: the rows) and the stance records, then:

1. For every calibrated rule the ledger got wrong on a played scene (a false negative or a false alarm), reruns mevr-scene-predict with
   the scene's input rewritten from the plays: (a) the player's observed place before the opening (records' start.from) in place of
   the predicted "where he engages", (b) the observed people (owner and named people at the opening record) in place of the level's
   placements, (c) both. A miss that (a) fixes is a player-place input error, (b) a people-place input error, (c) both; one that (c)
   leaves is the rule or the model (or timing: first seen before the scene settled, which the predictor never models).
2. Where the player engages: the predicted place against the observed one, by the ledger's engage rule and by how the play
   began (`player`: a scene-reach run's A or walk into the trigger; `runner`: a reach run that fired the event or the start where
   its walk stopped; `console`: outside reach runs, from the save's place), how far the player's facing was from the owner when the
   scene began, and how the scenes start over every predicted scene (the scan's start event, research/117 section 6).
3. The observed-only rules: how often (plays, scenes), and simple offline predicates tested against the records (catch and false
   alarms per play), with the true geometry and with the ledger's own inputs.

Usage: python -I tools/offline-gap.py [--ledger <folder of <game>/ ledgers>] [--games LE2,LE3] [--stances <dir>] [--exe <predictor>]
       (no --ledger: the scene tools' durable home's <game>/ledger, tools/scene_data.py)
       [--out <scratch folder>] [--json <file>]
Outputs are game data (positions, scene names): keep them in scratch.
"""
import collections
import copy
import glob
import importlib.util
import json
import math
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


ledger = _load('scene_ledger', 'scene-ledger.py')
audit = ledger.audit

GEOMETRIC = ('too-close', 'speaker-hidden', 'in-a-line', 'unreachable', 'walk-out', 'cut')
RECORD_RULES = ('too-close', 'speaker-hidden', 'in-a-line')
OBSERVED_ONLY = ('face-off-you', 'speaker-behind', 'squad-behind', 'eyes-off-body', 'authored-motion', 'pose-jump', 'look-at-body',
                 'person-not-drawn', 'eye-height', 'hands-off-controllers')
SEATED_HEAD_UNITS = 62.0   # a head less than this above its pawn's origin: seated (a standing head is ~76 above it)
NECK_DEG = 60.0            # how far a head turns on a body that does not: FACE_OFF_DEG past it is a face the player can't get


def yaw_off(a, b):
    return abs((a - b + 180.0) % 360.0 - 180.0)


def bearing(a, b):
    return math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))


def median(v):
    return statistics.median(v) if v else float('nan')


# ---- The plays -------------------------------------------------------------------------------------------------------------

def person_summary(p):
    return {'name': p.get('name'), 'id': p.get('id') or p.get('name'), 'owner': bool(p.get('owner')), 'squad': bool(p.get('squad')),
            'at': p.get('start') or p.get('at'), 'now': p.get('at'), 'yaw': p.get('yaw'), 'head': p.get('head'), 'role': p.get('role'),
            'meant': audit.meant_for_you(p), 'stunt': 'stunt' in str(p.get('id') or '').lower()}


def load_plays(folder, games, windows):
    stances = []
    for path in glob.glob(os.path.join(folder, '*.json')):
        if windows:
            try:
                if ledger.in_windows(audit.stamp_of(path), windows):
                    continue
            except ValueError:
                pass
        try:
            st = json.load(open(path, encoding='utf-8'))
        except (OSError, ValueError):
            continue
        if not isinstance(st, dict) or 'player' not in st or 'people' not in st or 'number' not in st:
            continue
        if st.get('game', 'LE1') not in games:
            continue
        st['_file'] = path
        stances.append(st)
    plays = collections.defaultdict(list)
    for _gk, records in audit.group(stances).items():
        records.sort(key=lambda s: s['_file'])
        last = records[-1]
        if last.get('opening') == 'moment' or records[0].get('opening') == 'moment':
            continue
        game = last.get('game', 'LE1')
        key = ledger.scene_key(last['conversation'])
        try:
            found = audit.findings(records)
        except (KeyError, TypeError, ValueError, ZeroDivisionError):
            found = []
        settled = audit.settled_flags(records)
        settle_t = next((st.get('seconds', 0.0) for st, ok in zip(records, settled) if ok), None)
        first = next((r for r in records if r.get('start')), records[0])
        sett = next((r for r, ok in zip(records, settled) if ok and r.get('tag') != 'end'), records[-1])
        speakers = {p.get('name') for r in records for p in r['people'] if p.get('role') == 'speaker' and not p.get('shepard')}
        walks = [(r.get('start') or {}).get('walkM') for r in records if (r.get('start') or {}).get('walkM') is not None]
        pl = first['player']
        behind = []
        for rule, who, at in [(f['rule'], f['who'], f['at']) for f in found if f['rule'] in ('speaker-behind', 'squad-behind')]:
            rec = next((r for r in records if round(r.get('seconds', 0.0), 1) == at), None)
            q = next((x for x in (rec or {}).get('people', []) if audit.same_person(x, who)), None)
            q0 = next((x for x in first['people'] if audit.same_person(x, who)), None)
            if rec and q and q0:
                behind.append({'rule': rule, 'squad': bool(q.get('squad')), 'owner': bool(q.get('owner')), 'movedM': ledger.flat(q['at'], q0.get('start') or q0['at']) / 100,
                               'turned': yaw_off(rec['player'].get('yaw') or 0.0, pl.get('yaw') or 0.0),
                               'eyesMovedM': ledger.flat(rec['player'].get('eyes') or rec['player']['at'], pl.get('eyes') or pl['at']) / 100,
                               'settled': settle_t is not None and at >= settle_t})
        plays[(game, key)].append({'behind': behind,
            'file': os.path.basename(records[0]['_file']), 'when': audit.stamp_of(records[0]['_file']),
            'rules': sorted({f['rule'] for f in found}), 'found': [(f['rule'], f['who'], f['at']) for f in found],
            'settleT': settle_t, 'start': first.get('start') or {}, 'opening': records[0].get('opening'),
            'staged': bool(last.get('staged')), 'walkM': max(walks) if walks else None, 'speakers': speakers,
            'people0': [person_summary(p) for p in first['people'] if not p.get('shepard') and (p.get('start') or p.get('at'))],
            'peopleS': [person_summary(p) for p in sett['people'] if not p.get('shepard') and p.get('at') and not audit.lying(p)],
            'eyes0': pl.get('eyes') or pl.get('at'), 'facing0': (pl.get('yaw') or 0.0) - (pl.get('turnedDeg') or 0.0),
            'eyesS': sett['player'].get('eyes') or sett['player'].get('at'),
            'facingS': (sett['player'].get('yaw') or 0.0) - (sett['player'].get('turnedDeg') or 0.0),
            'bodyFromEyesS': sett['player'].get('bodyFromEyesM'), 'seatS': ((sett['player'].get('hands') or {}).get('seat')),
            'sceneHandsS': sett['player'].get('sceneHands') or sett['player'].get('armsScene'),
        })
    return plays


# ---- What a play and a scene observe (scene-ledger's calibration, per play) ------------------------------------------------

def observed_play(rule, p):
    s = p['start']
    if rule == 'unreachable':
        return ledger.observed_unreachable(p)
    if rule == 'cut':
        if not p.get('opening') or p['opening'] == 'moment' or not s.get('known'):
            return None
        return p['opening'] == 'cut'
    if rule == 'walk-out':
        return None if p.get('walkM') is None else p['walkM'] > 4.0
    return rule in p['rules']


def scene_seen(rule, plays):
    vals = [v for v in (observed_play(rule, p) for p in plays) if v is not None]
    if not vals:
        return None, 0.0
    frac = sum(vals) / len(vals)
    seen = any(vals) if rule in ('unreachable', 'cut', 'walk-out') else frac >= 0.5
    return seen, frac


# ---- The counterfactual inputs ---------------------------------------------------------------------------------------------

def match(people, who, owner):
    if owner:
        return next((q for q in people if q['owner']), None)
    return next((q for q in people if who.get('name') and q['id'] == who['name']), None)


def cf_input(inp, play, use_player, use_people):
    x = copy.deepcopy(inp)
    if use_player:
        f = play['start'].get('from')
        if not f:
            return None, 0
        x['start'] = list(f)
    matched = 0
    if use_people:
        for who, owner in ([(x['owner'], True)] if x.get('owner') else []) + [(w, False) for w in x.get('people', [])]:
            q = match(play['people0'], who, owner)
            if q and q['at']:
                who['at'] = list(q['at'])
                if q['yaw'] is not None:
                    who['yaw'] = q['yaw']
                matched += 1
        if not matched:
            return None, 0
    return x, matched


def true_input(inp, play):
    """The settled record as the predictor's input: the eyes the place, everyone where they stood, nobody walking, no graph."""
    if not play['eyesS'] or not play['peopleS']:
        return None
    own = next((q for q in play['peopleS'] if q['owner']), None)
    if not own:
        return None
    x = {'id': inp['id'], 'start': list(play['eyesS']), 'mark': None, 'sightToMark': True, 'startPlace': 'scene', 'squad': 0,
         'doors': inp.get('doors', []),
         'owner': {'id': 0, 'at': list(own['now']), 'yaw': own['yaw'], 'walks': False, 'lines': 1 if own['name'] in play['speakers'] else 0},
         'people': []}
    for i, q in enumerate(q for q in play['peopleS'] if not q['owner']):
        x['people'].append({'id': 100 + i, 'at': list(q['now']), 'yaw': q['yaw'], 'walks': False, 'squad': q['squad'],
                            'lines': 1 if q['name'] in play['speakers'] else 0})
    return x


def predicted_set(pred, row):
    rules = {f['rule'] for f in (pred or {}).get('findings', [])}
    if (pred or {}).get('opening') == 'cut':
        rules.add('cut')
    if 'walk-out' in row.get('predicted', []):   # the census's (a line's walk past the circle): no input of the predictor's moves it
        rules.add('walk-out')
    return rules


def run_variants(game, inputs, rows, plays, exe, out):
    """{variant: {scene id: [predicted rule set per play (None: not built)]}} for variants 0 (as is), a, b, c."""
    jobs = {v: [] for v in '0abcd'}
    index = {}
    for sid, inp in inputs.items():
        r = rows.get(sid)
        if not r or not plays.get((game, r['key'])):
            continue
        jobs['0'].append(dict(inp, id=f'{sid}#0'))
        for i, p in enumerate(plays[(game, r['key'])]):
            for v, (a, b) in (('a', (True, False)), ('b', (False, True)), ('c', (True, True))):
                x, _m = cf_input(inp, p, a, b)
                if x is not None:
                    x['id'] = f'{sid}#{v}{i}'
                    jobs[v].append(x)
            x = true_input(inp, p)
            if x is not None:
                x['id'] = f'{sid}#d{i}'
                jobs['d'].append(x)
        index[sid] = len(plays[(game, r['key'])])
    res = {}
    for v, items in jobs.items():
        folder = os.path.join(out, f'{game.lower()}-{v}')
        os.makedirs(folder, exist_ok=True)
        res[v] = ledger.predict(items, exe, folder) if items else {}
    by = {v: {} for v in '0abcd'}
    for sid, n in index.items():
        row = rows[sid]
        base = res['0'].get(f'{sid}#0')
        by['0'][sid] = [predicted_set(base, row)] * n
        for v in 'abcd':
            by[v][sid] = [predicted_set(res[v][f'{sid}#{v}{i}'], row) if f'{sid}#{v}{i}' in res[v] else None for i in range(n)]
    return by, res


def scene_said(rule, sets):
    vals = [rule in s for s in sets if s is not None]
    if not vals:
        return None
    return sum(vals) * 2 >= len(vals)


def first_before_settle(rule, plays):
    """Of the plays where a records rule fired: the share whose first finding of it came before the scene settled."""
    fired = [p for p in plays if rule in p['rules']]
    if not fired:
        return 0.0
    early = sum(1 for p in fired if p['settleT'] is not None and min(at for r, _w, at in p['found'] if r == rule) < p['settleT'])
    return early / len(fired)


def classify(game, inputs, rows, plays, by):
    out = []
    table = {rule: collections.Counter() for rule in GEOMETRIC}
    for sid in by['0']:
        r = rows[sid]
        ps = plays[(game, r['key'])]
        for rule in GEOMETRIC:
            seen, frac = scene_seen(rule, ps)
            if seen is None:
                continue
            said = scene_said(rule, by['0'][sid])
            if said == seen:
                table[rule]['TP' if said else 'TN'] += 1
                continue
            kind = 'FN' if seen else 'FP'
            table[rule][kind] += 1
            fix = {v: scene_said(rule, by[v][sid]) for v in 'abcd'}
            ok = {v: fix[v] is not None and fix[v] == seen for v in 'abcd'}
            if ok['a']:
                cause = 'player place'
            elif ok['b']:
                cause = 'people places'
            elif ok['c']:
                cause = 'both places'
            elif rule == 'walk-out':
                cause = 'rule: no predictor input'
            elif kind == 'FN' and rule in RECORD_RULES and first_before_settle(rule, ps) >= 0.5:
                cause = 'timing'
            elif ok['d'] and rule in RECORD_RULES:
                cause = 'movement model'
            elif kind == 'FP' and frac > 0:
                cause = 'transient'
            else:
                cause = 'rule/model'
            table[rule][f'{kind}:{cause}'] += 1
            out.append({'scene': sid, 'rule': rule, 'kind': kind, 'cause': cause, 'frac': round(frac, 2), 'plays': len(ps),
                        'fix': {v: fix[v] for v in 'abcd'}})
    return table, out


# ---- Where the player engages ----------------------------------------------------------------------------------------------

def engage_report(game, inputs, rows, plays):
    reach = ledger.reach_windows(game)
    groups = collections.defaultdict(list)
    for sid, inp in inputs.items():
        r = rows.get(sid)
        if not r:
            continue
        for p in plays.get((game, r['key']), []):
            s = p['start']
            if not s.get('from'):
                continue
            run = next((r for a, b, r in reach if a <= p['when'] <= b), None)
            owner = (inp.get('owner') or {}).get('at')
            groups[inp.get('engageHow') or '?'].append({
                'err': ledger.flat(s['from'], inp['start']) / 100, 'markM': s.get('markM'), 'reach': run is not None,
                'began': 'console' if run is None else 'player' if run.get('by') in ledger.PLAYER_STARTS else 'runner',
                'fromOwner': ledger.flat(s['from'], owner) / 100 if owner else None,
                'facingOwner': yaw_off(p['facing0'], bearing(p['eyes0'], owner)) if owner and ledger.flat(p['eyes0'], owner) > 50 else None,
                'rule': s.get('rule')})
    return groups


# ---- The observed-only rules -----------------------------------------------------------------------------------------------

def owner_at(play):
    q = next((q for q in play['people0'] if q['owner']), None)
    return q['at'] if q else None


def behind_predicates(play, squad):
    """(observed, predicted from the true places with the player facing the owner, the same with the player's own facing, the
    player's facing more than 60 degrees off the owner). The squad at the opening record (the rule's own), a speaker at the settle."""
    rule = 'squad-behind' if squad else 'speaker-behind'
    seen = rule in play['rules']
    own = owner_at(play)
    eyes, people, facing = (play['eyes0'], play['people0'], play['facing0']) if squad else (play['eyesS'], play['peopleS'], play['facingS'])
    if not own or not eyes or ledger.flat(eyes, own) < 50:
        return seen, None, None, None
    face = bearing(eyes, own)
    limit = audit.SQUAD_BEHIND_DEG if squad else audit.BEHIND_DEG
    said_owner = said_own = False
    for q in people:
        if not q['now'] or (squad and (not q['squad'] or q['owner'])):
            continue
        if not squad and q['name'] not in play['speakers']:  # a speaker: the owner, a squadmate with a line, anyone (the rule's own)
            continue
        b = bearing(eyes, q['now'])
        said_owner |= yaw_off(b, face) > limit
        said_own |= yaw_off(b, facing) > limit
    return seen, said_owner, said_own, yaw_off(facing, face) > 60


def face_cases(game, play, inp):
    """Per owed person (the owner, a speaker): (fired, seated or stunt, body yaw at the opening off the bearing to the eyes, off the
    bearing to the ledger's engage place, off the bearing to the observed engage place)."""
    fired = {w for r, w, _a in play['found'] if r == 'face-off-you'}
    out = []
    for q in play['people0']:
        if q['squad'] or q['yaw'] is None or not q['at']:
            continue
        if not (q['owner'] or q['name'] in play['speakers']):
            continue
        now = next((s for s in play['peopleS'] if s['id'] == q['id']), None)
        if not now or not play['eyesS']:
            continue
        head = q.get('head')
        seated = bool(head and q['at'] and head[2] - q['at'][2] < SEATED_HEAD_UNITS and head[2] - q['at'][2] > audit.LYING_HEAD_UNITS)
        cant = seated or q['stunt'] or (game == 'LE1' and play['staged'])
        true_off = yaw_off(q['yaw'], bearing(now['now'], play['eyesS']))
        led = yaw_off(q['yaw'], bearing(q['at'], inp['start'])) if inp else None
        obs = yaw_off(q['yaw'], bearing(q['at'], play['start']['from'])) if play['start'].get('from') else None
        out.append((q['name'] in fired or q['id'] in fired, cant, true_off, led, obs))
    return out


def score(pairs):
    """[(seen, said)] -> (TP, FP, FN, TN)."""
    c = collections.Counter((bool(a), bool(b)) for a, b in pairs if b is not None)
    return c[(True, True)], c[(False, True)], c[(True, False)], c[(False, False)]


def fmt_score(name, t):
    tp, fp, fn, tn = t
    hit = f'{tp / (tp + fn) * 100:3.0f}%' if tp + fn else '  -'
    fa = f'{fp / (fp + tn) * 100:3.0f}%' if fp + tn else '  -'
    return f'    {name:<58} TP {tp:4d} FP {fp:4d} FN {fn:4d} TN {tn:5d}  catch {hit}  false alarms {fa}'


def observed_only_report(game, inputs, rows, plays):
    lines = []
    allp = [p for k, ps in plays.items() if k[0] == game for p in ps]
    scenes = {k: ps for k, ps in plays.items() if k[0] == game}
    lines.append(f'  observed-only rules over {len(allp)} plays of {len(scenes)} scenes (all played scenes, not only predicted ones):')
    for rule in OBSERVED_ONLY:
        n = sum(1 for p in allp if rule in p['rules'])
        sc = sum(1 for ps in scenes.values() if sum(1 for p in ps if rule in p['rules']) * 2 >= len(ps))
        anys = sum(1 for ps in scenes.values() if any(rule in p['rules'] for p in ps))
        lines.append(f'    {rule:<22} {n:4d} plays ({n / max(1, len(allp)) * 100:3.0f}%), scenes: in half their plays {sc:3d}, ever {anys:3d}')
    inp_by_key = {rows[s]['key']: inputs[s] for s in inputs if s in rows}
    for squad in (False, True):
        rule = 'squad-behind' if squad else 'speaker-behind'
        trip = [behind_predicates(p, squad) for p in allp]
        lines.append(fmt_score(f'{rule}: true places, player facing the owner', score((s, d) for s, d, _o, _r in trip)))
        lines.append(fmt_score(f'{rule}: true places, the player\'s own facing', score((s, o) for s, _d, o, _r in trip)))
        bh = [b for p in allp for b in p.get('behind', []) if b['rule'] == rule]
        if bh:
            lines.append(f'      at the record it fired ({len(bh)}): the person moved >1 m since the opening {sum(1 for b in bh if b["movedM"] > 1)}, '
                         f'the player turned >45 deg {sum(1 for b in bh if b["turned"] > 45)}, his eyes moved >1 m '
                         f'{sum(1 for b in bh if b["eyesMovedM"] > 1)}, before the settle {sum(1 for b in bh if not b["settled"])}; '
                         f'who: a squadmate {sum(1 for b in bh if b["squad"])}, the owner {sum(1 for b in bh if b["owner"])}')
        seen_runner = [r for s, _d, _o, r in trip if s and r is not None]
        if seen_runner:
            lines.append(f'      of its plays, the player faced >60 deg off the owner at the record judged: {sum(seen_runner)}/{len(seen_runner)}')
    cases = []
    for (g, key), ps in scenes.items():
        for p in ps:
            cases += face_cases(game, p, inp_by_key.get(key))
    for name, pred in (('face-off-you: body > FACE_OFF+NECK (95 deg) off the eyes, anyone', lambda c: c[2] > audit.FACE_OFF_DEG + NECK_DEG),
                       ('face-off-you: seated/stunt/ME1-staged and > 35 deg off the eyes', lambda c: c[1] and c[2] > audit.FACE_OFF_DEG),
                       ('face-off-you: either of the two above', lambda c: c[2] > audit.FACE_OFF_DEG + NECK_DEG or (c[1] and c[2] > audit.FACE_OFF_DEG)),
                       ('face-off-you: the same, eyes at the ledger\'s engage place', lambda c: None if c[3] is None else (c[3] > 95 or (c[1] and c[3] > 35))),
                       ('face-off-you: the same, eyes at the observed engage place', lambda c: None if c[4] is None else (c[4] > 95 or (c[1] and c[4] > 35)))):
        lines.append(fmt_score(name, score((c[0], pred(c)) for c in cases)))
    lines.append(fmt_score('look-at-body: body > 0.5 m from the eyes at the settle', score(
        ('look-at-body' in p['rules'], None if p['bodyFromEyesS'] is None else p['bodyFromEyesS'] > audit.LOOK_AWAY_M) for p in allp)))
    lines.append(fmt_score('eyes-off-body: seated or scene hands at the settle', score(
        ('eyes-off-body' in p['rules'], bool(p['seatS'] or p['sceneHandsS'])) for p in allp)))
    lines.append(fmt_score('hands-off-controllers: seated or scene hands at the settle', score(
        ('hands-off-controllers' in p['rules'], bool(p['seatS'] or p['sceneHandsS'])) for p in allp)))
    lines.append(fmt_score('eye-height: the mark 0.3 m or more above/below the engage place', score(
        ('eye-height' in p['rules'], None if p['start'].get('riseM') is None else abs(p['start']['riseM']) >= 0.3) for p in allp)))
    return lines


# ---- The report ------------------------------------------------------------------------------------------------------------

def report_game(game, folder, plays, exe, out):
    inputs = {s['id']: s for s in (json.loads(t) for t in open(os.path.join(folder, 'scenes.jsonl'), encoding='utf-8'))}
    rows = {r['id']: r for r in (json.loads(t) for t in open(os.path.join(folder, 'ledger.jsonl'), encoding='utf-8'))}
    lines = [f'{game}: {len(inputs)} predicted scenes; played with records: '
             f'{sum(1 for s in inputs if s in rows and plays.get((game, rows[s]["key"])))} scenes, '
             f'{sum(len(plays.get((game, rows[s]["key"]), [])) for s in inputs if s in rows)} plays']
    by, _res = run_variants(game, inputs, rows, plays, exe, out)
    table, cases = classify(game, inputs, rows, plays, by)
    lines.append('  1. the calibrated rules\' misses by cause (per scene; a: observed player place, b: observed people, c: both)')
    for rule in GEOMETRIC:
        t = table[rule]
        causes = ', '.join(f'{k} {v}' for k, v in sorted(t.items()) if ':' in k)
        lines.append(f'    {rule:<15} TP {t["TP"]:2d} FP {t["FP"]:2d} FN {t["FN"]:2d} TN {t["TN"]:2d}   {causes}')
    tot = collections.Counter(c['cause'] for c in cases)
    lines.append('    all misses: ' + ', '.join(f'{k} {v}' for k, v in tot.most_common()))
    groups = engage_report(game, inputs, rows, plays)
    lines.append('  2. where the player engages: the ledger\'s place against records\' start.from (m), by the engage rule')
    allg = [x for v in groups.values() for x in v]
    for how, v in sorted(groups.items(), key=lambda kv: -len(kv[1])) + [('all', allg)]:
        if not v:
            continue
        by = {b: [x['err'] for x in v if x['began'] == b] for b in ('player', 'runner', 'console')}
        fo = [x['facingOwner'] for x in v if x['facingOwner'] is not None]
        lines.append(f'    {how:<18} {len(v):4d} plays  error median {median([x["err"] for x in v]):6.2f}  (' +
                     '; '.join(f'{b} {len(e)}: {median(e):6.2f}' for b, e in by.items()) + ')  '
                     f'observed from->mark {median([x["markM"] for x in v if x["markM"] is not None]):5.2f}  from->owner '
                     f'{median([x["fromOwner"] for x in v if x["fromOwner"] is not None]):5.2f}  facing off the owner median '
                     f'{median(fo):4.0f} deg, >60: {sum(1 for f in fo if f > 60)}/{len(fo)}')
    lines.append(f'    plays begun as a player begins a scene: {sum(1 for x in allg if x["began"] == "player")} of {len(allg)} '
                 f'(the rest at the runner\'s place: their start.from is the harness, not a player)')
    events = collections.Counter(s.get('startEvent') or '-' for s in inputs.values())
    lines.append('    how the predicted scenes start (the scan\'s start event; engageKnown false for ' +
                 f'{sum(1 for s in inputs.values() if s.get("engageKnown") is False)}): ' +
                 ', '.join(f'{e} {n}' for e, n in events.most_common()))
    lines += observed_only_report(game, inputs, rows, plays)
    return lines, {'table': {k: dict(v) for k, v in table.items()}, 'cases': cases}


def main(argv):
    # A folder holding <game>\ ledgers, or (the default) the scene tools' durable home's <game>\ledger (tools/scene_data.py).
    folder = ledger.option(argv, '--ledger', 'home')
    games = (ledger.option(argv, '--games') or 'LE1,LE2,LE3').split(',')
    exe = ledger.predictor_exe(ledger.option(argv, '--exe'))
    out = ledger.option(argv, '--out', os.path.join(ROOT, 'scratch', 'offline-gap'))
    os.makedirs(out, exist_ok=True)
    windows = [] if '--keep-canaries' in argv else ledger.canary_windows()
    plays = load_plays(ledger.stances_dir(argv), set(games), windows)
    lines, data = [], {}
    for game in games:
        sub = ledger.SD.ledger(game) if folder == 'home' else os.path.join(folder, game.lower())
        if not os.path.exists(os.path.join(sub, 'scenes.jsonl')):
            continue
        g_lines, data[game] = report_game(game, sub, plays, exe, out)
        lines += g_lines
    print('\n'.join(lines))
    if ledger.option(argv, '--json'):
        json.dump(data, open(ledger.option(argv, '--json'), 'w', encoding='utf-8'), indent=1, default=str)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

# SPDX-License-Identifier: MIT
"""The scene sweep's data side (2026-12-03, research/114): a sampled percentage of each game's first-person scenes, chosen by kind and
by what holds the player (a seat, a ride, a black screen, a walk-and-talk, a far scene), played unattended by tools/scene-sweep.ps1,
then judged as a sample: per kind the share of plays with a finding, its 95% interval, the scenes it stands for, what differed from
play to play, the reach failures kept apart from the mod's, the eye check, and the trend against the previous sweep.

    python -I tools/scene-sweep.py sample --game LE1|LE2|LE3 --percent 10 [--seed 7] [--plays 1] [--hours 0] [--min 1]
                                          [--include k1,k2] [--exclude k3] [--retry] [--out sample.json] [--plan-out plan.json]
                                          [--me1-plan %LOCALAPPDATA%/MEVR/sweep/plan.json]
    python -I tools/scene-sweep.py report --run <sweep folder> [--previous <sweep folder>|none] [--stances <dir>]
    python -I tools/scene-sweep.py estimate --run <sweep folder>     what the samples would cost, no game

sample: the candidates are the scenes a runner can start: ME2 and ME3 the scene-reach routes (scratch/scene-reach/<game>/routes.jsonl:
a route with an arrival and a place to stand, not refused; a scene whose last reach run failed to reach it, not-streamed,
approach-blocked, load-failed or no-route, is left out unless --retry), ME1 the conversation sweep's plan (its `smoke` scenes; the
3D screen's set pieces and the barks are not first person). Each candidate is in its kind's stratum and in each hold stratum it has
(the scene ledger's holds; ME1's ledger has none, so SEATS names ME1's one seated scene). A stratum's quota is --percent of its
candidates, rounded up, at least --min; the strata are filled round by round (the rarest first), one scene each a round, so a time
budget (--hours, per game) that runs out still leaves every stratum its first scenes. Within a stratum the pick is random (--seed)
and weighted toward the ledger's predicted risk and toward scenes never played. ME1's --plan-out is the sweep plan cut down to the
sample (tools/conversation-sweep.ps1 -Plan), its maps in the plan's order so each level opens once.

report: reads the run folder tools/scene-sweep.ps1 wrote (run.json; sample-<game>.json; ME2/ME3 the scene-reach results whose `run` is
the sweep's id; ME1 the conversation sweep's results in le1-p<play>), the stance records of each game's window
(%LOCALAPPDATA%/MEVR/stances, judged by tools/scene_audit.py) and the eye checks (eyes.json, tools/eye-pair-check.py). Writes
report.md, summary.json and tour-candidates.json (scenes for tools/headset-tour.py plan --from-sweep: per game and kind one clean scene
the owner can confirm, and the scenes whose findings the owner should judge). Exit code 1 when a play had a severity-3 finding.

Everything this reads and writes is game data (scene names, places): keep it out of the repository; the sweep folders live under
%LOCALAPPDATA%/MEVR/scene-sweep. Tests: tests/SceneSweepTests.py (ctest mevr-scene-sweep).
"""
import argparse
import collections
import datetime
import glob
import importlib.util
import json
import math
import os
import random
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
GAMES = ('LE1', 'LE2', 'LE3')
LOCAL = os.environ.get('LOCALAPPDATA', '')
SWEEPS = os.path.join(LOCAL, 'MEVR', 'scene-sweep')
STANCES = os.path.join(LOCAL, 'MEVR', 'stances')
SESSIONS = os.path.join(LOCAL, 'MEVR', 'sessions')
ME1_PLAN = os.path.join(LOCAL, 'MEVR', 'sweep', 'plan.json')

HOLD_STRATA = ('seat', 'ride', 'black', 'pace', 'far')   # what holds the player (the census's); every sweep has some of each
# ME1's ledger has no holds: its seated scenes by name (research/76 B5 and section 11: the dancer's seat at Chora's Den, which the
# owner played in the world on 2026-11-21 though the plan files it with the set pieces, and Wrex at Fist's, where the seat rule ran).
SEATS = {'LE1': ('sta60_stripperseat', 'sta60_wrex_at_fists')}
REACH_FAILED = ('not-streamed', 'approach-blocked', 'load-failed', 'no-route', 'refused')
# Minutes a play costs, measured: ME2 and ME3 scene-reach plays 2026-12-03, about 5.3 min each with the whole walk up (the load, the
# route, the walk, the scene at -Seconds 45, its end); about 4.5 with -ApproachM 10. ME1's sweep, pace skip, about 2 min a scene and
# 1.5 a level opened. A stretch's own cost (prep or the session's deploy, the launch, the restore): 5 min.
PLAY_MIN = {'LE1': 2.0, 'LE2': 4.5, 'LE3': 4.5}
LEVEL_MIN = 1.5
STRETCH_MIN = 5.0
STRETCH_BUDGET_MIN = 48.0   # what one stretch plays at most (the run lock's hard cap is an hour from the take; prep, launch, restore)


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def read_jsonl(path):
    out = []
    if not os.path.exists(path):
        return out
    with open(path, encoding='utf-8-sig') as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            try:
                out.append(json.loads(line))
            except ValueError:
                continue
    return out


def bare(name):
    """A scene's name for matching across the tools: lower case, no game, no package (`BioConversation a_d.a_dlg` -> a), no
    `_dlg`/`_d` ending (scene-reach's key `procer_vixen_intro_d`, the records' `procer_vixen_intro_dlg`)."""
    name = str(name or '').lower()
    name = name.split(':', 1)[-1].split(' ')[-1].split('.')[-1]
    for end in ('_dlg', '_d'):
        if name.endswith(end):
            name = name[:-len(end)]
    return name


# ---------------------------------------------------------------------------------------------------------------------- sample

def ledger_rows(game, ledger=None):
    path = ledger or os.path.join(ROOT, 'scratch', 'scene-ledger', game.lower(), 'ledger.jsonl')
    return {bare(r.get('key')): r for r in read_jsonl(path)}


def last_outcomes(game, results=None):
    path = results or os.path.join(ROOT, 'scratch', 'scene-reach', game.lower(), 'results.jsonl')
    last = {}
    for r in read_jsonl(path):
        last[bare(r.get('key'))] = r.get('outcome')
    return last


def candidates(game, routes=None, ledger=None, results=None, me1_plan=None, retry=False):
    """[{key, kind, hold, strata, risk, plays, predicted, map?, why}] the scenes a runner can start, and the population per kind
    (the ledger's world scenes)."""
    rows = ledger_rows(game, ledger)
    population = collections.Counter(r.get('kind', '?') for r in rows.values() if r.get('world'))
    for h in HOLD_STRATA:
        n = sum(1 for r in rows.values() if r.get('world') and h in (r.get('hold') or []))
        if n:
            population[f'hold:{h}'] = n
    out = []
    if game == 'LE1':
        plan = json.load(open(me1_plan or ME1_PLAN, encoding='utf-8'))
        for level in plan.get('maps', []):
            for chunk in level.get('chunks', []):
                for s in chunk.get('scenes', []):
                    seat = bare(s['conversation']) in {bare(x) for x in SEATS.get(game, ())}
                    if s.get('sweep') != 'smoke' and not seat:
                        continue
                    row = rows.get(bare(s['conversation']), {})
                    hold = list(row.get('hold') or []) + (['seat'] if seat else [])
                    out.append({'key': s['conversation'], 'kind': s.get('kind') or row.get('kind', '?'), 'hold': hold,
                                'risk': row.get('risk', 0), 'plays': row.get('plays', 0), 'predicted': row.get('predicted', []),
                                'map': level['map']})
    else:
        last = last_outcomes(game, results)
        path = routes or os.path.join(ROOT, 'scratch', 'scene-reach', game.lower(), 'routes.jsonl')
        for r in read_jsonl(path):
            if r.get('reach') in ('none', 'refused') or not r.get('arrival') or not r.get('stand'):
                continue
            if not retry and last.get(bare(r['key'])) in REACH_FAILED:
                continue
            row = rows.get(bare(r['key']), {})
            out.append({'key': r['key'], 'kind': r.get('kind') or row.get('kind', '?'), 'hold': list(r.get('hold') or row.get('hold') or []),
                        'risk': row.get('risk', 0), 'plays': row.get('plays', 0), 'predicted': row.get('predicted', []),
                        'reach': r.get('reach'), 'method': r.get('method'), 'lastOutcome': last.get(bare(r['key']))})
    for c in out:
        c['strata'] = [f"kind:{c['kind']}"] + [f'hold:{h}' for h in HOLD_STRATA if h in c['hold']]
    return out, dict(population)


def estimate_min(game, scenes, plays):
    """Minutes the scenes cost to play `plays` times (no stretch overhead)."""
    minutes = PLAY_MIN[game] * plays * len(scenes)
    if game == 'LE1':
        minutes += LEVEL_MIN * plays * len({s.get('map') for s in scenes})
    return minutes


def choose(cands, percent, seed, minimum=1, budget_min=0.0, game='LE2', plays=1, include=(), exclude=()):
    """The sample: [candidate with `stratum` (the one it was picked for)], and each stratum's size and quota."""
    rng = random.Random(seed)
    exclude = {bare(k) for k in exclude}
    cands = [c for c in cands if bare(c['key']) not in exclude]
    members = collections.defaultdict(list)
    for c in cands:
        for s in c['strata']:
            members[s].append(c)
    quota = {s: max(minimum, math.ceil(len(m) * percent / 100.0)) for s, m in members.items()}
    order = sorted(members, key=lambda s: (not s.startswith('hold:'), len(members[s]), s))
    chosen, taken = [], set()

    def cost(c):
        return estimate_min(game, chosen + [c], plays) - estimate_min(game, chosen, plays)

    spent = 0.0
    for key in include:
        c = next((c for c in cands if bare(c['key']) == bare(key)), None)
        if c and bare(c['key']) not in taken:
            spent += cost(c)
            chosen.append(dict(c, stratum='included'))
            taken.add(bare(c['key']))
    full = set()
    while True:
        progress = False
        for s in order:
            if s in full:
                continue
            have = sum(1 for c in chosen if s in c['strata'])
            pool = [c for c in members[s] if bare(c['key']) not in taken]
            if have >= quota[s] or not pool:
                full.add(s)
                continue
            weights = [1.0 + float(c.get('risk') or 0) + (2.0 if not c.get('plays') else 0.0) for c in pool]
            pick = rng.choices(pool, weights=weights, k=1)[0]
            extra = cost(pick)
            if budget_min > 0 and spent + extra > budget_min:
                full.add(s)
                continue
            spent += extra
            chosen.append(dict(pick, stratum=s))
            taken.add(bare(pick['key']))
            progress = True
        if not progress:
            break
    if game == 'LE1':   # the plan's level order: each level opens once
        maps = []
        for c in cands:
            if c.get('map') not in maps:
                maps.append(c.get('map'))
        chosen.sort(key=lambda c: maps.index(c.get('map')))
    sizes = {s: len(m) for s, m in members.items()}
    return chosen, sizes, quota


def stretches_of(game, scenes, plays):
    """The sample cut into stretches that fit STRETCH_BUDGET_MIN: [[key, ...], ...] (ME1 whole levels: a level opens once)."""
    out, cur, used = [], [], 0.0
    groups = []
    if game == 'LE1':
        for s in scenes:
            if groups and groups[-1][0] == s.get('map'):
                groups[-1][1].append(s)
            else:
                groups.append((s.get('map'), [s]))
    else:
        groups = [(s['key'], [s]) for s in scenes]
    for _, group in groups:
        need = estimate_min(game, group, plays)
        if cur and used + need > STRETCH_BUDGET_MIN:
            out.append(cur)
            cur, used = [], 0.0
        cur += [s['key'] for s in group]
        used += need
    if cur:
        out.append(cur)
    return out


def cut_plan(plan, keys):
    """ME1's sweep plan with only these scenes (the runner's schema: maps, chunks, scenes; `scenes` the count)."""
    want = {bare(k) for k in keys}
    maps = []
    for level in plan.get('maps', []):
        chunks = []
        for chunk in level.get('chunks', []):
            scenes = [s for s in chunk.get('scenes', []) if bare(s['conversation']) in want]
            if scenes:
                chunks.append(dict(chunk, scenes=scenes))
        if chunks:
            maps.append(dict(level, chunks=chunks))
    return {'scenes': sum(len(c['scenes']) for m in maps for c in m['chunks']), 'maps': maps, 'unreachable': []}


def sample_cmd(a):
    cands, population = candidates(a.game, a.routes, a.ledger, a.results, a.me1_plan, a.retry)
    seed = a.seed if a.seed is not None else int(datetime.date.today().strftime('%Y%m%d'))
    chosen, sizes, quota = choose(cands, a.percent, seed, a.min, a.hours * 60.0, a.game, a.plays,
                                  [k for k in (a.include or '').split(',') if k], [k for k in (a.exclude or '').split(',') if k])
    minutes = estimate_min(a.game, chosen, a.plays)
    stretches = stretches_of(a.game, chosen, a.plays)
    doc = {'game': a.game, 'percent': a.percent, 'seed': seed, 'plays': a.plays, 'candidates': len(cands), 'population': population,
           'strata': {s: {'candidates': sizes[s], 'quota': quota[s], 'sampled': sum(1 for c in chosen if s in c['strata'])} for s in sorted(sizes)},
           'scenes': chosen, 'estimateMin': round(minutes + STRETCH_MIN * len(stretches)), 'stretches': stretches}
    if a.game == 'LE1' and a.plan_out:
        plan = json.load(open(a.me1_plan or ME1_PLAN, encoding='utf-8'))
        with open(a.plan_out, 'w', encoding='utf-8', newline='\n') as f:
            json.dump(cut_plan(plan, [c['key'] for c in chosen]), f, indent=1)
        doc['plan'] = a.plan_out
    text = json.dumps(doc, indent=1)
    if a.out:
        with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text + '\n')
    print(f"{a.game}: {len(chosen)} of {len(cands)} startable scenes ({a.percent:g}% a stratum, at least {a.min}; seed {seed}), "
          f"{a.plays} play(s) each: about {doc['estimateMin']} min in {len(stretches)} stretch(es)")
    for s, v in doc['strata'].items():
        print(f"  {s:14} {v['sampled']:3} of {v['candidates']:3} (quota {v['quota']})")
    return 0


# ---------------------------------------------------------------------------------------------------------------------- report

def wilson(k, n, z=1.96):
    """The 95% interval of a share k/n (Wilson's): (low, high) in 0..1; (0, 1) with no plays."""
    if n <= 0:
        return 0.0, 1.0
    p = k / n
    d = 1 + z * z / n
    c = p + z * z / (2 * n)
    r = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n))
    return max(0.0, (c - r) / d), min(1.0, (c + r) / d)


def stamp(text):
    return datetime.datetime.fromisoformat(str(text)[:19])


def read_stances(folder, since, until, game):
    out = []
    for path in glob.glob(os.path.join(folder, '*.json')):
        try:
            t = datetime.datetime.strptime(os.path.basename(path)[:19], '%Y-%m-%d_%H-%M-%S')
        except ValueError:
            continue
        if not (since <= t <= until):
            continue
        try:
            st = json.load(open(path, encoding='utf-8'))
        except (OSError, ValueError):
            continue
        if not isinstance(st, dict) or 'player' not in st or 'people' not in st or st.get('game', 'LE1') != game:
            continue
        st['_file'] = path
        st['_at'] = t
        out.append(st)
    return out


def eyes_of(path):
    """An eye check's verdict from its eyes.json (tools/eye-pair-check.py): 'clean', a finding's name, or None (no check)."""
    if not path or not os.path.exists(path):
        return None
    try:
        doc = json.load(open(path, encoding='utf-8'))
    except (OSError, ValueError):
        return 'unreadable'
    found = doc.get('findings') or doc.get('verdicts') or []
    if isinstance(found, dict):
        found = [k for k, v in found.items() if v]
    names = [f.get('verdict') or f.get('rule') or str(f) if isinstance(f, dict) else str(f) for f in found]
    if names:
        return ', '.join(sorted(set(names)))
    verdict = doc.get('verdict')
    return verdict if verdict else 'clean'


def plays_of(run, game, audit, stances_dir):
    """Every play of a game in the run: [{key, kind, hold, play, outcome, world, rules, severity, eyes, at}]."""
    meta = run['games'].get(game) or {}
    sample = json.load(open(os.path.join(run['_folder'], f'sample-{game.lower()}.json'), encoding='utf-8'))
    by_key = {bare(s['key']): s for s in sample['scenes']}
    if not meta.get('since'):
        return [], sample
    since, until = stamp(meta['since']), stamp(meta.get('until') or datetime.datetime.now().isoformat())
    records = read_stances(stances_dir, since, until + datetime.timedelta(seconds=30), game)
    groups = audit.group(records)
    plays = []
    if game == 'LE1':
        for path in sorted(glob.glob(os.path.join(run['_folder'], 'le1-p*', 'results.jsonl'))):
            play = int(re.search(r'le1-p(\d+)', path).group(1))
            for r in read_jsonl(path):
                k = bare(r.get('conversation'))
                s = by_key.get(k)
                if not s:
                    continue
                summary = r.get('summary') or {}
                eyes = r.get('eyes') if isinstance(r.get('eyes'), str) else None
                if eyes is None and isinstance(r.get('eyes'), dict):
                    eyes = eyes_of_doc(r['eyes'])
                if eyes is None:
                    eyes = eyes_of(os.path.join(os.path.dirname(path), 'eyes', f"{r.get('conversation')}.json"))
                plays.append({'key': s['key'], 'kind': s['kind'], 'hold': s.get('hold', []), 'play': play,
                              'outcome': 'started' if r.get('outcome') == 'played' else (r.get('outcome') or '?'),
                              'world': bool(summary.get('world')), 'eyes': eyes, '_bare': k})
        # Each play's records: the groups of its conversation, in the order played.
        mine = collections.defaultdict(list)
        for gkey, recs in sorted(groups.items(), key=lambda kv: kv[1][0]['_file']):
            mine[bare(recs[-1].get('conversation'))].append(recs)
        used = collections.Counter()
        for p in plays:
            got = mine.get(p['_bare'], [])
            i = used[p['_bare']]
            used[p['_bare']] += 1
            p['records'] = got[i] if i < len(got) else None
    else:
        lines = [r for r in read_jsonl(os.path.join(ROOT, 'scratch', 'scene-reach', game.lower(), 'results.jsonl'))
                 if r.get('run') == run['id']]
        for r in lines:
            s = by_key.get(bare(r['key']), {'key': r['key'], 'kind': r.get('kind', '?'), 'hold': r.get('hold', [])})
            a = stamp(r['since']) if r.get('since') else None
            b = stamp(r['when'])
            recs = None
            if a is not None:
                inside = [g for g in groups.values() if a <= g[0]['_at'] <= b + datetime.timedelta(seconds=10)]
                named = [g for g in inside if bare(g[-1].get('conversation')) == bare(r['key'])]
                recs = (named or inside or [None])[0]
            eyes = None
            if r.get('folder') and r.get('session'):
                eyes = eyes_of(os.path.join(SESSIONS, r['session'], r['folder'], 'eyes.json'))
            plays.append({'key': s['key'], 'kind': s.get('kind', '?'), 'hold': s.get('hold', []), 'play': r.get('play', 1),
                          'outcome': r.get('outcome', '?'), 'world': bool(r.get('world')), 'eyes': eyes, 'records': recs,
                          'detail': r.get('detail', '')})
    for p in plays:
        recs = p.pop('records', None)
        p.pop('_bare', None)
        found = []
        if recs and recs[-1]['player'].get('eyes'):
            try:
                found = audit.findings(recs)
            except (KeyError, TypeError, ValueError):
                found = []
        p['judged'] = bool(recs)
        p['rules'] = sorted({f['rule'] for f in found})
        p['severity'] = max((audit.RULES.get(r, (0,))[0] for r in p['rules']), default=0)
    return plays, sample


def eyes_of_doc(doc):
    found = doc.get('findings') or doc.get('verdicts') or []
    return ', '.join(sorted({f.get('verdict') or f.get('rule') or str(f) if isinstance(f, dict) else str(f) for f in found})) or \
        doc.get('verdict') or 'clean'


def previous_run(run_folder):
    root = os.path.dirname(os.path.abspath(run_folder))
    best = None
    for path in glob.glob(os.path.join(root, '*', 'summary.json')):
        folder = os.path.dirname(path)
        if os.path.abspath(folder) == os.path.abspath(run_folder):
            continue
        if os.path.basename(folder) < os.path.basename(os.path.abspath(run_folder)) and (best is None or folder > best):
            best = folder
    return best


def report_cmd(a):
    audit = _load('scene_audit', 'scene_audit.py')
    folder = os.path.abspath(a.run)
    run = json.load(open(os.path.join(folder, 'run.json'), encoding='utf-8'))
    run['_folder'] = folder
    prev_folder = None if a.previous == 'none' else (a.previous or previous_run(folder))
    prev = json.load(open(os.path.join(prev_folder, 'summary.json'), encoding='utf-8')) if prev_folder else None
    lines = [f"# Scene sweep {run['id']}", '',
             f"{run.get('percent')}% of each stratum's startable scenes, {run.get('plays', 1)} play(s) each, seed {run.get('seed')}; "
             f"started {run.get('started')}, finished {run.get('finished') or '(unfinished)'}.", '']
    summary = {'id': run['id'], 'games': {}}
    tour = []
    worst = 0
    for game in [g for g in GAMES if g in run.get('games', {})]:
        plays, sample = plays_of(run, game, audit, a.stances or STANCES)
        meta = run['games'][game]
        began = [p for p in plays if p['outcome'] == 'started']
        started = [p for p in began if p['judged']]
        screen = [p for p in began if not p['judged'] and not p['world']]
        lines += [f"## {game}", '',
                  f"Sampled {len(sample['scenes'])} of {sample['candidates']} startable scenes; played {len(plays)} time(s): "
                  f"{len(began)} started, {len(started)} of them judged from the overhead records"
                  + (f", {len(screen)} shown on the 3D screen by the mod's rules (nothing to judge from above)" if screen else '')
                  + f". Not played (the stretch at its cap or the game gone): {len(meta.get('notPlayed', []))}.", '']
        by_kind = collections.defaultdict(list)
        for p in started:
            by_kind[p['kind']].append(p)
            for h in HOLD_STRATA:
                if h in p['hold']:
                    by_kind[f'hold:{h}'].append(p)
        lines += ['| Kind | Scenes in the game | Sampled scenes | Plays judged | Plays with a finding (severity 2+) | 95% interval | '
                  'Scenes that stands for |', '|---|---|---|---|---|---|---|']
        kinds = {}
        for kind in sorted(by_kind):
            ps = by_kind[kind]
            bad = [p for p in ps if p['severity'] >= 2]
            lo, hi = wilson(len(bad), len(ps))
            pop = sample.get('population', {}).get(kind)
            stands = f"{round(len(bad) / len(ps) * pop)} ({round(lo * pop)}-{round(hi * pop)})" if pop and ps else '-'
            kinds[kind] = {'plays': len(ps), 'bad': len(bad), 'share': round(len(bad) / len(ps), 3) if ps else None,
                           'low': round(lo, 3), 'high': round(hi, 3), 'population': pop}
            trend = ''
            if prev and prev['games'].get(game, {}).get('kinds', {}).get(kind, {}).get('share') is not None and ps:
                was = prev['games'][game]['kinds'][kind]['share']
                trend = f" (was {round(was * 100)}%)"
            lines.append(f"| {kind} | {pop if pop is not None else '-'} | {len({p['key'] for p in ps})} | {len(ps)} | {len(bad)} "
                         f"({round(len(bad) * 100 / len(ps)) if ps else 0}%){trend} | {round(lo * 100)}-{round(hi * 100)}% | {stands} |")
        rules = collections.defaultdict(list)
        for p in started:
            for r in p['rules']:
                rules[r].append(p)
        lines += ['', '| Rule (severity) | Plays | Scenes |', '|---|---|---|']
        for r in sorted(rules, key=lambda r: (-audit.RULES.get(r, (0,))[0], r)):
            scenes = sorted({p['key'] for p in rules[r]})
            lines.append(f"| {r} ({audit.RULES.get(r, ('?',))[0]}) | {len(rules[r])} of {len(started)} | "
                         + ', '.join(f'`{bare(k)}`' for k in scenes[:12]) + (f' and {len(scenes) - 12} more' if len(scenes) > 12 else '') + ' |')
        # What varied from play to play (a scene played more than once whose findings differ).
        flaky = []
        for key in sorted({p['key'] for p in started}):
            ps = [p for p in started if p['key'] == key]
            if len(ps) > 1 and len({tuple(p['rules']) for p in ps}) > 1:
                flaky.append(f"- `{bare(key)}`: " + '; '.join(f"play {p['play']}: {', '.join(p['rules']) or 'clean'}" for p in ps))
        if flaky:
            lines += ['', 'Findings that varied from play to play:'] + flaky
        failed = collections.Counter(p['outcome'] for p in plays if p['outcome'] != 'started')
        if failed:
            lines += ['', 'Not started (the runner\'s reach, not the mod\'s scene): ' + ', '.join(f'{o} {n}' for o, n in failed.most_common())]
            for p in plays:
                if p['outcome'] != 'started':
                    lines.append(f"- `{bare(p['key'])}` play {p['play']}: {p['outcome']}{': ' + p['detail'] if p.get('detail') else ''}")
        # The eye check (tools/eye-pair-check.py): `not-taken` (no wheel came up) is no check; `unusable` (too few still frames,
        # no snapshot) is a check that answered nothing, kept apart from a finding.
        eyes = [p for p in plays if p.get('eyes') and p['eyes'] != 'not-taken']
        if eyes:
            off = [p for p in eyes if p['eyes'] not in ('clean', 'unusable', 'unreadable')]
            blind = [p for p in eyes if p['eyes'] in ('unusable', 'unreadable')]
            lines += ['', f"Eye checks at the first wheel: {len(eyes)} run, {len(off)} with a finding"
                      + (f", {len(blind)} unusable" if blind else '')]
            lines += [f"- `{bare(p['key'])}` play {p['play']}: {p['eyes']}" for p in off + blind]
        seats = [p for p in plays if 'seat' in p['hold']]
        lines += ['', f"Seated scenes: {len(seats)} play(s), {sum(1 for p in seats if p['outcome'] == 'started')} started"
                  + (': ' + ', '.join(sorted({f'`{bare(p["key"])}`' for p in seats})) if seats else ' (none sampled)'), '']
        worst = max([worst] + [p['severity'] for p in started])
        summary['games'][game] = {'kinds': kinds, 'plays': len(plays), 'started': sum(1 for p in plays if p['outcome'] == 'started'),
                                  'rules': {r: len(v) for r, v in rules.items()}, 'flaky': len(flaky),
                                  'notStarted': dict(failed), 'eyes': {'run': len(eyes), 'off': sum(1 for p in eyes if p['eyes'] != 'clean')}}
        # For the headset tour: per kind one clean scene the owner can confirm, and the scenes whose findings he should judge.
        for kind in sorted({p['kind'] for p in started}):
            clean = [p for p in started if p['kind'] == kind and not p['rules'] and p['world']]
            if clean:
                tour.append({'game': game, 'key': clean[0]['key'], 'kind': kind, 'why': 'clean by the audit: does the owner agree?'})
        for p in sorted(started, key=lambda p: -p['severity'])[:3]:
            if p['severity'] >= 2:
                tour.append({'game': game, 'key': p['key'], 'kind': p['kind'], 'why': 'the audit found: ' + ', '.join(p['rules'])})
    if prev_folder:
        lines += [f"Compared with {os.path.basename(prev_folder)}."]
    with open(os.path.join(folder, 'report.md'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    with open(os.path.join(folder, 'summary.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(summary, f, indent=1)
    with open(os.path.join(folder, 'tour-candidates.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(tour, f, indent=1)
    print('\n'.join(lines))
    print(f"report: {os.path.join(folder, 'report.md')}")
    return 1 if worst >= 3 else 0


def estimate_cmd(a):
    folder = os.path.abspath(a.run)
    total = 0
    for path in sorted(glob.glob(os.path.join(folder, 'sample-*.json'))):
        s = json.load(open(path, encoding='utf-8'))
        total += s['estimateMin']
        print(f"{s['game']}: {len(s['scenes'])} scenes, {s['plays']} play(s): about {s['estimateMin']} min in {len(s['stretches'])} stretch(es)")
    print(f"all: about {total} min of the game, plus the waits for the run lock")
    return 0


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd')
    s = sub.add_parser('sample')
    s.add_argument('--game', required=True, choices=GAMES)
    s.add_argument('--percent', type=float, default=10.0)
    s.add_argument('--seed', type=int)
    s.add_argument('--plays', type=int, default=1)
    s.add_argument('--hours', type=float, default=0.0)
    s.add_argument('--min', type=int, default=1)
    s.add_argument('--include', default='')
    s.add_argument('--exclude', default='')
    s.add_argument('--retry', action='store_true')
    s.add_argument('--out')
    s.add_argument('--plan-out')
    s.add_argument('--me1-plan')
    s.add_argument('--routes')
    s.add_argument('--ledger')
    s.add_argument('--results')
    r = sub.add_parser('report')
    r.add_argument('--run', required=True)
    r.add_argument('--previous')
    r.add_argument('--stances')
    e = sub.add_parser('estimate')
    e.add_argument('--run', required=True)
    a = ap.parse_args(argv)
    if a.cmd == 'sample':
        return sample_cmd(a)
    if a.cmd == 'report':
        return report_cmd(a)
    if a.cmd == 'estimate':
        return estimate_cmd(a)
    ap.print_help()
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

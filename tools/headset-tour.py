# SPDX-License-Identifier: MIT
"""The headset tour's stop list and its summary (research/113-headset-tour.md; the driver is tools/headset-tour.ps1).

  python -I tools/headset-tour.py plan --games LE1,LE2,LE3 [--per-kind 1] [--only-started] [--max 15]
        [--keys LE2:arvend_hackett_d,LE1:jug20_wrex] [--from-sweep <sweep run folder>] [--reach-dir <folder of <game>/routes.jsonl>]
        [--out <tour.json>]
  python -I tools/headset-tour.py summary <run folder> [--checklist notes/headset-checklist.md]
  python -I tools/headset-tour.py self-test

plan: one stop per scene the owner should look at, each with what the driver does to reach it and the question to answer:
  ME2/ME3  tools/scene-reach.py's routes (the durable home's <game>/reach/routes.jsonl, tools/scene_data.py) with
           their last result (results.jsonl): one scene per kind and per hold class (seat, ride, black), preferring a scene
           whose last play started it in the world (`outcome: started`, `world: true`); --only-started takes nothing else.
           Then the sequels' audit sets (tools/conversation-audit-set-le2.json, -le3.json) for a kind the routes didn't give.
  ME1      tools/conversation-headset-sample.json, one stop per scene, each from its numbered save (John02_<80 + n>,
           tools/conversation-sweep.py saves; tools/conversation-from-save.ps1 plays it).
  --keys       a hand list instead (LE2:<key>, LE1:<conversation>): looked up in the same sources, in that order.
  --from-sweep the scene sweep's tour-candidates.json in that folder ([{game, key, kind, why}]): those scenes, its `why`
               shown to the owner as the question's reason.
The tour is identifiers only (keys, save names, console lines): no game data. Generated tours go to
%LOCALAPPDATA%\\MEVR\\tour\\tour-<time>.json; tools/headset-tour-example.json is a committed one.

summary: a run folder of the driver's (%LOCALAPPDATA%\\MEVR\\tour\\<stamp>\\: tour.json, verdicts.jsonl) into verdicts.md (per
stop and per kind), and the lines of notes/headset-checklist.md that name a scene the owner passed (printed, never edited).
"""
from __future__ import annotations

import argparse
import datetime
import json
import math
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
GAMES = ('LE1', 'LE2', 'LE3')
HOLDS = ('seat', 'ride', 'black')
ANSWERS = ('good', 'problem', 'again', 'skip', 'end')

# The question per kind and per hold class: what the owner looks at (research/113 "The questions").
KIND_CHECK = {
    'framed': 'Does the scene open around you where you stand, and do the people face and look at you, not past you?',
    'stage': 'Do the people stand where the stage puts them, with you in the circle at a natural distance?',
    'moment': 'Does the scripted walk carry you smoothly, without a jump, a dip or your body left behind?',
    'walk': 'Do the people walk to their places naturally while you stand where you were?',
    'screen': 'It plays on the 3D cinema screen: is the screen well placed and steady, and does it close cleanly?',
}
HOLD_CHECK = {
    'seat': 'You are seated in it: the view stays at the seat with your head free, and the stick does not walk you.',
    'ride': 'A ride: the scene holds you in place while you look around freely.',
    'black': 'It opens from black: the picture comes back on the scene, with no flash or wrong frame.',
}
# The menu's "To start it by hand:" line per start method (empty: the driver starts it from the level's script; nothing to do).
HOW = {
    'use': 'face the person or the terminal in front of you and press A.',
    'touch': 'walk a step forward into the scene\'s trigger.',
    'fire': '',
}


def main_checkout() -> Path:
    """The main checkout (where scratch/ lives) when this is a worktree; this checkout otherwise."""
    try:
        out = subprocess.run(['git', 'rev-parse', '--path-format=absolute', '--git-common-dir'], cwd=REPO,
                             capture_output=True, text=True, timeout=20)
        common = Path(out.stdout.strip())
        if out.returncode == 0 and common.name == '.git' and common.parent.is_dir():
            return common.parent
    except (OSError, subprocess.SubprocessError):
        pass
    return REPO


def default_reach_dir() -> Path | None:
    """None: the scene tools' durable home (tools/scene_data.py), shared by every checkout."""
    return None


def game_reach(reach_dir: Path | None, game: str) -> Path:
    """A game's routes and results: <reach_dir>/<game> when one is given (--reach-dir), else the durable home's <game>/reach."""
    if reach_dir is not None:
        return reach_dir / game.lower()
    import importlib.util
    spec = importlib.util.spec_from_file_location('mevr_scene_data', REPO / 'tools' / 'scene_data.py')
    sd = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sd)
    return Path(sd.reach(game))


def read_jsonl(path: Path) -> list[dict]:
    if not path.is_file():
        return []
    rows = []
    for line in path.read_text(encoding='utf-8-sig').splitlines():
        line = line.strip()
        if line:
            try:
                rows.append(json.loads(line))
            except json.JSONDecodeError:
                pass
    return rows


def read_json(path: Path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def kind_word(text: str) -> str:
    """framed / stage / moment / walk / screen from a set's kind sentence or a route's kind."""
    t = (text or '').lower().strip()
    if t.startswith('a moment') or t.startswith('moment'):
        return 'moment'
    for k in ('framed', 'stage', 'walk', 'screen', 'moment'):
        if t.startswith(k) or t.startswith('a ' + k):
            return k
    for word, k in (('a stage', 'stage'), ('walk-up', 'walk'), ('framed', 'framed'), ('moment', 'moment'), ('3d screen', 'screen')):
        if word in t:
            return k
    return 'scene'


def short_name(key: str) -> str:
    """A moment's key (`SeqAct_Interp <package>.TheWorld....<sequence>.SeqAct_Interp_0`) as its sequence and object."""
    if ' ' not in key:
        return key
    return '.'.join(key.split(' ')[-1].split('.')[-2:])


def check_for(kind: str, holds: list[str], world: bool | None, why: str = '') -> str:
    parts = [KIND_CHECK.get(kind, 'Does the scene look and play right in first person?')]
    if world is False:
        parts = [KIND_CHECK['screen']]
    parts += [HOLD_CHECK[h] for h in HOLDS if h in holds]
    if why:  # the scene's context first: the sweep's reason or the audit set's description, as a sentence
        why = why.strip()
        parts.insert(0, why[:1].upper() + why[1:] + ('' if why[-1:] in '.?!' else '.'))
    return ' '.join(parts)


def short_key(key: str) -> str:
    return key.split(':', 1)[1] if re.match(r'^LE[123]:', key) else key


def face_from(stand, use) -> float | None:
    if not stand or not use:
        return None
    return round(math.degrees(math.atan2(use[1] - stand[1], use[0] - stand[0])), 1)


# ---- ME2 / ME3: the routes and the audit sets -----------------------------------------------------------------------------

def route_stop(route: dict, result: dict | None, why: str = '') -> dict | None:
    """A route of tools/scene-reach.py as the driver's reach: the arrival (save or fixture, its console lines), the player put at
    the scene's place (no walk: replays would take the real head), faced to it, then its starts."""
    arrival = route.get('arrival') or {}
    stand = route.get('stand')
    if route.get('reach') in ('none', 'refused') or not arrival or not stand:
        return None
    fires = [f"fire:{f['class']}:{f['text']}@{f.get('input', 0)}" for f in route.get('fires') or []]
    starts = list(fires)
    if result and result.get('by') == 'A' or route.get('method') == 'use' and not fires:
        starts.insert(0, 'a')  # the player's own A started it last time
    if not starts:
        return None
    face = face_from(stand, route.get('use'))
    if face is None:
        face = route.get('face')
    kind = kind_word(route.get('kind', ''))
    holds = [h for h in route.get('hold') or [] if h in HOLDS]
    world = result.get('world') if result else route.get('world')
    reach = {
        'save': arrival.get('save'),
        'fixture': arrival.get('fixture'),
        'route': [line for line in arrival.get('route') or [] if line],
        'before': ['mevr instances SFXGame.SFXPawn_Player TheWorld',
                   f'mevr setloc 0 {stand[0]:.0f} {stand[1]:.0f} {stand[2] + 40:.0f}', 'sleep:2'],
        'face': face,
        'starts': starts,
        'expect': (route.get('name') or route['key']).split('.')[-1],
        'package': route.get('package'),
    }
    title = route['key']
    return {
        'id': f"{route['game']}:{route['key']}", 'game': route['game'], 'key': route['key'], 'kind': kind, 'holds': holds,
        'source': 'route', 'title': title, 'check': check_for(kind, holds, world, why),
        'how': HOW.get(route.get('method') or 'fire', ''),
        'lastOutcome': result.get('outcome') if result else None, 'reach': reach,
    }


def audit_stop(game: str, entry: dict, career: str | None, why: str = '') -> dict | None:
    key = short_key(entry.get('key', ''))
    if not key or (not entry.get('save') and not entry.get('fixture')):
        return None
    save = entry.get('save')
    if save and '\\' not in save and career:
        save = career + '\\' + save
    start = entry.get('start') or 'wait'
    starts = [start] if start.startswith('fire:') or start in ('a', 'wait', 'idle') else ['wait']
    kind = kind_word(entry.get('kind', ''))
    moment = bool(entry.get('moment')) or kind == 'moment'
    reach = {
        'save': save, 'fixture': entry.get('fixture'), 'route': list(entry.get('route') or []),
        'before': list(entry.get('before') or []), 'face': entry.get('faceYaw'), 'starts': starts,
        'expect': '' if moment else key, 'package': None,
    }
    sid = f'{game}:{short_name(key)}' + (f"#{entry['id']}" if entry.get('id') else '')
    about = entry.get('kind') or ''
    if len(about) > 140:  # the set's description of the scene, cut at a word, as the question's context
        about = about[:140].rsplit(' ', 1)[0] + '...'
    return {
        'id': sid, 'game': game, 'key': key, 'kind': kind, 'holds': [], 'source': 'audit',
        'title': short_name(key) + (f" ({entry['id']})" if entry.get('id') else ''),
        'check': check_for(kind, [], None, why or about),
        'how': HOW['use'] if start == 'a' else '', 'lastOutcome': None, 'reach': reach,
    }


def last_results(results: list[dict]) -> dict[str, dict]:
    out: dict[str, dict] = {}
    for r in results:
        if r.get('key'):
            out[r['key']] = r  # the file is in time order: the last one wins
    return out


def score(result: dict | None) -> int:
    if not result:
        return 2
    if result.get('outcome') == 'started':
        return 0 if result.get('world', True) else 1
    return 3


def sequel_stops(game: str, reach_dir: Path | None, per_kind: int, only_started: bool) -> list[dict]:
    routes = read_jsonl(game_reach(reach_dir, game) / 'routes.jsonl')
    last = last_results(read_jsonl(game_reach(reach_dir, game) / 'results.jsonl'))
    candidates = []
    for r in routes:
        if r.get('noplace'):
            continue  # the presence table's (the 3D screen by the table): measured by name only
        res = last.get(r.get('key'))
        if only_started and score(res) > 1:
            continue
        stop = route_stop(r, res)
        if stop:
            candidates.append((score(res), stop))
    candidates.sort(key=lambda c: (c[0], c[1]['key']))
    chosen: list[dict] = []
    taken: set[str] = set()

    def take(pred, n):
        got = 0
        for s, stop in candidates:
            if got >= n:
                break
            if stop['key'] not in taken and pred(stop) and (s <= 1 or not only_started):
                chosen.append(stop)
                taken.add(stop['key'])
                got += 1

    for kind in sorted({c[1]['kind'] for c in candidates}):
        take(lambda st, k=kind: st['kind'] == k, per_kind)
    for hold in HOLDS:
        if not any(hold in st['holds'] for st in chosen):
            take(lambda st, h=hold: h in st['holds'], per_kind)
    # The audit set's kinds the routes didn't give (a moment, a walk-and-talk).
    set_file = REPO / 'tools' / f'conversation-audit-set-{game.lower()}.json'
    if set_file.is_file():
        data = read_json(set_file)
        kinds = {st['kind'] for st in chosen}
        for entry in data.get('scenes', []):
            stop = audit_stop(game, entry, data.get('career'))
            if stop and stop['kind'] not in kinds and stop['key'] not in taken:
                chosen.append(stop)
                taken.add(stop['key'])
                kinds.add(stop['kind'])
    return chosen


# ---- ME1: the headset sample --------------------------------------------------------------------------------------------

def me1_stops(sample: Path, first_slot: int = 80, career: str = 'John02', why: str = '') -> list[dict]:
    data = read_json(sample)
    stops = []
    for n, s in enumerate(data.get('scenes', [])):
        scene = s['scene']
        title = s.get('title') or scene
        m = re.search(r'\(([^)]*)\)', title)
        kind = 'moment' if scene.startswith('moment_') else kind_word(m.group(1) if m else '')
        if kind not in KIND_CHECK:
            kind = 'framed' if 'screen' not in title else 'screen'
        stops.append({
            'id': f'LE1:{scene}', 'game': 'LE1', 'key': scene, 'kind': kind, 'holds': [], 'source': 'sample', 'title': title,
            'check': check_for(kind, [], None, why), 'how': '', 'lastOutcome': None,
            'reach': {'career': career, 'slot': first_slot + n, 'list': 'tools/conversation-headset-sample.json',
                      'firstSlot': first_slot},
        })
    return stops


# ---- The plan ------------------------------------------------------------------------------------------------------------

def find_stop(game: str, key: str, reach_dir: Path | None, why: str = '') -> dict | None:
    key = short_key(key)
    if game == 'LE1':
        for st in me1_stops(REPO / 'tools' / 'conversation-headset-sample.json', why=why):
            if st['key'] == key:
                return st
        return None
    last = last_results(read_jsonl(game_reach(reach_dir, game) / 'results.jsonl'))
    for r in read_jsonl(game_reach(reach_dir, game) / 'routes.jsonl'):
        if r.get('key') == key or (r.get('name') or '').lower().startswith(key.lower() + '_'):
            st = route_stop(r, last.get(r.get('key')), why)
            if st:
                return st
    set_file = REPO / 'tools' / f'conversation-audit-set-{game.lower()}.json'
    if set_file.is_file():
        data = read_json(set_file)
        for entry in data.get('scenes', []):
            if short_key(entry.get('key', '')) == key:
                return audit_stop(game, entry, data.get('career'), why)
    return None


def plan(args) -> dict:
    reach_dir = Path(args.reach_dir) if args.reach_dir else default_reach_dir()
    games = [g.strip().upper() for g in args.games.split(',') if g.strip()]
    for g in games:
        if g not in GAMES:
            raise SystemExit(f'--games: {g} is not LE1, LE2 or LE3')
    stops: list[dict] = []
    missing: list[str] = []
    wanted: list[tuple[str, str, str]] = []
    if args.from_sweep:
        cand = Path(args.from_sweep) / 'tour-candidates.json'
        if not cand.is_file():
            raise SystemExit(f'--from-sweep: no {cand}')
        for c in read_json(cand):
            if c.get('game') in games:
                wanted.append((c['game'], c['key'], c.get('why', '')))
    for k in [k.strip() for k in (args.keys or '').split(',') if k.strip()]:
        m = re.match(r'^(LE[123]):(.+)$', k)
        if not m:
            raise SystemExit(f'--keys: {k} is not <game>:<key>')
        wanted.append((m.group(1), m.group(2), ''))
    if wanted:
        for game, key, why in wanted:
            st = find_stop(game, key, reach_dir, why)
            if st:
                stops.append(st)
            else:
                missing.append(f'{game}:{key}')
    else:
        for game in games:
            if game == 'LE1':
                stops += me1_stops(REPO / 'tools' / 'conversation-headset-sample.json')[: max(1, args.per_kind) * 10]
            else:
                stops += sequel_stops(game, reach_dir, max(1, args.per_kind), args.only_started)
    seen: dict[str, int] = {}
    for st in stops:  # ids unique in the tour
        n = seen.get(st['id'], 0)
        seen[st['id']] = n + 1
        if n:
            st['id'] = f"{st['id']}#{n + 1}"
    if args.max and len(stops) > args.max:
        stops = balanced(stops, args.max)
    return {
        'about': 'SPDX-License-Identifier: MIT. A headset tour (research/113): tools/headset-tour.ps1 -Tour <this file>. '
                 'Identifiers only.',
        'created': datetime.datetime.now().strftime('%Y-%m-%dT%H:%M:%S'),
        'games': games, 'missing': missing, 'stops': stops,
    }


def balanced(stops: list[dict], n: int) -> list[dict]:
    """At most n stops, taken in turn from each game (and within a game in its order)."""
    by_game: dict[str, list[dict]] = {}
    for st in stops:
        by_game.setdefault(st['game'], []).append(st)
    for g, mine in by_game.items():  # within a game, one of each kind, then of each hold class, before a second of any
        spread: list[dict] = []
        for st in mine:
            if all(st['kind'] != s['kind'] for s in spread):
                spread.append(st)
        groups: dict[tuple, list[dict]] = {}
        for st in mine:
            if all(st is not s for s in spread):
                groups.setdefault((st['kind'], tuple(st.get('holds') or [])), []).append(st)
        while any(groups.values()):
            for group in groups.values():
                if group:
                    spread.append(group.pop(0))
        by_game[g] = spread
    out: list[dict] = []
    while len(out) < n and any(by_game.values()):
        for g in GAMES:
            if by_game.get(g) and len(out) < n:
                out.append(by_game[g].pop(0))
    order = {id(st): i for i, st in enumerate(stops)}
    return sorted(out, key=lambda st: (GAMES.index(st['game']), order[id(st)]))


# ---- The summary ---------------------------------------------------------------------------------------------------------

def summarize(run: Path, checklist: Path | None) -> tuple[str, list[str]]:
    tour = read_json(run / 'tour.json') if (run / 'tour.json').is_file() else {'stops': []}
    verdicts = read_jsonl(run / 'verdicts.jsonl')
    stops = {st['id']: st for st in tour.get('stops', [])}
    per_stop: dict[str, list[dict]] = {}
    for v in verdicts:
        per_stop.setdefault(v.get('stop', '?'), []).append(v)
    lines = [f'# Headset tour {run.name}', '',
             f"{len(stops)} stops planned, {len(per_stop)} answered; {sum(1 for v in verdicts if v.get('answer') == 'good')} "
             f"looked right, {sum(1 for v in verdicts if v.get('answer') == 'problem')} problems.", '',
             '## Per stop', '', '| Stop | Game | Kind | Started | Answers | Report |', '|---|---|---|---|---|---|']
    final: dict[str, str] = {}
    for sid, st in stops.items():
        vs = per_stop.get(sid, [])
        answers = [v.get('answer', '?') for v in vs]
        verdict = next((a for a in reversed(answers) if a in ('good', 'problem')), answers[-1] if answers else 'not reached')
        final[sid] = verdict
        started = ', '.join(sorted({str(v.get('state', '')) for v in vs if v.get('state')})) or '-'
        reports = ', '.join(v['report'] for v in vs if v.get('report')) or '-'
        lines.append(f"| {sid} | {st.get('game')} | {st.get('kind')} | {started} | {', '.join(answers) or 'not reached'} | {reports} |")
    for sid, vs in per_stop.items():  # answers for stops the tour file doesn't name (a hand-edited tour)
        if sid not in stops:
            lines.append(f"| {sid} | ? | ? | - | {', '.join(v.get('answer', '?') for v in vs)} | - |")
    lines += ['', '## Per kind', '', '| Game | Kind | Looked right | Problem | Other |', '|---|---|---|---|---|']
    kinds: dict[tuple[str, str], list[str]] = {}
    for sid, st in stops.items():
        kinds.setdefault((st.get('game', '?'), st.get('kind', '?')), []).append(final[sid])
    for (game, kind), vs in sorted(kinds.items()):
        lines.append(f"| {game} | {kind} | {vs.count('good')} | {vs.count('problem')} | {len(vs) - vs.count('good') - vs.count('problem')} |")
    passed = [stops[sid] for sid, v in final.items() if v == 'good']
    proposals: list[str] = []
    if checklist and checklist.is_file() and passed:
        items = [ln for ln in checklist.read_text(encoding='utf-8-sig').splitlines() if ln.lstrip().startswith('- [ ]')]
        for st in passed:
            names = {st['key']}
            if st['game'] == 'LE1' and st.get('reach', {}).get('slot'):
                names.add(f"slot {st['reach']['slot']}")
            for ln in items:
                if any(name in ln for name in names):
                    proposals.append(f"{st['id']} looked right; the checklist item it may close: {ln.strip()[:200]}")
    for st in passed:
        proposals.append(f"- [x] {datetime.date.today().isoformat()} headset tour {run.name}: {st['id']} ({st.get('kind')}) looked "
                         f"right in the headset")
    lines += ['', '## Checklist', '', 'Proposed for notes/headset-checklist.md (not written: see whether each item is closed):', '']
    lines += [f'- {p}' if not p.startswith('- ') else p for p in proposals] or ['- (no stop passed)']
    return '\n'.join(lines) + '\n', proposals


# ---- Self-test -----------------------------------------------------------------------------------------------------------

def self_test() -> int:
    failures = 0

    def check(ok: bool, what: str):
        nonlocal failures
        if not ok:
            failures += 1
            print(f'FAIL headset-tour.py: {what}')

    with tempfile.TemporaryDirectory(prefix='mevr-tour-') as tmp:
        base = Path(tmp)
        le2 = base / 'reach' / 'le2'
        le2.mkdir(parents=True)

        def route(key, kind, hold, method='fire', fixture=False, by=None):
            return {'id': f'LE2:{key}', 'key': key, 'name': f'{key}_D.{key}_dlg', 'game': 'LE2', 'kind': kind, 'hold': hold,
                    'method': method, 'reach': 'open', 'package': 'BioD_X', 'stand': [100.0, 200.0, 300.0], 'face': 90.0,
                    'use': [100.0, 300.0, 300.0] if method == 'use' else None,
                    'arrival': ({'id': 'f', 'fixture': {'from': '%LOCALAPPDATA%\\x.pcsav', 'career': 'C', 'slot': 991}} if fixture
                                else {'id': 'o', 'save': 'C\\Save_0001.pcsav', 'route': ['open BioP_X']}),
                    'fires': [{'class': 'Engine.SequenceOp', 'text': f'{key}.Start_0', 'input': 0}]}
        routes = [route('a_framed_d', 'framed', ['wheel']), route('b_framed_d', 'framed', ['wheel']),
                  route('c_stage_d', 'stage', ['seat', 'wheel']), route('d_framed_d', 'framed', ['black'], 'use', True),
                  route('e_none_d', 'framed', [])]
        routes[-1]['reach'] = 'none'
        (le2 / 'routes.jsonl').write_text('\n'.join(json.dumps(r) for r in routes) + '\n', encoding='utf-8')
        results = [{'key': 'a_framed_d', 'outcome': 'approach-blocked'}, {'key': 'b_framed_d', 'outcome': 'started', 'world': True},
                   {'key': 'c_stage_d', 'outcome': 'started', 'world': True}, {'key': 'd_framed_d', 'outcome': 'started', 'world': True, 'by': 'A'}]
        (le2 / 'results.jsonl').write_text('\n'.join(json.dumps(r) for r in results) + '\n', encoding='utf-8')
        stops = sequel_stops('LE2', base / 'reach', 1, True)
        keys = [s['key'] for s in stops if s['source'] == 'route']
        check(keys[:2] == ['b_framed_d', 'c_stage_d'], f'one started route per kind first: {keys}')
        check('d_framed_d' in keys, f'the black hold class gets its own: {keys}')
        check('a_framed_d' not in keys and 'e_none_d' not in keys, 'not-started and unreachable routes left out')
        d = next(s for s in stops if s['key'] == 'd_framed_d')
        check(d['reach']['starts'][0] == 'a' and d['reach']['starts'][1].startswith('fire:Engine.SequenceOp:d_framed_d'),
              'A first where A started it, then the fires')
        check(d['reach']['face'] == 90.0 and d['reach']['fixture']['slot'] == 991, 'faced at the use point; the fixture kept')
        check(d['reach']['before'][1] == 'mevr setloc 0 100 200 340', 'put at the stand point, 40 units up')
        check('opens from black' in d['check'], 'the hold class asked about')
        b = next(s for s in stops if s['key'] == 'b_framed_d')
        check(b['reach']['route'] == ['open BioP_X'] and b['reach']['save'] == 'C\\Save_0001.pcsav', 'the arrival kept')
        check(b['reach']['expect'] == 'b_framed_d_dlg', 'the conversation the begin line must name')
        # Every source and every stop the driver needs: the plan's file shape.
        ns = argparse.Namespace(games='LE1,LE2', per_kind=1, only_started=True, max=0, keys='', from_sweep='',
                                reach_dir=str(base / 'reach'))
        tour = plan(ns)
        ids = [s['id'] for s in tour['stops']]
        check(len(ids) == len(set(ids)), 'ids unique')
        check(any(s['game'] == 'LE1' and s['reach']['slot'] == 80 for s in tour['stops']), 'ME1 from slot 80')
        for s in tour['stops']:
            check(all(k in s for k in ('id', 'game', 'key', 'kind', 'title', 'check', 'how', 'reach')), f'a whole stop: {s["id"]}')
        small = balanced(tour['stops'], 4)
        check(len(small) == 4 and {s['game'] for s in small} == {'LE1', 'LE2'}, '--max takes from each game')
        # A hand list and the sweep's candidates.
        ns.keys = 'LE2:c_stage_d,LE1:jug20_wrex,LE2:nope_d'
        tour2 = plan(ns)
        check([s['id'] for s in tour2['stops']] == ['LE2:c_stage_d', 'LE1:jug20_wrex'] and tour2['missing'] == ['LE2:nope_d'],
              f'a hand list in its order: {[s["id"] for s in tour2["stops"]]} {tour2["missing"]}')
        sweep = base / 'sweep'
        sweep.mkdir()
        (sweep / 'tour-candidates.json').write_text(json.dumps([{'game': 'LE2', 'key': 'b_framed_d', 'kind': 'framed',
                                                                  'why': 'clean by the audit: does the owner agree?'}]), encoding='utf-8')
        ns.keys, ns.from_sweep = '', str(sweep)
        tour3 = plan(ns)
        check(len(tour3['stops']) == 1 and tour3['stops'][0]['check'].startswith('Clean by the audit: does the owner agree? Does'),
              f"the sweep's why asked: {tour3['stops'][0]['check']}")
        # The summary.
        run = base / 'run'
        run.mkdir()
        (run / 'tour.json').write_text(json.dumps(tour), encoding='utf-8')
        first, second = tour['stops'][0]['id'], tour['stops'][1]['id']
        v = [{'stop': first, 'answer': 'again', 'state': 'ready'}, {'stop': first, 'answer': 'good', 'state': 'ready'},
             {'stop': second, 'answer': 'problem', 'state': 'ready', 'report': 'reports\\inbox\\x'}]
        (run / 'verdicts.jsonl').write_text('\n'.join(json.dumps(x) for x in v) + '\n', encoding='utf-8')
        cl = base / 'checklist.md'
        cl.write_text(f"# x\n- [ ] 2026-11-20 something about {tour['stops'][0]['key']} in the headset\n- [ ] other\n", encoding='utf-8')
        md, proposals = summarize(run, cl)
        check('again, good' in md and 'reports\\inbox\\x' in md, 'every answer and the report in the table')
        check(any('may close' in p for p in proposals), 'the checklist item naming a passed scene proposed')
        check(any(p.startswith('- [x]') and first in p for p in proposals), 'a done line for the passed stop')
        check('| 1 | 0 |' in md or '| 1 | 1 |' in md, 'counted per kind')
    print('headset-tour self-test: ' + ('ok' if failures == 0 else f'{failures} failures'))
    return 1 if failures else 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('plan')
    p.add_argument('--games', default='LE1,LE2,LE3')
    p.add_argument('--per-kind', type=int, default=1)
    p.add_argument('--only-started', action='store_true')
    p.add_argument('--max', type=int, default=15)
    p.add_argument('--keys', default='')
    p.add_argument('--from-sweep', default='')
    p.add_argument('--reach-dir', default='')
    p.add_argument('--out', default='')
    s = sub.add_parser('summary')
    s.add_argument('run')
    s.add_argument('--checklist', default=str(REPO / 'notes' / 'headset-checklist.md'))
    sub.add_parser('self-test')
    args = ap.parse_args()
    if args.cmd == 'self-test':
        return self_test()
    if args.cmd == 'summary':
        run = Path(args.run)
        md, proposals = summarize(run, Path(args.checklist) if args.checklist else None)
        (run / 'verdicts.md').write_text(md, encoding='utf-8')
        print(f'wrote {run / "verdicts.md"}')
        for line in proposals:
            print(line)
        return 0
    tour = plan(args)
    out = Path(args.out) if args.out else Path(os.environ.get('LOCALAPPDATA', '.')) / 'MEVR' / 'tour' / (
        'tour-' + datetime.datetime.now().strftime('%Y%m%d-%H%M%S') + '.json')
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(tour, indent=1) + '\n', encoding='utf-8')
    by_game = {g: sum(1 for s in tour['stops'] if s['game'] == g) for g in GAMES}
    print(f"wrote {out}: {len(tour['stops'])} stops ({', '.join(f'{g} {n}' for g, n in by_game.items() if n)})")
    for st in tour['stops']:
        print(f"  {st['id']:<48} {st['kind']:<8} {st['source']:<7} {st.get('lastOutcome') or ''}")
    for m in tour['missing']:
        print(f'  not found: {m}')
    return 0


if __name__ == '__main__':
    sys.exit(main())

# SPDX-License-Identifier: MIT
"""The session ledger: where a long unattended session's time goes, kept in a file the agent writes and reads back, so the
audit survives context compactions (the owner, 2026-12-04: "a system to allow an appropriate audit of your time since last
time you got target fixated and didn't make meaningful progress"; the night plan, research/119).

Every problem worked on gets a `start` with a budget, and ends in `park` (left, with why) or `done` (what moved). `check`
says how much of the budget is used; `tick` snapshots the global numbers (the proven pool, scenes started, scenes started by
the player's own A or trigger, clean plays, first-person seconds) and counts ticks in a row where none of them rose: at two it
says SWITCH PHASE. `report` writes the session's story.

  python tools/session-ledger.py start "ME3 arrives off foot" --kind runner
  python tools/session-ledger.py note "the focused panel is PartySelect in mode 9"
  python tools/session-ledger.py done "Reach-OnFoot keys on the panel; 5 of 6 arrivals on foot"
  python tools/session-ledger.py check
  python tools/session-ledger.py tick --note "after the ME3 rerun"
  python tools/session-ledger.py report --out research/119-night.md

Storage: <home>/<id>.jsonl (one event per line) and <home>/current.txt naming the open ledger, so no command needs an id.
<home> is %LOCALAPPDATA%/MEVR/session-ledger (MEVR_SESSION_LEDGER overrides; scratch/session-ledger until 2026-12-12, adopted
from there once: scratch/ is throw-away, docs/knowledge/working-rules "Data a tool reads again never lives in scratch/"). The hooks: tools/le2-halcyon-run/finish.ps1 and scene-sweep.ps1's ME1 stretch tick at
every stretch's end; tools/hooks/guard.py puts `check` into the context at every session start and compaction.
"""
import argparse
import datetime
import glob
import importlib.util
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..'))
OLD_ROOT = os.path.join(REPO, 'scratch', 'session-ledger')


def home():
    """The ledgers' durable folder (tools/hooks/guard.py and the runners' ticks find it the same way)."""
    return os.environ.get('MEVR_SESSION_LEDGER') or os.path.join(os.environ.get('LOCALAPPDATA', REPO), 'MEVR', 'session-ledger')


def adopt_old(root, old=OLD_ROOT):
    """Copy the ledgers kept in scratch/ before 2026-12-12 into the home once (never over a file the home has)."""
    if not os.path.isdir(old) or os.path.isfile(os.path.join(root, 'current.txt')):
        return 0
    os.makedirs(root, exist_ok=True)
    n = 0
    for name in os.listdir(old):
        src, dst = os.path.join(old, name), os.path.join(root, name)
        if os.path.isfile(src) and not os.path.exists(dst):
            with open(src, 'rb') as f, open(dst, 'wb') as g:
                g.write(f.read())
            n += 1
    return n


DEFAULT_ROOT = home()
GAMES = ('LE1', 'LE2', 'LE3')
BUDGETS = {'runner': 45, 'feature': 60, 'scene': 20}
SCENE_WIDE = 10           # a scene's finding that stands for this many scenes gets the wider budget
SCENE_WIDE_BUDGET = 45
STILL_SWITCH = 2          # ticks in a row with no outcome risen before SWITCH PHASE
# The outcome numbers: one of these rising is progress. The rest (attempts, commits, the sweep's counts) are shown as activity.
OUTCOME_LEAVES = ('started', 'startedInWorld', 'byPlayer', 'clean', 'firstSeconds', 'playable')
# The second block's audit repairs (docs/first-person-quality-block-plan.md phase 0): minutes are booked by the files a
# problem's commits touch, the runner is capped at a share of the booked minutes and a class at a number of minutes.
RUNNER_SHARE = 0.10
CLASS_CAP_MIN = 120
RUNNER_FILES = ('tools/scene-reach', 'tools/scene-sweep', 'tools/run-build', 'tools/le2-halcyon-run/', 'tools/steer-',
                'tools/conversation-walk', 'tools/conversation-from-save', 'tools/conversation-launch')
JUDGE_FILES = ('tools/scene_audit', 'tools/conversation-stance', 'tools/scene-scoreboard', 'tools/scene-check',
               'tests/SceneAudit', 'tools/eye-pair', 'tools/conversation-session')


def file_kind(path):
    """runner, judge, mod or other for a repository path."""
    p = path.replace('\\', '/')
    if p.startswith(RUNNER_FILES):
        return 'runner'
    if p.startswith(JUDGE_FILES):
        return 'judge'
    if p.startswith(('src/', 'tests/')):
        return 'mod'
    return 'other'


def commit_kinds(hashes):
    """{kind: number of touched files} over the given commits (the problem's own, named at its close)."""
    out = {}
    for h in hashes:
        r = subprocess.run(['git', '-C', REPO, 'show', '--name-only', '--format=', h], capture_output=True, text=True, timeout=20)
        for f in r.stdout.splitlines():
            if f.strip():
                k = file_kind(f.strip())
                out[k] = out.get(k, 0) + 1
    return out


def booked(events, now):
    """(minutes by file kind, minutes by class, total booked): a closed problem's minutes split over its commits' file kinds
    (all to its own kind's guess when it named no commits: runner problems to runner, the rest to other); the open problem's
    minutes so far count too."""
    by_kind, by_class, total, open_ = {}, {}, 0.0, None
    for e in events:
        if e['ev'] == 'start':
            open_ = e
        elif e['ev'] in ('park', 'done') and open_:
            took = e.get('minutes', 0)
            total += took
            kinds = e.get('fileKinds') or {('runner' if open_.get('kind') == 'runner' else 'other'): 1}
            n = sum(kinds.values())
            for k, c in kinds.items():
                by_kind[k] = by_kind.get(k, 0) + took * c / n
            if open_.get('class'):
                by_class[open_['class']] = by_class.get(open_['class'], 0) + took
            open_ = None
    if open_:
        took = minutes(parse_time(open_['t']), now)
        total += took
        k = 'runner' if open_.get('kind') == 'runner' else 'other'
        by_kind[k] = by_kind.get(k, 0) + took
        if open_.get('class'):
            by_class[open_['class']] = by_class.get(open_['class'], 0) + took
    return by_kind, by_class, total


def caps(events, now):
    """The stop lines the audit calls: the runner past its share, a class past its cap."""
    by_kind, by_class, total = booked(events, now)
    out = []
    if total >= 60 and by_kind.get('runner', 0) > RUNNER_SHARE * total:
        out.append(f"RUNNER CAP: the runner has {by_kind['runner']:.0f} of {total:.0f} booked min "
                   f"(over {RUNNER_SHARE:.0%}): no runner work until the share falls")
    for c, m in sorted(by_class.items()):
        if m > CLASS_CAP_MIN:
            out.append(f'CLASS CAP: {c} has {m:.0f} min (cap {CLASS_CAP_MIN}): park it and take the next class')
    return out

RULES = """The rules (the night plan, research/119):
- Every problem gets `start` with a budget: a runner fault 45 min, a feature slice 60 min, a single scene's finding 20 min
  (45 when it stands for 10+ scenes). Past the budget: park it with why, or done with what moved. No silent overruns.
- A parked problem may be resumed once. The second resume is refused: it goes to the owner's parked list.
- Two ticks in a row with no outcome risen (proven pool, started, started by the player, clean plays, first-person seconds):
  SWITCH PHASE. Park the open problem and move to the next phase of the plan.
- Never fix one scene unless the fix is a rule over a class; a finding with no class is parked with its scene list.
- Close a problem with `--commits <its hashes>`: its minutes are booked by the files they touch. RUNNER CAP past 10% of the
  booked minutes in the runner; CLASS CAP past 2 h on one class (`start --class`). No game run without an open problem."""


# ------------------------------------------------------------------------------------------------------------- the file

def parse_time(text):
    return datetime.datetime.fromisoformat(str(text)[:19])


def iso(t):
    return t.isoformat(timespec='seconds')


class Ledger:
    def __init__(self, root, now):
        self.root = root
        self.now = now
        self.id = None
        self.events = []
        cur = os.path.join(root, 'current.txt')
        if os.path.exists(cur):
            with open(cur, encoding='utf-8') as f:
                self.id = f.read().strip() or None
        if self.id and os.path.exists(self.path):
            with open(self.path, encoding='utf-8') as f:
                for line in f:
                    line = line.strip()
                    if line:
                        try:
                            self.events.append(json.loads(line))
                        except ValueError:
                            pass

    @property
    def path(self):
        return os.path.join(self.root, f'{self.id}.jsonl')

    def open_new(self, session=None):
        os.makedirs(self.root, exist_ok=True)
        self.id = session or f"night-{self.now.strftime('%Y%m%d-%H%M')}"
        self.events = []
        with open(os.path.join(self.root, 'current.txt'), 'w', encoding='utf-8', newline='\n') as f:
            f.write(self.id + '\n')
        self.add({'ev': 'open'})

    def add(self, event):
        event = dict({'t': iso(self.now)}, **event)
        os.makedirs(self.root, exist_ok=True)
        with open(self.path, 'a', encoding='utf-8', newline='\n') as f:
            f.write(json.dumps(event) + '\n')
        self.events.append(event)
        return event

    @property
    def began(self):
        return parse_time(self.events[0]['t']) if self.events else self.now

    def problem(self):
        """The open problem's start event, or None."""
        open_ = None
        for e in self.events:
            if e['ev'] == 'start':
                open_ = e
            elif e['ev'] in ('park', 'done'):
                open_ = None
        return open_

    def starts_of(self, name):
        return [e for e in self.events if e['ev'] == 'start' and e['problem'] == name]

    def ticks(self):
        return [e for e in self.events if e['ev'] == 'tick']


def minutes(a, b):
    return round((b - a).total_seconds() / 60.0, 1)


# ------------------------------------------------------------------------------------------------------------ metrics

def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def _safe(fn):
    try:
        return fn()
    except Exception as e:  # a missing or odd source is null, never a crash
        return {'error': f'{type(e).__name__}: {e}'[:160]}


def reach_counts(rows):
    out = {'attempts': len(rows), 'started': 0, 'startedInWorld': 0, 'byPlayer': 0, 'notStarted': 0, 'otherScene': 0,
           'reachFailed': 0}
    for r in rows:
        o = r.get('outcome')
        if o == 'started':
            out['started'] += 1
            out['startedInWorld'] += 1 if r.get('world') else 0
            out['byPlayer'] += 1 if r.get('by') in ('A', 'the trigger') else 0
        elif o == 'not-started':
            out['notStarted'] += 1
        elif o == 'other-scene':
            out['otherScene'] += 1
        else:
            out['reachFailed'] += 1
    return out


def metrics(now, since):
    sw = _load('scene_sweep', 'scene-sweep.py')
    out = {'proven': {}, 'reach': {}, 'cleanPlays': {}, 'coverage': {}}
    for g in GAMES:
        out['proven'][g] = _safe(lambda: len(sw.proven(g)))
    for g in ('LE2', 'LE3'):
        def reach():
            rows = sw.read_jsonl(sw.SD.results(g))
            recent = [r for r in rows if r.get('when') and parse_time(r['when']) >= since]
            return {'all': reach_counts(rows), 'since': reach_counts(recent)}
        out['reach'][g] = _safe(reach)
    audit = _load('scene_audit', 'scene_audit.py')
    for g in GAMES:
        def plays():
            records = sw.read_stances(sw.STANCES, since, now, g)
            groups = audit.group(records)
            judged = clean = 0
            for recs in groups.values():
                if not recs[-1].get('player', {}).get('eyes'):
                    continue
                judged += 1
                found = audit.findings(recs)
                if not any(f['rule'] in audit.ABSOLUTE or f['severity'] >= 3 for f in found):
                    clean += 1
            return {'scenes': len(groups), 'judged': judged, 'clean': clean}
        out['cleanPlays'][g] = _safe(plays)

    def coverage():
        cov = _load('scene_coverage', 'scene-coverage.py')
        res = {g: {'rows': 0, 'firstSeconds': 0.0, 'seconds': 0.0} for g in GAMES}
        if os.path.exists(cov.ARCHIVE):
            for line in open(cov.ARCHIVE, encoding='utf-8'):
                try:
                    r = json.loads(line)
                except ValueError:
                    continue
                if r.get('game') in res and r.get('when') and parse_time(r['when']) >= since:
                    c = res[r['game']]
                    c['rows'] += 1
                    c['firstSeconds'] = round(c['firstSeconds'] + float(r.get('firstSeconds') or 0), 1)
                    c['seconds'] = round(c['seconds'] + float(r.get('seconds') or 0), 1)
        return res
    out['coverage'] = _safe(coverage)

    def board():
        sb = _load('scene_scoreboard', 'scene-scoreboard.py')
        numbers, _, _ = sb.scoreboard(sb.SINCE, now)
        return {g: {k: numbers[g][k] for k in ('judged', 'playable', 'clean')} for g in GAMES}
    out['scoreboard'] = _safe(board)

    def sweep():
        found = [p for p in glob.glob(os.path.join(sw.SWEEPS, 'sweep-*', 'summary.json'))
                 if datetime.datetime.fromtimestamp(os.path.getmtime(p)) >= since]
        if not found:
            return None
        newest = max(found, key=os.path.getmtime)
        doc = json.load(open(newest, encoding='utf-8'))
        return {'id': doc.get('id'), **{g: {k: v.get(k) for k in ('plays', 'started', 'exploredInWorld')}
                                        for g, v in (doc.get('games') or {}).items()}}
    out['sweep'] = _safe(sweep)

    def commits():
        r = subprocess.run(['git', '-C', REPO, 'rev-list', '--count', 'HEAD', f'--since={iso(since)}'],
                           capture_output=True, text=True, timeout=20)
        return int(r.stdout.strip() or 0)
    out['commits'] = _safe(commits)
    return out


def leaves(doc, prefix=''):
    """{path: number} of every numeric leaf (booleans and strings left out)."""
    out = {}
    if isinstance(doc, dict):
        for k, v in doc.items():
            out.update(leaves(v, f'{prefix}{k}.'))
    elif isinstance(doc, (int, float)) and not isinstance(doc, bool):
        out[prefix.rstrip('.')] = doc
    return out


def is_outcome(path):
    parts = path.split('.')
    if parts[0] == 'proven':
        return True
    if parts[0] == 'sweep':
        return False
    return parts[-1] in OUTCOME_LEAVES


# ----------------------------------------------------------------------------------------------------------- commands

def cmd_start(led, a):
    name = a.problem
    if not led.id or not led.events:
        led.open_new(a.session)
    cur = led.problem()
    if cur:
        print(f"REFUSED: '{cur['problem']}' is still open ({minutes(parse_time(cur['t']), led.now)} min): park or done it first")
        return 2
    before = led.starts_of(name)
    if len(before) >= 2:
        print(f"REFUSED: '{name}' was already resumed once; park it for the owner and switch phase")
        return 3
    budget = a.budget
    if budget is None:
        budget = BUDGETS[a.kind]
        if a.kind == 'scene' and (a.stands_for or 0) >= SCENE_WIDE:
            budget = SCENE_WIDE_BUDGET
    ev = {'ev': 'start', 'problem': name, 'kind': a.kind, 'budgetMin': budget, 'standsFor': a.stands_for,
          'resume': len(before)}
    if a.phase:
        ev['phase'] = a.phase
    if getattr(a, 'cls', None):
        ev['class'] = a.cls
    led.add(ev)
    print(('RESUMED (the one allowed): ' if before else 'started: ') + f"'{name}' ({a.kind}, {budget} min) in {led.id}")
    return 0


def cmd_note(led, a):
    if not led.events:
        print('no ledger open: start a problem first')
        return 2
    cur = led.problem()
    led.add({'ev': 'note', 'text': a.text, 'problem': cur['problem'] if cur else None})
    print('noted')
    return 0


def cmd_close(led, a, how):
    cur = led.problem()
    if not cur:
        print(f'no open problem to {how}')
        return 2
    took = minutes(parse_time(cur['t']), led.now)
    ev = {'ev': how, 'problem': cur['problem'], 'text': a.text, 'minutes': took, 'budgetMin': cur['budgetMin']}
    hashes = [h for h in (getattr(a, 'commits', None) or '').replace(',', ' ').split() if h]
    if hashes:
        ev['commits'] = hashes
        ev['fileKinds'] = getattr(a, 'file_kinds', None) or commit_kinds(hashes)
    led.add(ev)
    over = took - cur['budgetMin']
    print(f"{how}: '{cur['problem']}' after {took:g} of {cur['budgetMin']} min" + (f' ({over:.0f} over)' if over > 0 else '') +
          (f"; its files: {ev['fileKinds']}" if hashes else ''))
    for line in caps(led.events, led.now):
        print(line)
    return 0


def cmd_open(led, a):
    cur = led.problem() if led.events else None
    if cur:
        print(f"REFUSED: '{cur['problem']}' is still open in {led.id}: park or done it first")
        return 2
    led.open_new(a.session)
    print(f'opened {led.id}')
    return 0


def cmd_check(led, a):
    if not led.events:
        print('no session ledger open (python tools/session-ledger.py start <problem> opens one)')
        print(RULES)
        return 0
    cur = led.problem()
    code = 0
    print(f'session ledger {led.id}: began {iso(led.began)}, {minutes(led.began, led.now)} min ago')
    if cur:
        used = minutes(parse_time(cur['t']), led.now)
        line = f"open: '{cur['problem']}' ({cur['kind']}), {used:.0f} of {cur['budgetMin']} min used"
        if cur.get('resume'):
            line += ', resumed once (no further resume)'
        print(line)
        if used > cur['budgetMin']:
            print(f"OVER BUDGET by {used - cur['budgetMin']:.0f} min: park it with why, or done with what moved")
            code = 1
    else:
        print('no open problem; the last events:')
        for e in led.events[-3:]:
            print('  ', e['t'], e['ev'], e.get('problem') or e.get('text') or e.get('note') or '')
    ticks = led.ticks()
    if ticks:
        last = ticks[-1]
        print(f"last tick {last['t']} ({minutes(parse_time(last['t']), led.now):.0f} min ago), still {last.get('still', 0)} in a row")
        if last.get('still', 0) >= STILL_SWITCH:
            print('SWITCH PHASE is due: no outcome rose over the last ticks')
    parked = [e for e in led.events if e['ev'] == 'park']
    if parked:
        print(f'parked so far: {len(parked)}')
    by_kind, _, total = booked(led.events, led.now)
    if total:
        print(f'booked {total:.0f} min: ' + ', '.join(f'{k} {v:.0f}' for k, v in sorted(by_kind.items())))
    for line in caps(led.events, led.now):
        print(line)
        code = code or 1
    print(RULES)
    return code


def cmd_tick(led, a):
    if not led.events:
        led.open_new(a.session)
    if a.harvest:
        try:
            _load('scene_coverage', 'scene-coverage.py').harvest(list(GAMES), 'all')
        except Exception as e:
            print(f'harvest failed: {e}')
    if a.metrics_json:
        with open(a.metrics_json, encoding='utf-8') as f:
            snap = json.load(f)
    else:
        snap = metrics(led.now, led.began)
    ticks = led.ticks()
    prev = ticks[-1] if ticks else None
    now_l = leaves(snap)
    rose, fell = [], []
    if prev:
        old = leaves(prev['metrics'])
        for k, v in sorted(now_l.items()):
            d = v - old.get(k, 0)
            if d > 0:
                rose.append(k)
            elif d < 0:
                fell.append(k)
        progress = [k for k in rose if is_outcome(k)]
        still = 0 if progress else prev.get('still', 0) + 1
    else:
        old, progress, still = {}, [], 0
    led.add({'ev': 'tick', 'note': a.note, 'metrics': snap, 'rose': rose, 'progress': progress, 'still': still})
    print(f'tick {iso(led.now)}' + (f' ({a.note})' if a.note else '') + (' - the first, the baseline' if not prev else ''))
    for k, v in sorted(now_l.items()):
        d = v - old.get(k, 0) if prev else 0
        mark = ' *' if k in progress else ''
        print(f'  {k:42} {v:>10g}' + (f'  ({d:+g})' if d else '') + mark)
    for path, v in sorted(leaves_errors(snap).items()):
        print(f'  {path:42} unreadable: {v}')
    if prev:
        print(f"progress: {', '.join(progress) if progress else 'none'}; still ticks in a row: {still}")
    if still >= STILL_SWITCH:
        span = minutes(parse_time(ticks[-still]['t']) if len(ticks) >= still else led.began, led.now)
        bar = '=' * 20
        print(f'{bar} SWITCH PHASE {bar}')
        print(f'{still} ticks ({span:.0f} min) with no outcome risen. Park the open problem and move to the next phase.')
        print(f'{bar}==============={bar}')
    return 0


def leaves_errors(doc, prefix=''):
    out = {}
    if isinstance(doc, dict):
        if set(doc) == {'error'}:
            out[prefix.rstrip('.')] = doc['error']
        else:
            for k, v in doc.items():
                out.update(leaves_errors(v, f'{prefix}{k}.'))
    return out


def cmd_report(led, a):
    if not led.events:
        print('no session ledger open')
        return 2
    lines = [f'# Session ledger {led.id}', '',
             f'Began {iso(led.began)}; this report {iso(led.now)} ({minutes(led.began, led.now) / 60:.1f} h).', '']
    # Problems: each start with how it ended.
    rows, open_ = [], None
    for e in led.events:
        if e['ev'] == 'start':
            open_ = {'start': e, 'notes': [], 'end': None}
            rows.append(open_)
        elif e['ev'] == 'note' and open_:
            open_['notes'].append(e['text'])
        elif e['ev'] in ('park', 'done') and open_:
            open_['end'] = e
            open_ = None
    lines += ['## Problems', '', '| Problem | Kind | Started | Minutes | Budget | Resume | Outcome |', '|---|---|---|---|---|---|---|']
    for r in rows:
        s, end = r['start'], r['end']
        took = end['minutes'] if end else minutes(parse_time(s['t']), led.now)
        outcome = f"{end['ev']}: {end.get('text') or ''}" if end else 'still open'
        lines.append(f"| {s['problem']} | {s['kind']} | {s['t'][11:16]} | {took:.0f} | {s['budgetMin']} | "
                     f"{'yes' if s.get('resume') else ''} | {outcome.replace('|', '/')} |")
    spent = {}
    for r in rows:
        took = r['end']['minutes'] if r['end'] else minutes(parse_time(r['start']['t']), led.now)
        spent[r['start']['kind']] = spent.get(r['start']['kind'], 0) + took
    over = [r for r in rows if r['end'] and r['end']['minutes'] > r['start']['budgetMin']]
    lines += ['', 'Minutes by kind: ' + ', '.join(f'{k} {v:.0f}' for k, v in sorted(spent.items())) +
              f'; over budget: {len(over)} of {len(rows)}.', '']
    notes = [(r['start']['problem'], n) for r in rows for n in r['notes']]
    if notes:
        lines += ['### Notes', ''] + [f'- {p}: {n}' for p, n in notes] + ['']
    parked = [r for r in rows if r['end'] and r['end']['ev'] == 'park']
    lines += ['## Parked', '']
    lines += [f"- {r['start']['problem']}: {r['end'].get('text') or ''}" for r in parked] or ['- none']
    lines.append('')
    ticks = led.ticks()
    lines += ['## The numbers', '']
    if ticks:
        first, last = leaves(ticks[0]['metrics']), leaves(ticks[-1]['metrics'])
        lines += [f"First tick {ticks[0]['t']}, last {ticks[-1]['t']} ({len(ticks)} ticks).", '',
                  '| Number | First | Last | Change |', '|---|---|---|---|']
        for k in sorted(set(first) | set(last)):
            f0, f1 = first.get(k, 0), last.get(k, 0)
            if f0 or f1:
                lines.append(f'| {k} | {f0:g} | {f1:g} | {f1 - f0:+g} |')
        episodes = [t for t in ticks if t.get('still', 0) >= STILL_SWITCH]
        lines += ['', f'Ticks that called SWITCH PHASE: {len(episodes)}' +
                  (' (' + ', '.join(t['t'][11:16] for t in episodes) + ')' if episodes else '') + '.']
    else:
        lines.append('No ticks.')
    lines.append('')
    try:
        r = subprocess.run(['git', '-C', REPO, 'log', f'--since={iso(led.began)}', '--format=%h %s'],
                           capture_output=True, text=True, timeout=20)
        commits = [c for c in r.stdout.splitlines() if c.strip()]
    except Exception:
        commits = []
    lines += [f'## Commits ({len(commits)})', ''] + [f'- {c}' for c in commits] + ['']
    text = '\n'.join(lines)
    if a.out:
        with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        print(f'wrote {a.out}')
    else:
        print(text)
    return 0


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--root', default=DEFAULT_ROOT)
    p.add_argument('--now', help='the time to act at (tests)')
    sub = p.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('start')
    s.add_argument('problem')
    s.add_argument('--kind', choices=sorted(BUDGETS), default='feature')
    s.add_argument('--budget', type=int)
    s.add_argument('--stands-for', type=int)
    s.add_argument('--phase')
    s.add_argument('--session')
    s.add_argument('--class', dest='cls', help='the finding class it works on (capped at CLASS_CAP_MIN minutes)')
    sub.add_parser('note').add_argument('text')
    for name in ('park', 'done'):
        c = sub.add_parser(name)
        c.add_argument('text')
        c.add_argument('--commits', help="the problem's own commits (books its minutes by the files they touch)")
        c.add_argument('--file-kinds', type=json.loads, help='{kind: files} instead of reading the commits (tests)')
    o = sub.add_parser('open')
    o.add_argument('session', help='the new ledger id, e.g. block-20261206')
    sub.add_parser('check')
    t = sub.add_parser('tick')
    t.add_argument('--note')
    t.add_argument('--harvest', action='store_true')
    t.add_argument('--metrics-json', help='a metrics snapshot to use instead of the sources (tests)')
    t.add_argument('--session')
    r = sub.add_parser('report')
    r.add_argument('--out')
    a = p.parse_args(argv)
    now = parse_time(a.now) if a.now else datetime.datetime.now().replace(microsecond=0)
    if a.root == DEFAULT_ROOT:
        adopt_old(a.root)
    led = Ledger(a.root, now)
    if a.cmd == 'start':
        return cmd_start(led, a)
    if a.cmd == 'note':
        return cmd_note(led, a)
    if a.cmd in ('park', 'done'):
        return cmd_close(led, a, a.cmd)
    if a.cmd == 'open':
        return cmd_open(led, a)
    if a.cmd == 'check':
        return cmd_check(led, a)
    if a.cmd == 'tick':
        return cmd_tick(led, a)
    return cmd_report(led, a)


if __name__ == '__main__':
    sys.exit(main())

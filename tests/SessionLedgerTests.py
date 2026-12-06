# SPDX-License-Identifier: MIT
"""tools/session-ledger.py (the session's time audit, research/119): budgets and OVER BUDGET, the one resume, SWITCH PHASE after
two ticks with no outcome risen, the report, and a check with no ledger. Fake metrics through --metrics-json; times through --now.

  python -I tests/SessionLedgerTests.py
"""
import contextlib
import importlib.util
import io
import json
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('session_ledger', os.path.join(HERE, '..', 'tools', 'session-ledger.py'))
sl = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sl)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


root = tempfile.mkdtemp(prefix='mevr-session-ledger-')


def run(*args, now):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = sl.main(['--root', root, '--now', now] + list(args))
    return code, out.getvalue()


def events():
    led = sl.Ledger(root, sl.parse_time('2026-12-04T22:00:00'))
    return led.events


def fake(path, **values):
    doc = {'proven': {'LE1': 96, 'LE2': values.get('le2', 17), 'LE3': 6},
           'reach': {'LE2': {'since': {'attempts': values.get('attempts', 0), 'started': values.get('started', 0)}}},
           'commits': values.get('commits', 0)}
    with open(path, 'w', encoding='utf-8') as f:
        json.dump(doc, f)
    return path


try:
    # ---- no ledger: check says so and does not crash
    code, out = run('check', now='2026-12-04T21:00:00')
    check(code == 0 and 'no session ledger open' in out and 'The rules' in out, 'check with no ledger')

    # ---- start opens the ledger; default budgets by kind
    code, out = run('start', 'ME3 off foot', '--kind', 'runner', now='2026-12-04T21:00:00')
    check(code == 0 and '45 min' in out, f'runner budget 45: {out}')
    check(os.path.exists(os.path.join(root, 'current.txt')), 'current.txt written')
    code, out = run('start', 'another', now='2026-12-04T21:05:00')
    check(code == 2 and 'still open' in out, 'a second problem while one is open is refused')
    code, out = run('check', now='2026-12-04T21:30:00')
    check(code == 0 and '30 of 45 min used' in out, f'check inside the budget: {out}')
    code, out = run('check', now='2026-12-04T21:50:00')
    check(code == 1 and 'OVER BUDGET by 5 min' in out, f'check past the budget: {out}')
    code, out = run('note', 'mode 9 is the squad screen', now='2026-12-04T21:51:00')
    code, out = run('park', 'needs the ME3 panel names', now='2026-12-04T21:52:00')
    check(code == 0 and '52 of 45' in out, f'park records its minutes: {out}')

    code, out = run('start', 'one scene', '--kind', 'scene', now='2026-12-04T21:53:00')
    check('20 min' in out, 'scene budget 20')
    run('done', 'fixed', now='2026-12-04T21:54:00')
    code, out = run('start', 'wide scene', '--kind', 'scene', '--stands-for', '12', now='2026-12-04T21:55:00')
    check('45 min' in out, 'a scene finding standing for 12 scenes gets 45')
    run('done', 'a rule over the class', now='2026-12-04T21:56:00')

    # ---- the one resume, then refused with nothing written
    code, out = run('start', 'ME3 off foot', '--kind', 'runner', now='2026-12-04T22:00:00')
    check(code == 0 and 'RESUMED' in out, f'the first resume is allowed: {out}')
    run('park', 'still stuck', now='2026-12-04T22:10:00')
    n = len(events())
    code, out = run('start', 'ME3 off foot', '--kind', 'runner', now='2026-12-04T22:11:00')
    check(code == 3 and 'REFUSED' in out and len(events()) == n, f'the second resume is refused and writes nothing: {out}')

    # ---- ticks: the baseline, activity only (still 1), still again (SWITCH PHASE), then an outcome resets it
    m = os.path.join(root, 'm.json')
    code, out = run('tick', '--metrics-json', fake(m), now='2026-12-04T22:15:00')
    check('baseline' in out and 'SWITCH' not in out, 'the first tick is the baseline')
    code, out = run('tick', '--metrics-json', fake(m, attempts=15, commits=2), now='2026-12-04T22:45:00')
    check('still ticks in a row: 1' in out and 'SWITCH' not in out, f'attempts and commits are activity, not progress: {out}')
    code, out = run('tick', '--metrics-json', fake(m, attempts=30, commits=3), now='2026-12-04T23:15:00')
    check('SWITCH PHASE' in out, f'two still ticks call SWITCH PHASE: {out}')
    code, out = run('check', now='2026-12-04T23:16:00')
    check('SWITCH PHASE is due' in out, 'check repeats a due SWITCH PHASE')
    code, out = run('tick', '--metrics-json', fake(m, attempts=45, started=4, le2=21), now='2026-12-04T23:45:00')
    check('still ticks in a row: 0' in out and 'proven.LE2' in out and 'SWITCH' not in out, f'an outcome risen resets: {out}')

    # ---- the report
    rep = os.path.join(root, 'report.md')
    code, out = run('report', '--out', rep, now='2026-12-05T00:00:00')
    text = open(rep, encoding='utf-8').read()
    check('| ME3 off foot | runner |' in text, 'the report lists the problems')
    check('## Parked' in text and 'needs the ME3 panel names' in text, 'the report lists the parked items')
    check('| proven.LE2 | 17 | 21 | +4 |' in text, f'the report has the numbers first to last')
    check('Ticks that called SWITCH PHASE: 1' in text, 'the report counts the SWITCH PHASE ticks')
    check('over budget: 1 of 4' in text, 'the report counts the overruns')

    # ---- the leaves and what counts as an outcome
    check(sl.is_outcome('proven.LE3') and sl.is_outcome('reach.LE2.since.byPlayer') and sl.is_outcome('cleanPlays.LE3.clean'),
          'outcomes')
    check(not sl.is_outcome('reach.LE2.since.attempts') and not sl.is_outcome('commits') and not sl.is_outcome('sweep.LE2.started'),
          'activity is not an outcome')
    check(sl.leaves({'a': {'b': 1, 'c': True, 'd': 'x'}, 'e': 2.5}) == {'a.b': 1, 'e': 2.5}, 'numeric leaves only')
    check(sl.is_outcome('scoreboard.LE2.playable') and sl.is_outcome('scoreboard.LE1.clean')
          and not sl.is_outcome('scoreboard.LE2.judged'), 'the scoreboard: playable and clean are outcomes, judged is not')

    # ---- the second block's repairs: open a new ledger, book minutes by files, the runner and class caps
    code, out = run('open', 'block-test', now='2026-12-06T01:00:00')
    check(code == 0 and 'opened block-test' in out and len(events()) == 1, f'open starts a new ledger: {out}')
    check(sl.file_kind('tools/scene-reach.ps1') == 'runner' and sl.file_kind('tools/scene_audit.py') == 'judge'
          and sl.file_kind('src/game/SceneLighting.cpp') == 'mod' and sl.file_kind('docs/x.md') == 'other', 'file kinds')
    run('start', 'light', '--class', 'relit', now='2026-12-06T01:00:00')
    code, out = run('done', 'neutral', '--file-kinds', '{"mod": 3, "judge": 1}', '--commits', 'abc1234',
                    now='2026-12-06T02:00:00')
    check(code == 0 and "'mod': 3" in out and 'CAP' not in out, f'done books by its files: {out}')
    run('start', 'spawn', '--kind', 'runner', now='2026-12-06T02:00:00')
    code, out = run('park', 'later', '--file-kinds', '{"runner": 2}', '--commits', 'def5678', now='2026-12-06T02:20:00')
    check('RUNNER CAP' in out, f'20 runner min of 80 booked is past 10%: {out}')
    code, out = run('check', now='2026-12-06T02:21:00')
    check(code == 1 and 'RUNNER CAP' in out and 'booked 80 min' in out, f'check repeats the cap: {out}')
    run('start', 'light again', '--class', 'relit', now='2026-12-06T02:21:00')
    code, out = run('check', now='2026-12-06T03:30:00')
    check('CLASS CAP: relit has 129 min' in out, f'a class past 2 h: {out}')
finally:
    shutil.rmtree(root, ignore_errors=True)

if failures:
    print(f'{len(failures)} session ledger tests failed')
    sys.exit(1)
print('session ledger tests passed')

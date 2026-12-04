# SPDX-License-Identifier: MIT
"""tools/scene-sweep.py (the scene sweep, research/114): the sample by strata and its budget, ME1's plan cut to the sample, the
stretches, and the report over a made-up run (scene-reach results, stance records judged by tools/scene_audit.py, an eye check)."""
import datetime
import importlib.util
import json
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_sweep', os.path.join(HERE, '..', 'tools', 'scene-sweep.py'))
sw = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sw)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def write_jsonl(path, rows):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        for r in rows:
            f.write(json.dumps(r) + '\n')


folder = tempfile.mkdtemp(prefix='mevr-scene-sweep-')
try:
    # ---- names across the tools
    check(sw.bare('LE2:procer_vixen_intro_d') == sw.bare('BioConversation procer_vixen_intro_d.procer_vixen_intro_dlg') == 'procer_vixen_intro',
          'scene-reach keys and record conversations meet')

    # ---- the sample: 40 framed scenes, 10 stage, 3 seats (two framed, one stage), one ride; a scene whose reach failed last
    routes, ledger = [], []
    for i in range(50):
        kind = 'framed' if i < 40 else 'stage'
        hold = ['wheel'] + (['seat'] if i in (3, 4, 45) else []) + (['ride'] if i == 7 else [])
        routes.append({'key': f'scene{i:02d}_d', 'id': f'LE2:scene{i:02d}_d', 'kind': kind, 'hold': hold, 'reach': 'visible',
                       'method': 'use', 'arrival': {'id': 'a'}, 'stand': [0, 0, 0]})
        ledger.append({'id': f'LE2:scene{i:02d}_d', 'key': f'scene{i:02d}_d', 'kind': kind, 'world': True, 'hold': hold,
                       'risk': 3 if i == 9 else 0, 'plays': 0, 'predicted': []})
    routes.append({'key': 'refused_d', 'kind': 'framed', 'hold': [], 'reach': 'refused', 'arrival': {'id': 'a'}, 'stand': [0, 0, 0]})
    write_jsonl(os.path.join(folder, 'routes.jsonl'), routes)
    write_jsonl(os.path.join(folder, 'ledger.jsonl'), ledger)
    write_jsonl(os.path.join(folder, 'results.jsonl'), [{'key': 'scene11_d', 'outcome': 'not-streamed'},
                                                       {'key': 'scene12_d', 'outcome': 'not-streamed'}, {'key': 'scene12_d', 'outcome': 'started'}])
    paths = dict(routes=os.path.join(folder, 'routes.jsonl'), ledger=os.path.join(folder, 'ledger.jsonl'),
                 results=os.path.join(folder, 'results.jsonl'))
    cands, population = sw.candidates('LE2', **paths)
    keys = {c['key'] for c in cands}
    check('refused_d' not in keys and 'scene11_d' not in keys and 'scene12_d' in keys,
          "a refused route and a scene whose last reach failed are left out; one that started since stays")
    check(population == {'framed': 40, 'stage': 10, 'hold:seat': 3, 'hold:ride': 1}, f'the population per kind and hold: {population}')
    check(len(sw.candidates('LE2', retry=True, **paths)[0]) == 50, '--retry samples the failed ones too')
    chosen, sizes, quota = sw.choose(cands, 10, seed=3, game='LE2')
    strata = {s for c in chosen for s in c['strata']}
    check({'kind:framed', 'kind:stage', 'hold:seat', 'hold:ride'} <= strata, f'every stratum sampled: {strata}')
    check(quota['kind:framed'] == 4 and quota['hold:seat'] == 1 and quota['hold:ride'] == 1, f'the quotas: {quota}')
    check(sum(1 for c in chosen if 'kind:framed' in c['strata']) == 4, 'a kind gets its quota (picks for a hold count toward it)')
    again, _, _ = sw.choose(cands, 10, seed=3, game='LE2')
    check([c['key'] for c in again] == [c['key'] for c in chosen], 'the same seed, the same sample')
    small, _, _ = sw.choose(cands, 50, seed=3, game='LE2', budget_min=sw.PLAY_MIN['LE2'] * 4)
    check(len(small) == 4 and {'hold:seat', 'hold:ride'} <= {s for c in small for s in c['strata']},
          f'a budget of four plays still covers the rare strata first: {[c["stratum"] for c in small]}')
    inc, _, _ = sw.choose(cands, 1, seed=3, game='LE2', include=['scene30_d'], exclude=['scene45_d'])
    check(inc[0]['key'] == 'scene30_d' and 'scene45_d' not in {c['key'] for c in inc}, '--include first, --exclude never')
    many = [dict(c, key=f'k{i}') for i, c in enumerate(cands)]
    st = sw.stretches_of('LE2', many[:25], 1)
    check(len(st) == 3 and sum(len(s) for s in st) == 25 and all(len(s) * sw.PLAY_MIN['LE2'] <= sw.STRETCH_BUDGET_MIN for s in st),
          f'stretches within the budget: {[len(s) for s in st]}')

    # ---- ME1: the plan's smoke scenes and the named seat (a set piece by the plan), cut to the sample in level order
    plan = {'scenes': 4, 'maps': [
        {'map': 'BIOA_A', 'chunks': [{'chunk': 'A1', 'scenes': [{'conversation': 'a_one', 'kind': 'stage', 'sweep': 'smoke'},
                                                              {'conversation': 'a_bark', 'kind': 'ambient', 'sweep': 'bark'}]}]},
        {'map': 'BIOA_STA00', 'chunks': [{'chunk': 'S', 'scenes': [{'conversation': 'sta60_stripperseat', 'kind': 'framed', 'sweep': 'screen'},
                                                                  {'conversation': 'sta_two', 'kind': 'stage', 'sweep': 'smoke'}]}]}]}
    with open(os.path.join(folder, 'plan.json'), 'w', encoding='utf-8') as f:
        json.dump(plan, f)
    write_jsonl(os.path.join(folder, 'ledger1.jsonl'), [])
    c1, _ = sw.candidates('LE1', ledger=os.path.join(folder, 'ledger1.jsonl'), me1_plan=os.path.join(folder, 'plan.json'))
    check(sorted(c['key'] for c in c1) == ['a_one', 'sta60_stripperseat', 'sta_two'], f"ME1's candidates: {[c['key'] for c in c1]}")
    check('hold:seat' in next(c for c in c1 if c['key'] == 'sta60_stripperseat')['strata'], "ME1's seat is in the seat stratum")
    ch1, _, _ = sw.choose(c1, 100, seed=1, game='LE1')
    check([c['map'] for c in ch1] == ['BIOA_A', 'BIOA_STA00', 'BIOA_STA00'], 'ME1 in the plan\'s level order')
    cut = sw.cut_plan(plan, ['sta_two'])
    check(cut['scenes'] == 1 and [m['map'] for m in cut['maps']] == ['BIOA_STA00'], f'the plan cut to the sample: {cut}')
    check(abs(sw.estimate_min('LE1', ch1, 2) - (2 * 3 * sw.PLAY_MIN['LE1'] + 2 * 2 * sw.LEVEL_MIN)) < 1e-9, "ME1's estimate counts levels")

    # ---- the report over a made-up ME2 run: three plays of two scenes, one finding, one reach failure, an eye check
    run_dir = os.path.join(folder, 'sweep-20261203-100000')
    stances = os.path.join(folder, 'stances')
    sessions = os.path.join(folder, 'sessions')
    os.makedirs(run_dir)
    os.makedirs(stances)
    sample = {'game': 'LE2', 'candidates': 50, 'population': {'framed': 40, 'stage': 10}, 'scenes': [
        {'key': 'scene01_d', 'kind': 'framed', 'hold': ['wheel'], 'strata': ['kind:framed']},
        {'key': 'scene45_d', 'kind': 'stage', 'hold': ['wheel', 'seat'], 'strata': ['kind:stage', 'hold:seat']},
        {'key': 'scene20_d', 'kind': 'framed', 'hold': ['wheel'], 'strata': ['kind:framed']}]}
    with open(os.path.join(run_dir, 'sample-le2.json'), 'w', encoding='utf-8') as f:
        json.dump(sample, f)
    run = {'id': 'sweep-20261203-100000', 'percent': 10, 'plays': 2, 'seed': 3, 'started': '2026-12-03T10:00:00',
           'finished': '2026-12-03T11:00:00', 'games': {'LE2': {'since': '2026-12-03T10:00:00', 'until': '2026-12-03T11:00:00',
                                                                'played': ['scene01_d', 'scene45_d', 'scene20_d'], 'notPlayed': []}}}
    with open(os.path.join(run_dir, 'run.json'), 'w', encoding='utf-8') as f:
        json.dump(run, f)

    def rec(t, conv, gap, toyou=10):
        at = datetime.datetime(2026, 12, 3, 10, 0, 0) + datetime.timedelta(seconds=t)
        name = at.strftime('%Y-%m-%d_%H-%M-%S-') + '000'
        st = {'game': 'LE2', 'conversation': f'BioConversation {conv}.{conv}lg', 'number': int(t), 'tag': 'tick', 'seconds': 0.0,
              'opening': 'walk in', 'staged': False,
              'player': {'at': [0, 0, 178], 'yaw': 0.0, 'eyes': [0.0, 0.0, 160.0], 'bodyFromEyesM': gap, 'detached': False, 'turnedDeg': 0},
              'people': [{'name': 'Shepard', 'at': [-gap * 100, 0, 0], 'head': [-gap * 100, 0, 165], 'yaw': 0, 'shepard': True,
                          'hidden': False, 'role': 'listener'},
                         {'name': 'Miri', 'at': [150, 0, 0], 'head': [150, 0, 170], 'yaw': 180, 'role': 'speaker', 'squad': False,
                          'shepard': False, 'hidden': False, 'face': {'yaw': 180, 'toYouDeg': toyou, 'toShepardDeg': toyou},
                          'gameLook': {'target': 'Shepard', 'rank': 1, 'aim': None}}], 'walkAlong': None}
        path = os.path.join(stances, f'{name}-{int(t)}.json')
        with open(path, 'w', encoding='utf-8') as f:
            json.dump(st, f)

    def play_records(t0, conv, gap):
        # the same number for the scene's records (one conversation), several seconds apart
        for i, dt in enumerate((0, 2, 4, 6)):
            at = datetime.datetime(2026, 12, 3, 10, 0, 0) + datetime.timedelta(seconds=t0 + dt)
            name = at.strftime('%Y-%m-%d_%H-%M-%S-') + '000'
            rec_doc = None
            rec(t0 + dt, conv, gap)
            # renumber: every record of this play the play's number
            path = os.path.join(stances, f'{name}-{int(t0 + dt)}.json')
            rec_doc = json.load(open(path, encoding='utf-8'))
            rec_doc['number'] = t0
            rec_doc['seconds'] = float(dt)
            rec_doc['tag'] = ('begin', 'opening', 'line-1', 'line-2')[i]
            json.dump(rec_doc, open(path, 'w', encoding='utf-8'))

    play_records(60, 'scene01_d', 0.05)      # clean
    play_records(400, 'scene01_d', 0.9)      # the second play: Shepard's head 0.9 m from the eyes (eyes-off-body, severity 2)
    play_records(800, 'scene45_d', 0.05)
    play_records(1100, 'scene45_d', 0.05)
    os.makedirs(os.path.join(sessions, 's1', 'w1'))
    with open(os.path.join(sessions, 's1', 'w1', 'eyes.json'), 'w', encoding='utf-8') as f:
        # tools/eye-pair-check.py's shape (research/112): the first finding's kind, every kind, each finding with its verdict.
        json.dump({'verdict': 'one-eye-unstable', 'verdicts': ['one-eye-unstable'],
                   'findings': [{'kind': 'one-eye-unstable', 'verdict': 'one-eye-unstable', 'eye': 'left', 'detail': 'x'}]}, f)
    t = lambda s: (datetime.datetime(2026, 12, 3, 10, 0, 0) + datetime.timedelta(seconds=s)).isoformat(timespec='seconds')
    reach_rows = [
        {'key': 'scene01_d', 'kind': 'framed', 'hold': ['wheel'], 'outcome': 'started', 'world': True, 'play': 1, 'run': run['id'],
         'since': t(50), 'when': t(300), 'folder': 'w1', 'session': 's1'},
        {'key': 'scene01_d', 'kind': 'framed', 'hold': ['wheel'], 'outcome': 'started', 'world': True, 'play': 2, 'run': run['id'],
         'since': t(390), 'when': t(700)},
        {'key': 'scene45_d', 'kind': 'stage', 'hold': ['wheel', 'seat'], 'outcome': 'started', 'world': True, 'play': 1, 'run': run['id'],
         'since': t(790), 'when': t(1000)},
        {'key': 'scene45_d', 'kind': 'stage', 'hold': ['wheel', 'seat'], 'outcome': 'started', 'world': True, 'play': 2, 'run': run['id'],
         'since': t(1090), 'when': t(1300)},
        {'key': 'scene20_d', 'kind': 'framed', 'hold': ['wheel'], 'outcome': 'not-streamed', 'play': 1, 'run': run['id'],
         'since': t(1400), 'when': t(1420), 'detail': 'its chunk not loaded'},
        {'key': 'scene20_d', 'outcome': 'started', 'run': 'another-run', 'since': t(1500), 'when': t(1600)}]
    scratch_results = os.path.join(sw.ROOT, 'scratch', 'scene-reach', 'le2', 'results.jsonl')
    # (the report reads the reach results from the repository's scratch folder: point it at ours for the test)
    sw_root = sw.ROOT
    sw.ROOT = folder
    sw.SESSIONS = sessions
    os.makedirs(os.path.join(folder, 'scratch', 'scene-reach', 'le2'))
    write_jsonl(os.path.join(folder, 'scratch', 'scene-reach', 'le2', 'results.jsonl'), reach_rows)

    class Args:
        pass
    a = Args()
    a.run, a.previous, a.stances = run_dir, 'none', stances
    code = sw.report_cmd(a)
    sw.ROOT = sw_root
    text = open(os.path.join(run_dir, 'report.md'), encoding='utf-8').read()
    summary = json.load(open(os.path.join(run_dir, 'summary.json'), encoding='utf-8'))
    tour = json.load(open(os.path.join(run_dir, 'tour-candidates.json'), encoding='utf-8'))
    g = summary['games']['LE2']
    check(g['plays'] == 5 and g['started'] == 4, f"five plays of this run (not the other run's), four started: {g}")
    check(g['kinds']['framed']['plays'] == 2 and g['kinds']['framed']['bad'] == 1, f"framed: one of two plays with a finding: {g['kinds']}")
    check(g['kinds']['hold:seat']['plays'] == 2 and g['kinds']['hold:seat']['bad'] == 0, 'the seat stratum is reported')
    # (the second play's body 0.9 m away: the eyes off his head, and the speaker's look, meant for the player, lands on his body)
    check(g['rules'] == {'eyes-off-body': 1, 'look-at-body': 1} and g['flaky'] == 1,
          f"the rules and the scene whose findings varied: {g['rules']}, {g['flaky']}")
    check('play 1: clean; play 2: eyes-off-body, look-at-body' in text, 'the varying scene says each play')
    check(g['notStarted'] == {'not-streamed': 1} and 'its chunk not loaded' in text, 'the reach failure kept apart, with its detail')
    check(g['eyes'] == {'run': 1, 'off': 1} and 'one-eye-unstable' in text, 'the eye check counted and named')
    check(code == 1, 'a severity-3 finding (look-at-body): exit 1')
    check(any(x['key'] == 'scene45_d' and 'clean' in x['why'] for x in tour) and any('eyes-off-body' in x['why'] for x in tour),
          f'tour candidates: a clean scene per kind and the scenes with findings: {tour}')
    lo, hi = sw.wilson(1, 2)
    check(0.0 < lo < 0.5 < hi < 1.0 and sw.wilson(0, 0) == (0.0, 1.0), f"Wilson's interval: {lo}, {hi}")
finally:
    shutil.rmtree(folder, ignore_errors=True)

print(f"scene sweep tests: {'ok' if not failures else f'{len(failures)} FAILED'}")
sys.exit(1 if failures else 0)

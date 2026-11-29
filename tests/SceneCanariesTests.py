# SPDX-License-Identifier: MIT
"""Tests for tools/scene_canaries.py (a canary for every rule of tools/scene_audit.py, lane RULES1; research/98 section 10): the
committed table holds to the rules, the sets and the baselines, and the checker and the judge on synthetic tables. Run:
python -I tests/SceneCanariesTests.py (ctest mevr-scene-canaries)."""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_canaries', os.path.join(HERE, '..', 'tools', 'scene_canaries.py'))
sc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sc)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


# The committed table: no problem, and every rule of scene_audit has its row (a new rule without one fails here).
problems = sc.check()
check(problems == [], f'the committed table: {problems}')

# Synthetic: two rules, one set per game.
rules = {'too-close': (2, ''), 'walk-off-ledge': (3, '')}
absolute = ('walk-off-ledge',)
sets = {g: {'canaries': [{'name': 'in-your-face', 'key': 'LE2:x', 'mustFind': ['too-close']},
                         {'name': 'ledge', 'key': 'LE2:y', 'breaks': 'the floor off', 'mustFind': ['walk-off-ledge']}]} for g in sc.GAMES}
baselines = {g: {'scenes': {'LE2:x_dlg': {'findings': []}, 'LE2:y_dlg': {'findings': ['walk-off-ledge']}}} for g in sc.GAMES}
none = {'none': 'why'}
good = {'rules': {'too-close': {'LE1': none, 'LE2': {'canary': 'in-your-face'}, 'LE3': none},
                  'walk-off-ledge': {'LE1': none, 'LE2': {'canary': 'ledge'}, 'LE3': 'ledge'}}}
check(sc.check(good, sets, baselines, rules, absolute) == [], f'a good table: {sc.check(good, sets, baselines, rules, absolute)}')
missing = {'rules': {'too-close': good['rules']['too-close']}}
check(any('walk-off-ledge: no row' in p for p in sc.check(missing, sets, baselines, rules, absolute)), 'a rule without a row is a problem')
blank = {'rules': dict(good['rules'], **{'too-close': {'LE1': {}, 'LE2': {'canary': 'in-your-face'}, 'LE3': none}})}
check(any('neither a canary nor why' in p for p in sc.check(blank, sets, baselines, rules, absolute)), 'a cell with neither is a problem')
unknown = {'rules': dict(good['rules'], **{'too-close': {'LE1': none, 'LE2': {'canary': 'nobody'}, 'LE3': none}})}
check(any('is not in' in p for p in sc.check(unknown, sets, baselines, rules, absolute)), 'a canary not in the set is a problem')
unlisted = {'rules': dict(good['rules'], **{'too-close': {'LE1': none, 'LE2': {'canary': 'ledge'}, 'LE3': none}})}
check(any('does not list it' in p for p in sc.check(unlisted, sets, baselines, rules, absolute)), "a canary whose mustFind lacks the rule")
held = {g: {'scenes': {'LE2:x_dlg': {'findings': ['too-close']}}} for g in sc.GAMES}
check(any('proves nothing' in p for p in sc.check(good, sets, held, rules, absolute)),
      "a canary on a scene whose baseline holds the rule proves nothing")
check(not any('walk-off-ledge' in p for p in sc.check(good, sets, baselines, rules, absolute)),
      'a rule never excused by a baseline may be proved on a scene that has it')
stale = {'rules': dict(good['rules'], **{'gone-rule': {'LE1': none, 'LE2': none, 'LE3': none}})}
check(any('gone-rule: in the table but not a rule' in p for p in sc.check(stale, sets, baselines, rules, absolute)), 'a stale row')

# The plan and the report.
check(sc.plan('LE2', good) == {'in-your-face': ['too-close'], 'ledge': ['walk-off-ledge']}, f"the plan: {sc.plan('LE2', good)}")
lines, quiet = sc.report('LE2', [{'canary': 'in-your-face', 'caught': ['too-close'], 'found': ['too-close', 'face-off-you']},
                                 {'canary': 'ledge', 'caught': [], 'found': ['walk-through-wall']}], good)
check(quiet == ['walk-off-ledge'] and any('fired' in line for line in lines) and any('QUIET' in line for line in lines),
      f'the report: {lines} {quiet}')
lines, quiet = sc.report('LE2', [], good)
check(quiet == ['too-close', 'walk-off-ledge'] and all('NOT RUN' in line for line in lines), f'nothing run: {lines}')
lines, quiet = sc.report('LE2', [{'canary': 'ledge', 'caught': ['walk-off-ledge'], 'found': ['walk-off-ledge']}], good, only=['ledge'])
check(quiet == [] and len(lines) == 1 and 'fired' in lines[0], f'a -Rule run judges only the canaries it ran: {lines} {quiet}')
lines, quiet = sc.report('LE2', [], good, only=['ledge'])
check(quiet == ['walk-off-ledge'] and len(lines) == 1 and 'NOT RUN' in lines[0], f'an asked canary that did not run: {lines}')
lines, quiet = sc.report('LE1', [], good)
check(quiet == [] and all('no canary' in line for line in lines), f"a game with no canaries: {lines}")
# ME1's runner output: `BROKEN RUN (<breaks>): caught by ...` lines named by their breaks text.
rows = sc.results_from_log('x\n  BROKEN RUN (the floor off): caught by walk-off-ledge\n  BROKEN RUN (other): BLIND: none of a\n', sets['LE1'])
check(rows[0] == {'canary': 'ledge', 'caught': ['walk-off-ledge'], 'found': ['walk-off-ledge']} and rows[1]['caught'] == [],
      f"ME1's log: {rows}")
check(sc.baseline_findings({'scenes': {'LE3:SeqAct_Interp a.b.Drinking.SeqAct_Interp_0': {'findings': ['x']}}},
                           'SeqAct_Interp a.b.Drinking.SeqAct_Interp_0') == {'x'}, "a moment's baseline by its matinee")

# Two entries of one conversation (lane RUNS2): each its own `id`, and a canary's baseline is its entry's alone.
two = {'scenes': {'LE2:tali_d_dlg#reintroduction': {'findings': ['speaker-hidden']}, 'LE2:tali_d_dlg#walk-up': {'findings': ['in-a-line']}}}
check(sc.baseline_findings(two, 'LE2:tali_d', 'walk-up') == {'in-a-line'}, "the walk-up's canary reads the walk-up's baseline only")
check(sc.baseline_findings(two, 'LE2:tali_d') == {'speaker-hidden', 'in-a-line'}, 'with no entry named, both entries count (the safe side)')
paired = {g: {'scenes': [{'key': 'LE2:x'}, {'key': 'LE2:x'}], 'canaries': sets[g]['canaries']} for g in sc.GAMES}
check(any("each needs its own `id`" in p for p in sc.check(good, paired, baselines, rules, absolute)),
      'two entries of one key without ids are a problem')
named = {g: {'scenes': [{'key': 'LE2:x', 'id': 'a'}, {'key': 'LE2:x', 'id': 'b'}], 'canaries': sets[g]['canaries']} for g in sc.GAMES}
check(not any('its own `id`' in p for p in sc.check(good, named, baselines, rules, absolute)), 'two entries with their own ids are fine')

print(f"scene canaries tests: {'ok' if not failures else f'{len(failures)} FAILED'}")
sys.exit(1 if failures else 0)

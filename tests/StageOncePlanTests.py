# SPDX-License-Identifier: MIT
"""Tests for tools/stage-once-plan.py (stage once offline, lane STAGE1) over a synthetic conversation (no game data): the
conversation's space from its opening places, a re-stage to a similar location dropped, one out of the space a real move (the
person's home moves with it), the way back judged from the new home, a squadmate never moved for distance alone, and the facings
of a place the person doesn't stand at. Run: python -I tests/StageOncePlanTests.py (ctest mevr-stage-once-plan)."""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('stage_once_plan', os.path.join(HERE, '..', 'tools', 'stage-once-plan.py'))
plan = importlib.util.module_from_spec(spec)
spec.loader.exec_module(plan)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def key(t, node, ori=0.0, apply=True):
    return {'t': t, 'node': node, 'ori': ori, 'apply': apply}


def line(facings, length=4.0, cameras=None):
    return {'length': length, 'gestures': [], 'facings': [{'actor': a, 'keys': ks} for a, ks in facings.items()],
            'cameras': cameras or [], 'cuts': []}


NAME = 'test_scene_d.test_scene_dlg'
conv = {'name': NAME, 'speakers': ['hench_vixen'], 'starting': [0], 'package': 'BioD_Test_100Room',
        'entries': [{'exportId': 10, 'speaker': -1, 'listener': -2, 'replies': [0]},
                    {'exportId': 11, 'speaker': -1, 'listener': -2, 'replies': [1]},
                    {'exportId': 12, 'speaker': 0, 'listener': -2, 'replies': []}],
        'replies': [{'exportId': 20, 'entries': [1]}, {'exportId': 21, 'entries': [2]}]}
lines = {
    # The opening: Shepard on node0, the owner on node1, the squadmate on node3; at 1 s the owner re-staged 1.5 m onto node2.
    (NAME, 10): line({'player': [key(0.0, 'node0')], 'owner': [key(0.0, 'node1'), key(1.0, 'node2', 30.0), key(2.0, 'node2', 60.0)],
                      'hench_vixen': [key(0.0, 'node3')]}),
    # The owner sent 7.5 m away (out of the space), the squadmate 4 m along inside it.
    (NAME, 11): line({'owner': [key(0.0, 'node5')], 'hench_vixen': [key(0.0, 'node4')]}),
    # ... and the owner back near its first place: far from its new home, so a real move again.
    (NAME, 12): line({'owner': [key(0.0, 'node1')]}),
}
stage = {'node0': (0.0, 0.0, 0.0, 0.0), 'node1': (300.0, 0.0, 0.0, 180.0), 'node2': (300.0, 150.0, 0.0, 180.0),
         'node3': (150.0, 200.0, 0.0, -90.0), 'node4': (150.0, -200.0, 0.0, 90.0), 'node5': (1050.0, 0.0, 0.0, 180.0)}

r = plan.plan_scene('LE2', NAME, conv, lines, {}, 1.0 / 30.0, stage, [], plan.SIMILAR_M, plan.MARGIN_M)
check(r['space'] is not None and r['space']['people'] == 3, f'the space from three opening places: {r["space"]}')
by = {(v['line'], v['actor'], v['node']): v for v in r['verdicts']}
v = by.get(('E0', 'owner', 'node2'))
check(v is not None and v['kind'] == 'shuffle' and 'similar' in v['why'], f'1.5 m onto node2: dropped ({v})')
v = by.get(('E1', 'owner', 'node5'))
check(v is not None and v['kind'] == 'real' and 'out of the space' in v['why'], f'onto node5, 7.5 m out: a real move ({v})')
v = by.get(('E2', 'owner', 'node1'))
check(v is not None and v['kind'] == 'real' and v['stand'] == 'node5', f'back from node5 (its new home) onto node1: real ({v})')
v = by.get(('E1', 'hench_vixen', 'node4'))
check(v is not None and v['kind'] == 'shuffle', f'the squadmate 4 m along inside the space: never moved for distance ({v})')
check(r['kinds'].get('real') == 2 and r['kinds'].get('shuffle') == 2, f'the tally {r["kinds"]}')
# On node2 while it stands on node1: its 30-degree re-aim there is another place's facing.
check(r['offPlaceFacings'] == 1, f'facings of another place: {r["offPlaceFacings"]}')
# A similar location stays one wherever it lies: with "similar" at 10 m even the 7.5 m way out of the space is dropped.
r2 = plan.plan_scene('LE2', NAME, conv, lines, {}, 1.0 / 30.0, stage, [], 10.0, plan.MARGIN_M)
check(not r2['kinds'].get('real'), f'similar 10 m: nothing real ({r2["kinds"]})')

# The walk-ins' rule offline (research/110; cw::JudgeLineWalkIn without the sight test): Miranda's 6.4 m walk-in to a node 6 m off is
# carried; Jacob's 2.5 m one to the same node stood (the way much longer); no mark, a door, the player on the way: stood.
way, why, ratio = plan.walkin_way(640.0, 600.0, False, False)
check(way == 'carry' and why == 'mark' and abs(ratio - 600.0 / 640.0) < 1e-9, f'Miranda carried: {way} {why} {ratio}')
way, why, ratio = plan.walkin_way(250.0, 600.0, False, False)
check(way == 'stand' and why == 'way long', f'Jacob stood (way long): {way} {why}')
check(plan.walkin_way(640.0, None, False, False)[1] == 'no mark', 'no mark: stood')
check(plan.walkin_way(640.0, 30.0, False, False)[1] == 'no mark', 'a mark within 0.5 m is no mark')
check(plan.walkin_way(640.0, 600.0, True, False)[1] == 'blocked', 'a door on the way: stood')
check(plan.walkin_way(640.0, 600.0, False, True)[1] == 'past the player', 'the player on the way: stood')
check(plan.walkin_way(640.0, 100.0, False, False)[1] == 'way short', 'the mark much nearer: stood')
check(plan.walkin_way(30.0, 600.0, False, False)[1] == 'way long', 'a step is no walk to carry')

if failures:
    print(f'{len(failures)} failed')
    sys.exit(1)
print('stage-once-plan: all passed')

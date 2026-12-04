# SPDX-License-Identifier: MIT
"""Tests for the composition timeline (research/115, tools/scene-composition.py) on synthetic scenes: a stage with nodes, lines
with facing keys, a re-stage, a walk, a scene change, a matinee move, a join, a world-anchored rank and a seated person, and the
composition distance's fit with and without the rotation. Made-up places and names; no game data.

    python -I tests/SceneCompositionTests.py   (ctest mevr-scene-composition)
"""
import importlib.util
import io
import os
import sys
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_composition', os.path.join(HERE, '..', 'tools', 'scene-composition.py'))
sc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sc)
pc = sc.pc
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def near(a, b, tol=0.01):
    return a is not None and b is not None and abs(a - b) <= tol


# ---- A synthetic scene --------------------------------------------------------------------------------------------------------

NAME = 'test_scene_d_D.test_scene_d_dlg'
KEY = 'test_scene_d'
STAGE = {
    'node1': (0.0, 0.0, 0.0, 0.0),        # Shepard's, facing +X
    'node2': (200.0, 0.0, 0.0, 180.0),    # the owner's opening place
    'node3': (200.0, 150.0, 0.0, 180.0),  # the speaker's
    'node4': (600.0, 0.0, 0.0, 180.0),    # the re-stage's
    'node6': (200.0, -150.0, 0.0, 90.0),  # the walk's
    'far1': (3200.0, 0.0, 0.0, 180.0),    # 30 m away: another place
    'far2': (3200.0, 150.0, 0.0, 180.0),
}


def anim(set_name, seq, pelvis, length):
    """A census anim record: the pelvis at 0 s, length/2, length (frames at 30 fps, a sample every half)."""
    frames = int(round(length * 30)) + 1
    step = max(1, (frames - 1) // (len(pelvis) - 1))
    flat = [v for p in pelvis for v in p]
    return pc.Anim({'kind': 'anim', 'set': set_name, 'seq': seq, 'length': length, 'frames': frames, 'step': step, 'fps': 30,
                    'pelvis': flat, 'heading': [0.0] * len(pelvis)})


ANIMS = {}
for a in (anim('HMM_DL_StandingDefault', 'DL_Idle', [(0, 0, 95), (0, 0, 95), (0, 0, 95)], 2.0),
          anim('HMM_AM_Walk', 'Walk_Fwd', [(0, 0, 95), (75, 0, 95), (150, 0, 95)], 2.0),
          anim('HMM_WI_Sitting', 'WI_SittingIdle', [(0, 0, 55), (0, 0, 55), (0, 0, 55)], 2.0)):
    ANIMS[a.key] = a


def key(t, node, ori=0.0, apply=True):
    return {'t': t, 'node': node, 'ori': ori, 'apply': apply}


def facing(actor, *keys):
    return {'actor': actor, 'disabled': False, 'keys': list(keys)}


def gesture(actor, start_set='HMM_DL_StandingDefault', start_pose='DL_Idle', keys=()):
    return {'actor': actor, 'disabled': False, 'startSet': start_set, 'startPose': start_pose, 'startOffset': 0, 'keys': list(keys)}


def walk_key(t):
    return {'t': t, 'poseSet': None, 'pose': None, 'gestureSet': 'HMM_AM_Walk', 'gesture': 'Walk_Fwd', 'rate': 1, 'startOffset': 0,
            'endOffset': 0, 'blendIn': 0, 'blendOut': 0, 'weight': 1, 'oneShot': True, 'untilNext': False, 'snap': False}


def scene_lines(seat=False):
    """E0 the opening (2 s), E1 the owner re-staged onto node4 at 1 s (10 s), E2 the speaker walks onto node6 at 3 s (6 s), E3 both
    taken 30 m away at 0.5 s (3 s); a squadmate joins on node4's side in E1."""
    start = ('HMM_WI_Sitting', 'WI_SittingIdle') if seat else ('HMM_DL_StandingDefault', 'DL_Idle')
    lines = [
        (2.0, [facing('Owner', key(0, 'node2')), facing('npc_a', key(0, 'node3'))], [gesture('npc_a', *start)], []),
        (10.0, [facing('Owner', key(1.0, 'node4')), facing('hench_x', key(0.5, 'node6', apply=False))], [gesture('npc_a', *start)], [1.0]),
        (6.0, [facing('npc_a', key(3.0, 'node6')), facing('Owner', key(2.0, 'None'))], [gesture('npc_a', keys=[walk_key(0.5)])], []),
        (3.0, [facing('Owner', key(0.5, 'far1')), facing('npc_a', key(0.5, 'far2'))], [], [0.5]),
    ]
    conv = {'name': NAME, 'speakers': ['npc_a'], 'starting': [0], 'package': 'BioD_Test_100_LOC_INT',
            'entries': [{'exportId': 100 + i, 'speaker': -1, 'listener': -2, 'replies': [i] if i < 3 else []} for i in range(4)],
            'replies': [{'exportId': 200 + i, 'type': 'REPLY_AUTOCONTINUE', 'entries': [i + 1]} for i in range(3)]}
    recs = {}
    for i, (length, facings, gestures, cuts) in enumerate(lines):
        recs[(NAME, 100 + i)] = {'kind': 'line', 'node': 100 + i, 'length': length, 'facings': facings, 'gestures': gestures,
                                 'cameras': [], 'cuts': cuts, 'package': 'BioD_Test_100_LOC_INT', 'conversation': NAME}
    return conv, recs


INPUT = {'id': 'LE2:' + KEY, 'mark': [0, 0, 0], 'package': 'BioD_Test_100',
         'owner': {'id': 0, 'at': [200, 0, 0], 'yaw': 180, 'node': 2, 'tag': 'npc_owner'},
         'people': [{'id': 1, 'speakerIndex': 0, 'tag': 'npc_a', 'at': [200, 150, 0], 'yaw': 180, 'node': 3}]}


def compose(seat=False, moves=None, bystanders=(), inp=INPUT):
    conv, lines = scene_lines(seat)
    cast = sc.Cast(conv, 'npc_owner', {'hench_x'})
    return sc.compose_scene(KEY, conv, lines, ANIMS, STAGE, inp, cast, moves or {}, [], list(bystanders)), cast


def test_timeline():
    r, cast = compose()
    check(r is not None, 'the scene composes')
    if r is None:
        return
    check(r['compositions'] == 4, f"four compositions: the opening, the re-stage, the walk, the other place ({r['compositions']})")
    check(r['changes'] == {'restage': 1, 'walk': 1, 'scene': 1}, f"one change of each cause ({r['changes']})")
    # The line time: C0 2 + 1 s, C1 9 + 3 s, C2 3 s, C3 3 s: the re-stage's composition holds the most.
    shares = {c['id']: c['seconds'] for c in r['comps']}
    check(near(shares.get(r['dominant']), 12.0), f'the dominant composition holds 12 s ({shares})')
    check(near(r['dominantShare'], 12.0 / 21.0, 0.002), f"its share 12 of 21 s ({r['dominantShare']})")
    check(r['opening'] == 0 and r['final'] == 3 and r['openingIsDominant'] is False and r['finalIsDominant'] is False,
          f"the main path opens on the first and ends on the last ({r['opening']}, {r['final']})")
    check(r['mainPathLines'] == 4 and r['mainPathChanges'] == {'restage': 1, 'walk': 1, 'scene': 1},
          f"the main path walks every line ({r['mainPathLines']}, {r['mainPathChanges']})")
    dom = next(c for c in r['comps'] if c['id'] == r['dominant'])
    owner = dom['people'].get('owner') or {}
    check(near(owner.get('m'), 6.0) and owner.get('deg') == 0, f'the owner 6 m straight ahead of Shepard in it ({owner})')
    check([j['who'] for j in r['joins']] == ['squad:hench_x'], f"the squadmate's first place is a join, not a change ({r['joins']})")
    check(any(w['who'] == 'npc_a' and w['m'] >= 1.0 for w in r['walks']), f"the speaker's walk is seen ({r['walks']})")
    check(r['anchor'] == 'free', f"nobody seated, no door, no formation: free ({r['anchor']})")
    check(r['shepardMoves'] == 0, 'Shepard never moved')
    check(r['unresolved'] == 0, f"a key naming no node (None) places nobody and is no unknown ({r['unresolved']})")
    # The ledger's opening guess wrong by 8 m: the first line's own keys at its start are the opening, not a change.
    r2, _ = compose(inp=dict(INPUT, owner=dict(INPUT['owner'], at=[1000, 0, 0])))
    first = r2 and next((c for c in r2['comps'] if c['id'] == r2['opening']), None)
    check(r2 is not None and r2['changes'] == {'restage': 1, 'walk': 1, 'scene': 1} and first is not None
          and first['people']['owner']['at'] == [200, 0, 0], f"a start's keys at its start place the opening ({r2 and r2['changes']})")


def test_moves():
    """A matinee move track: world frame (its last key), relative to the initial place, an anchor's frame (unresolved)."""
    conv, lines = scene_lines()
    cast = sc.Cast(conv, 'npc_owner', set())
    state = {'npc_a': sc.place((200, 150, 0), 180, 'node3', 'opening')}
    line = lines[(NAME, 101)]
    ev = sc.line_events(line, 'E1', cast, STAGE, [('npc_a', {'from': [200, 150, 0], 'to': [500, 150, 0], 'netUnits': 300, 'frame': None})],
                        state)
    moved = [e for e in ev if e[3] == 'moved']
    check(len(moved) == 1 and moved[0][2]['at'] == (500, 150, 0) and moved[0][0] == 10.0, f'a world-frame move ends at its last key ({moved})')
    ev = sc.line_events(line, 'E1', cast, STAGE, [('npc_a', {'from': [0, 0, 0], 'to': [100, 0, 0], 'netUnits': 100,
                                                              'frame': 'IMF_RelativeToInitial'})], state)
    moved = [e for e in ev if e[3] == 'moved']
    check(len(moved) == 1 and moved[0][2]['at'] == (300, 150, 0), f'a relative move adds to the place ({moved})')
    ev = sc.line_events(line, 'E1', cast, STAGE, [('npc_a', {'from': [0, 0, 0], 'to': [300, 0, 0], 'netUnits': 300,
                                                              'frame': 'IMF_AnchorObject'})], state)
    moved = [e for e in ev if e[3] == 'moved']
    check(len(moved) == 1 and moved[0][2] is None, f"an anchor's frame leaves the place unresolved ({moved})")
    check(sc.Cast(conv, 'npc_owner', set()).group_person('Cam1') is None and cast.group_person('Owner') == 'owner'
          and cast.group_person('Hench1') == 'squad:hench1', 'groups map to people (a camera to nobody)')
    # The whole scene with a world move of the speaker in E3's place: the move ends the line far away (a scene change).
    r, _ = compose(moves={(KEY, 102): [('npc_a', {'from': [200, 150, 0], 'to': [200, 150, 0], 'netUnits': 0, 'frame': None})]})
    check(r is not None and r['changes'].get('moved', 0) == 0, 'a move that goes nowhere is no change')


def test_causes():
    line = {'cuts': [2.0], 'cameras': []}
    a = ('npc_a', (0, 0, 0), (300, 0, 0), 'key', 'node9')
    b = ('npc_b', (0, 100, 0), (300, 100, 0), 'key', 'node9')
    check(sc.change_cause([a, b], [a, b], line, 2.0, {}, {}) == 'scene', 'the group shifted together at a cut: another place')
    check(sc.change_cause([a, b], [a, b], line, 5.0, {}, {}) == 'restage', '... away from a cut: a re-stage')
    c = ('npc_b', (0, 100, 0), (0, 400, 0), 'key', 'node9')
    check(sc.change_cause([a, c], [a, c], line, 2.0, {}, {}) == 'restage', 'two people moved different ways at a cut: a re-stage')
    check(sc.change_cause([a], [a], line, 5.0, {}, {'npc_a': {'m': 1.2}}) == 'walk', 'a walk in the line before: walk')
    m = ('npc_a', (0, 0, 0), (300, 0, 0), 'moved', 'npc_a')
    check(sc.change_cause([m], [m], line, 5.0, {}, {}) == 'moved', 'a matinee move: moved')


def test_registry():
    reg = sc.Registry()
    c0 = reg.find({'a': (0, 0, 0), 'b': (100, 0, 0)})
    c1 = reg.find({'a': (30, 0, 0)})                       # within KEEP_M of C0's
    c2 = reg.find({'a': (0, 0, 0), 'b': (300, 0, 0)})      # b moved 2 m
    c3 = reg.find({'a': (0, 0, 0), 'b': (100, 0, 0), 'c': (0, 500, 0)})
    check(c0 == c1 == c3 == 0 and c2 == 1 and 'c' in reg.comps[0], f'compositions by places within KEEP_M ({c0}, {c1}, {c2}, {c3})')


def test_anchoring():
    # Seated: the speaker on a WI_ sitting pose throughout.
    r, _ = compose(seat=True)
    check(r is not None and 'seat' in r['anchor'], f"a seated speaker anchors the composition ({r and r['anchor']})")
    check(sc.seat_of([('HMM_WI_Desk', 'WI_DeskIdle')]) == ('world interaction', 'HMM_WI_Desk WI_DeskIdle'), 'a desk: world interaction')
    check(sc.seat_of([('HMM_DL_StandingDefault', 'DL_Idle')], ANIMS) is None, 'standing: no anchor')
    check(sc.seat_of([('HMM_FC_Custom', 'Kneel01')]) == ('seat', 'HMM_FC_Custom Kneel01'), 'a kneel by its name')
    # A rank: three side by side facing +Y with the owner before them (cw::AuthoredFormation's rule).
    rank = [{'at': (x, 0.0), 'yaw': 90.0, 'squad': False, 'focus': False, 'seated': False, 'owner': False} for x in (0.0, 150.0, 300.0)]
    owner = {'at': (150.0, 600.0), 'yaw': -90.0, 'squad': False, 'focus': True, 'seated': False, 'owner': True}
    f = sc.authored_formation(rank + [owner], (150.0, 1200.0))
    check(f is not None and f[0] == 'an audience' and f[1] == 3, f'three facing the owner from 6 m: an audience ({f})')
    f = sc.authored_formation(rank + [dict(owner, at=(150.0, 1500.0))], None)
    check(f is None, f'... 15 m away, past an audience and a rank reach: nothing ({f})')
    f = sc.authored_formation([dict(rank[0], focus=True)] + rank[1:], None)
    check(f is not None and f[0] == 'a rank' and f[2] == [0, 1, 2], f'three side by side facing one way, a speaker among them: a rank ({f})')
    facing_you = [{'at': (x, 300.0), 'yaw': -90.0, 'squad': False, 'focus': False, 'seated': False, 'owner': False}
                  for x in (-100.0, 0.0, 100.0)]
    f = sc.authored_formation(facing_you, (0.0, 0.0))
    check(f is not None and f[0] == 'a group facing you', f'three within 5 m facing the player ({f})')
    f = sc.authored_formation([dict(p, squad=True) for p in facing_you], (0.0, 0.0))
    check(f is None, 'the squad never forms one')
    # The whole scene with three bystanders in a rank before the owner's place: anchored by formation.
    bys = [(f'pawn{i}', (650.0 + 100.0 * i, -400.0, 0.0), 90.0) for i in range(3)]
    r, _ = compose(bystanders=bys)
    check(r is not None and 'formation' in r['anchor'], f"bystanders in a rank before the owner: formation ({r and r['anchorEvidence']})")


def test_distance():
    r, cast = compose()
    # The prediction: the dominant composition (the owner 6 m ahead, the speaker at 2, 1.5) turned 90 degrees about the player.
    pred = {'place': [0, 0, 0], 'spots': [{'id': 0, 'at': [0, 600, 0]}, {'id': 1, 'at': [-150, 200, 0]}]}
    d = sc.distance(r, pred, cast)
    check(d is not None and near(d['compDistM'], 0.0) and abs(abs(d['compTurnDeg']) - 90) <= 1 and d['compClass'] == 'near',
          f'a free composition may turn about the player: nothing off ({d})')
    r2 = dict(r, anchored=True)
    d = sc.distance(r2, pred, cast)
    check(d is not None and near(d['compDistM'], 8.49) and d['compTurnDeg'] == 0 and d['compClass'] == 'far',
          f'an anchored one may not: the owner 8.49 m off ({d})')
    check(d is not None and d['compOff']['owner']['deg'] == 90, f"... and 90 degrees off his bearing ({d and d['compOff']})")
    # The player's own place off: the people where they stand in the world, the player 3 m away.
    pred = {'place': [-300, 0, 0], 'spots': [{'id': 0, 'at': [600, 0, 0]}, {'id': 1, 'at': [200, 150, 0]}]}
    d = sc.distance(r2, pred, cast)
    check(d is not None and near(d['compWorldM'], 0.0) and near(d['compPlayerM'], 3.0) and near(d['compDistM'], 3.0),
          f'the people in place, the player 3 m off: far by the player alone ({d})')
    theta, offs = sc.fit([((100, 0), (0, 100))], (0, 0), (0, 0), True)
    check(abs(theta - 90) < 1e-6 and offs[0][0] < 1e-9, f'the fit turns +90 degrees ({theta}, {offs})')


def test_party_and_ledger():
    convs, lines = {}, {}
    for i in range(sc.PARTY_MAPS):
        convs[f'c{i}'] = {'name': f'c{i}', 'speakers': ['hench_often', 'hench_once' if i == 0 else 'npc'], 'package': f'BioD_Map{i}_100'}
    lines[('c0', 1)] = {'package': 'BioD_Map99_100', 'gestures': [{'actor': 'hench_track_only'}], 'facings': []}
    party = sc.party_tags(convs, lines)
    check(party == {'hench_often'}, f'a hench_ tag in {sc.PARTY_MAPS} maps is a squadmate, in one not ({party})')
    r, _ = compose()
    rows = [{'key': KEY}, {'key': 'other'}]
    sc.add_columns(rows, {KEY: dict(r, kind='stage', world=True)})
    check(rows[0]['compositions'] == 4 and rows[0]['compChanges'] == ['scene:1', 'walk:1', 'restage:1'] and rows[1]['compositions'] is None,
          f'the ledger columns ({rows})')
    with redirect_stdout(io.StringIO()):
        text = sc.report('LE2', {KEY: dict(r, kind='stage', world=True)})
    check(any('stage' in t for t in text) and any('farthest' in t for t in text), 'the report renders')


def main():
    test_timeline()
    test_moves()
    test_causes()
    test_registry()
    test_anchoring()
    test_distance()
    test_party_and_ledger()
    print('scene composition tests:', 'FAILED ' + str(len(failures)) if failures else 'ok')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())

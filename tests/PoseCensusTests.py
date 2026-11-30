# SPDX-License-Identifier: MIT
"""Tests for tools/pose-census.py (the continuity census, research/103), over synthetic conversations, lines and animations (no
game data): the body a gesture track draws, a line's start pop and the gesture carried across a line, the facing keys, the runs of
jumps inside a line, the squad's one person, the mirrored gesture, what the layer does with each pop, and the calibration's log and
trail-ring readers. Run: python -I tests/PoseCensusTests.py (ctest mevr-pose-census)."""
import importlib.util
import json
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('pose_census', os.path.join(HERE, '..', 'tools', 'pose-census.py'))
pc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pc)
failures = []
TICK = 1.0 / 30.0


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def near(a, b, tol=0.6):
    return a is not None and b is not None and abs(a - b) <= tol


def anim(set_, seq, points, length, headings=None):
    """An animation whose pelvis goes through `points` evenly over `length` seconds (sampled at 10 Hz, as the census writes)."""
    frames = int(round(length * 30)) + 1
    step = 3
    idx = list(range(0, frames, step))
    if idx[-1] != frames - 1:
        idx.append(frames - 1)
    pelvis, heading = [], []
    for i in idx:
        f = i / (frames - 1) * (len(points) - 1) if frames > 1 else 0.0
        lo = min(int(f), len(points) - 2) if len(points) > 1 else 0
        w = f - lo if len(points) > 1 else 0.0
        a, b = points[lo], points[min(lo + 1, len(points) - 1)]
        pelvis += [a[k] + (b[k] - a[k]) * w for k in range(3)]
        heading.append(0.0 if headings is None else headings)
    return pc.Anim({'set': set_, 'seq': seq, 'length': length, 'frames': frames, 'step': step, 'fps': (frames - 1) / length,
                    'pelvis': pelvis, 'heading': heading})


IDLE = anim('Std', 'Idle', [(0.7, 0.7, 100.9), (0.7, 0.7, 100.9)], 5.0)
URGENT_IDLE = anim('Urgent', 'UrgentIdle', [(-9.1, -1.6, 99.8), (-9.1, -1.6, 99.8)], 4.0)
WALK_IN = anim('Urgent', 'UrgentEnter', [(-250.4, 0.8, 94.9), (-9.1, -1.6, 99.8)], 2.4)        # walks in from 2.5 m back
LONG_WALK = anim('Wander', 'LongWalk', [(-640.0, 0.7, 100.9), (0.7, 0.7, 100.9)], 7.8)          # a 6.4 m walk-in
DESK_IDLE = anim('Desk', 'DeskIdleB', [(23.8, 81.8, 59.1), (23.8, 81.8, 59.1)], 3.0)
DESK_TWITCH = anim('Desk', 'DeskTwitch', [(23.8, -81.8, 59.1), (23.8, -81.8, 59.1)], 3.0)    # the set's twitch, mirrored
ANIMS = {a.key: a for a in (IDLE, URGENT_IDLE, WALK_IN, LONG_WALK, DESK_IDLE, DESK_TWITCH)}


def track(actor, start=('Std', 'Idle', 0.5), keys=()):
    return {'actor': actor, 'startSet': start[0], 'startPose': start[1], 'startOffset': start[2], 'keys': list(keys)}


def gesture(t, set_, seq, so=0.0, blend_in=0.0, until=False, one_shot=True, rate=1.0):
    return {'t': t, 'gestureSet': set_, 'gesture': seq, 'startOffset': so, 'endOffset': 0.0, 'rate': rate, 'blendIn': blend_in,
            'blendOut': 0.1, 'weight': 1.0, 'oneShot': one_shot, 'untilNext': until}


def conversation(name, lines):
    """A chain E0 -> E1 -> ... (no replies with matinees between: auto-continue replies), each a line record."""
    entries, replies, recs = [], [], {}
    for i, line in enumerate(lines):
        entries.append({'exportId': 100 + i, 'speaker': 0, 'replies': [i] if i + 1 < len(lines) else []})
        if i + 1 < len(lines):
            replies.append({'exportId': 900 + i, 'type': 'REPLY_AUTOCONTINUE', 'entries': [i + 1]})
        recs[(name, 100 + i)] = dict(line, kind='line', node=100 + i, conversation=name)
    return {'kind': 'conversation', 'name': name, 'speakers': ['hench_leading'], 'starting': [0], 'entries': entries,
            'replies': replies}, recs


def line(length, gestures=(), facings=(), cuts=()):
    return {'length': length, 'gestures': list(gestures), 'facings': list(facings), 'cameras': [], 'cuts': list(cuts)}


def test_body():
    # The starting pose alone; a gesture at the start with no blend: its frame (one tick in).
    tr = track('jacob', ('Urgent', 'UrgentIdle', 0.04))
    check(near(pc.body_at(tr, TICK, ANIMS)[0], -9.1), 'the starting pose alone draws its own pelvis')
    tr = track('jacob', ('Urgent', 'UrgentIdle', 0.04), [gesture(0.0, 'Urgent', 'UrgentEnter')])
    x = pc.body_at(tr, TICK, ANIMS)[0]
    check(-250.0 < x < -240.0, f'a gesture at the start with no blend draws its frame a tick in ({x:.1f})')
    # Blended in over 0.3 s: a third of the way at 0.1 s.
    tr = track('jacob', ('Std', 'Idle', 0.0), [gesture(0.0, 'Urgent', 'UrgentEnter', blend_in=0.3)])
    x = pc.body_at(tr, 0.1, ANIMS)[0]
    check(-80.0 < x < -70.0, f'a gesture blended in is drawn part of the way ({x:.1f})')
    # A one-shot gesture ends (its blend out done): the pose again.
    check(near(pc.body_at(tr, 3.0, ANIMS)[0], 0.7), 'after a one-shot gesture ends, the pose')
    # A missing animation: no body.
    check(pc.body_at(track('x', ('Std', 'Nothing', 0.0)), 0.1, ANIMS) is None, 'an animation not in the census: no body')


def test_line_start_pop():
    # Jacob's line on Lazarus (research/103's calibration): standing in the idle, the next line starts its walk-in at once.
    conv, lines = conversation('c.jacob_dlg', [
        line(4.5, [track('hench_leading', ('Std', 'Idle', 0.3))]),
        line(1.7, [track('hench_leading', ('Urgent', 'UrgentIdle', 0.04), [gesture(0.0, 'Urgent', 'UrgentEnter')])]),
    ])
    pops, nodes, starts = pc.predict_conversation(conv, lines, ANIMS, TICK)
    start = [p for p in pops if p['kind'] == 'start' and p['line'] == 'E1']
    check(len(start) == 1 and 235.0 < start[0]['cm'] < 252.0, f'the walk-in starting metres off is a start pop ({start})')
    check(start and start[0]['class'] == 'root-lock', 'a start pop of 2.4 m is the root lock\'s')
    walk = [p for p in pops if p['kind'] == 'key' and p['line'] == 'E1']
    check(not walk, f'the walk-in itself, under 3 m/s, is no pop ({walk})')
    check(starts == {'E0'} and nodes['E0']['next'] == {'E1'}, 'the graph through an auto-continue reply')


def test_carried_gesture():
    # A walk-in still playing as its line ends goes on into a line with no key: no pop (Jacob's E0 to E1 on Lazarus).
    conv, lines = conversation('c.walk_dlg', [
        line(4.8, [track('hench_leading', ('Std', 'Idle', 0.0), [gesture(0.0, 'Wander', 'LongWalk', so=0.5)])]),
        line(2.9, [track('hench_leading', ('Std', 'Idle', 2.9))]),
    ])
    pops, _, _ = pc.predict_conversation(conv, lines, ANIMS, TICK)
    check(not [p for p in pops if p['line'] == 'E1'], f'a carried walk-in crosses the line with no pop ({pops})')
    # ... but the next line's first key ends it: a pose change at 1 s is a pop back to the pose.
    conv, lines = conversation('c.cut_dlg', [
        line(4.8, [track('hench_leading', ('Std', 'Idle', 0.0), [gesture(0.0, 'Wander', 'LongWalk', so=0.5)])]),
        line(2.9, [track('hench_leading', ('Std', 'Idle', 2.9), [{'t': 1.0, 'poseSet': 'Std', 'pose': 'Idle', 'snap': True}])]),
    ])
    pops, _, _ = pc.predict_conversation(conv, lines, ANIMS, TICK)
    key = [p for p in pops if p['line'] == 'E1' and p['kind'] == 'key']
    check(key and key[0]['tickCm'] > 30.0, f'the carried gesture ends at the next line\'s first key ({key})')


def test_facing():
    keys = lambda *ks: [{'actor': 'owner', 'keys': [{'t': t, 'node': n, 'ori': o, 'apply': a} for t, n, o, a in ks]}]
    yaws = {'node1': (0, 0, 0, 0.0), 'node3': (100, 0, 0, 111.0), 'pup1_1': (0, 100, 0, 169.5)}
    conv, lines = conversation('c.face_dlg', [
        line(3.0, facings=keys((0.0, 'Node1', 30.0, True))),
        line(2.5, facings=keys((1.566, 'Node1', -20.0, True))),            # 50 deg at once on the same node (the catwalk's)
        line(2.0, facings=keys((0.0, 'Node1', -15.0, True))),              # 5: kept
        line(2.0, facings=keys((0.0, 'Node3', 70.0, True))),               # onto another node: its own heading + 70
        line(2.0, facings=keys((0.0, 'Pup1_1', 0.0, False))),              # moved, not turned
    ])
    pops, _, _ = pc.predict_conversation(conv, lines, ANIMS, TICK, stage=yaws)
    f = {p['line']: p for p in pops if p['kind'] == 'facing'}
    check(near(f.get('E1', {}).get('deg'), 50.0) and f['E1']['class'] == 'jump', f'a facing set at once on the same node ({f.get("E1")})')
    check(f.get('E2', {}).get('class') == 'kept', f'a turn under worldTurnKeepDeg is kept ({f.get("E2")})')
    # From Node1 at -15 (heading 0 - 15) onto Node3 at 70 (heading 111 + 70 = 181): 164 degrees.
    check(near(f.get('E3', {}).get('deg'), 164.0, 1.0), f'onto another node the turn is the nodes\' headings plus the orientations ({f.get("E3")})')
    restage = [p for p in pops if p['kind'] == 'restage']
    check({p['line'] for p in restage} == {'E3', 'E4'}, f're-stages onto another node, with or without a turn ({restage})')
    check(all(p.get('m') is not None for p in restage), 'a re-stage\'s distance from the stage\'s nodes')
    check('E4' not in f, 'bApplyOrientation false moves, never turns')
    # A person's first key: turned by its orientation from its node's own heading (Miranda's 25 at the shuttle bay).
    conv, lines = conversation('c.first_dlg', [line(2.0), line(2.0, facings=keys((0.0, 'Node1', 25.0, True)))])
    pops, _, _ = pc.predict_conversation(conv, lines, ANIMS, TICK, stage=yaws)
    check([p['deg'] for p in pops if p['kind'] == 'facing'] == [25.0], 'a first key turns by its orientation')
    # ... but not in a conversation's first line (the opening's: never measured).
    conv, lines = conversation('c.opening_dlg', [line(2.0, facings=keys((0.0, 'Node1', 25.0, True)))])
    pops, _, _ = pc.predict_conversation(conv, lines, ANIMS, TICK, stage=yaws)
    check(not [p for p in pops if p['kind'] == 'facing'], 'the opening\'s first keys are no pops')


def test_runs_and_classes():
    sim = [(i * TICK, (0.0, 0.0, 0.0)) for i in range(3)] + [((3 + i) * TICK, (60.0 * (i + 1), 0.0, 0.0)) for i in range(3)] \
        + [((6 + i) * TICK, (180.0, 0.0, 0.0)) for i in range(3)]
    runs = pc.jump_runs(sim, pc.jump_limit_cm(TICK), TICK)
    check(len(runs) == 1 and runs[0]['ticks'] == 3 and near(runs[0]['cm'], 180.0) and near(runs[0]['tickCm'], 60.0),
          f'consecutive jumping ticks are one event ({runs})')
    check(pc.pose_class(5.0) is None and pc.pose_class(20.0) == 'blend' and pc.pose_class(100.0) == 'root-lock'
          and pc.pose_class(400.0) == 'as-is', 'what the layer does with a pop, by its size')
    check(pc.facing_class(5.0) == 'kept' and pc.facing_class(12.0) == 'eased' and pc.facing_class(40.0) == 'jump', 'and with a facing')
    check(near(pc.blend_seconds(10.0), 0.4) and near(pc.blend_seconds(1000.0), 2.0) and near(pc.blend_seconds(250.0), 1.74, 0.01),
          'the blend time stretched to the glide limit')
    check(pc.scene_key('pkg_D.procer_vixen_intro_d_dlg') == 'procer_vixen_intro_d', 'the scene key')


def test_squad_and_mirror():
    same = {'line': 'E1', 'kind': 'key', 't': 0.6, 'cm': 221.0}
    merged = pc.merge_squad([dict(same, actor='hench_garrus'), dict(same, actor='hench_tali'), dict(same, actor='owner')])
    check(len(merged) == 2 and merged[0]['actor'] == 'hench_*' and merged[0]['squad'] == 2, f'the squad\'s identical pops are one ({merged})')
    tr = track('owner', ('Desk', 'DeskIdleB', 0.0), [gesture(0.0, 'Desk', 'DeskTwitch', blend_in=0.1, one_shot=False)])
    y = pc.body_at(tr, 0.5, ANIMS)[1]
    check(near(y, 81.8), f'a gesture that is its pose mirrored plays mirrored onto it ({y:.1f})')


def test_calibration_readers():
    folder = tempfile.mkdtemp(prefix='mevr-pose-census-')
    log = os.path.join(folder, 'LE2MEVR.log')
    with open(log, 'w', encoding='utf-8') as f:
        f.write('[22:16:12.796] [info] conversation world: conversation 2 (BioConversation c.jacob_dlg) begins: shown in the world, first person\n')
        f.write('[22:16:20.100] [info] conversation world: pose jump: Wilson head 11 cm in one tick of 32 ms (at 7.8 s, entry 0 (0.06 s into it), shot 8)\n')
        f.write('[22:16:25.139] [info] conversation world: pose jump: Jacob yaw 29 deg, pelvis 241 cm, head 238 cm in one tick of 33 ms '
                '(at 12.3 s, entry 1 (0.00 s into it), shot 8)\n')
        f.write('[22:17:00.000] [info] conversation world: continuity: conversation 2: 2 pose jumps drawn ... the facing off (worldTurn), '
                'the camera\'s cheats kept ... the pose blend off (inertial; worldPoseBlend); nobody sampled\n')
    plays = pc.read_logs([log])
    check(len(plays) == 1 and plays[0]['blendOn'] is False and plays[0]['facingOn'] is False, f'the continuity line ({plays})')
    check(plays[0]['order'] == [0, 1] and plays[0]['jumps'][1]['parts'] == {'yaw': 29.0, 'pelvis': 241.0, 'head': 238.0},
          f'the pose jump lines and the lines\' order ({plays[0]})')
    conv, lines = conversation('c.jacob_dlg', [
        line(4.5, [track('hench_leading', ('Std', 'Idle', 0.3))]),
        line(1.7, [track('hench_leading', ('Urgent', 'UrgentIdle', 0.04), [gesture(0.0, 'Urgent', 'UrgentEnter')])]),
    ])
    rows, alarms = pc.calibrate_play(plays[0], conv, lines, ANIMS, TICK, None)
    pose = [r for r in rows if r['kind'] == 'pose' and r['measured'] == 241.0]
    check(pose and pose[0]['actor'] == 'hench_leading' and 235.0 < pose[0]['predicted'] < 252.0, f'a measured start pop matched ({rows})')
    verdict = pc.play_verdict(plays[0], conv, lines, ANIMS, TICK)
    check(verdict == (True, True), f'the ledger\'s pose-jump verdict for the play ({verdict})')
    # The trail ring's file: the ended scene's absorbed events and lines.
    ring = os.path.join(folder, 'ring')
    os.makedirs(ring)
    with open(os.path.join(ring, '20261130-101010-000-jacob.json'), 'w', encoding='utf-8') as f:
        json.dump({'kind': 'mevr-scene-trail', 'version': 2, 'ended': 3, 'facing': True, 'poseBlend': True,
                   'scenes': [{'scene': 3, 'conversation': 'BioConversation c.jacob_dlg'}],
                   'people': [{'scene': 3, 'name': 'Jacob', 'tag': 'hench_leading', 'rows': []}],
                   'absorbed': [{'scene': 3, 'who': 'Jacob', 'tag': 'hench_leading', 'kind': 'root lock', 'entry': 1, 'intoLine': 0.0,
                                 'cm': 240.0}],
                   'lines': [{'scene': 3, 'entry': 0, 't': -10.0}, {'scene': 3, 'entry': 1, 't': -5.0}]}, f)
    trails = pc.read_trails(ring)
    check(len(trails) == 1 and trails[0]['order'] == [0, 1] and trails[0]['absorbed'][0]['tag'] == 'hench_leading',
          f'the ring\'s scene read ({trails})')
    rows, _ = pc.calibrate_play(trails[0], conv, lines, ANIMS, TICK, None)
    check(rows and rows[0]['absorbed'] == 'root lock' and abs(rows[0]['predicted'] - 240.0) < 10.0, f'an absorbed root lock matched ({rows})')
    shutil.rmtree(folder, ignore_errors=True)


def test_after_layer():
    # The layer at its defaults (research/103 section 9): Jacob's 2.4 m walk-in is held where he stood (the root lock), its walk
    # back played on the spot until the root reaches the pawn.
    conv, lines = conversation('c.jacob_dlg', [
        line(4.5, [track('hench_leading', ('Std', 'Idle', 0.3))]),
        line(2.6, [track('hench_leading', ('Urgent', 'UrgentIdle', 0.04), [gesture(0.0, 'Urgent', 'UrgentEnter')])]),
    ])
    pops, _, _ = pc.predict_conversation(conv, lines, ANIMS, TICK)
    lock = [p for p in pops if p['kind'] == 'after' and p['what'] == 'lock' and p['line'] == 'E1']
    check(len(lock) == 1 and lock[0]['of'] == 'start' and 235.0 < lock[0]['cm'] < 252.0, f'the start pop is root-locked ({lock})')
    walk = lock[0]['walk'] if lock else {}
    check(walk.get('walkIn') and 2.2 <= walk.get('stepsS', 0) <= 2.45 and walk['anim']['seq'] == 'urgententer',
          f'its walk-in is played on the spot for the walk\'s length, and the frame where the root arrives is named ({walk})')
    check(not [p for p in pops if p['kind'] == 'after' and p['what'] in ('as-is', 'jump')], 'nothing drawn as is, no drawn jump')
    start = [p for p in pops if p['kind'] == 'start' and p['line'] == 'E1']
    check(start and start[0].get('walkIn', {}).get('walkIn'), 'the start pop carries its walk-in')
    # A pure vertical jump of 4 m (no root lock: horizontal only) is a gap drawn as is; a vertical 1.5 m one is a blend over 1 s.
    sim = [(TICK * i, (0.0, 0.0, 100.0)) for i in range(1, 4)] + [(TICK * i, (0.0, 0.0, 500.0)) for i in range(4, 8)]
    events, _ = pc.after_layer((0.0, 0.0, 100.0), sim, TICK)
    check([e['kind'] for e in events] == ['as-is'], f'a 4 m gap the lock does not take is drawn as is ({events})')
    sim = [(TICK * i, (0.0, 0.0, 100.0)) for i in range(1, 4)] + [(TICK * i, (0.0, 0.0, 250.0)) for i in range(4, 80)]
    events, _ = pc.after_layer((0.0, 0.0, 100.0), sim, TICK)
    blend = [e for e in events if e['kind'] == 'blend']
    check(blend and near(blend[0]['blendS'], 1.04, 0.02) and not [e for e in events if e['kind'] == 'jump'],
          f'a 1.5 m gap blends over 1.74 x 150 / 250 s and never moves faster than a body ({events})')
    # The root lock off (a mesh without a "pelvis"): a 4 m horizontal jump is the blend's to refuse: as is.
    sim = [(TICK * i, (0.0, 0.0, 100.0)) for i in range(1, 4)] + [(TICK * i, (400.0, 0.0, 100.0)) for i in range(4, 8)]
    check([e['kind'] for e in pc.after_layer((0.0, 0.0, 100.0), sim, TICK, lock=False)[0]] == ['as-is'], 'without the lock, as is')
    check([e['kind'] for e in pc.after_layer((0.0, 0.0, 100.0), sim, TICK)[0]] == ['lock'], 'with it, held (no walk-in: held on)')
    # The facings: within the game's own turn followed, within the keep kept, else eased (ME1's 60 deg/s, slower near its end).
    check(pc.facing_after(3.0, 1 / 90)[0] == 'followed' and pc.facing_after(8.0, 1 / 90)[0] == 'kept', 'small facings')
    what, s = pc.facing_after(90.0, 1 / 90)
    check(what == 'eased' and 1.9 < s < 2.6, f'a 90 deg facing eased in view ({s} s)')
    check(pc.facing_after(11.0, 1 / 30)[0] == 'followed', 'at 30 fps the game\'s own gradual turn takes 12 deg at once')


def test_dialogue_gestures():
    # Rule 8 (research/103, the Veetor door): a still dialogue gesture over a seated pose leaves the pelvis to the pose; a dialogue
    # walk-in (its pelvis travels) still moves the body.
    seated = anim('HMM_WI_Desk', 'DeskIdle', [(24.0, -82.0, 59.0), (24.0, -82.0, 59.0)], 2.4)
    shake = anim('HMM_DL_StandingDefault', 'HeadShake', [(1.0, 1.0, 101.0), (1.0, 0.0, 101.0)], 2.2)
    rifle = anim('HMM_DL_RifleMove', 'RifleEnter', [(-619.0, 1.6, 90.0), (-19.0, 1.6, 90.0)], 4.0)
    anims = {**ANIMS, seated.key: seated, shake.key: shake, rifle.key: rifle}
    tr = track('owner', ('HMM_WI_Desk', 'DeskIdle', 0.0), [gesture(0.5, 'HMM_DL_StandingDefault', 'HeadShake', blend_in=0.1)])
    check(near(pc.body_at(tr, 1.0, anims)[2], 59.0), 'a still dialogue gesture leaves the seated pelvis where it is')
    tr = track('owner', ('Std', 'Idle', 0.0), [gesture(0.0, 'HMM_DL_RifleMove', 'RifleEnter')])
    check(pc.body_at(tr, 0.1, anims)[0] < -500.0, 'a dialogue walk-in still moves the body')


def test_far_jumps():
    # A walk-in from 6.4 m back: a real move; a static 4 m shuffle; two people jumping at a cut: a scene change.
    conv, lines = conversation('c.far_dlg', [
        line(3.0, [track('owner', ('Std', 'Idle', 0.0))]),
        line(8.0, [track('owner', ('Std', 'Idle', 0.0), [gesture(0.0, 'Wander', 'LongWalk')])]),
    ])
    pops, _, _ = pc.predict_conversation(conv, lines, ANIMS, TICK)
    far = [p for p in pops if p.get('farKind')]
    check(len(far) == 1 and far[0]['farKind'] == 'move', f'a walk-in from elsewhere is a real move ({far})')
    far_anim = anim('Far', 'Stand', [(400.7, 0.7, 100.9), (400.7, 0.7, 100.9)], 3.0)
    anims = {**ANIMS, far_anim.key: far_anim}
    conv, lines = conversation('c.shuffle_dlg', [
        line(3.0, [track('owner', ('Std', 'Idle', 0.0))]),
        line(3.0, [track('owner', ('Far', 'Stand', 0.0))]),
    ])
    pops, _, _ = pc.predict_conversation(conv, lines, anims, TICK)
    check([p['farKind'] for p in pops if p.get('farKind')] == ['shuffle'], 'one person put 4 m away, standing: a shuffle')
    conv, lines = conversation('c.cut_dlg', [
        line(3.0, [track('owner', ('Std', 'Idle', 0.0)), track('hench_leading', ('Std', 'Idle', 0.0))]),
        line(3.0, [track('owner', ('Far', 'Stand', 0.0)), track('hench_leading', ('Urgent', 'UrgentEnter', 0.0))], cuts=[0.0]),
    ])
    pops, _, _ = pc.predict_conversation(conv, lines, anims, TICK)
    check(any(p.get('farKind') == 'scene change' for p in pops), f'two people jumping at a cut: a scene change ({[p.get("farKind") for p in pops]})')


def test_rigs():
    # The pelvis on a mesh (research/103 section 10): a rotation-only set takes the mesh's Pelvis translation; a human mesh (Pelvis at
    # Root's origin) changes nothing, a mesh whose Pelvis stands 20 cm forward of its Root turns that offset with the Root.
    q90 = (0.0, 0.0, 0.7071, 0.7071)
    rec = {'set': 'HMM_Test', 'seq': 'Turn', 'length': 1.0, 'frames': 31, 'step': 30, 'fps': 30.0, 'chain': ['God', 'Root', 'Pelvis'],
           'track0': 'God', 'translationBones': ['Root'], 'pelvis': [0.7, 0.7, 100.9, 0.7, 0.7, 100.9], 'heading': [0, 90],
           'linksAt': [0, 0, 88, 0, 0, 0, 1, 0.7, 0.7, 12.9, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1,
                       0, 0, 88, 0, 0, 0, 1, 0.7, 0.7, 12.9, *q90, 0, 0, 0, 0, 0, 0, 1]}
    a = pc.Anim(rec)
    check(near(pc.compose(a.links[0], a.chain)[2], 100.9, 0.01), 'the links compose to the census\'s pelvis')
    human = {'mesh': 'BIOG_HMM_X.Y', 'chain': [{'name': 'God', 't': [0, 0, 88.02], 'q': [0, 0, 0, 1]},
                                                {'name': 'Root', 't': [-0.87, 0, 13.2], 'q': [0, 0, 0, 1]},
                                                {'name': 'Pelvis', 't': [0, 0, 0], 'q': [0, 0, 0, 1]}]}
    check(pc.RigAnims({a.key: a}, human).get(a.key) is a, 'on a human mesh the animation is the census\'s own')
    other = {'mesh': 'BIOG_KRO_X.Y', 'chain': human['chain'][:2] + [{'name': 'Pelvis', 't': [20.0, 0, 0], 'q': [0, 0, 0, 1]}]}
    b = pc.RigAnims({a.key: a}, other).get(a.key)
    check(b is not a and near(b.pelvis[0][0], 20.7, 0.05) and near(b.pelvis[-1][1], 20.7, 0.1),
          f'on a mesh whose Pelvis stands off its Root the offset turns with the Root ({b.pelvis})')
    rigs = {'pawns': {'hench_grunt': [('BioH_Grunt_00', 'SFXPawn_Grunt', 'BIOG_KRO_X.Y')], 'cin_mech': [('BioD_X', 'SFXPawn_M', 'BIOG_MCH_X.Y')],
                      'noskel': [('BioD_X', 'BioPawn', 'BIOG_RBT_X.Y')]},
            'meshes': {'biog_kro_x.y': dict(other, found=True, hasPelvis=True), 'biog_mch_x.y': dict(human, mesh='BIOG_MCH_X.Y', found=True, hasPelvis=True),
                       'biog_rbt_x.y': {'mesh': 'BIOG_RBT_X.Y', 'found': True, 'hasPelvis': False, 'chain': [{'name': 'Root', 't': [0, 0, 0], 'q': [0, 0, 0, 1]}]}},
            'rotationOnly': True}
    check(pc.actor_rig('hench_grunt', rigs)[2] == 'known' and pc.actor_rig('noskel', rigs)[2] == 'rig unknown'
          and pc.actor_rig('nobody', rigs)[2] == 'mesh unknown', 'the verdicts by the mesh\'s chain')
    conv, lines = conversation('c.mech_dlg', [
        line(2.0, [track('cin_mech', ('HMM_Test', 'Turn', 0.0))]),
        line(2.0, [track('cin_mech', ('Urgent', 'UrgentEnter', 0.0))]),
    ])
    pops, _, _ = pc.predict_conversation(conv, lines, {**ANIMS, a.key: a}, TICK, rigs=rigs)
    check(pops and all(p.get('rig') == 'rig unknown' for p in pops if p['kind'] in ('start', 'key')) and not pc.counted(
        [p for p in pops if p['kind'] in ('start', 'key')]), f'a machine playing a human set: listed, not counted ({pops})')


def test_trail_jumps():
    # The ring of a play with the layer off: the measure's jumps it kept (in sight and out of it) are measured jumps, by line.
    folder = tempfile.mkdtemp(prefix='mevr-pose-census-')
    with open(os.path.join(folder, '20261130-101010-000-jacob.json'), 'w', encoding='utf-8') as f:
        json.dump({'kind': 'mevr-scene-trail', 'version': 2, 'ended': 3, 'facing': False, 'poseBlend': False,
                   'scenes': [{'scene': 3, 'conversation': 'BioConversation c.jacob_dlg'}],
                   'people': [{'scene': 3, 'name': 'Jacob', 'tag': 'hench_leading', 'rows': [[-12.0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]]}],
                   'events': [{'t': -5.0, 'scene': 3, 'who': 'Jacob', 'what': 'jump out of sight', 'detail': 'pelvis 241 cm, head 238 cm',
                               'entry': 1, 'shot': 2}],
                   'absorbed': [], 'lines': [{'scene': 3, 'entry': 0, 't': -10.0}, {'scene': 3, 'entry': 1, 't': -5.0}]}, f)
    plays = pc.read_trails(folder)
    check(len(plays) == 1 and plays[0]['jumps'] and plays[0]['jumps'][0]['parts'] == {'pelvis': 241.0, 'head': 238.0}
          and plays[0]['jumps'][0]['intoLine'] == 0.0 and plays[0]['jumps'][0]['unseen'], f'the trail\'s jumps ({plays})')
    conv, lines = conversation('c.jacob_dlg', [
        line(4.5, [track('hench_leading', ('Std', 'Idle', 0.3))]),
        line(1.7, [track('hench_leading', ('Urgent', 'UrgentIdle', 0.04), [gesture(0.0, 'Urgent', 'UrgentEnter')])]),
    ])
    rows, _ = pc.calibrate_play(plays[0], conv, lines, ANIMS, TICK, None)
    check(rows and rows[0]['absorbed'] == 'out of sight' and 235.0 < rows[0]['predicted'] < 252.0, f'matched ({rows})')
    # The ledger's pose-jump after the layer, against a play with the layer on: a facing eased past the measure is what it saw.
    play = dict(plays[0], blendOn=True, facingOn=True, absorbed=[{'kind': 'facing eased', 'entry': 1, 'deg': 40.0}], facings=[])
    check(pc.play_verdict_after(play, conv, lines, ANIMS, TICK) == (False, True), 'the after-the-layer verdict of a play with the layer on')
    check(pc.play_verdict_after(dict(play, blendOn=False, facingOn=False), conv, lines, ANIMS, TICK) is None, 'a play with it off says nothing')
    shutil.rmtree(folder, ignore_errors=True)


def test_le1_logs():
    """ME1's LE1MEVR.log (lane TOOLS1): `convo:` lines, the begin line's owner, `; tag <Tag> (the owner)`, the absorbed events where
    the sequels have the ring, the facings as the scene's words, ME1's `speaker` tracks, a seated person, a play that sampled nobody,
    the tick after a line's start. A synthetic excerpt in ME1's wording (no game's log)."""
    folder = tempfile.mkdtemp(prefix='mevr-pose-census-le1-')
    log = os.path.join(folder, 'LE1MEVR.log')
    tag = '; tag le1_walk (the owner)'
    lines_ = [
        # The layer on: a root lock and its blend at E1's start, a finger's blend (no pelvis), the scene's words (40 at E1, 57 at E2's
        # first tick, which an older build named the line before; ME1's own re-face ignored), the guard seated.
        '[10:00:00.000] [info] convo: conversation 7 began: BioConversation c.le1_walk_D.le1_walk_dlg (owner BioPawn_1, player SFXPawn_Player_0, '
        'stage BioStage_0 at (0, 0, 0)); shown in the world (first person)',
        '[10:00:00.000] [info] convo: at 0.0 s BioPawn_1 speaks to SFXPawn_Player_0; its head bone\'s axes are 1/2/3 deg off its line to Shepard\'s eyes',
        '[10:00:00.000] [info] convo: at 0.0 s the line: "Someone: One."',
        '[10:00:00.050] [info] convo: pose blend: conversation 7: 2 bodies through the inertial blend (worldPoseBlendS 0.40), the root lock on',
        "[10:00:00.500] [info] convo: BioPawn_2's body keeps the scene's facing for the player: seated (its head 0.42 m above its place)",
        '[10:00:00.600] [info] convo: absorbed: BioPawn_2 pose blend: pelvis 0 cm, LeftIndexFinger2 14 cm / 1 deg, gap 14 cm, blend 0.40 s '
        '(at 0.6 s, entry 0 (0.60 s into it), shot 1 (0.60 s into it)); tag le1_guard',
        '[10:00:04.500] [info] convo: at 4.5 s the line: "Someone: Two."',
        '[10:00:04.500] [info] convo: absorbed: BioPawn_1 root lock: pelvis 244 cm, Pelvis 244 cm / 0 deg, gap 0 cm, blend 0.00 s '
        '(at 4.5 s, entry 1 (0.00 s into it), shot 1 (4.50 s into it))' + tag,
        '[10:00:04.500] [info] convo: absorbed: BioPawn_1 pose blend: pelvis 244 cm, LeftToe 51 cm / 7 deg, gap 51 cm, blend 0.40 s '
        '(at 4.5 s, entry 1 (0.00 s into it), shot 1 (4.50 s into it))' + tag,
        "[10:00:05.500] [info] convo: facing: BioPawn_1 at 5.5 s (entry 1, shot 1): facing cheat dropped: the scene's facing 58 deg at once, "
        "40 deg from the one drawn (18): 40 deg nearer the director's camera (88 off it, the one drawn 128), its place 0.00 m: kept as it was" + tag,
        '[10:00:05.600] [info] convo: absorbed: BioPawn_1 pose blend: pelvis 0 cm, RightRingFinger2 47 cm / 19 deg, gap 47 cm, blend 0.40 s '
        '(at 5.6 s, entry 1 (1.10 s into it), shot 1 (5.60 s into it))' + tag,
        '[10:00:06.200] [info] convo: at 6.2 s the line: "Someone: Three."',
        "[10:00:06.200] [info] convo: facing: BioPawn_1 at 6.2 s (entry 1, shot 1): facing cheat dropped: the scene's facing 115 deg at once, "
        "97 deg from the one drawn (18): 97 deg nearer the director's camera (31 off it, the one drawn 128), its place 0.00 m: kept as it was" + tag,
        '[10:00:06.300] [info] console: mevr convo -> convo: mode world; game mode 5; conversation 7 (BioConversation c.le1_walk_D.le1_walk_dlg), '
        '6.3 s, 1 shots, speaker BioPawn_1, entry 2, wheel down; actors: SFXPawn_Player_0 (0, 0, 0)',
        "[10:00:07.000] [info] convo: facing: BioPawn_1 at 7.0 s (entry 2, shot 1): re-face: the scene's facing 140 deg at once, 0 deg from the "
        "one drawn (141): the player stayed past what the look-at covers (ME1's re-face)" + tag,
        '[10:00:09.000] [info] convo: continuity: conversation 7: 0 pose jumps drawn in the player\'s sight (...), the facing on (worldTurn), '
        'the camera\'s cheats dropped (2 dropped), ..., the pose blend on (inertial, the root lock on; 1 root locks at most 244 cm, 2 blends, '
        '0 too wide); BioPawn_1: 0 jumps',
        # The layer off: the start's two ticks (the second the start's tail, not the start again), ME1's own facing (not measurable).
        '[10:01:00.000] [info] convo: conversation 8 began: BioConversation c.le1_walk_D.le1_walk_dlg (owner BioPawn_1, player SFXPawn_Player_1, '
        'stage BioStage_0 at (0, 0, 0)); shown in the world (first person)',
        '[10:01:04.500] [info] convo: pose jump: BioPawn_1 pelvis 245 cm, head 240 cm in one tick of 33 ms (at 4.5 s, entry 1 (0.00 s into it), '
        'shot 1 (4.50 s into it))' + tag,
        '[10:01:04.530] [info] convo: pose jump: BioPawn_1 pelvis 12 cm, head 16 cm in one tick of 33 ms (at 4.5 s, entry 1 (0.03 s into it), '
        'shot 1 (4.53 s into it))' + tag,
        '[10:01:09.000] [info] convo: continuity: conversation 8: 2 pose jumps drawn in the player\'s sight (...), the facing off (worldTurn), '
        'the camera\'s cheats kept (0 dropped), ..., the pose blend off (inertial, the root lock off; 0 root locks at most 0 cm, 0 blends, '
        '0 too wide); BioPawn_1: 2 jumps',
        # Its people never drawn: nobody sampled, nothing measurable.
        '[10:02:00.000] [info] convo: conversation 9 began: BioConversation c.le1_walk_D.le1_walk_dlg (owner BioPawn_1, player SFXPawn_Player_2, '
        'stage BioStage_0 at (0, 0, 0)); shown in the world (first person)',
        '[10:02:06.300] [info] console: mevr convo -> convo: mode world; game mode 5; conversation 9 (BioConversation c.le1_walk_D.le1_walk_dlg), '
        '6.3 s, 1 shots, speaker BioPawn_1, entry 2, wheel down; actors: SFXPawn_Player_2 (0, 0, 0)',
        '[10:02:09.000] [info] convo: continuity: conversation 9: 0 pose jumps drawn in the player\'s sight (...), the facing off (worldTurn), '
        'the camera\'s cheats kept (0 dropped), ..., the pose blend off (inertial, the root lock off; 0 root locks at most 0 cm, 0 blends, '
        '0 too wide); nobody sampled',
    ]
    with open(log, 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines_) + '\n')
    plays = pc.read_logs([log])
    check(len(plays) == 3 and all(p.get('game') == 'LE1' and p['key'] == 'le1_walk' for p in plays), f'ME1\'s begin lines ({plays})')
    on, off, unseen = plays
    check(on['blendOn'] is True and on['facingOn'] is True and off['blendOn'] is False and off['facingOn'] is False,
          'ME1\'s continuity line (`convo:`)')
    check(on['order'] == [0, 1, 2] and on['starts'] == {0: 0.0, 1: 4.5, 2: 6.2}, f'the lines and their starts ({on["order"]}, {on.get("starts")})')
    pose = [e for e in on['absorbed'] if e['kind'] in ('root lock', 'pose blend')]
    check([(e['kind'], e['cm'], e['owner']) for e in pose] == [('root lock', 244.0, True), ('pose blend', 244.0, True)],
          f'the absorbed lines, a finger\'s blend left out ({pose})')
    faces = [(e['entry'], e['intoLine'], e['deg'], e['speaker']) for e in on['absorbed'] if e['kind'].startswith('facing')]
    check(faces == [(1, 1.0, 40.0, True), (2, 0.0, 57.0, True)],
          f'the scene\'s words against each other, the second at E2\'s first tick, the re-face left out ({faces})')
    check(on['seatedActors'] == {'le1_guard'}, f'the seated guard by its tag ({on["seatedActors"]})')
    owner_body = [{'t': 1.0, 'node': 'Node1', 'ori': 18.0, 'apply': True}]
    conv, lines = conversation('c.le1_walk_D.le1_walk_dlg', [
        line(4.5, [track('owner', ('Std', 'Idle', 0.3)), track('le1_guard', ('Std', 'Idle', 0.3))],
             facings=[{'actor': 'speaker', 'keys': owner_body}]),
        line(1.7, [track('owner', ('Urgent', 'UrgentIdle', 0.04), [gesture(0.0, 'Urgent', 'UrgentEnter')]), track('le1_guard', ('Std', 'Idle', 0.3))],
             facings=[{'actor': 'speaker', 'keys': [{'t': 1.0, 'node': 'Node1', 'ori': 58.0, 'apply': True}]}]),
        line(3.0, [track('owner', ('Urgent', 'UrgentIdle', 1.7)),
                   track('le1_guard', ('Urgent', 'UrgentIdle', 0.04), [gesture(0.0, 'Urgent', 'UrgentEnter')])],
             facings=[{'actor': 'speaker', 'keys': [{'t': 0.0, 'node': 'Node1', 'ori': 115.0, 'apply': True}]}]),
    ])
    rows, alarms = pc.calibrate_play(on, conv, lines, ANIMS, TICK, None)
    body = [r for r in rows if r['kind'] == 'pose']
    check(len(body) == 2 and all(r['actor'] == 'owner' and r['predicted'] is not None and abs(r['predicted'] - 244.0) <= 10.0 for r in body),
          f'the owner\'s root lock and blend matched to the start pop ({body})')
    turns = sorted((r['entry'], r['actor'], r['measured'], r['predicted']) for r in rows if r['kind'] == 'facing')
    check(turns == [(1, 'speaker', 40.0, 40.0), (2, 'speaker', 57.0, 57.0)], f'the facings matched to ME1\'s `speaker` tracks ({turns})')
    seated = [a for a in alarms if (a.get('why') or '').startswith('seated')]
    check(len(seated) == 1 and seated[0]['actor'] == 'le1_guard' and seated[0]['line'] == 'E2' and len(alarms) == 1,
          f'the seated guard\'s predicted pop listed, not counted ({alarms})')
    rows, alarms = pc.calibrate_play(off, conv, lines, ANIMS, TICK, None)
    body = sorted((r['measured'], r['predicted'] is not None, r.get('note')) for r in rows if r['kind'] == 'pose')
    check(body == [(12.0, False, "the tick after the line's start"), (245.0, True, None)], f'the start and the tick after it ({body})')
    check(all((a.get('why') or '').startswith('not measurable') or (a.get('why') or '').startswith('seated') for a in alarms)
          and any(a['kind'] == 'facing' for a in alarms), f'ME1\'s own facing: its predicted turns not measurable ({alarms})')
    rows, alarms = pc.calibrate_play(unseen, conv, lines, ANIMS, TICK, None)
    check(not rows and alarms and all('nobody sampled' in (a.get('why') or '') for a in alarms if a['actor'] != 'le1_guard'),
          f'a play that sampled nobody measures nothing ({alarms})')
    summary = pc.calibration_summary([{'kind': 'pose', 'first': False, 'seated': True, 'measured': 0.0, 'predicted': 95.0},
                                      {'kind': 'pose', 'first': False, 'seated': False, 'measured': 48.0, 'predicted': 45.0}],
                                     {'pose': 10.0, 'facing': 5.0}, {'pose': 30.0, 'facing': 15.0})
    check(summary[0].startswith('  pose: 1 measured past the first line; within 10 cm on 1'), f'a seated row is not counted ({summary})')
    shutil.rmtree(folder, ignore_errors=True)


VECTOR = os.path.join(HERE, 'continuity-vector.json')


def layer_vector():
    """The shared test vector (research/103 section 9): a one-bone skeleton (the pelvis, a root) through the layer at its defaults,
    tick by tick, as tools/pose-census.py's port draws it. A C++ test that feeds the same inputs to ik::inertial::StepRootLock and
    ik::inertial::Advance (parents [-1], blended [1]) must draw the same pelvis within 0.01 units."""
    tick = 1.0 / 90.0
    cases = []
    walk = [(0.0, 0.0, 100.0)] * 3 + [(-240.0 + min(240.0, 300.0 * tick * i), 0.0, 100.0) for i in range(90)] + [(0.0, 0.0, 100.0)] * 10
    up = [(0.0, 0.0, 100.0)] * 3 + [(0.0, 0.0, 250.0)] * 150
    far = [(0.0, 0.0, 100.0)] * 3 + [(0.0, 0.0, 500.0)] * 5
    for name, seq in (('a 2.4 m walk-in held by the root lock', walk), ('a 1.5 m rise blended', up), ('a 4 m rise drawn as is', far)):
        layer, drawn, events = pc.Layer(), [], []
        for i, p in enumerate(seq):
            dt = 0.0 if i == 0 else tick
            shift, began = layer.root_lock(p, dt)
            shifted = (p[0] + shift[0], p[1] + shift[1], p[2])
            d, ev = layer.advance(shifted, dt)
            drawn.append([round(v, 3) for v in d])
            events.append(('lock' if began else '') + ('' if ev is None else ('+' if began else '') + ev[0]))
        cases.append({'name': name, 'dt': tick, 'pelvis': [list(p) for p in seq], 'drawn': drawn, 'events': events})
    return {'about': 'tests/PoseCensusTests.py layer_vector(): the continuity layer (ik::inertial StepRootLock then Advance, defaults: '
                     'worldPoseRootLockM 0.3, release 5 cm, blendS 0.4, speed 4 m/s, glide 2.5 m/s, max 2 s, gap 3 m) on one bone',
            'cases': cases}


def test_layer_vector():
    vec = layer_vector()
    if '--write-vector' in sys.argv or not os.path.exists(VECTOR):
        with open(VECTOR, 'w', encoding='utf-8', newline='\n') as f:
            json.dump(vec, f, indent=1)
            f.write('\n')
    stored = json.load(open(VECTOR, encoding='utf-8'))
    for a, b in zip(stored['cases'], vec['cases']):
        worst = max(max(abs(x - y) for x, y in zip(p, q)) for p, q in zip(a['drawn'], b['drawn']))
        check(worst <= 0.01 and a['events'] == b['events'], f'the shared vector "{a["name"]}" (python -I tests/PoseCensusTests.py --write-vector '
                                                            f'after a deliberate change; worst {worst:.3f})')
    walk = vec['cases'][0]
    check(walk['events'][3].startswith('lock') and all(abs(d[0]) <= pc.LOCK_RELEASE_CM for d in walk['drawn'][3:]),
          f'the walk-in is drawn in place (within the release) ({[d[0] for d in walk["drawn"] if abs(d[0]) > 0.01][:5]})')
    check(vec['cases'][2]['events'][3] == 'refused' and vec['cases'][2]['drawn'][3][2] == 500.0, 'the 4 m rise drawn as is')


def main():
    for test in (test_body, test_line_start_pop, test_carried_gesture, test_facing, test_runs_and_classes, test_squad_and_mirror,
                 test_calibration_readers, test_after_layer, test_dialogue_gestures, test_far_jumps, test_rigs, test_trail_jumps,
                 test_le1_logs, test_layer_vector):
        test()
    print(f'pose census tests: {"FAILED " + str(len(failures)) if failures else "ok"}')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())

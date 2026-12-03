# SPDX-License-Identifier: MIT
"""Tests for tools/scene-flow.py (how a conversation flows, research/110 section 11) over a synthetic conversation (no game data):
a hub wheel the first-card picks loop on and the cover picks play through, a plan's rank toward a target line, the replies that end
the conversation, a target behind another start, the picks inferred from the lines a trail shows, and each predicted walk-in judged
against the log's verdict. The timeline over a synthetic trail (each line's length, speaker and wheel, a person's walk, a jump across
a line's start, a walk-in whose body stood, a non-text gap, the log's walk-ins and re-stages per line), and a scene with no trail (the
3D cinema screen): its log lines, the runner's replies and the lines walked from them. Run: python -I tests/SceneFlowTests.py (ctest
mevr-scene-flow)."""
import contextlib
import importlib.util
import io
import json
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_flow', os.path.join(HERE, '..', 'tools', 'scene-flow.py'))
flow = importlib.util.module_from_spec(spec)
spec.loader.exec_module(flow)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


AUTO, STD = 'REPLY_AUTOCONTINUE', 'REPLY_STANDARD'


def node(speaker, replies):
    return {'speaker': speaker, 'conditional': -1, 'replyEdges': [{'index': r, 'category': 'x', 'paraphrase': 0} for r in replies]}


# E0 -R0-> E1 (the hub: R1, R2, R3); R1 -> E2 -R4-> E1; R2 -> E3 -R5-> E1; R3 -> E4 (the end).
# A second start E5 -R6-> E6 (the target only it reaches).
RECORD = {'kind': 'conversation', 'name': 'test_scene_d_D.test_scene_d_dlg', 'speakers': ['hench_a'], 'starting': [0, 5],
          'nodes': [node(0, [0]), node(0, [1, 2, 3]), node(0, [4]), node(0, [5]), node(0, []), node(0, [6]), node(0, [])],
          'replyNodes': [{'type': AUTO, 'entries': [1]}, {'type': STD, 'entries': [2]}, {'type': STD, 'entries': [3]},
                         {'type': STD, 'entries': [4]}, {'type': AUTO, 'entries': [1]}, {'type': AUTO, 'entries': [1]},
                         {'type': AUTO, 'entries': [6]}]}

g = flow.Graph(RECORD)
check(g.wheel(1) and not g.wheel(0) and not g.wheel(2), 'the hub is the one wheel')
check(g.ends() == {3, 6}, f'R3 (and the other start\'s R6) end the conversation, the hub replies come back: {g.ends()}')
check(g.reachable(0) == {0, 1, 2, 3, 4} and 6 not in g.reachable(0), 'E6 is behind the other start')

lines, picks = flow.simulate(g, 0, policy='first', limit=40)
check(len(lines) == 40 and set(lines) == {0, 1, 2}, f'first-card picks loop on the hub\'s first reply: {lines[:8]}')

lines, picks = flow.simulate(g, 0, ends=g.ends())
check(lines == [0, 1, 2, 1, 3, 1, 4], f'cover plays each hub reply once, then ends: {lines}')

dist, rank = g.distances({3})
check(rank[2] == 0 and rank[1] is not None and rank[1] > rank[2], f'the rank toward E3 prefers R2: {rank}')
lines, _ = flow.simulate(g, 0, rank=rank, ends=g.ends())
check(lines[:4] == [0, 1, 3, 1], f'a plan toward E3 takes R2 first: {lines}')

plan = flow.make_plan(g, 'test_scene_d', 0, [3, 6])
check(plan['reached'] == [3] and plan['unreached'] == [6] and plan['otherStarts'] == [5], f'the plan says E6 needs start E5: {plan}')

check(flow.choose([(0, 1), (1, 3)], {1: 1, 3: 0}) == (1, 3), 'cover: the reply taken fewer times')
check(flow.choose([(0, 1), (1, 2), (2, 3)], {1: 1, 2: 1, 3: 1}, ends={3}) == (2, 3), 'cover: every card taken -> the ending one')
check(flow.choose([(0, 1), (1, 2)], {}, rank={2: 1, 1: 4}) == (1, 2), 'cover: ties to the rank')

found, gaps = flow.infer_picks(g, [0, 1, 2, 1, 3, 1, 4])
check([(e, r) for e, _, r, _ in found] == [(1, 1), (1, 2), (1, 3)] and gaps == 0, f'the picks inferred from the lines: {found}')

check(flow.observed_verdict('a 6.48 m walk (0.1 s, 3% in): carried to its mark 4.40 m away') == 'carry', 'a carry logged')
check(flow.observed_verdict("x: no mark: it stands until the walk arrives") == 'stand', 'a stand logged')

with tempfile.TemporaryDirectory() as tmp:
    log = os.path.join(tmp, 'LE2MEVR.log')
    with open(log, 'w', encoding='utf-8') as f:
        f.write('[12:00:00.000] [info] conversation world: conversation 3 (BioConversation test_scene_d_D.test_scene_d_dlg) begins: shown\n')
        f.write("[12:00:05.000] [info] conversation world: walk-in: Pawn_A at 5.0 s (entry 3, shot 0): a 2.00 m walk (0.1 s, 3% in): "
                "carried to its mark 2.10 m away (the way over the walk 1.05), turned +4 deg onto the way\n")
        f.write("[12:00:08.000] [info] conversation world: walk-in: Pawn_A OFF ITS MARK: arrived 210 cm from where the scene sends it\n")
        f.write('[12:00:20.000] [info] conversation world: walk-ins: conversation 3: worldPoseWalkIn walk (x)\n')
    plays = flow.read_log(log, 'test_scene_d')
    check(len(plays) == 1 and plays[0]['mode'] == 'walk' and plays[0]['walkins'][0]['entry'] == 3, f'the log read: {plays}')
    check(plays[0]['offMark'] == [{'who': 'Pawn_A', 'cm': 210}], 'the off-mark line read')
    trail = {'written': '2026-12-03 12:00:21', 'lines': [0, 1, 3], 'people': {'Pawn_A': 'hench_a'}}
    check(flow.pair(trail, plays) is plays[0], 'the trail paired with its play by the end time')
    pred = flow.predicted_events({'locks': [{'line': 'E3', 'actor': 'hench_a', 'walkIn': 'carry', 'walkInWhy': 'mark', 'cm': 200,
                                             'markCm': 210, 'ratio': 1.05},
                                            {'line': 'E2', 'actor': 'hench_a', 'walkIn': 'carry', 'walkInWhy': 'mark', 'cm': 200,
                                             'markCm': 210, 'ratio': 1.05}]})
    rows = flow.judge_events(pred, {0, 1, 3}, plays[0]['walkins'], trail['people'])
    by = {r['entry']: r['judged'] for r in rows}
    check(by == {2: 'not reached', 3: 'as predicted'}, f'the predicted carries judged: {by}')
    stood = [dict(plays[0]['walkins'][0], verdict='stand')]
    rows = flow.judge_events(pred, {0, 1, 3}, stood, trail['people'])
    check({r['entry']: r['judged'] for r in rows}[3] == 'NOT CARRIED', 'a predicted carry the game stood')
    scans = os.path.join(tmp, 'base.jsonl')
    with open(scans, 'w', encoding='utf-8') as f:
        f.write(json.dumps(RECORD) + '\n')
    check(flow.find_conversation(tmp, 'test_scene_d') is not None, 'the scans searched by key')


# ---- the timeline: a synthetic trail of a 20 s scene written at its end (the trail's times are seconds before the writing) ----
# E0 (hench_a) -R0-> E1 (non-text) -R1-> E2 (the owner's wheel: R2 -> E3, R3 -> E4); lines E0 at 1 s, E1 at 5 s (4 s of no spoken
# line), E2 at 9 s, E3 at 13 s to the end. Pawn_A (no bones) stands, then jumps 2 m at E2's start; Pawn_B walks 3 m at 1 m/s in E0,
# then its walk-in at 13.5 s (the log's carry) either stands still (its legs on the spot) or moves 2 m.
TL_RECORD = {'kind': 'conversation', 'name': 'flow_scene_d_D.flow_scene_d_dlg', 'speakers': ['hench_a', 'hench_b'], 'starting': [0],
             'nodes': [node(0, [0]), dict(node(1, [1]), nonText=True), node(-1, [2, 3]), node(1, []), node(0, [])],
             'replyNodes': [{'type': AUTO, 'entries': [1]}, {'type': AUTO, 'entries': [2]}, {'type': STD, 'entries': [3]},
                            {'type': STD, 'entries': [4]}]}


def rows(x_of, bones=True):
    out = []
    for k in range(201):
        clock = k / 10.0
        b = [0.0, 0.0, 100.0, 0.0, 0.0, 170.0] if bones else [None] * 6
        out.append([round(clock - 20.0, 2), x_of(clock), 0.0, 100.0, 90.0] + b + [0, 0, 0])
    return out


def make_trail(b_carried):
    walk = lambda c: min(max(c - 1.0, 0.0), 3.0) * 100.0 + (min(max(c - 13.5, 0.0), 2.0) * 100.0 if b_carried else 0.0)
    return {'kind': 'mevr-scene-trail', 'version': 2, 'written': '2026-12-03 12:00:21', 'why': 'the conversation ended', 'seconds': 30,
            'ended': 1, 'scenes': [{'scene': 1, 'conversation': 'BioConversation flow_scene_d_D.flow_scene_d_dlg', 'startS': -20.0}],
            'people': [{'scene': 1, 'name': 'Pawn_A', 'id': 'Pawn_A', 'tag': 'hench_a',
                        'rows': rows(lambda c: 0.0 if c < 9.0 else 200.0, bones=False)},
                       {'scene': 1, 'name': 'Pawn_B', 'id': 'Pawn_B', 'tag': 'hench_b', 'rows': rows(walk)}],
            'events': [{'t': -11.0, 'scene': 1, 'who': 'Pawn_A', 'what': 'pose-jump', 'detail': 'pelvis 200 cm (at 9.0 s, entry 2)',
                        'entry': 2, 'shot': 1}],
            'absorbed': [{'t': -18.0, 'scene': 1, 'who': 'Pawn_A', 'tag': 'hench_a', 'kind': 'facing kept', 'entry': 0, 'deg': 4.0,
                          'cm': None},
                         {'t': -6.5, 'scene': 1, 'who': 'Pawn_B', 'tag': 'hench_b', 'kind': 'root lock', 'entry': 3, 'cm': 200.0,
                          'deg': None}],
            'lines': [{'scene': 1, 'entry': 0, 't': -19.0}, {'scene': 1, 'entry': 1, 't': -15.0}, {'scene': 1, 'entry': 2, 't': -11.0},
                      {'scene': 1, 'entry': 3, 't': -7.0}]}


TL_LOG = ('[12:00:00.000] [info] conversation world: conversation 1 (BioConversation flow_scene_d_D.flow_scene_d_dlg) begins: shown in the '
          'world, first person\n'
          '[12:00:09.000] [info] conversation world: re-stage: Pawn_A at 9.0 s (entry 2, shot 1): put back where the stage had it\n'
          '[12:00:13.500] [info] conversation world: walk-in: Pawn_B at 13.5 s (entry 3, shot 2): a 2.00 m walk (0.1 s, 3% in): carried '
          'to its mark 2.10 m away (the way over the walk 1.05), turned +4 deg onto the way\n'
          '[12:00:15.600] [warn] conversation world: walk-in: Pawn_B OFF ITS MARK: arrived 210 cm from where the scene sends it\n'
          "[12:00:15.600] [info] conversation world: walk-in: Pawn_B at 15.6 s (entry 3, shot 2): arrived after 2.1 s (2.00 m, 0.95 m/s; "
          "3 cm left when the walk ended, eased on): 210 cm from the scene's mark\n"
          '[12:00:20.000] [info] conversation world: conversation 1 ends (the conversation ended): source hooks so far placement 0 calls\n'
          '[12:00:20.000] [info] conversation world: walk-ins: conversation 1: worldPoseWalkIn walk (x)\n')

check(flow.scene_key('BioConversation flow_scene_d_D.flow_scene_d_dlg') == 'flow_scene_d', 'the key from the conversation')
check(flow.scene_key('', r'x\20261203-120045-878-procer_vixen_intro_d.json') == 'procer_vixen_intro_d', 'the key from the ring file')

with tempfile.TemporaryDirectory() as tmp:
    scans = os.path.join(tmp, 'scans')
    os.makedirs(scans)
    with open(os.path.join(scans, 'base.jsonl'), 'w', encoding='utf-8') as f:
        f.write(json.dumps(RECORD) + '\n' + json.dumps(TL_RECORD) + '\n')
    log = os.path.join(tmp, 'LE2MEVR.log')
    with open(log, 'w', encoding='utf-8') as f:
        f.write(TL_LOG)
    tg = flow.Graph(TL_RECORD)
    plays = flow.read_log(log, 'flow_scene_d')
    check(len(plays) == 1 and plays[0]['ended'] == '12:00:20.000' and plays[0]['mode'] == 'walk', f'the play read: {plays}')
    check([w.get('offMarkCm') for w in plays[0]['walkins']] == [None, 210], 'the off-mark line goes with its arrival')
    check(plays[0]['restages'][0]['at'] == 9.0, 'a re-stage keeps its time')
    for carried in (False, True):
        path = os.path.join(tmp, f'20261203-120021-000-flow_scene_d-{int(carried)}.json')
        with open(path, 'w', encoding='utf-8') as f:
            json.dump(make_trail(carried), f)
        trail = flow.load_trail_scene(path)
        check(trail['key'] == 'flow_scene_d' and trail['endS'] == 20.0 and [l['at'] for l in trail['lines']] == [1.0, 5.0, 9.0, 13.0],
              f'the trail on the scene\'s clock: {trail["lines"]}')
        play = flow.pair({'written': trail['written']}, plays)
        tl = flow.build_timeline(trail, tg, play)
        r = tl['lines']
        check([x['seconds'] for x in r] == [4.0, 4.0, 4.0, 7.0], f'each line lasts to the next, the last to the end: {r}')
        check(r[0].get('speaker') == 'hench_a' and r[0].get('speakerName') == 'Pawn_A', 'the speaker and who it is')
        check(r[2].get('wheel') and r[2].get('reply') == 2 and r[2].get('card') == 0, 'the wheel and the reply taken from it')
        b = r[0]['people']['Pawn_B']
        check(abs(b['walkedM'] - 3.0) < 0.05 and abs(b['topMps'] - 1.0) < 0.05 and b['from']['x'] == 0.0 and b['to']['x'] == 3.0,
              f'Pawn_B walks 3 m at 1 m/s in E0: {b}')
        check('facing kept 1 (4 deg)' in r[0]['people']['Pawn_A']['notes'], 'the facing decision counted in its line')
        a = r[2]['people']['Pawn_A']
        check([j['m'] for j in a['jumps']] == [2.0] and a['walkedM'] == 0.0, f'the jump is no walk: {a}')
        check(any(n.startswith('pose jump pelvis 200 cm') for n in a['notes'])
              and any(n.startswith('re-stage: put back') for n in a['notes']), f'the pose jump and the re-stage: {a["notes"]}')
        notes = r[3]['people']['Pawn_B']['notes']
        check(notes[:3] == ['walk-in carry 2.00 m', 'walk-in arrived, OFF ITS MARK 210 cm', 'root lock 200 cm'], f'E3\'s walk-in: {notes}')
        kinds = sorted((f['kind'], f['line']) for f in tl['flags'])
        want = [('gap', 1), ('jump', 2)] + ([] if carried else [('still', 3)])
        check(kinds == want, f'the flow\'s problems ({"carried" if carried else "on the spot"}): {tl["flags"]}')
        gap = next(f for f in tl['flags'] if f['kind'] == 'gap')
        check(gap['seconds'] == 4.0 and gap['entries'] == [1], f'the non-text line is a gap: {gap}')
        if not carried:
            still = next(f for f in tl['flags'] if f['kind'] == 'still')
            check(still['who'] == 'Pawn_B' and still['verdict'] == 'carry' and still['stillS'] >= 1.9, f'its legs on the spot: {still}')
    # The command: --json to stdout is the same as data.
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        flow.main(['timeline', '--trail', path, '--scans', scans, '--log', log, '--json'])
    data = json.loads(out.getvalue())
    check(data['scene'] == 'flow_scene_d' and data['log']['walkins'] == 2 and len(data['lines']) == 4, 'timeline --json')
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        flow.main(['timeline', '--trail', path, '--scans', scans])
    check('flow: 1 jumps' in out.getvalue() and 'E2' in out.getvalue(), f'timeline\'s text: {out.getvalue()[-300:]}')

# A walk-in goes to its logged entry's line, even logged a hair before the trail's line start (Lazarus 2026-12-03: Jacob's E7 walk-in
# at 44.1 s, E7 starting at 44.12, was E5's, and E7's root lock looked like an unjudged walk); the same entry played twice: the
# nearer; no entry (the trail's own): by time.
placed = flow.place_walk_ins([{'who': 'J', 'at': 44.1, 'entry': 7}, {'who': 'J', 'at': 44.1}, {'who': 'M', 'at': 30.0, 'entry': 5},
                              {'who': 'M', 'at': 60.5, 'entry': 9}, {'who': 'M', 'at': 99.0, 'entry': 4}],
                             [{'entry': 5, 'at': 21.0}, {'entry': 7, 'at': 44.12}, {'entry': 9, 'at': 50.0}, {'entry': 8, 'at': 55.0},
                              {'entry': 9, 'at': 61.0}], 70.0)
check([w['line'] for w in placed] == [1, 0, 0, 4, None], f'walk-ins placed on their lines: {[w["line"] for w in placed]}')


# ---- a scene with no trail (the 3D cinema screen): the log's begin, no-place, picks and end, the runner's replies ---------------
CINEMA_LOG = ('[13:00:00.000] [info] conversation world: conversation 1 (BioConversation test_scene_d_D.test_scene_d_dlg) begins: shown in '
              'the world, first person\n'
              '[13:00:00.400] [info] conversation world: conversation 1: no place for the player in this scene (the owner far (40 m, '
              'worldAbsentSightM)): on the 3D screen (worldAutoScreen = on)\n'
              '[13:00:05.000] [info] console: mevr convo pick 1 -> conversation world: picked position 1 at wheel location 2: called\n'
              '[13:00:20.000] [info] conversation world: conversation 1 ends (the game left its conversation mode): source hooks so far\n'
              '[13:00:30.000] [info] conversation world: conversation 2 (BioConversation other_d_D.other_d_dlg) begins: shown in the world, '
              'first person\n'
              '[13:00:35.000] [info] conversation world: walk-in: Pawn_C at 5.0 s (entry 1, shot 0): a 1.00 m walk (0.1 s, 3% in): '
              'carried to its mark 1.00 m away\n'
              '[13:00:40.000] [info] console: mevr convo pick 0 -> conversation world: picked position 0 at wheel location 1: called\n')
STEER = ('﻿13:00:01.000 conversation walk on ME3: guard on, start a\n'
         '13:00:05.100 reply (cover): card 0 (reply 1) not picked: no wheel\n'
         '13:00:05.200 reply (cover): card 1, reply 2 (taken 1x, rank ; the cards: 0:R1 1:R2 2:R3): > mevr convo pick 1\n'
         'conversation world: picked position 1 at wheel location 2: called\n'
         '13:00:12.000 reply (cover): card 2, reply 3 (taken 1x, rank ; the cards: 0:R1 1:R2 2:R3): > mevr convo pick 2\n')

# A reply with two entries (the first whose condition holds plays): E0 -R0-> [E1, E2]; E1's wheel R1/R2, E2's R3/R4, all to E3.
ALT_RECORD = {'kind': 'conversation', 'name': 'alt_d_D.alt_d_dlg', 'speakers': [], 'starting': [0],
              'nodes': [node(0, [0]), node(0, [1, 2]), node(0, [3, 4]), node(0, [])],
              'replyNodes': [{'type': AUTO, 'entries': [1, 2]}] + [{'type': STD, 'entries': [3]} for _ in range(4)]}

steps, left, stop = flow.walk_picks(g, 0, [{'reply': 2}, {'reply': 3}])
check([s['entry'] for s in steps] == [0, 1, 3, 1, 4] and not left and stop == 'the end', f'the runner\'s replies walked: {steps} {stop}')
steps, left, stop = flow.walk_picks(g, 0, [{'reply': 2}])
check([s['entry'] for s in steps] == [0, 1, 3, 1] and 'no pick left' in stop, f'out of picks at the hub: {stop}')
steps, left, stop = flow.walk_picks(g, 0, [{'position': 1}])
check([s['entry'] for s in steps][:3] == [0, 1, 3] and steps[1]['reply'] == 2, 'the console\'s position picks the wheel\'s card')
steps, left, stop = flow.walk_picks(g, 0, [{'reply': 6}])
check(len(left) == 1 and 'offers no R6' in stop, f'a pick the wheel does not offer: {stop}')
ag = flow.Graph(ALT_RECORD)
steps, left, stop = flow.walk_picks(ag, 0, [{'reply': 3}])
check(steps[1]['entry'] == 2 and steps[1]['alternatives'] == [1, 2] and [s['entry'] for s in steps] == [0, 2, 3],
      f'the alternative that leads to the next pick: {steps}')
check(flow.path_text(steps) == 'E0 E1|E2 (on through E2) [R3] E3', f'the path: {flow.path_text(steps)}')
check(flow.no_place('(a (b)): c') == {'why': 'a (b)', 'then': 'c'}, 'the no-place line split at its outer parenthesis')

with tempfile.TemporaryDirectory() as tmp:
    log = os.path.join(tmp, 'LE3MEVR.log')
    with open(log, 'w', encoding='utf-8') as f:
        f.write(CINEMA_LOG)
    plays = flow.read_log(log, 'test_scene_d')
    p = plays[0] if plays else {}
    check(len(plays) == 1 and p['how'] == 'shown in the world, first person' and p['ended'] == '13:00:20.000'
          and p['endWhy'] == 'the game left its conversation mode', f'the cinema play read: {plays}')
    check(p.get('noPlace', {}).get('why') == 'the owner far (40 m, worldAbsentSightM)'
          and p['noPlace']['then'] == 'on the 3D screen (worldAutoScreen = on)', f'its no-place line: {p.get("noPlace")}')
    check(p.get('picks') == [{'clock': '13:00:05.000', 'position': 1, 'location': 2}] and p.get('walkins') == [],
          'after its end, the next conversation\'s picks and walk-ins are not its')
    runner = os.path.join(tmp, 'conversation-walk-reach-130000')
    os.makedirs(runner)
    with open(os.path.join(runner, 'steer.txt'), 'w', encoding='utf-8') as f:
        f.write(STEER)
    picks = flow.read_runner([runner])
    check([(k['card'], k['reply'], k['clock']) for k in picks] == [(1, 2, '13:00:05.200'), (2, 3, '13:00:12.000')],
          f'the runner\'s picks (not the refused card): {picks}')
    inf = flow.infer_plays(g, plays, picks)
    check(len(inf) == 1 and inf[0]['source'] == 'runner' and [s['entry'] for s in inf[0]['steps']] == [0, 1, 3, 1, 4]
          and inf[0]['seconds'] == 20.0 and not inf[0]['note'], f'the lines inferred from the runner: {inf}')
    inf = flow.infer_plays(g, plays, [])
    check(inf[0]['source'] == 'log' and [s['entry'] for s in inf[0]['steps']] == [0, 1, 3, 1], f'from the console\'s pick alone: {inf}')
    inf = flow.infer_plays(g, plays, [dict(picks[0], clock='14:00:00.000')])
    check(inf[0]['source'] == 'runner' and inf[0]['note'], 'a runner outside the play\'s time taken anyway, said so')
    inf = flow.infer_plays(g, [], picks)
    check(len(inf) == 1 and 'n' not in inf[0] and len(inf[0]['steps']) == 5, 'the runner alone')
    check(flow.runner_start([runner]) is None, 'no forced start')
    with open(os.path.join(runner, 'reach.json'), 'w', encoding='utf-8') as f:
        f.write('﻿{"began": true, "startAt": 5}')
    check(flow.runner_start([runner]) == 5, 'the runner\'s -StartAt from its reach.json')
    inf = flow.infer_plays(g, [], [], start=5)
    check(inf[0]['start'] == 5 and inf[0]['forcedStart'] and [s['entry'] for s in inf[0]['steps']] == [5, 6],
          f'from the forced start: {inf}')
    os.remove(os.path.join(runner, 'reach.json'))
    scans = os.path.join(tmp, 'base.jsonl')
    with open(scans, 'w', encoding='utf-8') as f:
        f.write(json.dumps(RECORD) + '\n')
    report = os.path.join(tmp, 'report.json')
    before = os.environ.get('LOCALAPPDATA')
    os.environ['LOCALAPPDATA'] = tmp   # (no ring of trails there)
    try:
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            flow.main(['report', '--scans', scans, '--scene', 'test_scene_d', '--log', log, '--runner', runner, '--json', report])
    finally:
        if before is None:
            del os.environ['LOCALAPPDATA']
        else:
            os.environ['LOCALAPPDATA'] = before
    text = out.getvalue()
    check('inferred, no trail' in text and 'E0 E1 [R2, card 1] E3 E1 [R3, card 2] E4 (the end)' in text
          and 'no place for the player in this scene: the owner far' in text, f'report with no trail: {text}')
    with open(report, encoding='utf-8') as f:
        data = json.load(f)
    check(data['plays'] == [] and len(data['inferred']) == 1, 'the report\'s data carries the inferred play')

print(f'scene-flow tests: {len(failures)} failed')
sys.exit(1 if failures else 0)

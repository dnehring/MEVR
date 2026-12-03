# SPDX-License-Identifier: MIT
"""Tests for tools/scene-flow.py (how a conversation flows, research/110 section 11) over a synthetic conversation (no game data):
a hub wheel the first-card picks loop on and the cover picks play through, a plan's rank toward a target line, the replies that end
the conversation, a target behind another start, the picks inferred from the lines a trail shows, and each predicted walk-in judged
against the log's verdict. Run: python -I tests/SceneFlowTests.py (ctest mevr-scene-flow)."""
import importlib.util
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

print(f'scene-flow tests: {len(failures)} failed')
sys.exit(1 if failures else 0)

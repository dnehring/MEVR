# SPDX-License-Identifier: MIT
"""Tests for tools/sequel-scene-census.py (research/97, lane AUD3): synthetic scan records written the way `conversation-scan --game LE3`
writes them (made-up names in the games' naming styles; no game data) are sorted into ME1's kinds and verdicts, the sequels' verdict,
and what holds the player still. Run: python -I tests/SequelSceneCensusTests.py (ctest mevr-sequel-scene-census)."""
import importlib.util
import json
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('census', os.path.join(HERE, '..', 'tools', 'sequel-scene-census.py'))
census = importlib.util.module_from_spec(spec)
spec.loader.exec_module(census)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def conversation(name, package, entries=4, ambient=False, wheel=True):
    nodes = [{'ambient': ambient, 'speaker': -1, 'replies': [0]} for _ in range(entries)]
    replies = [{'type': 'REPLY_STANDARD' if wheel else 'REPLY_AUTOCONTINUE', 'entries': [0]}]
    return {'kind': 'conversation', 'name': f'{name}_d.{name}_dlg', 'package': package, 'entries': entries, 'replies': 1, 'starting': [0],
            'nodes': nodes, 'replyNodes': replies, 'matineeSequence': {'path': f'{name}_d.Node_Data_Sequence', 'uIndex': 1}}


def line(name, package, node, groups):
    return {'kind': 'cinematic', 'path': f'{name}_d.Node_Data_Sequence.BioSeqEvt_ConvNode_{node}', 'package': package,
            'props': {'m_nNodeID': node}, 'matinees': [{'path': f'{name}_d.Node_Data_Sequence.SeqAct_Interp_{node}', 'groups': groups}]}


def talk():
    return {'class': 'InterpGroup', 'name': 'Conversation', 'tracks': ['BioEvtSysTrackVOElements', 'BioEvtSysTrackGesture'], 'actors': ['Player', 'Owner']}


def director():
    return {'class': 'InterpGroupDirector', 'name': None, 'tracks': ['InterpTrackDirector']}


def mover(name, units, *extra):
    return {'class': 'InterpGroup', 'name': name, 'tracks': ['InterpTrackMove', *extra],
            'moves': [{'keys': 2, 'from': [0, 0, 0], 'to': [units, 0, 0], 'netUnits': units, 'pathUnits': units}]}


def start(name, package, stage=True, **flags):
    r = {'kind': 'start', 'path': f'TheWorld.PersistentLevel.Main_Sequence.{name}.SFXSeqAct_StartConversation_0', 'conv': f'{name}_d.{name}_dlg',
         'package': package.replace('_LOC_INT', '')}
    if stage:
        r['stage'] = 'TheWorld.PersistentLevel.BioStage_0'
        r['stageAt'] = [0, 0, 0]
    r.update(flags)
    return r


records = []
P = 'BioD_Test_100Hub_LOC_INT'
# 1. A plain staged wheel conversation: stage, world, nothing holds but the wheel.
records += [conversation('tst_plain_d', P), start('tst_plain_d', P)] + [line('tst_plain_d', P, i, [talk()]) for i in range(4)]
# 2. Framed: a director on every line; ME1's verdict screen, the sequels' world.
records += [conversation('tst_framed_m', P), start('tst_framed_m', P)] + [line('tst_framed_m', P, 10 + i, [talk(), director()]) for i in range(4)]
# 3. A walk-and-talk: Shepard's group moves 6 m with his walking gesture in that line (pace, far).
walk_talk = dict(talk())
walk_talk['walkGestures'] = [{'actor': 'Player', 'anims': ['WalktoNode_Forward']}]
records += [conversation('tst_walk_m', P), start('tst_walk_m', P)] + [line('tst_walk_m', P, 20, [walk_talk, mover('Player', 600.0)])] + \
           [line('tst_walk_m', P, 21 + i, [talk()]) for i in range(3)]
# 4. Seated, a ride, a black screen, someone else walks (walks), a placement of Shepard for a shot (pace without his gesture).
seated = dict(talk())
seated['seatPoses'] = [{'actor': 'Player', 'poses': ['HMM_WI_Sitting']}]
records += [conversation('tst_seat_m', P), start('tst_seat_m', P, blackOut=True)] + [
    line('tst_seat_m', P, 30, [seated, mover('Shuttle', 2000.0)]),
    line('tst_seat_m', P, 31, [talk(), {'class': 'InterpGroup', 'name': 'Fx', 'tracks': ['SFXInterpTrackBlackScreen']}]),
    line('tst_seat_m', P, 32, [talk(), mover('Owner', 300.0)]),
    line('tst_seat_m', P, 33, [talk(), mover('Player', 250.0)])]
# 5. A video call (remote by the sequels' name) and an ambient one.
records += [conversation('tst_call_v', P), start('tst_call_v', P, stage=False)] + [line('tst_call_v', P, 40, [talk()])]
records += [conversation('tst_barks_a', P, ambient=True)]
# 6. A trigger 3 m from the stage; a level matinee that walks Shepard 10 m (a moment).
records += [{'kind': 'trigger', 'name': 'TheWorld.PersistentLevel.TriggerVolume_0', 'class': 'TriggerVolume', 'package': 'BioD_Test_100Hub', 'at': [0, 300, 0]}]
records += [{'kind': 'matinee', 'path': 'TheWorld.PersistentLevel.Main_Sequence.Walk.SeqAct_Interp_0', 'package': 'BioD_Test_100Hub', 'length': 12.0,
             'groups': [director(), mover('Player', 1000.0)]}]

with tempfile.TemporaryDirectory() as folder:
    path = os.path.join(folder, 'scan.jsonl')
    with open(path, 'w', encoding='utf-8') as f:
        for r in records:
            f.write(json.dumps(r) + '\n')
    convs, lines, starts, matinees, triggers = census.load([path])
    out = census.classify(convs, lines, starts, 'LE3')
    census.triggers_near(out, starts, triggers)
    by = {c['key']: c for c in out.values()}

    plain = by['tst_plain_d']
    check(plain['kind'] == 'stage' and plain['verdict'] == 'world' and plain['sequel'] == 'world', f'plain: {plain["kind"]} {plain["verdict"]}')
    check('wheel' in plain['hold'] and 'trigger' in plain['hold'], f'plain holds {plain["hold"]}')
    check(not set(plain['hold']) & {'seat', 'ride', 'black', 'pace'}, 'plain: nothing imperative')
    framed = by['tst_framed_m']
    check(framed['kind'] == 'framed' and framed['verdict'] == 'screen' and framed['sequel'] == 'world', f'framed: {framed["kind"]} {framed["verdict"]} {framed["sequel"]}')
    walk = by['tst_walk_m']
    check('pace' in walk['hold'] and 'far' in walk['hold'] and walk['facts'].get('shepWalked'), f'walk: {walk["hold"]} {walk["facts"]}')
    check(walk['verdict'] == 'screen', 'ME1 sends a scene that walks Shepard to the screen')
    check(abs(walk['shepWalkM'] - 6.0) < 1e-6, f'walk: {walk.get("shepWalkM")}')
    seat = by['tst_seat_m']
    check({'seat', 'ride', 'black', 'pace'} <= set(seat['hold']) and 'far' not in seat['hold'], f'seat holds {seat["hold"]}')
    check(seat['kind'] == 'walks' and not seat['facts'].get('shepWalked'), f'seat: {seat["kind"]} {seat["facts"]}')
    call = by['tst_call_v']
    check(call['kind'] == 'remote', f'call: {call["kind"]}')
    check(by['tst_barks_a']['kind'] == 'ambient', 'ambient')
    rows = census.summary(out, matinees, 'LE3')
    check(any(r.startswith('moments') and ': 1;' in r for r in rows), f'moments: {[r for r in rows if r.startswith("moments")]}')
    check(any('ambient' in r and '1 ambient' in r for r in rows), 'the summary counts the ambient')

print('sequel scene census tests:', 'ok' if not failures else f'{len(failures)} FAILED')
sys.exit(1 if failures else 0)

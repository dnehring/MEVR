# SPDX-License-Identifier: MIT
"""Tests for tools/sequel-conversation-census.py (ME1's kinds and verdicts on the sequels' scans, the audit's flags; research/96),
over synthetic scan records (no game data). Run: python -I tests/SequelConversationCensusTests.py (ctest
mevr-sequel-conversation-census)."""
import importlib.util
import json
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('census', os.path.join(HERE, '..', 'tools', 'sequel-conversation-census.py'))
census = importlib.util.module_from_spec(spec)
spec.loader.exec_module(census)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def conversation(name, package, entries=2, ambient=False, wheel=True):
    nodes = [{'ambient': ambient, 'replies': [0]} for _ in range(entries)]
    return {'kind': 'conversation', 'name': f'{name}_D.{name}_dlg', 'package': package + '_LOC_INT', 'starting': [0],
            'nodes': nodes, 'replyNodes': [{'type': 'REPLY_STANDARD' if wheel else 'REPLY_AUTOCONTINUE', 'entries': [1]}],
            'entries': entries, 'replies': 1, 'matineeSequence': {'path': f'{name}_D.Node_Data_Sequence'}}


def line(name, package, node, groups):
    return {'kind': 'cinematic', 'path': f'{name}_D.Node_Data_Sequence.BioSeqEvt_ConvNode_{node}', 'package': package + '_LOC_INT',
            'props': {'m_nNodeID': node}, 'matinees': [{'groups': groups}]}


def start(name, package, owner, stage=None, engage=None, event='SeqEvent_Used', originator='SFXPointOfInterest_1'):
    via = {'eventClass': event, 'originator': originator, 'originatorAt': engage} if engage else {'eventClass': 'SeqEvent_RemoteEvent'}
    return {'kind': 'start', 'conv': f'{name}_D.{name}_dlg', 'package': package, 'ownerAt': owner, 'stage': 'BioStage_0' if stage else None,
            'stageAt': stage, 'stageType': 'biostage.ST_Test' if stage else None, 'via': via}


TALK = {'class': 'InterpGroup', 'name': 'Conversation', 'tracks': ['BioEvtSysTrackVOElements'], 'actors': ['Player', 'Owner']}
records = [
    # A plain stage, the player at the owner (Used on its point of interest 1 m away): stage, world, nothing flagged.
    conversation('tst_plain_d', 'BioD_Tst_100'), line('tst_plain_d', 'BioD_Tst_100', 1, [TALK]),
    start('tst_plain_d', 'BioD_Tst_100', [100, 0, 0], stage=[50, 0, 0], engage=[0, 0, 0]),
    # The Miranda shape: the scene's own door opens in its first line, Shepard walks west by a gesture, someone else walks too.
    conversation('tst_door_d', 'BioD_Tst_100'),
    line('tst_door_d', 'BioD_Tst_100', 1, [TALK, {'class': 'InterpGroup', 'name': 'Copied', 'tracks': ['BioEvtSysTrackGesture'],
                                                   'walkGestures': [{'actor': 'Player', 'anims': ['DL_WanderWest']},
                                                                    {'actor': 'hench_test', 'anims': ['DL_WanderEast']}]},
                                          {'class': 'InterpGroup', 'name': 'door', 'tracks': ['InterpTrackMove'],
                                           'moves': [{'netUnits': 58.0}]}]),
    start('tst_door_d', 'BioD_Tst_100', [1000, 0, 0], stage=[1000, 50, 0]),
    # A scene the player starts by opening a door, its owner 12 m beyond it: doorStart and beyondLeash.
    conversation('tst_opens_d', 'BioD_Tst_100'), line('tst_opens_d', 'BioD_Tst_100', 1, [TALK]),
    start('tst_opens_d', 'BioD_Tst_100', [1200, 0, 0], engage=[0, 0, 0], event='SFXSeqEvt_SFXDoorInteraction', originator='SFXDoor_1'),
    # A placed door half way between the engage point and the owner (6 m): doorBetween.
    conversation('tst_behind_d', 'BioD_Tst_100'), line('tst_behind_d', 'BioD_Tst_100', 1, [TALK]),
    start('tst_behind_d', 'BioD_Tst_100', [600, 0, 0], engage=[0, 0, 0], event='SeqEvent_Touch', originator='BioTriggerVolume_1'),
    # Framed: a director on every line, and Shepard seated (the hands census below).
    conversation('tst_framed_d', 'BioD_Tst_100'),
    line('tst_framed_d', 'BioD_Tst_100', 1, [TALK, {'class': 'InterpGroupDirector', 'name': None, 'tracks': ['InterpTrackDirector']}]),
    # Barks only: ambient.
    conversation('tst_bark_a', 'BioD_Tst_100', ambient=True, wheel=False),
    # A level cutscene that moves Shepard's stand-in 3 m, and one that only shows him.
    {'kind': 'matinee', 'path': 'TheWorld.PersistentLevel.Main_Sequence.ANIMCUTSCENE_Test.SeqAct_Interp_0', 'package': 'BioD_Tst_200',
     'groups': [{'class': 'InterpGroup', 'name': 'PC_', 'tracks': ['InterpTrackMove'], 'moves': [{'netUnits': 300.0}]}]},
    {'kind': 'matinee', 'path': 'TheWorld.PersistentLevel.Main_Sequence.SeqAct_Interp_1', 'package': 'BioD_Tst_200',
     'groups': [{'class': 'InterpGroup', 'name': 'HMF_PC_Shepard', 'tracks': ['InterpTrackAnimControl']}]},
]
hands = [
    {'kind': 'scene', 'inConversation': True, 'path': 'tst_framed_d_D.Node_Data_Sequence.SeqAct_Interp_0',
     'groups': [{'name': 'Conversation', 'tracks': [{'actor': 'Player', 'gestures': [{'nmPoseSet': 'HMM_WI_Sitting', 'nmPoseAnim': 'WI_SittingIdle'}]}]}]},
    # Standing up out of a seat is no seat.
    {'kind': 'scene', 'inConversation': True, 'path': 'tst_plain_d_D.Node_Data_Sequence.SeqAct_Interp_0',
     'groups': [{'name': 'Conversation', 'tracks': [{'actor': 'Owner', 'gestures': [{'nmTransitionSet': 'HMM_WI_Sitting', 'nmTransitionAnim': 'WI_SittingExit'}]}]}]},
]
doors = "# 1 x, first BioD_Tst_100.pcc:TheWorld.PersistentLevel.SFXDoor_7\nSFXDoor_7\n  Location = {X=300, Y=10, Z=0}\n"

tmp = tempfile.mkdtemp(prefix='mevr-census-')
try:
    scan = os.path.join(tmp, 'scan.jsonl')
    with open(scan, 'w', encoding='utf-8') as fh:
        fh.write('\n'.join(json.dumps(r) for r in records) + '\n')
    hands_path = os.path.join(tmp, 'hands.jsonl')
    with open(hands_path, 'w', encoding='utf-8') as fh:
        fh.write('\n'.join(json.dumps(r) for r in hands) + '\n')
    doors_path = os.path.join(tmp, 'doors.txt')
    with open(doors_path, 'w', encoding='utf-8') as fh:
        fh.write(doors)
    out = os.path.join(tmp, 'census.json')
    census.MOMENTS.clear()
    code = census.main(['--game', 'LE2', scan, '--hands', hands_path, '--doors', doors_path, '--json', out])
    check(code == 0, 'the census runs')
    rows = json.load(open(out, encoding='utf-8'))
    check(rows['tst_plain_d']['kind'] == 'stage' and rows['tst_plain_d']['verdict'] == 'world', 'a plain stage is stage / world')
    check(not any(rows['tst_plain_d'][f] for f in ('sceneDoor', 'doorStart', 'doorBetween', 'beyondLeash', 'seatedOther')),
          'nothing flagged in a plain stage (standing up is no seat)')
    d = rows['tst_door_d']
    check(d['kind'] == 'walks' and d['verdict'] == 'screen', "the Miranda shape: walks, and ME1's verdict screen (the game walks Shepard)")
    check(d['sceneDoor'] == 1 and d['shepardGesture'] == 1 and d['otherGesture'] == 1, 'its door, his gesture walk and the other walker')
    check(d['today'] == 'world', 'held in the world today (no presence or acted-on table names it)')
    check(rows['tst_opens_d']['doorStart'] and rows['tst_opens_d']['beyondLeash'], 'a scene opened by a door, 12 m beyond it')
    check(rows['tst_behind_d']['doorBetween'] and not rows['tst_behind_d']['doorStart'], 'a placed door between engage and owner')
    check(rows['tst_framed_d']['kind'] == 'framed' and rows['tst_framed_d']['seatedShepard'], 'framed, Shepard seated')
    check(rows['tst_bark_a']['kind'] == 'ambient' and rows['tst_bark_a']['verdict'] == '-', 'barks are ambient')
    check(census.MOMENTS["a move track on it"] == 1 and census.MOMENTS['moving him 1.5 m or more'] == 1 and
          census.MOMENTS["a group of Shepard's"] == 2, 'level cutscenes that move Shepard')
    check(census.key('procer_vixen_intro_d_D.procer_vixen_intro_d_dlg') == 'procer_vixen_intro_d', 'the conversation key')
    check(census.seq_key('procer_vixen_intro_d_D.Node_Data_Sequence.SeqAct_Interp_0') == 'procer_vixen_intro_d', "a line's key")
finally:
    shutil.rmtree(tmp, ignore_errors=True)

print(f'{len(failures)} failure(s)' if failures else 'all census checks passed')
sys.exit(1 if failures else 0)

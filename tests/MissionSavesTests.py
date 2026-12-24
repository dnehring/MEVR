# SPDX-License-Identifier: MIT
"""tools/mission-saves.py over a small invented mission: its checkpoints, plot, streaming states, the save and the verdicts."""
import importlib.util
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    loaded = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(loaded)
    return loaded


ms = module('mission_saves', ROOT / 'tools' / 'mission-saves.py')
le3_tests = module('le3_save_tests', ROOT / 'tests' / 'Le3SaveTests.py')


def op(cls, path='Main_Sequence.x', parent=None, out=(), **more):
    row = dict({'class': cls, 'path': path, 'props': more.pop('props', {})}, out=[['Out', n, 0] for n in out], **more)
    if parent is not None:
        row['parent'] = parent
    return row


def transition(number, **more):
    return op('BioSeqAct_PMExecuteTransition', props={'m_nIndex': number}, **more)


def volume(name, lo, hi, states):
    return {'class': 'BioTriggerStream', 'name': name, 'box': [lo, hi], 'at': lo,
            'states': [dict(state=s, visible=v, load=l) for s, v, l in states]}


def set_bool(flag, value=True, **more):
    return dict(type='BioStateEventElementBool', data=dict(GlobalBool=flag, NewState=value, **more))


def mission():
    first = dict(package='BioD_Tst001_100Yard', actors=[
        dict({'class': 'BioTriggerVolume', 'name': 'Gate'}, box=[[0, 0, 0], [200, 200, 400]]),
        volume('Stream_0', [-5000, -5000, -5000], [5000, 5000, 5000], [
            ('None', ['BioD_Tst001_100Yard'], ['BioD_Tst001_200Hall']),
            ('stream_hall', ['BioD_Tst001_100Yard', 'BioD_Tst001_200Hall'], [])]),
        {'class': 'SFXVehicle_MountedGun_Content', 'name': 'Gun_0', 'at': [1, 2, 3], 'yaw': 90.0}], ops=[
        op('SeqEvent_Touch', origin='Gate', out=[1]),
        transition(50, out=[2]),
        op('SequenceReference', props={'m_aObjComment': 'Yard cleared'}, out=[5], vars={'Saved': [4]}),
        op('SFXSeqAct_SaveGame', parent=2),
        op('SFXSeqVar_SavedBool', guid='00112233-4455-6677-8899-aabbccddeeff'),
        transition(51),
        op('SeqEvent_SequenceActivated', parent=2, out=[3])])
    second = dict(package='BioD_Tst001_200Hall', actors=[
        dict({'class': 'TargetPoint', 'name': 'Drop'}, at=[1000, 0, 0], yaw=180.0),
        dict({'class': 'TargetPoint', 'name': 'MechSpot'}, at=[1500, 0, 0], yaw=0.0)], ops=[
        op('SeqEvent_RemoteEvent', props={'EventName': 'Go'}, out=[1]),
        op('SeqAct_Teleport', out=[2], vars={'Target': [3], 'Destination': [4]}),
        op('SFXSeqAct_SaveGame'),
        op('SeqVar_Player'),
        op('SeqVar_Object', props={'ObjValue': 'PersistentLevel.Drop'}),
        op('SeqAct_ActivateRemoteEvent', props={'EventName': 'go'}),
        op('BioSeqAct_SetStreamingState', out=[5], vars={'State Name': [7], 'New Value': [8]}),
        op('SeqVar_Name', props={'NameValue': 'stream_hall'}),
        op('SeqVar_Bool', props={'bValue': 1}),
        op('SFXSeqAct_AIFactory2', makes=['SFXPawn_AtlasUnmanned'], vars={'Spawn Points': [10]}),
        op('SeqVar_Object', props={'ObjValue': 'PersistentLevel.MechSpot'})])
    lent = dict(package='BioD_Oth001_100Elsewhere', actors=[], ops=[transition(90), op('SFXSeqAct_SaveGame')])
    events = {50: [set_bool(700)], 51: [set_bool(701, ParentIndex=702, ParentTypeOr=True)], 90: [set_bool(999)]}
    nodes = [dict(package='BioD_Tst001_100Yard', at=[110, 90, 40]), dict(package='BioD_Tst001_200Hall', at=[1010, 0, 40])]
    return ms.Mission('BioP_Tst001', [first, second, lent], events, nodes)


class Checkpoints(unittest.TestCase):
    def setUp(self):
        self.mission = mission()
        self.yard, self.hall = self.mission.checkpoints()

    def test_found_in_the_missions_order_without_lent_packages(self):
        self.assertEqual([c['package'] for c in (self.yard, self.hall)], ['BioD_Tst001_100Yard', 'BioD_Tst001_200Hall'])
        self.assertEqual((self.yard['label'], self.yard['guid']), ('Yard cleared', '00112233-4455-6677-8899-aabbccddeeff'))
        self.assertIsNone(self.hall['guid'])

    def test_place_is_the_touched_volume_or_the_teleport_on_the_floor(self):
        yard, hall = self.mission.candidate(self.yard), self.mission.candidate(self.hall)
        self.assertEqual((yard['at'], hall['at'], hall['yaw']), ([110, 90, 40], [1010, 0, 40], 180.0))
        self.assertEqual(yard['doubts'], [])
        self.assertIn('no saved bool: only its plot says where it is', hall['doubts'])
        self.assertEqual(self.mission.candidate(self.hall, [7, 8, 9, 45])['at'], [7, 8, 9])

    def test_plot_stops_at_the_checkpoint(self):
        flags, applied = self.mission.plot(self.yard)
        self.assertEqual((flags, applied), ({700: True, 701: False, 702: False}, [50]))
        self.assertEqual(self.mission.plot(self.hall)[0], {700: True, 701: True, 702: True})

    def test_streaming_follows_the_linked_variables(self):
        self.assertEqual(self.mission.states(self.yard), {'stream_hall': False})
        self.assertEqual(self.mission.states(self.hall), {'stream_hall': True})
        yard = self.mission.candidate(self.yard)
        self.assertEqual((yard['visible'], yard['loaded']), (['BioD_Tst001_100Yard'], ['BioD_Tst001_200Hall']))

    def test_a_hidden_package_is_shown_by_its_own_state(self):
        states = {'stream_hall': False}
        self.assertEqual(self.mission.show('BioD_Tst001_200Hall', [0, 0, 0], states), 'stream_hall')
        self.assertTrue(states['stream_hall'])
        self.assertIsNone(self.mission.show('BioD_Tst001_300None', [0, 0, 0], states))

    def test_a_package_that_switched_itself_off_stays_off(self):
        own, switches = ('BioD_Tst001_200Hall', 99), [('stream_hall', True)]
        self.mission.ops[own] = {'class': ms.STATES[0], 'path': ''}
        with mock.patch.object(self.mission, 'ran', lambda c, classes: [own]), mock.patch.object(self.mission, 'switch', lambda key: switches[-1]):
            self.assertFalse(self.mission.left(self.hall))
            switches.append(('stream_hall', False))
            hall = self.mission.candidate(self.hall, [0, 0, 0, 0])
            self.assertEqual((hall['handed'], hall['states']['stream_hall'], self.mission.left(self.yard)), (True, False, False))

    def test_start_of_a_package(self):
        spot = self.mission.spot('biod_tst001_200hall')
        self.assertEqual((spot['number'], spot['package']), (1200, 'BioD_Tst001_200Hall'))
        self.assertEqual(self.mission.plot(spot)[0], {700: True, 701: True, 702: True})
        self.assertRaises(ms.MissionError, self.mission.spot, 'BioD_Nowhere')

    def test_special_places(self):
        self.assertEqual([(s['kind'], s['at']) for s in self.mission.special()], [('gun', [1, 2, 3]), ('atlas', [1500, 0, 0])])

    def test_jumps_are_the_named_console_events(self):
        yard = dict(package='BioD_Tst001_100Yard', actors=[], ops=[
            op('SeqEvent_Console', props={'ConsoleEventName': 'yard2', 'EventDesc': 'the far gate'}), op('SeqEvent_Console'), op('SeqEvent_Touch')])
        self.assertEqual(ms.Mission('BioP_Tst001', [yard], {}, []).jumps(), [dict(name='yard2', package='BioD_Tst001_100Yard', what='the far gate')])


class Saves(unittest.TestCase):
    def test_compose_and_encode(self):
        le3 = ms.codec()
        base = le3.Save(le3_tests.fixture()[0])
        base.data['player']['class_name'] = 'SFXPawn_PlayerTestNonCombat'
        made = mission()
        checkpoint = made.checkpoints()[0]
        before = json.dumps(base.data, default=repr)
        data = ms.compose(base.data, made, checkpoint, made.candidate(checkpoint), ('liara',))
        self.assertEqual(json.dumps(base.data, default=repr), before)
        read = le3.Save(ms.encode(le3, base, data)).data
        self.assertEqual(read['base_level_name'], 'BioP_Tst001')
        self.assertEqual(read['location'], dict(x=110.0, y=90.0, z=40.0))
        self.assertEqual([(k['guid'], k['value']) for k in read['kismet_records']], [(checkpoint['guid'], True)])
        self.assertEqual([(v['name'], v['should_be_visible']) for v in read['levels']], [('BioD_Tst001_100Yard', True), ('BioD_Tst001_200Hall', False)])
        self.assertEqual(read['player']['class_name'], 'SFXPawn_PlayerTest')
        bits = read['plot']['booleans']
        self.assertEqual([bits[n] for n in (700, 701, 702, ms.PARTY['liara'], ms.PARTY['garrus'], ms.DEBUG_START, ms.CHAPTER_SAVE)],
                         [True, False, False, True, False, True, False])

    def test_write_keeps_a_manifest_and_never_touches_the_base(self):
        with tempfile.TemporaryDirectory(prefix=f'mevr-mission-{os.getpid()}-') as folder:
            base = Path(folder) / 'base.pcsav'
            base.write_bytes(le3_tests.fixture()[0])
            raw = base.read_bytes()
            with mock.patch.object(ms, 'DATA', Path(folder)), mock.patch.object(ms, 'load_mission', lambda name: mission()):
                self.assertEqual(ms.main(['write', 'BioP_Tst001', '--base', str(base)]), 0)
                self.assertEqual(ms.main(['write', 'BioP_Tst001', '--base', str(base), '--squad', 'nobody']), 2)
                rows = json.loads((Path(folder) / 'saves' / 'biop_tst001' / 'manifest.json').read_text())['saves']
                evidence = Path(folder) / 'evidence.json'
                evidence.write_text(json.dumps(dict(map='BioP_Tst001', sha256=rows[0]['sha256'], at='now', state=STATE)))
                self.assertEqual(ms.main(['judge', str(evidence)]), 0)
                self.assertEqual(ms.main(['dictionary']), 0)
            self.assertEqual([r['number'] for r in rows], [1, 2])
            self.assertEqual(base.read_bytes(), raw)


STATE = ('mevr state: world World BioP_Tst001.TheWorld; pawn SFXPawn_PlayerVanguard BioP_Tst001.TheWorld.PersistentLevel.P_0 '
         'at (110, 90, 40); game mode 0; worldId 0x1; pawnId 0x2')


class Verdicts(unittest.TestCase):
    ROW = dict(at=[110, 90, 40], package='BioD_Tst001_100Yard')

    def verdict(self, **evidence):
        return ms.judge_load(self.ROW, dict(dict(map='BioP_Tst001', state=STATE), **evidence))[0]

    def test_an_old_scanners_empty_file_is_no_scan(self):
        with tempfile.TemporaryDirectory(prefix=f'mevr-mission-{os.getpid()}-') as folder:
            path = Path(folder) / 'x.jsonl'
            graph, plot = ['--mission-graph', 'BioP_Tst001'], ['--plot-events']
            self.assertTrue(ms.scanned(path, graph))
            path.write_text('', encoding='utf-8')
            self.assertTrue(ms.scanned(path, graph) and ms.scanned(path, plot))
            path.write_text(json.dumps(dict(kind='package')) + '\n' + json.dumps(dict(kind='summary', packages=1)) + '\n', encoding='utf-8')
            self.assertIsNone(ms.scanned(path, graph))

    def test_verdicts(self):
        self.assertEqual(self.verdict(chunks='BioD_Tst001_100Yard loaded=1 visible=1'), 'ok')
        self.assertEqual(self.verdict(chunks='BioD_Tst001_100Yard loaded=1 visible=0'), 'off')
        handed = dict(self.ROW, handed=True, visible=['BioD_Tst001_200Hall'])
        for on, verdict in ((1, 'ok'), (0, 'off')):
            chunks = f'BioD_Tst001_100Yard loaded=0 visible=0\nBioD_Tst001_200Hall loaded=1 visible={on}'
            self.assertEqual(ms.judge_load(handed, dict(map='BioP_Tst001', state=STATE, chunks=chunks))[0], verdict)
        self.assertEqual(self.verdict(state=STATE.replace('110, 90', '9110, 90')), 'off')
        self.assertEqual(self.verdict(state=STATE.replace('PlayerVanguard ', 'PlayerVanguardNonCombat ')), 'off')
        self.assertEqual(self.verdict(state=STATE.replace('World BioP_Tst001', 'World BioP_Other')), 'wrong world')
        self.assertEqual(self.verdict(state=''), 'no answer')
        self.assertEqual(self.verdict(loadError='timed out'), 'no load')


if __name__ == '__main__':
    unittest.main()

# SPDX-License-Identifier: MIT
"""Synthetic stance geometry. Run with python -I tests/SceneGazeTests.py."""
import copy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import scene_gaze as gaze


def stance():
    person = dict(name='Guest', id='Guest_2', at=[0, 0, 0], head=[0, 0, 75], yaw=0,
                  walks=True, inSight=True, role='speaker',
                  gameLook=dict(target='you', aim=[100, 0, 75], rank=5),
                  face=dict(yaw=0, pitch=-15, toYouDeg=60, axesToAimDeg=[15, 90, 105]))
    return dict(game='LE2', number=1, conversation='example', entry=3, tag='opening', seconds=2,
                player=dict(eyes=[100, 0, 175], eyesDrawn=True), people=[person])


class SceneGazeTests(unittest.TestCase):
    def test_distinguishes_chain_and_face(self):
        row, = gaze.diagnose([stance()])['samples']
        self.assertEqual(row['faceToEyes'], 60)
        self.assertEqual(row['aimToEyes'], 45)
        self.assertEqual(row['faceMinusAimPitch'], -15)
        self.assertEqual(row['aimMinusEyesPitch'], -45)
        self.assertEqual(row['yawOnlyFloor'], 60)
        self.assertEqual(row['recordedAxesToAim'][0], row['faceToAim'])
        self.assertFalse(row['settled'])

    def test_aim_offset_can_coexist_with_correct_face(self):
        data = gaze.geometry([0, 0, 0], dict(yaw=0, pitch=0), [1, 0, 0], [1, 0, 1])
        self.assertEqual(data['faceToEyes'], 0)
        self.assertEqual(data['faceToAim'], 45)
        self.assertEqual(data['aimToEyes'], 45)

    def test_wrap_pole_and_missing_aim(self):
        origin = [0, 0, 0]
        data = gaze.geometry(origin, dict(yaw=-179, pitch=0), [-1, 0, 0], origin)
        self.assertEqual(data['faceMinusEyesYaw'], 1)
        self.assertIsNone(data['faceToAim'])
        data = gaze.geometry(origin, dict(yaw=37, pitch=40), [0, 0, 1], None)
        self.assertIsNone(data['faceMinusEyesYaw'])
        self.assertEqual(data['faceToEyes'], 50)
        self.assertIsNone(data['aimToEyes'])
        self.assertIsNone(gaze.geometry(origin, {}, origin, None))

    def test_off_axis_held_speaker_and_directed_address(self):
        st = stance()
        p = st['people'][0]
        p.update(walks=False, yaw=120)
        self.assertEqual(gaze.diagnose([st])['skipped'], {'notOwed': 1})
        p['yaw'] = 20
        self.assertTrue(gaze.diagnose([st])['samples'][0]['holdsPose'])
        p['addressesAnother'] = True
        self.assertFalse(gaze.diagnose([st])['samples'])

    def test_coverage_and_unknown_axis(self):
        st = stance()
        st['player']['eyesDrawn'] = False
        self.assertEqual(gaze.diagnose([st])['skipped'], {'noDrawnEyes': 1})
        st = stance()
        st['people'][0]['face']['toYouDeg'] = 90
        rows = [dict(st, tag='tick', seconds=t) for t in range(3)]
        self.assertEqual(gaze.diagnose(rows)['skipped'], {'unknownAxis': 3})
        st['people'][0]['hidden'] = True
        self.assertEqual(gaze.diagnose([st])['skipped'], {'notVisible': 1})

    def test_take_boundaries_and_cut(self):
        first = dict(stance(), cut=0)
        with self.assertRaises(ValueError):
            gaze.diagnose([first, copy.deepcopy(first)])
        with self.assertRaises(ValueError):
            gaze.diagnose([first, dict(first, tag='tick', game='LE1')])
        after = dict(first, cut=1, tag='tick', seconds=4)
        result = gaze.diagnose([first, after, dict(after, seconds=6), dict(after, tag='end', seconds=7)])
        self.assertEqual(result['skipped'], {'transition': 2})
        self.assertEqual([row['settled'] for row in result['samples']], [False, True])


def trail(mode):
    actor = dict(tag='Guest', id=1, at=[0, 0, 0], yaw=30, worldHead=[0, 0, 75],
                 faceForward=[1, 0, 0], aim=[0, 100, 75], lookRank=9)
    frames = [dict(entry=3, ms=t, held=mode == 'world', people=[copy.deepcopy(actor)])
              for t in (0, 120, 240, 360)]
    return dict(game='LE3', scenes=[dict(conversation='example')], observation=dict(mode=mode, frames=frames))


class ObserverGazeTests(unittest.TestCase):
    def test_missing_target_can_retain_an_aim(self):
        cinema, world = trail('cinema'), trail('world')
        frames = world['observation']['frames']
        for frame, target in zip(frames, (0, -1, -1, 0)):
            frame['people'][0]['look'] = target
        def gaps():
            return gaze.compare(cinema, world)['entries'][0]['actors']['guest']['targetGaps']
        self.assertEqual(gaps(), [dict(lastPresentMs=0, firstMissingMs=120, lastMissingMs=240,
                                       returnedMs=360, ranks=[9], aimSamples=2, samples=2)])
        frames[3]['people'][0]['look'] = 2
        self.assertEqual(gaps(), [])
        frames[3]['people'][0]['look'] = 0
        frames[1]['people'][0]['hidden'] = True
        self.assertEqual(gaps(), [])

    def test_transfer_uses_world_root_and_eye_ray(self):
        cinema, world = trail('cinema'), trail('world')
        for frame in world['observation']['frames']:
            frame['people'][0]['yaw'] = 120
            frame['eyes'] = [0, 100, 75]
        frames = world['observation']['frames']
        frames[0]['eyes'] = None
        frames[1]['eyes'] = [100, 0, 75]
        actor = gaze.compare(cinema, world)['entries'][0]['actors']['guest']
        self.assertEqual(actor['eyeComparisons'], 3)
        self.assertIsNone(actor['gaze'][0]['transfer'])
        self.assertEqual(actor['gaze'][1]['transfer']['gainDeg'], 90)
        self.assertEqual(actor['medianGainDeg'], -90)
        chart = gaze.review(gaze.compare(cinema, world))
        self.assertEqual(chart.count('<circle '), 9)
        self.assertIn('-90.0°', chart)

    def test_paired_directions_and_previous_eyes(self):
        cinema, world = trail('cinema'), trail('world')
        frames = world['observation']['frames']
        frames[0]['held'] = False
        frames[1]['eyes'] = [0, 100, 75]
        frames[1]['people'][0]['faceForward'] = [0, 2, 0]
        frames[2]['people'][0]['hidden'] = True
        frames[3]['people'][0]['faceForward'] = None
        actor = gaze.compare(cinema, world)['entries'][0]['actors']['guest']
        self.assertEqual(actor['pairedAxes'], 1)
        a, b = actor['gaze']
        self.assertEqual(a['worldEntryMs'], 120)
        self.assertEqual(a['faceDelta'], 90)
        self.assertEqual(a['rootYawDelta'], 0)
        self.assertEqual(a['cinema']['faceToAim'], 90)
        self.assertEqual(a['world']['faceToPriorEyes'], 0)
        self.assertEqual(a['world']['rank'], 9)
        self.assertIsNone(b['faceDelta'])
        self.assertIsNone(b['world']['aimToPriorEyes'])

    def test_old_observations_keep_coverage_unknown(self):
        cinema, world = trail('cinema'), trail('world')
        for f in cinema['observation']['frames']:
            del f['people'][0]['faceForward']
        actor = gaze.compare(cinema, world)['entries'][0]['actors']['guest']
        self.assertEqual(actor['pairedAxes'], 0)
        self.assertIsNone(actor['medianGainDeg'])
        self.assertIn('No paired head axes', gaze.review(gaze.compare(cinema, world)))
        self.assertTrue(all(r['faceDelta'] is None for r in actor['gaze']))
        world['game'] = 'LE1'
        with self.assertRaises(ValueError):
            gaze.compare(cinema, world)


if __name__ == '__main__':
    unittest.main()

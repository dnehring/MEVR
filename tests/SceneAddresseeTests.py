# SPDX-License-Identifier: MIT
from pathlib import Path
import runpy
import unittest

decisions = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tools/scene-addressee.py'))['decisions']


class TestAddressee(unittest.TestCase):
    def rows(self, pairs):
        scene = dict(id='synthetic', owner=dict(id=0, also=3), people=[dict(id=1, speakerIndex=0)],
                     graph=dict(entries=[dict(speaker=s, listener=t) for s, t in pairs]))
        prediction = dict(looks=[dict(id=0, mobility='fixed', owed=True),
                                 dict(id=1, mobility='standing', owed=False)])
        return list(decisions(scene, prediction))

    def test_switch_keeps_mobility(self):
        rows = self.rows([(3, -2), (3, 0), (0, 3), (-2, 0)])
        self.assertEqual([r['action'] for r in rows], ['retain-player', 'review-player-look',
                                                       'retain-other', 'review-authored-facing'])
        self.assertEqual(rows[1]['mobility'], 'fixed')
        self.assertEqual(rows[3]['role'], 'listening-to-player')

    def test_unknown_and_alias(self):
        rows = self.rows([(3, -1), (-1, 3), (0, 7), (7, -2), (None, None), (0, 0)])
        self.assertTrue(all(r['action'] == 'insufficient-evidence' for r in rows))
        self.assertEqual([r['ownerDefaultPossible'] for r in rows], [True, True, False, False, False, False])

    def test_owner_defaults_separate(self):
        rows = self.rows([(-1, 0), (3, 0)])
        self.assertEqual([r['ownerDefaultPossible'] for r in rows], [True, False])
        self.assertEqual(rows[0]['actor'], rows[1]['actor'])


if __name__ == '__main__':
    # Run both static and time-based attention checks in the dialogue test target.
    SceneJudgeTests = runpy.run_path(str(Path(__file__).with_name('SceneJudgeTests.py')))['SceneJudgeTests']
    unittest.main()

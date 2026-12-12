# SPDX-License-Identifier: MIT
"""Synthetic only. Never use a credential or call a model during CTest."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('judge', Path(__file__).resolve().parents[1]/'tools/scene-judge.py')
j = importlib.util.module_from_spec(spec)
spec.loader.exec_module(j)


def record(t, entry=1):
    return dict(seconds=t, entry=entry, player=dict(eyes=[400, 200, 70], yaw=90), unitsPerMeter=100,
                people=[dict(id='private1', name='private2', role='speaker', at=[400, 400, 0],
                             face={'toYouDeg': 8}, gameLook={'target': 'Shepard'}),
                        dict(id='private3', name='Shepard', role='listener', shepard=True, at=[400, 200, 0])])


class SceneJudgeTests(unittest.TestCase):
    def test_no_identifiers_or_answers(self):
        b = j.extract([record(1)])[0]
        self.assertEqual(b['samples'][0][1:4], [2, 0, -.7])
        request = json.loads(j.payload('gpt-6-luna', [b]))
        self.assertFalse(request['store'])
        for word in ('private', 'Shepard', 'aligned', 'expected'):
            self.assertNotIn(word, request['input'])

    def test_split(self):
        missing = record(3)
        missing['people'][1]['hidden'] = True
        beats = j.extract([record(1), record(2), missing, record(4), record(5, 2), record(9, 2)])
        self.assertEqual([len(b['samples']) for b in beats], [2, 1, 1, 1])

    def test_no_inferred_gaze_from_invalid_pose(self):
        r = record(1)
        r['people'][0]['head'] = [400, 400, -80]
        self.assertEqual(j.extract([r]), [])
        rows = [record(t) for t in range(5)]
        for row in rows:
            row['people'][0]['face']['toYouDeg'] = 90
        self.assertEqual(j.extract(rows), [])

    def test_controls_and_conflicts(self):
        beats, labels = j.controls()
        self.assertEqual([j.local(b) for b in beats], list(labels))
        b = beats[labels.index('diverted')]
        vote = dict(label='diverted', first=0, last=3, reason='sustained_offset')
        self.assertEqual(j.reconcile(b, [vote]), 'diverted')
        self.assertEqual(j.reconcile(b, [dict(vote, first=1)]), 'review')
        self.assertEqual(j.reconcile(b, [vote, dict(vote, label='aligned')]), 'review')
        self.assertEqual(j.reconcile(beats[labels.index('unknown')], [vote]), 'review')

    def test_invalid_citations(self):
        beats = j.extract([record(1)])
        row = dict(id=0, first=0, last=0, label='aligned', reason='face_tracks')
        for rows in ([], [dict(row, id=2)], [dict(row, last=1)], [dict(row, first=-1)]):
            with self.assertRaises(ValueError):
                j.validate(rows, beats)

    def test_sustained_window_and_recovery(self):
        b = j.extract([record(t) for t in (0, 1, 3, 6, 7)])[0]
        for sample in b['samples'][1:4]:
            sample[4] = 75
        self.assertEqual(j.decide(b), dict(label='diverted', reason='sustained_offset', first=1, last=3))
        b['samples'][3][0] = 5.99
        self.assertEqual(j.local(b), 'aligned')
        b['samples'][3][0] = 6.01
        self.assertEqual(j.decide(b)['reason'], 'discontinuous')
        b['samples'][3][0] = 6
        b['samples'][1][5] = 9
        self.assertEqual(j.decide(b)['reason'], 'target_change')

    def test_replay_and_tampering(self):
        beats, _ = j.controls()
        with tempfile.TemporaryDirectory() as d:
            empty = j.write_decisions(Path(d), [])
            self.assertEqual(json.loads(empty.read_text())['status'], 'insufficient_evidence')
            first = j.write_decisions(Path(d), beats)
            self.assertEqual(first, j.write_decisions(Path(d), json.loads(json.dumps(beats))))
            first.write_text('corrupt')
            with self.assertRaises(ValueError):
                j.write_decisions(Path(d), beats)

    def test_votes_cannot_change_decision(self):
        beats = j.extract([record(1)])
        offline = j.summarize(beats, [{}])[0]
        challenged = j.summarize(beats, [{'judge': dict(label='protect')}])[0]
        self.assertEqual(challenged['decision'], offline['decision'])
        self.assertEqual(challenged['advisory'], 'review')

    def test_effort_and_budget(self):
        beats, _ = j.controls()
        normal = json.loads(j.payload('gpt-6-luna', beats))
        high = json.loads(j.payload('gpt-6-luna', beats, 'high'))
        self.assertEqual(high['input'], normal['input'])
        self.assertEqual(high['reasoning'], {'effort': 'high'})
        with tempfile.TemporaryDirectory() as d, patch.object(j, 'request') as send:
            with self.assertRaises(SystemExit):
                j.evaluate(beats, 'gpt-6-luna', Path(d), .003, 'high')
            send.assert_not_called()

    def test_offline_file_survives_failed_judge(self):
        with tempfile.TemporaryDirectory() as d, patch.object(j, 'request', side_effect=SystemExit), \
                patch.object(j.sys, 'argv', ['judge', '--out', d, '--model', 'gpt-6-luna', '--budget-usd', '.01']):
            with self.assertRaises(SystemExit):
                j.main()
            result = json.loads(next(Path(d).glob('*.decisions.json')).read_text())
            self.assertEqual(len(result['timeline']), 8)

    def test_offline_budget_and_cache(self):
        b = j.extract([record(1)])
        fake = dict(rows=[dict(id=0, first=0, last=0, label='aligned', reason='face_tracks')],
                    input=500, output=120, model='gpt-6-luna')
        with tempfile.TemporaryDirectory() as d, patch.object(j, 'request', return_value=fake) as send:
            with self.assertRaises(SystemExit):
                j.evaluate(b, 'gpt-6-luna', Path(d), 0)
            send.assert_not_called()
            self.assertGreater(j.evaluate(b, 'gpt-6-luna', Path(d), .02)[1], 0)
            self.assertEqual(j.evaluate(b, 'gpt-6-luna', Path(d), 0)[1], 0)
            with self.assertRaises(SystemExit):
                j.evaluate(b, 'gpt-6.1-terra', Path(d), 0)
            send.assert_called_once()


if __name__ == '__main__':
    unittest.main()

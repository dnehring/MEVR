# SPDX-License-Identifier: MIT
"""Synthetic package graphs and first attempts. Run python -I tests/SceneGoalTests.py."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import scene_goal as goal


START, END = [0, 0, 0], [1000, 0, 0]
NODES = [dict(kind='node', package='Level', path=name, at=at) for name, at in [('A', START), ('B', END)]]
EDGE = {'kind': 'floor', 'from': 'Level:A', 'to': 'Level:B'}
PLAN = dict(cast={'guest': dict(at=START)}, walks={'guest': [dict(kind='walk goal', at=END)]}, environment={})


class Geometry:
    info = {}

    def __init__(self, hit):
        self.hit = hit

    def sweep(self, a, b, extent=(34, 34, 0)):
        if a == b == END and extent[0] >= self.hit:
            return dict(cm=0)


class GoalTests(unittest.TestCase):
    def test_directed_and_two_way(self):
        nav = goal.Nav(NODES + [EDGE])
        self.assertFalse(goal.support(nav, START, END)['earlyRelease'])
        self.assertEqual(goal.support(nav, END, START)['status'], 'disconnected')
        both = goal.Nav(NODES + [dict(EDGE, twoWay=True)])
        self.assertFalse(goal.support(both, END, START)['earlyRelease'])

    def test_radius_rise_absence_and_isolation(self):
        nav = goal.Nav(NODES + [EDGE])
        self.assertEqual(goal.support(nav, START, [1250, 0, 120])['goalAnchors'], 1)
        for p in ([1251, 0, 120], [1250, 0, 121]):
            self.assertTrue(goal.support(nav, START, p)['earlyRelease'])
            self.assertIsNone(goal.support(nav, p, END)['earlyRelease'])
        self.assertEqual(goal.support(goal.Nav(NODES), START, START)['status'], 'disconnected')

    def test_all_anchors_not_only_closest(self):
        extra = dict(kind='node', package='Level', path='C', at=[1100, 0, 0])
        nav = goal.Nav(NODES + [EDGE, extra])
        row = goal.support(nav, START, extra['at'])
        self.assertEqual(row['goalAnchors'], 2)
        self.assertEqual(row['connectedPairs'], 1)
        self.assertEqual(row['floorCm'], 1000)

    def test_endpoint_diagnostic_preserves_baseline(self):
        nav = goal.Nav(NODES + [EDGE])
        for limit, expected in [(20, True), (30, False), (40, False)]:
            row = goal.forecast(nav, PLAN, Geometry(limit))['guest']
            self.assertEqual(row['withEndpoint'], expected)
            self.assertFalse(row['earlyRelease'])
        with self.assertRaises(ValueError):
            goal.forecast(nav, dict(PLAN, environment={'other': 1}), Geometry(20))

    def test_first_attempt_only_and_no_outcome_input(self):
        nav = goal.Nav(NODES + [EDGE])
        predicted = goal.forecast(nav, PLAN)
        events = [dict(kind='walk goal', at=END), dict(kind='arrived'), dict(kind='retry')]
        replay = dict(unmapped=[], actors={'guest': dict(commandReplay=dict(events=events))})
        self.assertTrue(goal.score(predicted, replay)['guest']['correct'])
        events[1]['kind'] = 'retry'
        self.assertFalse(goal.score(predicted, replay)['guest']['correct'])
        self.assertEqual(predicted, goal.forecast(nav, dict(PLAN, **replay)))
        events[1]['kind'] = 'place'
        self.assertIsNone(goal.score(predicted, replay)['guest']['correct'])
        events[1]['kind'] = 'refused'
        events[0]['at'] = START
        self.assertIsNone(goal.score(predicted, replay)['guest']['correct'])

    def test_scan_identity_and_counts(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'nav.jsonl'
            records = [dict(kind='package', package='Level'), *NODES, EDGE,
                       dict(kind='summary', navPoints=2, failed=0)]
            path.write_text('\n'.join(json.dumps(dict(row, game='LE2')) for row in records), encoding='utf8')
            goal.load_graph(path, 'LE2', 'level')
            with self.assertRaises(ValueError):
                goal.load_graph(path, 'LE3', 'Level')
            with self.assertRaises(ValueError):
                goal.load_graph(path, 'LE2', 'elsewhere')
            path.write_text(path.read_text().replace('"navPoints": 2', '"navPoints": 3'))
            with self.assertRaises(ValueError):
                goal.load_graph(path, 'LE2', 'Level')


if __name__ == '__main__':
    unittest.main()

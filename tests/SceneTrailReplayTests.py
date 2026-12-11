# SPDX-License-Identifier: MIT
"""tools/scene-trail-replay.py on made-up trails (ctest mevr-scene-trail-replay). No game data."""
import importlib.util
import math
import os
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_trail_replay', os.path.join(HERE, '..', 'tools', 'scene-trail-replay.py'))
replay = importlib.util.module_from_spec(spec)
spec.loader.exec_module(replay)


def row(t, yaw, px, py, x=0.0, y=0.0):
    return [t, x, y, 0.0, yaw, px, py, 90.0, px, py, 160.0, 1, 1, 0]


def turning(held_world=None):
    """A pawn at the origin turning 4 degrees a step 43 times (the debriefing's runs of 'facing kept') with its body 640 cm
    off: held in the pawn's frame (the old lock), or at one world place (`held_world`, the fixed lock)."""
    rows = []
    for n in range(44):
        yaw = 4.0 * n
        px, py = (640.0, 0.0) if held_world is None else replay.to_local(0.0, 0.0, yaw, *held_world)
        rows.append(row(-30.0 + 0.5 * n, yaw, px, py))
    return rows


class SceneTrailReplayTests(unittest.TestCase):
    def test_arc_as_played_and_the_fix(self):
        runs = replay.replay({'people': [{'name': 'Miranda', 'rows': turning()}]})
        self.assertEqual(len(runs), 1)
        r = runs[0]
        self.assertEqual((r['verdict'], r['turnedDeg'], r['heldCm']), ('arc', 172, 640))
        chord = 2 * 640 * math.sin(math.radians(172) / 2)  # the farthest the swung body got from its start
        self.assertAlmostEqual(r['recorded'], chord, delta=1)
        self.assertEqual(r['before'], r['recorded'])
        self.assertEqual(r['after'], 0)

    def test_fixed_build_reads_held(self):
        runs = replay.replay({'people': [{'name': 'Jacob', 'rows': turning(held_world=(640.0, 0.0))}]})
        self.assertEqual((runs[0]['verdict'], runs[0]['recorded'], runs[0]['after']), ('held', 0, 0))

    def test_follows_the_pawns_moves_not_its_turns(self):
        # A pawn that walks 200 cm without turning: the held body follows (the lock keeps it in the pawn's frame for moves).
        rows = [row(-10 + n, 90.0, 640.0, 0.0, x=20.0 * n) for n in range(11)]
        r = replay.replay({'people': [{'name': 'A', 'rows': rows}]})[0]
        self.assertEqual((r['recorded'], r['before'], r['after'], r['verdict']), (0, 0, 0, 'held'))
        # Something else moved the body (not explained by the turn): 'moved'.
        rows = [row(-10 + n, 0.0, 640.0 + 30.0 * n, 0.0) for n in range(11)]
        self.assertEqual(replay.replay({'people': [{'name': 'B', 'rows': rows}]})[0]['verdict'], 'moved')

    def test_runs_split_by_near_rows_and_missing_values(self):
        rows = turning()[:10] + [row(-20.0, 0.0, 10.0, 0.0), [-19.9, None, None, None, None, None, None]] + turning()[:5]
        runs = replay.replay({'people': [{'name': 'C', 'rows': rows}, {'name': 'near', 'rows': [row(0, 0, 20, 0)] * 5}]})
        self.assertEqual([r['rows'] for r in runs], [10, 5])
        self.assertEqual(replay.replay({'people': [{'name': 'short', 'rows': turning()[:2]}]}), [])


if __name__ == '__main__':
    unittest.main()

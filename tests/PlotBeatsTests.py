# SPDX-License-Identifier: MIT
"""tools/plot_beats.py, the story beats shared by the games' save tools (ctest mevr-plot-beats). No game data."""
import importlib.util
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('mevr_plot_beats', os.path.join(HERE, '..', 'tools', 'plot_beats.py'))
beats = importlib.util.module_from_spec(spec)
sys.modules['mevr_plot_beats'] = beats
spec.loader.exec_module(beats)


class PlotBeatsTests(unittest.TestCase):
    def test_plot_shapes(self):
        # ME1's 32-bit words, ME2's list of bools and ME3's keyed records read as the same plain values.
        words = beats.plot_from_lists([0x80000002, 1], [0, 5], [1.5])
        self.assertEqual((words.booleans, words.bool_count), ({1, 31, 32}, 64))
        bools = beats.plot_from_lists([False, True, False], [4], [])
        self.assertEqual((bools.booleans, bools.integers, bools.bool_count), ({1}, {0: 4}, 3))
        keyed = beats.plot_from_lists([], [{'key': 167, 'value': 11}], [{'key': 3, 'value': 0.5}])
        self.assertEqual((keyed.integers, keyed.floats), ({167: 11}, {3: 0.5}))

    def test_diff_and_rewind(self):
        before = beats.Plot({1, 5}, {167: 11, 4: 1}, {0: 1.0})
        after = beats.Plot({5, 9}, {167: 0, 4: 1}, {0: 2.0})
        spec = beats.diff(before, after, 'LE2', 'John')
        self.assertEqual(spec['booleans'], {'1': True, '9': False})
        self.assertEqual((spec['integers'], spec['afterIntegers']), ({'167': 11}, {'167': 0}))
        self.assertEqual(spec['floats'], {'0': 1.0})
        later = beats.Plot({5, 9, 12}, {167: 0, 4: 2}, {0: 2.0})
        edits = beats.rewind_edits(spec, later, 'LE2')
        self.assertEqual(sorted((e.kind, e.index, e.value) for e in edits),
                         [('bool', 1, True), ('bool', 9, False), ('float', 0, 1.0), ('int', 167, 11)])
        self.assertEqual(beats.rewind_edits(spec, beats.Plot({1, 5}, {167: 11}, {0: 1.0}), 'LE2'), [])  # already so
        with self.assertRaises(beats.BeatError):
            beats.rewind_edits(spec, later, 'LE1')  # another game's
        with self.assertRaises(beats.BeatError):
            beats.rewind_edits({'format': 'x'}, later, 'LE2')
        legacy = {'format': 'mevr-le1-rewind 1', 'booleans': {'40': False}, 'integers': {}, 'floats': {}}
        self.assertEqual([e.line() for e in beats.rewind_edits(legacy, beats.Plot({40}), 'LE1')], ['bool 40 = 0 (was 1)'])

    def test_assignments(self):
        now = beats.Plot({2}, {167: 0}, {})
        edits = beats.assignment_edits(now, bools=['2=0'], ints=['167=11'], floats=['3=0.5'])
        self.assertEqual([(e.kind, e.index, e.value, e.was) for e in edits],
                         [('bool', 2, False, True), ('int', 167, 11, 0), ('float', 3, 0.5, 0.0)])
        for kind, text in (('bool', '2=5'), ('int', '167'), ('int', 'x=1'), ('float', '1=a')):
            with self.assertRaises(beats.BeatError):
                beats.parse_assignment(text, kind)

    def test_names(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, 'db.ron')
            with open(path, 'w', encoding='utf-8') as f:
                f.write('(\n  booleans: {\n    9: "ME2.Test.Bool",\n  },\n  integers: {\n    167: "ME2.Global.Normandy.Debriefing_To_Fire",\n  },\n'
                        '  floats: {\n  },\n)\n')
            names = beats.load_names('LE2', path)
            self.assertEqual(names['integers'][167], 'ME2.Global.Normandy.Debriefing_To_Fire')
            spec = beats.diff(beats.Plot(set(), {167: 11}), beats.Plot({9}, {167: 0}), 'LE2')
            text = beats.describe(spec, names)
            self.assertIn('Debriefing_To_Fire', text)
            self.assertIn('ME2.Test.Bool', text)
            found = beats.read_values(beats.Plot(set(), {167: 11}), names, find='debriefing')
            self.assertEqual(len(found), 1)
            self.assertIn('= 11', found[0])
        self.assertEqual(beats.load_names('LE2', os.path.join(HERE, 'no-such.ron'))['integers'], {})


if __name__ == '__main__':
    unittest.main()

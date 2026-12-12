# SPDX-License-Identifier: MIT
"""tools/scene-scoreboard.py: the board's counts from plays (no records read), the light markers counted by membership."""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(os.path.dirname(HERE), 'tools')


def load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(TOOLS, file))
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


sb = load('scene_scoreboard', 'scene-scoreboard.py')
ABSOLUTE = {'eyes-off-body'}
failures = 0


def check(cond, what):
    global failures
    if not cond:
        failures += 1
        print('FAIL:', what)


# A scene whose last play carries the light, a director's light out of sight: judged for the light, director-lit, not relit.
scenes = {
    'a': [(1.0, {'_light': 0, '_custom': 0})],
    'b': [(1.0, {'relit': 2}), (2.0, {'_light': 0, 'relit': 2})],
    'c': [(1.0, {'_light': 0})],
    'd': [(1.0, {'eyes-off-body': 2})],
    'e': [(1.0, {'in-a-line': 1})],
}
b = sb.board(scenes, ABSOLUTE)
check(b['lightJudged'] == 3, f"lightJudged {b['lightJudged']} (the marker's value 0 must still count)")
check(b['directorLit'] == 1, f"directorLit {b['directorLit']}")
check(b['relit'] == 1, f"relit {b['relit']}")
check(b['judged'] == 5 and b['playable'] == 4, f"judged {b['judged']} playable {b['playable']}")
check(b['clean'] == 3, f"clean {b['clean']} (e has a composition class)")
check(b['unplayable'] == {'eyes-off-body': 1}, f"unplayable {b['unplayable']}")
check(b['composition']['in-a-line'] == 1, f"composition {b['composition']}")

# Count repeated failures once per scene and retain them across successful retries.
history = {'retry': [(1, {'eyes-off-body': 1}), (2, {'eyes-off-body': 2}), (3, {})],
           'clean': [(1, {}), (2, {})], 'once': [(1, {})], 'mixed': [(1, {}), (2, {'in-a-line': 1})],
           'bad': [(1, {'pose-jump': 3}), (2, {'pose-jump': 3})]}
counts = sb.board(history, ABSOLUTE)
check((counts['clean'], counts['repeatedClean'], counts['singleClean'], counts['mixedClean']) == (4, 1, 1, 2),
      'repeat evidence partitions historical clean scenes')
check(counts['mixedBlocking'] == 1 and counts['recurringBlockers'] == {'eyes-off-body': 1, 'pose-jump': 1},
      'a successful retry must not hide recurring blockers')

# Only the last play decides the light.
b = sb.board({'x': [(1.0, {'_light': 0, 'relit': 2}), (2.0, {'_light': 0})]}, ABSOLUTE)
check(b['relit'] == 0 and b['lightJudged'] == 1, f"last play: relit {b['relit']} judged {b['lightJudged']}")

# Records whose people carry `"light": null` (ME1 since 184c3b37: no light environment read) are neither judged for the light nor
# counted custom, and don't crash the board (2026-12-06: AttributeError on None).
class FakeAudit:
    @staticmethod
    def group(records):
        return {('LE1', 1, 'n'): records}

    @staticmethod
    def findings(recs):
        return []


recs = [{'_at': 1.0, 'player': {'eyes': [0, 0, 0]}, 'people': [{'name': 'Opold', 'light': None}]}]
try:
    s = sb.plays_by_scene(recs, FakeAudit)
    check(s['n'] == [(1.0, {})], f"null light: {s['n']} (no _light, no _custom)")
except Exception as e:  # noqa: BLE001
    check(False, f"null light crashed: {e!r}")
recs[0]['people'].append({'name': 'Anoleis', 'light': {'custom': True}})
s = sb.plays_by_scene(recs, FakeAudit)
check(s['n'] == [(1.0, {'_light': 0, '_custom': 0})], f"a read light beside a null one: {s['n']}")

print('scene scoreboard tests:', 'FAILED' if failures else 'ok')
sys.exit(1 if failures else 0)

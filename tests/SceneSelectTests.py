# SPDX-License-Identifier: MIT
"""tools/scene-select.py (research/114 section 9): which first-person scene checks a change calls for, game by game: the judge
alone judged again, a runner a smoke, a set or the scene code the whole set, other mod code a smoke everywhere, words nothing."""
import importlib.util
import json
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_select', os.path.join(HERE, '..', 'tools', 'scene-select.py'))
sel = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sel)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


ALL = ('LE1', 'LE2', 'LE3')
# ---- each path's class
for path, want in (
        ('research/114-scene-sweep.md', ((), 'none')),
        ('docs/systems/conversations-world.md', ((), 'none')),
        ('tests/SceneAuditTests.py', ((), 'none')),
        ('.codex-attachments/x/y.png', ((), 'none')),
        ('tools/scene_audit.py', (ALL, 'judge')),
        ('tools/conversation-stance.py', (ALL, 'judge')),
        ('tools/conversation-audit-set.json', (('LE1',), 'full')),
        ('tools/conversation-audit-set-le3.json', (('LE3',), 'full')),
        ('tools/conversation-audit-baseline-le2.json', ((), 'none')),
        ('tools/conversation-from-save.ps1', (('LE1',), 'smoke')),
        ('tools/le2-halcyon-run/conversation-walk.ps1', (('LE2', 'LE3'), 'smoke')),
        ('tools/le2-halcyon-run/line-pace.ps1', (('LE2', 'LE3'), 'smoke')),
        ('tools/sequel-conversation-audit.ps1', (('LE2', 'LE3'), 'smoke')),
        ('tools/headset-tour.py', ((), 'none')),
        ('src/halcyon/le2/vr_render.cpp', (('LE2',), 'full')),
        ('src/game/ConversationWorld.cpp', (('LE1',), 'full')),
        ('src/game/SequelCircle.inc', (('LE2', 'LE3'), 'full')),
        ('src/game/SequelConversationWorld.cpp', (('LE2', 'LE3'), 'full')),
        ('src/core/vr/ConversationWorld.cpp', (ALL, 'full')),
        ('src/game/BodyFollow.cpp', (ALL, 'full')),
        ('src/engine/BonePose.cpp', (ALL, 'full')),
        ('src/game/Weapon.cpp', (ALL, 'smoke')),
        ('CMakeLists.txt', (ALL, 'smoke')),
        ('src/install/Manifest.cpp', ((), 'none')),
        ('src\\game\\Thespian.cpp', (ALL, 'full'))):
    got = sel.classify(path)
    check(got == want, f'{path}: {got}, wanted {want}')

# ---- a game's checks from its changes
run = {'since': '2026-12-03T10:00:00', 'until': '2026-12-03T10:40:00', 'pace': 'lines 5 s'}
pick = sel.select('LE2', ['tools/scene_audit.py', 'docs/x.md'], run, 'LE2:first_d')
check(pick['what'] == 'judge' and pick['judge'] == run and pick['only'] is None, f'the judge alone: its run judged again: {pick}')
pick = sel.select('LE2', ['tools/scene_audit.py'], None, 'LE2:first_d')
check(pick['what'] == 'full' and any('no run' in w for w, _ in pick['why']), f'no run to judge again: the whole set: {pick}')
pick = sel.select('LE1', ['tools/conversation-from-save.ps1'], run, 'sta20_chorban_dlg')
check(pick['what'] == 'smoke' and pick['only'] == 'sta20_chorban_dlg', f"ME1's runner: a smoke of the first scene: {pick}")
pick = sel.select('LE2', ['tools/conversation-from-save.ps1'], run, 'LE2:first_d')
check(pick['what'] == 'none', f"ME1's runner is not ME2's: {pick}")
pick = sel.select('LE3', ['tools/scene_audit.py', 'tools/le2-halcyon-run/conversation-world.ps1'], run, 'x_d')
check(pick['what'] == 'judge+smoke' and pick['judge'] and pick['only'] == 'x_d', f'the judge and a runner: both: {pick}')
pick = sel.select('LE3', ['tools/conversation-audit-set-le3.json', 'tools/scene_audit.py'], run, 'x_d')
check(pick['what'] == 'full' and pick['judge'] is None and pick['only'] is None, f'the set: the whole set (it judges too): {pick}')
pick = sel.select('LE1', ['src/game/SequelCircle.inc'], run, 'a')
check(pick['what'] == 'none', f"the sequels' scene code is not ME1's: {pick}")
pick = sel.select('LE1', ['research/x.md'], run, 'a', full=True)
check(pick['what'] == 'full', '--full: the whole set whatever changed')
check(sel.select('LE2', [], run, 'a')['what'] == 'none', 'nothing changed: nothing')

# ---- the baseline's run and the set's first scene from the files
folder = tempfile.mkdtemp(prefix='mevr-scene-select-')
try:
    os.makedirs(os.path.join(folder, 'tools'))
    with open(os.path.join(folder, sel.BASELINE['LE2']), 'w', encoding='utf-8') as f:
        json.dump({'written': '2026-12-03T10:40:00', 'since': '2026-12-03T10:00:00', 'pace': 'lines 5 s', 'scenes': {}}, f)
    with open(os.path.join(folder, sel.BASELINE['LE3']), 'w', encoding='utf-8') as f:
        json.dump({'written': '2026-12-01T10:40:00', 'scenes': {}}, f)
    with open(os.path.join(folder, sel.SET['LE2']), 'w', encoding='utf-8') as f:
        json.dump({'scenes': [{'key': 'LE2:tali_d', 'id': 'reintroduction'}, {'key': 'LE2:b'}]}, f)
    check(sel.baseline_run('LE2', folder) == {'since': '2026-12-03T10:00:00', 'until': '2026-12-03T10:40:00', 'pace': 'lines 5 s'},
          "a baseline's own run")
    check(sel.baseline_run('LE3', folder) is None and sel.baseline_run('LE1', folder) is None,
          'a baseline written before its run was kept, or none: no run')
    check(sel.first_scene('LE2', folder) == 'LE2:tali_d#reintroduction', "the set's first scene with its id")
    with open(os.path.join(folder, sel.BASELINE['LE1']), 'w', encoding='utf-8') as f:
        json.dump({'written': '2026-12-04T00:20:00', 'since': '2026-12-03T23:01:31', 'until': '2026-12-03T23:27:24',
                   'pace': 'lines 5 s', 'scenes': {}}, f)
    check(sel.baseline_run('LE1', folder)['until'] == '2026-12-03T23:27:24',
          'a baseline written from an earlier run judged again: its window ends at its until, not when it was written')
finally:
    shutil.rmtree(folder, ignore_errors=True)

print(f"scene select tests: {'ok' if not failures else f'{len(failures)} FAILED'}")
sys.exit(1 if failures else 0)

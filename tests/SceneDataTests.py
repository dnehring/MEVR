# SPDX-License-Identifier: MIT
"""tools/scene_data.py: the scene tools' durable home (paths, the runner's history adopted and kept, a step's made test, the
rebuild's order, a scan written only when the scanner succeeded). No game: a fake game folder and a fake scanner.
Run: python -I tests/SceneDataTests.py (ctest mevr-scene-data)."""
import datetime
import importlib.util
import io
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('mevr_scene_data', os.path.join(HERE, '..', 'tools', 'scene_data.py'))
sd = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sd)

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)


def write(path, text=''):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)


def main():
    root = tempfile.mkdtemp(prefix='mevr-scene-data-')
    old = {k: os.environ.get(k) for k in ('MEVR_SCENE_DATA', 'MEVR_GAME_DIR', 'MEVR_SCANNER')}
    try:
        home = os.path.join(root, 'home')
        os.environ['MEVR_SCENE_DATA'] = home

        # Paths: one folder per game, never under scratch/.
        check(sd.home() == home, 'MEVR_SCENE_DATA overrides the home')
        check(sd.reach('LE2') == os.path.join(home, 'le2', 'reach'), f'reach: {sd.reach("LE2")}')
        check(sd.results('LE3') == os.path.join(home, 'le3', 'reach', 'results.jsonl'), 'results under reach')
        check(sd.doors('LE2') == os.path.join(home, 'le2', 'doors.txt'), 'doors beside the folders')
        check(os.path.isdir(sd.part('LE2', 'ledger', make=True)), 'part(make=True) makes the folder')
        check(open(os.path.join(home, 'README.txt'), encoding='utf-8').read().startswith("The scene tools' data"),
              'the README says what the folder is')
        try:
            sd.part('LE2', 'scratch')
            check(False, 'an unknown part is refused')
        except ValueError:
            pass

        # The runner's history: adopted from the old scratch folder once, never overwritten.
        repo = os.path.join(root, 'repo')
        write(os.path.join(repo, 'scratch', 'scene-reach', 'le2', 'results.jsonl'), '{"key": "a"}\n{"key": "b"}\n')
        write(os.path.join(repo, 'scratch', 'scene-reach', 'le2', 'arrivals-seen.json'), '{}')
        out = io.StringIO()
        copied = sd.adopt_history('LE2', root=repo, say=lambda t: out.write(t + '\n'))
        check(sorted(copied) == ['arrivals-seen.json', 'results.jsonl'], f'both history files adopted: {copied}')
        check(sd.lines(sd.results('LE2')) == 2, 'the runs kept')
        write(os.path.join(repo, 'scratch', 'scene-reach', 'le2', 'results.jsonl'), '{"key": "old"}\n')
        check(sd.adopt_history('LE2', root=repo, say=lambda t: None) == [], 'never overwrites the home\'s history')
        check(sd.lines(sd.results('LE2')) == 2, 'the home\'s runs untouched')

        # A dated copy once a day; the newest 30 kept.
        for d in range(32):
            sd.keep_history('LE2', today=datetime.date(2026, 11, 1) + datetime.timedelta(days=d))
        kept = sorted(f for f in os.listdir(os.path.join(home, 'history')) if f.endswith('results.jsonl'))
        check(len(kept) == 30 and kept[0] == 'le2-2026-11-03-results.jsonl', f'30 dated copies, oldest dropped: {kept[:2]}')
        check(sd.keep_history('LE2', today=datetime.date(2026, 12, 2)) == [], 'the same day twice: no second copy')

        # Made: every output present and not empty.
        check(not sd.made('LE2', 'scans'), 'no scan yet')
        write(os.path.join(sd.scans('LE2'), 'base.jsonl'), '')
        check(not sd.made('LE2', 'scans'), 'an empty scan is not made')
        write(os.path.join(sd.scans('LE2'), 'base.jsonl'), '{}\n')
        check(sd.made('LE2', 'scans'), 'a scan made')
        check(sd.outputs('LE1', 'routes') == [], 'ME1 has no routes step')

        # The rebuild: a fake game and a fake scanner (a batch file that writes its output, or fails for one DLC).
        game = os.path.join(root, 'game')
        for d in ('ME2/BioGame/CookedPCConsole', 'ME2/BioGame/DLC/DLC_A/CookedPCConsole', 'ME2/BioGame/DLC/DLC_B/CookedPCConsole'):
            os.makedirs(os.path.join(game, *d.split('/')))
        os.environ['MEVR_GAME_DIR'] = game
        scanner = os.path.join(root, 'scanner', 'conversation-scan.bat')
        write(scanner, '@echo off\r\necho %1 | findstr /c:"DLC_B" >nul && exit /b 3\r\necho {"from": "%~1"}> "%~2"\r\n')
        os.environ['MEVR_SCANNER'] = scanner
        shutil.rmtree(sd.scans('LE2'))
        lines = []
        check(sd.rebuild(['LE2'], only=('scans',), dry=True, say=lines.append) == 0, 'a dry run succeeds')
        cmds = [t for t in lines if t.strip().startswith('$')]
        check(len(cmds) == 3 and 'DLC_A' in cmds[0] and 'DLC_B' in cmds[1] and 'base.jsonl' in cmds[2],
              f'the DLCs first, the base last (it marks the step made): {cmds}')
        check(not os.path.exists(sd.scans('LE2')) or not os.listdir(sd.scans('LE2')), 'a dry run writes nothing')
        lines = []
        code = sd.rebuild(['LE2'], only=('scans',), say=lines.append)
        check(code == 1, f'a failed scan fails the rebuild: {code}')
        check(os.path.exists(os.path.join(sd.scans('LE2'), 'dlc-DLC_A.jsonl')), 'the good DLC scan kept')
        check(not os.path.exists(os.path.join(sd.scans('LE2'), 'dlc-DLC_B.jsonl')) and
              not os.path.exists(os.path.join(sd.scans('LE2'), 'dlc-DLC_B.jsonl.partial')), 'a failed scan leaves nothing')
        check(not sd.made('LE2', 'scans'), 'the step stays unmade (no base.jsonl)')
        check(any('FAILED' in t for t in lines), 'the failure said')
        # DLC_B now has nothing to record: the real scanner says so and exits 1 on a sequel (ME3's DLC_CON_GUN01): an empty scan
        # for a DLC, not a failure.
        write(scanner, '@echo off\r\necho %1 | findstr /c:"DLC_B" >nul && (echo 16 packages read ^(0 failed^), 0 records -^> %2& exit /b 1)\r\n'
                       'echo {"from": "%~1"}> "%~2"\r\n')
        check(sd.rebuild(['LE2'], only=('scans',), say=lambda t: None) == 0 and sd.made('LE2', 'scans'), 'a second rebuild makes it')
        b = os.path.join(sd.scans('LE2'), 'dlc-DLC_B.jsonl')
        check(os.path.exists(b) and os.path.getsize(b) == 0, 'a scan with nothing to record is an empty file')
        check(os.path.exists(os.path.join(home, 'scanner', 'conversation-scan.bat')), 'the scanner kept in the home')
        lines = []
        sd.rebuild(['LE2'], only=('scans',), say=lines.append)
        check(any('made already' in t for t in lines), 'a made step is skipped without --force')
        check(sd.lines(sd.results('LE2')) == 2, 'a rebuild never touches the runner\'s history')
    finally:
        for k, v in old.items():
            if v is None:
                os.environ.pop(k, None)
            else:
                os.environ[k] = v
        shutil.rmtree(root, ignore_errors=True)

    if failures:
        for f in failures:
            print('FAIL: ' + f)
        print(f'{len(failures)} scene data tests failed')
        return 1
    print('scene data tests passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())

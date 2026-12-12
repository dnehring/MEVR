# SPDX-License-Identifier: MIT
"""The scene tools' data in one durable home, and one command that makes again whatever is missing.

The reach chain (the scans, the doors, the scene ledger, scene-reach's routes and the cutscene census) lived in scratch/ until
2026-12-11, and a drive cleanup took it on 2026-12-05: the sequels' proven pools read 0 for a whole block. The owner (2026-12-11):
build it so it can't be destroyed. So it lives in %LOCALAPPDATA%\\MEVR\\scene-data (beside the stance records and the beta
fixtures; `prune-run-data.py` never touches it), shared by every worktree, with a README.txt that says what it is, and every tool
that reads or writes it asks this module for the path. A guard hook row (`scene-data-delete`, tools/hooks/rules.json) refuses
commands that delete it.

    python -I tools/scene_data.py status  [--games LE1,LE2,LE3]
    python -I tools/scene_data.py rebuild [--games LE1,LE2,LE3] [--only scans,doors,ledger,routes,cutscenes] [--force] [--dry-run]
    python -I tools/scene_data.py path    --game LE2 --part reach       (prints one folder; the PowerShell runners use it)

`rebuild` runs, per game, only the steps whose outputs are missing (`--force` runs them all again), in order:
  scans      conversation-scan's plain scan of the base game and each DLC        scan/base.jsonl, scan/dlc-<DLC>.jsonl
  doors      the doors' class dump (SFXDoor; ME1's BioDoor)                       doors.txt
  ledger     tools/scene-ledger.py run (needs mevr-scene-predict.exe built)        ledger/scenes.jsonl, predictions.jsonl, ...
  routes     tools/scene-reach.py routes (ME2 and ME3)                             reach/routes.jsonl, census-cache.json, nav/
  cutscenes  conversation-scan --hands-census, then tools/cutscene-census.py       cutscene/hands.jsonl, cutscene/cutscenes.jsonl
It also keeps a copy of the scanner it ran (scanner/), so the chain can be made again after a cleanup of the build folder.

The runner's history is not made again by anything: reach/results.jsonl (every scene-reach run: the proven pool) and
reach/arrivals-seen.json. `rebuild` never writes them; the first run copies them in from the old scratch/scene-reach/<game> when
the home has none (and keeps a dated copy of both in history/ once a day).

Everything here is game data (identifiers and places read from the player's own game files): never commit it.
Tests: tests/SceneDataTests.py (ctest mevr-scene-data). MEVR_SCENE_DATA overrides the home (the tests' own folder).
"""
import datetime
import glob
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
GAMES = ('LE1', 'LE2', 'LE3')
PARTS = ('scan', 'ledger', 'reach', 'cutscene')
STEPS = ('scans', 'doors', 'ledger', 'routes', 'cutscenes')
HISTORY = ('results.jsonl', 'arrivals-seen.json')
GAME_DIR = r'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition\Game'
SCANNER_BUILD = os.path.join(ROOT, 'tools', 'conversation-scan', 'bin', 'Release', 'net10.0-windows')
DOOR_CLASS = {'LE1': 'BioDoor', 'LE2': 'SFXDoor', 'LE3': 'SFXDoor'}

README = """The scene tools' data (tools/scene_data.py). DO NOT DELETE.

Shared by every checkout and worktree of the MEVR repository. Everything here except the runner's history can be made again
with one command (an hour or so of reading the game's files):

    python -I tools/scene_data.py rebuild

The runner's history can NOT be made again: <game>\\reach\\results.jsonl (every scene-reach run, the proven pool) and
<game>\\reach\\arrivals-seen.json. A dated copy of both is kept in history\\.

Game data (identifiers and places from the player's own game files): never commit it, never share it.
"""


def home():
    return os.environ.get('MEVR_SCENE_DATA') or os.path.join(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'scene-data')


def ensure_home():
    h = home()
    os.makedirs(h, exist_ok=True)
    readme = os.path.join(h, 'README.txt')
    if not os.path.exists(readme) or open(readme, encoding='utf-8').read() != README:
        with open(readme, 'w', encoding='utf-8', newline='\r\n') as f:
            f.write(README)
    return h


def game_dir(game):
    return os.path.join(home(), game.lower())


def part(game, name, make=False):
    """One of a game's folders: scan, ledger, reach, cutscene."""
    if name not in PARTS:
        raise ValueError(f'part {name}: one of {", ".join(PARTS)}')
    folder = os.path.join(game_dir(game), name)
    if make:
        ensure_home()
        os.makedirs(folder, exist_ok=True)
    return folder


def scans(game):
    return part(game, 'scan')


def doors(game):
    return os.path.join(game_dir(game), 'doors.txt')


def ledger(game):
    return part(game, 'ledger')


def reach(game, make=False):
    return part(game, 'reach', make)


def results(game):
    return os.path.join(reach(game), 'results.jsonl')


def routes(game):
    return os.path.join(reach(game), 'routes.jsonl')


def cutscene(game):
    return part(game, 'cutscene')


def bio_game(game):
    return os.path.join(os.environ.get('MEVR_GAME_DIR', GAME_DIR), 'ME' + game[-1], 'BioGame')


def scanner(arg=None):
    """conversation-scan.exe: --scanner, MEVR_SCANNER, the tree's build, the copy kept in the home."""
    for c in (arg, os.environ.get('MEVR_SCANNER'), os.path.join(SCANNER_BUILD, 'conversation-scan.exe'),
              os.path.join(home(), 'scanner', 'conversation-scan.exe')):
        if c and os.path.exists(c):
            return os.path.abspath(c)
    return None


def keep_scanner(exe):
    """A copy of the scanner's folder in the home (a cleanup of tools/conversation-scan/bin leaves the chain unmakeable)."""
    src = os.path.dirname(exe)
    dst = os.path.join(ensure_home(), 'scanner')
    if os.path.normcase(os.path.abspath(src)) == os.path.normcase(os.path.abspath(dst)):
        return
    os.makedirs(dst, exist_ok=True)
    for f in os.listdir(src):
        p = os.path.join(src, f)
        if os.path.isfile(p):
            q = os.path.join(dst, f)
            if not os.path.exists(q) or os.path.getmtime(q) < os.path.getmtime(p):
                shutil.copy2(p, q)


# ---- The runner's history ---------------------------------------------------------------------------------------------------

def old_reach(game, root=None):
    """The pre-2026-12-11 folder, in this checkout or the main one (a worktree's scratch/ is empty)."""
    base = root or ROOT
    out = [os.path.join(base, 'scratch', 'scene-reach', game.lower())]
    main = os.path.normpath(os.path.join(base, '..', '..', '..'))
    if os.path.basename(os.path.dirname(base)) == 'worktrees':
        out.append(os.path.join(main, 'scratch', 'scene-reach', game.lower()))
    return out


def adopt_history(game, root=None, say=print):
    """Copies the runner's history in from the old scratch folder when the home has none. Never overwrites."""
    copied = []
    for old in old_reach(game, root):
        for f in HISTORY:
            src, dst = os.path.join(old, f), os.path.join(reach(game), f)
            if os.path.exists(src) and not os.path.exists(dst):
                os.makedirs(reach(game), exist_ok=True)
                shutil.copy2(src, dst)
                copied.append(f)
                say(f'{game}: {f} copied in from {old}')
    return copied


def keep_history(game, today=None):
    """A dated copy of the history files once a day (history/<game>-<date>-<file>); the newest 30 per file kept."""
    day = (today or datetime.date.today()).isoformat()
    kept = []
    folder = os.path.join(home(), 'history')
    for f in HISTORY:
        src = os.path.join(reach(game), f)
        if not os.path.exists(src):
            continue
        os.makedirs(folder, exist_ok=True)
        dst = os.path.join(folder, f'{game.lower()}-{day}-{f}')
        if not os.path.exists(dst) or os.path.getsize(dst) != os.path.getsize(src):
            shutil.copy2(src, dst)
            kept.append(dst)
        old = sorted(glob.glob(os.path.join(folder, f'{game.lower()}-*-{f}')))
        for o in old[:-30]:
            os.remove(o)
    return kept


# ---- Status -----------------------------------------------------------------------------------------------------------------

def outputs(game, step):
    """The files a step's output must hold to count as made."""
    if step == 'scans':
        return [os.path.join(scans(game), 'base.jsonl')]
    if step == 'doors':
        return [doors(game)]
    if step == 'ledger':
        return [os.path.join(ledger(game), f) for f in ('scenes.jsonl', 'predictions.jsonl', 'ledger.jsonl')]
    if step == 'routes':
        return [routes(game)] if game != 'LE1' else []
    if step == 'cutscenes':
        return [os.path.join(cutscene(game), f) for f in ('hands.jsonl', 'cutscenes.jsonl')]
    raise ValueError(step)


def made(game, step):
    return all(os.path.exists(p) and os.path.getsize(p) > 0 for p in outputs(game, step))


def lines(path):
    try:
        with open(path, 'rb') as f:
            return sum(1 for _ in f)
    except OSError:
        return None


def status(games, say=print):
    say(f'scene data: {home()}')
    sc = scanner()
    say(f'  scanner: {sc or "NOT FOUND (build tools/conversation-scan: its README)"}')
    missing = 0
    for g in games:
        parts = []
        for step in STEPS:
            if not outputs(g, step):
                continue
            ok = made(g, step)
            missing += not ok
            newest = max((os.path.getmtime(p) for p in outputs(g, step) if os.path.exists(p)), default=None)
            when = time.strftime('%Y-%m-%d', time.localtime(newest)) if newest else ''
            parts.append(f'{step} {"ok " + when if ok else "MISSING"}')
        say(f'  {g}: ' + ', '.join(parts))
        if g != 'LE1':
            r, a = results(g), os.path.join(reach(g), 'arrivals-seen.json')
            say(f'      history: results.jsonl {lines(r) if os.path.exists(r) else "none"} runs, '
                f'arrivals-seen.json {"yes" if os.path.exists(a) else "none"}')
    if missing:
        say(f'  {missing} step(s) missing: python -I tools/scene_data.py rebuild')
    return missing


# ---- Rebuild ----------------------------------------------------------------------------------------------------------------

def run(cmd, say, dry):
    say('  $ ' + subprocess.list2cmdline(cmd))
    if dry:
        return 0
    return subprocess.run(cmd).returncode


def scan_to(exe, src, dst, extra, say, dry):
    """One scanner call into dst.partial, renamed only when it succeeded (a half-written scan never counts as made)."""
    tmp = dst + '.partial'
    cmd = [exe, src, tmp] + extra
    say('  $ ' + subprocess.list2cmdline(cmd))
    if dry:
        return 0
    done = subprocess.run(cmd, stdout=subprocess.PIPE, text=True, errors='replace')
    out = done.stdout or ''
    for t in out.splitlines():
        say(t)
    code = done.returncode
    # The scanner fails a sequel's scan with no records (a whole game with none is broken); one DLC folder with none is real
    # (ME3's DLC_CON_GUN01: 16 packages, 0 records). Only a DLC's, only with no package failed.
    if code == 1 and os.path.basename(dst).startswith('dlc-') and re.search(r'\(0 failed\), 0 records ->', out):
        code = 0
    if code != 0:
        if os.path.exists(tmp):
            os.remove(tmp)
        return code
    if not os.path.exists(tmp):
        # The scanner succeeded with nothing to record and wrote no file (ME3's DLC_CON_GUN01: 0 records): an empty scan.
        open(tmp, 'w').close()
    os.replace(tmp, dst)
    return 0


def step_scans(g, exe, say, dry):
    os.makedirs(scans(g), exist_ok=True)
    bio = bio_game(g)
    jobs = [(os.path.join(bio, 'CookedPCConsole'), os.path.join(scans(g), 'base.jsonl'))]
    for d in sorted(glob.glob(os.path.join(bio, 'DLC', '*', 'CookedPCConsole'))):
        name = os.path.basename(os.path.dirname(d))
        jobs.append((d, os.path.join(scans(g), f'dlc-{name}.jsonl')))
    # base.jsonl marks the step made: write it last
    for src, dst in jobs[1:] + jobs[:1]:
        code = scan_to(exe, src, dst, ['--game', g, '--threads', '6'], say, dry)
        if code:
            return code
    return 0


def step_doors(g, exe, say, dry):
    os.makedirs(game_dir(g), exist_ok=True)
    return scan_to(exe, os.path.join(bio_game(g), 'CookedPCConsole'), doors(g),
                   ['--game', g, '--class-dump', DOOR_CLASS[g]], say, dry)


def step_ledger(g, exe, say, dry):
    return run([sys.executable, '-I', os.path.join(HERE, 'scene-ledger.py'), 'run', '--game', g, '--scans', scans(g),
                '--doors', doors(g), '--out', ledger(g)], say, dry)


def step_routes(g, exe, say, dry):
    if g == 'LE1':
        return 0
    os.makedirs(reach(g), exist_ok=True)
    return run([sys.executable, '-I', os.path.join(HERE, 'scene-reach.py'), 'routes', '--game', g, '--scanner', exe], say, dry)


def step_cutscenes(g, exe, say, dry):
    os.makedirs(cutscene(g), exist_ok=True)
    hands = os.path.join(cutscene(g), 'hands.jsonl')
    if not (os.path.exists(hands) and os.path.getsize(hands) > 0):   # --force moved it aside first
        code = scan_to(exe, bio_game(g), hands, ['--hands-census', '--game', g, '--threads', '6'], say, dry)
        if code:
            return code
    return run([sys.executable, '-I', os.path.join(HERE, 'cutscene-census.py'), 'summarize', hands, '--out', cutscene(g)], say, dry)


STEP_FN = {'scans': step_scans, 'doors': step_doors, 'ledger': step_ledger, 'routes': step_routes, 'cutscenes': step_cutscenes}


def rebuild(games, only=STEPS, force=False, dry=False, say=print):
    ensure_home()
    exe = scanner()
    if exe is None:
        say('conversation-scan.exe not found: build it (tools/conversation-scan/README.md "Build and check") or set MEVR_SCANNER')
        return 2
    if not dry:
        keep_scanner(exe)
    failed = []
    for g in games:
        if g != 'LE1' and not dry:
            adopt_history(g, say=say)
            keep_history(g)
        if not os.path.isdir(bio_game(g)):
            say(f'{g}: no game files at {bio_game(g)} (MEVR_GAME_DIR): skipped')
            continue
        for step in STEPS:
            if step not in only or not outputs(g, step):
                continue
            if made(g, step) and not force:
                say(f'{g}: {step} made already')
                continue
            if step == 'cutscenes' and force and not dry:
                hands = os.path.join(cutscene(g), 'hands.jsonl')
                if os.path.exists(hands):
                    os.replace(hands, hands + '.old')
            say(f'{g}: {step} ...')
            t = time.time()
            code = STEP_FN[step](g, exe, say, dry)
            if code:
                say(f'{g}: {step} FAILED (exit {code}); the steps after it for {g} are skipped')
                failed.append(f'{g} {step}')
                break
            say(f'{g}: {step} done in {time.time() - t:.0f} s')
    say('rebuild: ' + ('failed: ' + ', '.join(failed) if failed else 'every step made'))
    return 1 if failed else 0


# ---- CLI --------------------------------------------------------------------------------------------------------------------

def option(argv, name, default=None):
    return argv[argv.index(name) + 1] if name in argv and argv.index(name) + 1 < len(argv) else default


def game_list(argv, default):
    text = option(argv, '--games', option(argv, '--game', default))
    games = [g.strip().upper() for g in text.split(',') if g.strip()]
    bad = [g for g in games if g not in GAMES]
    if bad:
        sys.exit(f'--games: {", ".join(bad)}: one of {", ".join(GAMES)}')
    return games


def main(argv):
    if not argv or argv[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    cmd, rest = argv[0], argv[1:]
    if cmd == 'status':
        return 1 if status(game_list(rest, 'LE1,LE2,LE3')) else 0
    if cmd == 'rebuild':
        only = [s.strip() for s in option(rest, '--only', ','.join(STEPS)).split(',') if s.strip()]
        bad = [s for s in only if s not in STEPS]
        if bad:
            sys.exit(f'--only: {", ".join(bad)}: one of {", ".join(STEPS)}')
        return rebuild(game_list(rest, 'LE1,LE2,LE3'), only, '--force' in rest, '--dry-run' in rest)
    if cmd == 'path':
        game, name = option(rest, '--game'), option(rest, '--part', 'reach')
        if game not in GAMES:
            sys.exit('--game LE1, LE2 or LE3')
        print(part(game, name, make=True))
        return 0
    sys.exit(f'unknown command {cmd}: status, rebuild or path')


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

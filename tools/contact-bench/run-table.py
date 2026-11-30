# SPDX-License-Identifier: MIT
"""research/104 step 0.1: the first table of the contact bench, for a set of rigs on one or more games.

    python -I tools/contact-bench/run-table.py LE3 [LE1 LE2] [--only krogan,turian] [--samples 3000] [--poses]

--poses adds the bench's six test poses (each elbow and knee at 90 degrees, the shoulders raised, a bow) to every race's block.

Needs, from `mevr-rig contact census` (tools/rig/contact-census.ps1): %LOCALAPPDATA%\\MEVR\\rig\\contact\\<GAME>\\meshes.csv and
physics.csv; the rig tool (tools/rig/bin/out or bin/probe) and the bench (build/Release/mevr-contact-bench.exe). For each race it
picks the biggest body mesh, the physics asset whose bones the mesh has and whose name shares the most tokens with it, writes the
probe (%LOCALAPPDATA%\\MEVR\\rig\\contact\\probes\\<GAME>\\) and runs the bench on it. Writes table-<GAME>.md next to the census
(the player's game data: local, never committed; the owner's numbers go into research/104 as figures only).
"""
import csv
import os
import re
import subprocess
import sys

LOCAL = os.environ['LOCALAPPDATA']
BASE = os.path.join(LOCAL, 'MEVR', 'rig', 'contact')
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GAME_ROOT = os.environ.get('MEVR_GAME_ROOT', r'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition')
FOLDER = {'LE1': 'ME1', 'LE2': 'ME2', 'LE3': 'ME3'}

RACES = {
    'human-m': r'HMM_', 'human-f': r'HMF_', 'asari': r'ASA_', 'krogan': r'KRO_', 'turian': r'TUR_', 'salarian': r'SAL_',
    'quarian': r'QRN_', 'volus': r'VOL_', 'elcor': r'ELC_', 'hanar': r'HAN_', 'geth': r'GTH_', 'husk': r'HSK_',
    'varren': r'VAR_', 'batarian': r'BAT_', 'collector': r'COL_', 'vorcha': r'VOR_', 'drell': r'DRL_',
}


def tokens(text):
    out = set()
    for part in re.split(r'[._ ]', text):
        for t in re.findall(r'[A-Z]+[a-z]*|[a-z]+|\d+', part):
            out.add(t.lower())
    out -= {'mdl', 'arm', 'r', 'biog', 'phy', 'humanoid', 'f', 'nkd', 'a', 'b', 'c', 'd'}
    return out


def main(argv):
    games = [a for a in argv if a in FOLDER]
    only = None
    samples = '3000'
    poses = '--poses' in argv
    for i, a in enumerate(argv):
        if a == '--only':
            only = argv[i + 1].split(',')
        if a == '--samples':
            samples = argv[i + 1]
    rig = next(p for p in (os.path.join(ROOT, 'tools', 'rig', 'bin', 'probe', 'mevr-rig.exe'),
                           os.path.join(ROOT, 'tools', 'rig', 'bin', 'out', 'mevr-rig.exe')) if os.path.exists(p))
    bench = next(p for p in (os.path.join(ROOT, 'build', 'Release', 'mevr-contact-bench.exe'),
                             os.path.join(ROOT, 'build-mono', 'Release', 'mevr-contact-bench.exe')) if os.path.exists(p))
    for game in games:
        meshes = [r for r in list(csv.reader(open(os.path.join(BASE, game, 'meshes.csv'), encoding='utf-8')))[1:]
                  if len(r) >= 6 and r[2].isdigit()]
        physics = [r for r in list(csv.reader(open(os.path.join(BASE, game, 'physics.csv'), encoding='utf-8')))[1:] if len(r) >= 4]
        phys_sets = [(r, set(r[3].split())) for r in physics if int(r[2]) > 0]
        out_dir = os.path.join(BASE, 'probes', game)
        os.makedirs(out_dir, exist_ok=True)
        report = [f'# Contact bench, {game}\n']
        for race, pattern in RACES.items():
            if only and race not in only:
                continue
            hits = []
            for r in meshes:
                name = r[1].split('.')[-1]
                if re.search(pattern, name, re.I) and 'MDL' in name.upper() and int(r[2]) >= 1500 and int(r[3]) >= 30 \
                        and 'MP_' not in name.upper() and 'MEVR' not in name.upper() and not re.search(r'HED|FAC|VEH|_HGR', name.upper()):
                    hits.append((int(r[2]), int(r[3]), r))
            if not hits:
                continue
            hits.sort(key=lambda h: (-h[0]))
            seen = set()
            chosen = []
            for h in hits:
                key = h[2][1].split('.')[-1]
                if key in seen:
                    continue
                seen.add(key)
                chosen.append(h)
                if len(chosen) >= 1:
                    break
            for _, _, r in chosen:
                mesh_name = r[1].split('.')[-1]
                bones = set(r[5].split())
                mtok = tokens(mesh_name)
                best = None
                for pr, pbones in phys_sets:
                    if not pbones <= bones:
                        continue
                    score = len(tokens(pr[1].split('.')[-1]) & mtok) * 10 + (5 if pr[0] == r[0] else 0) + min(int(pr[2]), 30) / 100
                    if best is None or score > best[0]:
                        best = (score, pr)
                cmd = [rig, 'contact', 'probe', os.path.join(GAME_ROOT, 'Game', FOLDER[game], 'BioGame', r[0]), r[1],
                       '--out', out_dir, '--game', game, '--game-root', GAME_ROOT]
                if best:
                    # The asset may live in another package: the probe reads the mesh's package, so pass only one in the same file.
                    if best[1][0] == r[0]:
                        cmd += ['--physics', best[1][1]]
                    else:
                        cmd += ['--physics-package', os.path.join(GAME_ROOT, 'Game', FOLDER[game], 'BioGame', best[1][0]), '--physics', best[1][1]]
                res = subprocess.run(cmd, capture_output=True, text=True)
                if res.returncode != 0:
                    report.append(f'## {race}: {mesh_name}: probe failed: {res.stderr.strip().splitlines()[:1]}\n')
                    continue
                probe = os.path.join(out_dir, mesh_name + '.probe.json')
                b = subprocess.run([bench, '--probe', probe, '--samples', samples] + (['--poses'] if poses else []),
                                   capture_output=True, text=True)
                report.append(f'## {race}: {mesh_name} ({r[2]} vertices, {r[3]} bones; {r[0]})\n')
                report.append(f'physics asset: {best[1][1] if best else "none matched"}\n')
                report.append('```\n' + b.stdout + '```\n')
                print(race, mesh_name, 'ok' if b.returncode == 0 else 'bench failed')
        with open(os.path.join(BASE, f'table-{game}.md'), 'w', encoding='utf-8') as f:
            f.write('\n'.join(report))
        print('->', os.path.join(BASE, f'table-{game}.md'))


if __name__ == '__main__':
    main(sys.argv[1:])

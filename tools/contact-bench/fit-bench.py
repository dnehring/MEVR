# SPDX-License-Identifier: MIT
"""research/104 step 1: fit tier A shapes for the table's rigs and measure them, one line per rig.

    python -I tools/contact-bench/fit-bench.py LE3 [--only human-f,krogan] [--poses] [-- <mevr-rig contact fit options>]

Reads table-<GAME>.md (run-table.py's) for each rig's package and mesh, runs `mevr-rig contact fit` into the probes folder
(next to the probe the bench reads) and the bench on tier A and C only. Prints, per rig, the shape count and tier A's and C's
ALL and bust/glute/hand rows (mean sink, 95th percentile sink, 95th percentile air). Local game data: nothing is committed.
"""
import os
import re
import subprocess
import sys

LOCAL = os.environ['LOCALAPPDATA']
BASE = os.path.join(LOCAL, 'MEVR', 'rig', 'contact')
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GAME_ROOT = os.environ.get('MEVR_GAME_ROOT', r'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition')
FOLDER = {'LE1': 'ME1', 'LE2': 'ME2', 'LE3': 'ME3'}
ROW = re.compile(r'^(\w+)\s+(\d+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)%')


def rows(text):
    out = {}
    tier = None
    for line in text.split('\n'):
        if line.startswith('tier A'):
            tier = 'A'
        elif line.startswith('tier C'):
            tier = 'C'
        elif line.startswith('tier B'):
            tier = 'B'
        m = ROW.match(line)
        if m and tier:
            g = m.groups()
            out[(tier, g[0])] = (int(g[1]), float(g[2]), float(g[3]), float(g[4]), float(g[6]), float(g[8]))
    return out


def main(argv):
    extra = []
    if '--' in argv:
        extra = argv[argv.index('--') + 1:]
        argv = argv[:argv.index('--')]
    games = [a for a in argv if a in FOLDER]
    only = None
    for i, a in enumerate(argv):
        if a == '--only':
            only = argv[i + 1].split(',')
    rig = os.path.join(ROOT, 'tools', 'rig', 'bin', 'fit', 'mevr-rig.exe')
    bench = os.path.join(ROOT, 'build', 'Release', 'mevr-contact-bench.exe')
    for game in games:
        table = open(os.path.join(BASE, f'table-{game}.md'), encoding='utf-8').read()
        probes = os.path.join(BASE, 'probes', game)
        print('==', game, ' '.join(extra))
        for block in table.split('\n## ')[1:]:
            head = block.split('\n')[0]
            m = re.match(r'(\S+): (\S+) \((\d+) vertices, (\d+) bones; (.+)\)', head)
            if not m:
                continue
            race, mesh, _, _, package = m.groups()
            if only and race not in only:
                continue
            fit = subprocess.run([rig, 'contact', 'fit', os.path.join(GAME_ROOT, 'Game', FOLDER[game], 'BioGame', package), mesh,
                                  '--out', probes, '--game', game, '--game-root', GAME_ROOT] + extra, capture_output=True, text=True)
            if fit.returncode != 0:
                print(f'{race:10s} fit failed: {fit.stderr.strip()[:120]}')
                continue
            count = re.search(r'(\d+) shapes ->', fit.stdout)
            uncovered = re.search(r'(\d+) vertices uncovered', fit.stdout)
            cmd = [bench, '--probe', os.path.join(probes, mesh + '.probe.json'), '--samples', '2500', '--tier', 'all']
            b = subprocess.run(cmd, capture_output=True, text=True)
            r = rows(b.stdout)
            parts = [f'{race:9s} {count.group(1) if count else "?":>4s} shapes']
            for tier in ('A', 'C'):
                a = r.get((tier, 'ALL'))
                if a:
                    parts.append(f'{tier}: mean {a[1]:.1f} p95 {a[2]:.1f} air95 {a[4]:.1f} miss {a[5]:.0f}%')
            for region in ('bust', 'glute'):
                a, c = r.get(('A', region)), r.get(('C', region))
                if a and c:
                    parts.append(f'{region} A {a[2]:.1f}/{a[3]:.1f} C {c[2]:.1f}/{c[3]:.1f}')
            print(' | '.join(parts))


if __name__ == '__main__':
    main(sys.argv[1:])

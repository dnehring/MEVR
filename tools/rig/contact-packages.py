# SPDX-License-Identifier: MIT
"""research/104 step 1: the list of packages `mevr-rig contact fit-all --packages` scans: a cover of every character mesh.

    python -I tools/rig/contact-packages.py LE1 LE2 LE3        (after tools/rig/contact-census.ps1 -Game LEn)

Reads %LOCALAPPDATA%\\MEVR\\rig\\contact\\<GAME>\\meshes.csv (the census: every skeletal mesh of the game and its DLC) and writes
tools/rig/contact-packages-<GAME>.txt: the fewest packages (greedy set cover) that between them hold every distinct character
mesh (8 bones or more, 300 vertices or more, not hair; distinct = name, vertices, bones), one path per line under the BioGame
folder. The lists are package NAMES only (identifiers, no game data): committed, so MEVR Setup scans about 70 to 200 packages a
game instead of thousands. A DLC the player lacks is skipped by the tool; a mod's or a new DLC's meshes are not in the list, and
fall to the game's own physics bodies or today's capsules (run `fit-all` without --packages to scan everything).
Packages MEVR built itself (MEVR_*) are left out of the list; `fit-all --packages` adds every MEVR_*.pcc in the game CookedPCConsole.
"""
import csv
import collections
import os
import re
import sys

LOCAL = os.environ['LOCALAPPDATA']
BASE = os.path.join(LOCAL, 'MEVR', 'rig', 'contact')
HERE = os.path.dirname(os.path.abspath(__file__))
csv.field_size_limit(10 ** 9)

for game in sys.argv[1:]:
    by_file = collections.defaultdict(set)
    meshes = set()
    with open(os.path.join(BASE, game, 'meshes.csv'), encoding='utf-8') as f:
        reader = csv.reader(f)
        next(reader)
        for row in reader:
            if len(row) < 6 or not row[2].isdigit() or int(row[3]) < 8 or int(row[2]) < 300:
                continue
            name = row[1].split('.')[-1]
            if re.search(r'HIR_|HAIR', name, re.I) or os.path.basename(row[0]).upper().startswith('MEVR_'):
                continue
            key = (name, row[2], row[3])
            meshes.add(key)
            by_file[row[0]].add(key)
    left = set(meshes)
    chosen = []
    while left:
        best = max(by_file, key=lambda p: (len(by_file[p] & left), p))
        if not by_file[best] & left:
            break
        chosen.append(best)
        left -= by_file[best]
    out = os.path.join(HERE, f'contact-packages-{game}.txt')
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(f'# SPDX-License-Identifier: MIT\n# {game}: a cover of every character mesh, by tools/rig/contact-packages.py ({len(chosen)} packages, '
                f'{len(meshes)} distinct meshes). Package paths under the game\'s BioGame folder; identifiers only.\n')
        for p in sorted(chosen, key=str.lower):
            f.write(p.replace('\\', '/') + '\n')
    print(f'{game}: {len(chosen)} packages for {len(meshes)} meshes -> {out}')

# SPDX-License-Identifier: MIT
"""Probe every recorded stance as a potential look at the player, with default thresholds.

Compare the C++ policy with the independent Python audit. This is a counterfactual,
not evidence that a character actually looked at the player or turned in the game.
"""
import argparse
import collections
import json
import math
import os
import pathlib
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import scene_audit as audit


def samples(folder, since):
    for file in sorted(folder.glob('*.json')):
        if file.name[:10] < since:
            continue
        st = json.loads(file.read_text(encoding='utf-8-sig'))
        if not isinstance(st, dict) or not st.get('player') or not st.get('people'):
            continue
        eyes = st['player'].get('eyes')
        if not eyes:
            continue
        for p in st['people']:
            at, head = p.get('at'), p.get('head')
            if (p.get('hidden') or p.get('shepard') or not at or not head or p.get('yaw') is None
                    or p.get('walks') is None or p.get('role') not in ('speaker', 'listener', 'bystander')):
                continue
            angle = audit._yaw_off(at, eyes, p['yaw'])
            spectator = p['role'] == 'bystander'
            elsewhere = not spectator and audit.addresses_another(st, p)
            distance = math.dist(at[:2], eyes[:2])
            fields = (head[2] - at[2], int(p['walks']), int(spectator), int(elsewhere), angle, distance)
            owed = not audit.lying(p) and audit.owed_look(st, p, True)
            turn = owed and not spectator and not audit.holds_pose(p)
            yield st.get('game', 'LE1'), st.get('conversation'), file.name, fields, (owed, owed, turn)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('predictor')
    parser.add_argument('--stances', type=pathlib.Path,
                        default=pathlib.Path(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'stances'))
    parser.add_argument('--since', default='2026-11-20')
    args = parser.parse_args()
    rows = list(samples(args.stances, args.since))
    if not rows:
        parser.error('no complete stance rows')
    data = ''.join(' '.join(map(str, r[3])) + '\n' for r in rows)
    result = subprocess.run([args.predictor, '--attention'], input=data, text=True, capture_output=True, check=True)
    scenes = collections.defaultdict(set)
    counts = collections.defaultdict(collections.Counter)
    failures = 0
    for (game, scene, file, fields, expected), line in zip(rows, result.stdout.splitlines(), strict=True):
        scenes[game].add(scene)
        actual = tuple(map(int, line.split()))
        if actual != expected:
            if failures < 5:
                print(file, fields, 'expected', expected, 'got', actual)
            failures += 1
        head, walks, spectator, elsewhere, angle, distance = fields
        counts[game]['samples'] += 1
        if not spectator and not elsewhere and distance <= audit.FACE_REACH_UNITS and head >= audit.LYING_HEAD_UNITS:
            if not walks or head < audit.SEATED_HEAD_UNITS:
                counts[game]['held front' if angle <= audit.GLANCE_DEG else 'held outside'] += 1
            elif actual[2]:
                counts[game]['free pair'] += 1
    for game in sorted(counts):
        print(game, len(scenes[game]), 'conversations', dict(counts[game]))
    print(len(rows), 'probes,', failures, 'disagreements')
    return int(failures != 0)


if __name__ == '__main__':
    sys.exit(main())

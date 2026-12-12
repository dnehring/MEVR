# SPDX-License-Identifier: MIT
"""Summarize development cut probes. Fade timing is an estimate, never proof of presentation."""
import argparse
import collections
import json
from pathlib import Path
import re


def read(lines):
    groups = collections.defaultdict(list)
    for line in lines:
        if 'cut probe: scene ' not in line:
            continue
        fields = line.split('cut probe: ', 1)[1].split()
        row = dict(zip(fields[::2], fields[1::2], strict=True))
        t = int(row['elapsed'])
        key = int(row['scene']), int(row['cut']), int(row['ms']) - t
        sample = dict(elapsed=t, **{k: float(row[k]) for k in ('gap', 'left', 'right', 'age')})
        for k in ('ready', 'drive'):
            sample[k] = {'true': True, 'false': False}[row[k]]
        groups[key].append(sample)
    return [dict(scene=s, cut=c, startMs=start, **summary(rows)) for (s, c, start), rows in groups.items()]


def summary(rows):
    def first(predicate):
        return next((r['elapsed'] for r in rows if predicate(r)), None)

    def grip(r):
        if min(r['left'], r['right']) < 0:
            return None
        return max(r['left'], r['right'])

    # The host starts its own clock on receiving the cut. Keep all observations,
    # including the first stale sample, and separate the normal 400 ms gate.
    window = [grip(r) for r in rows if 40 <= r['elapsed'] < 400 and grip(r) is not None]
    return dict(samples=rows, readyMs=first(lambda r: r['ready']), driveMs=first(lambda r: r['drive']),
                lastLargeOffsetMs=max((r['elapsed'] for r in rows if max(r['gap'], r['left'], r['right']) > 2), default=None),
                peakGrip40to400M=max(window, default=None), measuredPairs=len(window),
                maxSpacingMs=max((b['elapsed']-a['elapsed'] for a, b in zip(rows, rows[1:])), default=None))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    cuts = read(args.log.read_text(encoding='utf-8-sig', errors='replace').splitlines())
    if not cuts:
        parser.error('No cut probes')
    data = json.dumps(cuts, indent=2, allow_nan=False)
    with args.out.open('x', encoding='utf8') as stream:
        stream.write(data)
    for cut in cuts:
        print({k: v for k, v in cut.items() if k != 'samples'})

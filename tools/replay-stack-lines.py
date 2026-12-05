# SPDX-License-Identifier: MIT
"""The draw recorder's and the replay's render-thread time by source line (research/118).

Usage: python -I tools/replay-stack-lines.py <raw stacks.txt> <LE1MEVR.asi> [--top N]

<raw stacks.txt> is tools/sample-render-thread.ps1's raw file (%LOCALAPPDATA%/MEVR/perf/<stamp>-stacks.txt, one sample a
line, innermost frame first); <LE1MEVR.asi> must be the build that ran, with its PDB beside it. For every sample, the
innermost frame in plugin/DrawReplay.cpp (inline frames included) is charged. Samples split by eye (draw_replay::Replay on
the stack = the second eye's replay; otherwise the first eye's recording) and by the top frame: `self` (our code), or the
module below it (d3d11, the driver nvwgf2umx, VCRUNTIME140's copies, ntdll's heap). In the first eye, d3d11 and the driver
under a hook are the engine's own calls passing through; only `self`, VCRUNTIME140 and ntdll there are the recorder's cost.
"""
import argparse
import collections
import json
import subprocess
import sys
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('raw')
parser.add_argument('image')
parser.add_argument('--top', type=int, default=28)
args = parser.parse_args()

resolver = Path(__file__).resolve().parent / 'resolve-native-symbols.py'
lines = [l.strip().split(';') for l in open(args.raw) if l.strip()]
offs = sorted({int(f.split('+')[1], 16) for fr in lines for f in fr if f.startswith('LE1MEVR+')})
info = {}
for i in range(0, len(offs), 200):
    chunk = offs[i:i + 200]
    out = subprocess.run([sys.executable, '-I', str(resolver), args.image] + [hex(o) for o in chunk],
                         capture_output=True, text=True).stdout
    for e in json.loads(out):
        info[int(e['Address'], 16)] = e.get('Symbol') or []
n = len(lines)
by = collections.Counter()
for fr in lines:
    ours = [int(f.split('+')[1], 16) for f in fr if f.startswith('LE1MEVR+')]
    syms = [info.get(o, []) for o in ours]
    flat = [s for ss in syms for s in ss]
    second = any('draw_replay::Replay' in s['FunctionName'] for s in flat)
    hit = next((s for ss in syms for s in ss if s['FileName'].endswith('DrawReplay.cpp')), None)
    if not hit:
        continue
    top = 'self' if fr[0].startswith('LE1MEVR+') else fr[0].split('+')[0]
    fn = hit['FunctionName'].split('::')[-1][:48]
    by[('2nd' if second else '1st', f"{fn}:{hit['Line']}", top)] += 1
tot = collections.Counter()
for (eye, _, _), c in by.items():
    tot[eye] += c
print(f'{n} samples')
for eye in ('1st', '2nd'):
    print(f'\n{eye} eye: {100.0 * tot[eye] / n:.1f}% of the samples have a DrawReplay.cpp frame')
    rows = [(c, where, top) for (e, where, top), c in by.items() if e == eye]
    for c, where, top in sorted(rows, reverse=True)[:args.top]:
        print(f'  {100.0 * c / n:5.2f}%  {where:<56} {top}')

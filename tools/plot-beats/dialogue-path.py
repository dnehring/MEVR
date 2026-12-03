# SPDX-License-Identifier: MIT
"""The plot gates on the way to a conversation's node, named by Legendary Explorer's plot database.

    python -I tools/plot-beats/dialogue-path.py scan.jsonl cha00_asari_liara E60      the shortest route from a start to E60
    python -I tools/plot-beats/dialogue-path.py scan.jsonl cha00_asari_liara S        the starting entries in order
    python -I tools/plot-beats/dialogue-path.py scan.jsonl cha00_humanfemale_ashley R0  a reply's next entries in order

scan.jsonl: tools/conversation-scan --hands-census (its conversation records carry entryGates, replyGates and starting). The game
plays the first next entry (or starting entry) whose gate passes: a plot bool (`bool N==1`) or a plot conditional (`cond N(p)`,
an UnrealScript function BioAutoConditionals.F<N> in PlotManager.pcc: read it with conversation-scan's --script, never commit
the output). README.md here says how a route becomes a beat file.
"""
import argparse
import collections
import json
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PLOTDB_ZIP = ROOT / 'reference/LegendaryExplorer/LegendaryExplorer/LegendaryExplorerCore/Embedded/PlotDatabases.zip'


def plot_names(game: str) -> dict:
    """{kind: {plot id: dotted label}} for bools, conditionals and transitions, from LEX's embedded plot database."""
    with zipfile.ZipFile(PLOTDB_ZIP) as z:
        member = next(n for n in z.namelist() if n.lower().endswith(f'{game}.json'))
        db = json.loads(z.read(member).decode('utf-8-sig'))
    elements = {r.get('elementid'): r for kind in db for r in db[kind] if isinstance(r, dict)}

    def path_of(row):
        parts = []
        while row is not None and len(parts) < 4:
            parts.append(row.get('label', '?'))
            row = elements.get(row.get('parentelementid'))
        return '.'.join(reversed(parts))
    return {kind: {r.get('plotid'): path_of(r) for r in db.get(kind, []) if isinstance(r, dict)}
            for kind in ('bools', 'conditionals', 'transitions')}


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('scan')
    ap.add_argument('conversation', help='e.g. cha00_asari_liara (its _dlg record)')
    ap.add_argument('target', help='E<n> or R<n> for a route; S for the starting list; R<n> with --next for its next entries')
    ap.add_argument('--next', action='store_true', help='with R<n>: list its next entries instead of the route to it')
    ap.add_argument('--game', default='le1')
    a = ap.parse_args()
    names = plot_names(a.game)
    rec = None
    for line in open(a.scan, encoding='utf-8'):
        if line.startswith('{"kind":"conversation"') and f'{a.conversation}_dlg' in line:
            rec = json.loads(line)
            break
    if rec is None or 'entryGates' not in rec:
        raise SystemExit(f'no conversation record with gates for {a.conversation} in {a.scan} (rescan with --hands-census)')

    def gate(g):
        if g['cond'] < 0:
            return ''
        if g['fn']:
            return f"cond {g['cond']}({g['param']}) {names['conditionals'].get(g['cond'], '?')}"
        return f"bool {g['cond']}=={g['param']} {names['bools'].get(g['cond'], '?')}"

    def fires(g):
        return '' if g['transition'] < 0 else f"fires {g['transition']} {names['transitions'].get(g['transition'], '?')}"

    if a.target == 'S' or a.next:
        nexts = rec['starting'] if a.target == 'S' else rec['replyEntries'][int(a.target[1:])]
        for e in nexts:
            print(f"  E{e:<5} {gate(rec['entryGates'][e]) or 'always'}")
        return
    goal = (a.target[0], int(a.target[1:]))
    prev = {('E', e): None for e in rec['starting']}
    queue = collections.deque(prev)
    while queue:
        n = queue.popleft()
        if n == goal:
            break
        nexts = [('R', x) for x in rec['entryReplies'][n[1]]] if n[0] == 'E' else [('E', x) for x in rec['replyEntries'][n[1]]]
        for m in nexts:
            if m not in prev:
                prev[m] = n
                queue.append(m)
    if goal not in prev:
        raise SystemExit(f'{a.target} is not reachable from the starting list')
    route, n = [], goal
    while n:
        route.append(n)
        n = prev[n]
    for kind, i in reversed(route):
        g = (rec['entryGates'] if kind == 'E' else rec['replyGates'])[i]
        print(f'  {kind}{i:<5} {gate(g):70} {fires(g)}')


if __name__ == '__main__':
    main()

# SPDX-License-Identifier: MIT
"""The scenes where someone acts on Shepard (research/76 Phase 3 item 17, the owner's answer Q4 (a), 2026-11-21: "held scenes where
someone acts on him go to the 3D screen, by a rule from the census kind"), generated from the hands census (research/74), never
typed.

Reads the JSON lines `conversation-scan <BioGame> <out.jsonl> --hands-census --game LE1|LE2|LE3` writes (tools/conversation-scan/
README.md "Hands census"), classifies each scene with tools/hands-census.py's rule, and keeps every scene of the census kind
`other-actor` (a two-person animation, a contact: a kiss, a hug, a punch, a shove, a grab, a fight; a damage gesture, a fall, a
get-up), at any confidence the census gives (it gives none of them low). Two lists per game:

  - the conversations with at least one such line (cw::OthersActOnPlayer);
  - those lines by node (cw::ActedOnLineAt; the owner, 2026-12-02: first person until that line, then the 3D screen for the rest
    under one dip): each line's conversation node (the line matinee's BioSeqEvt_ConvNode ID, the scan's `upstream` `node`) found
    among its conversation's entries (`entryIds`: an m_EntryList index, m_nCurrentEntry) or replies (`replyIds`: an m_ReplyList
    index, the chosen reply), in every copy of the conversation the scans hold; a line whose node is not found gives the row -1/-1:
    the whole conversation on the screen (the rule before 2026-12-02, research/76 section 10.1);
  - the level matinees of that kind (cw::MatineeActsOnPlayer): the package and the matinee's path, as the scene actions' table.

  python tools/acted-on-scenes.py table scratch/hands-census/le1.jsonl scratch/hands-census/le2.jsonl scratch/hands-census/le3.jsonl [--write]
      prints the table (or replaces src/core/vr/ActedOnTable.inc) and the counts on stderr
  python tools/acted-on-scenes.py show scratch/hands-census/le3.jsonl <text>   the classified scenes whose package or path holds it

A conversation line's key is its conversation's: the line matinees live in `<name>_D.Node_Data_Sequence` (ME1 `<name>_N`), the
conversation object is `<name>_D.<name>_dlg`; both give cw::ConversationKey's `<name>`.

Tests: tests/ActedOnTableTests.py (ctest mevr-acted-on-table) regenerates tests/data/acted-on-synthetic.inc from synthetic scenes and
compares, and checks the committed table's form. The scans are game data (keep them in scratch/); the table holds names only.
"""
import collections
import importlib.util
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TABLE = os.path.join(HERE, '..', 'src', 'core', 'vr', 'ActedOnTable.inc')
GAMES = ('LE1', 'LE2', 'LE3')

_spec = importlib.util.spec_from_file_location('hands_census', os.path.join(HERE, 'hands-census.py'))
hc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(hc)


def conversation_key(prefix):
    """cw::ConversationKey of a line's conversation: after the last dot, lower case, without one _dlg, _d or _n."""
    k = prefix[prefix.rfind('.') + 1:].lower()
    for suffix in ('_dlg', '_d', '_n'):
        if len(k) > len(suffix) and k.endswith(suffix):
            return k[:-len(suffix)]
    return k


def read_conversations(paths):
    """{(game, key): [conversation records]} of the scans (every copy: the same conversation in several packages)."""
    out = collections.defaultdict(list)
    for path in paths:
        for line in open(path, encoding='utf-8'):
            if '"kind":"conversation"' not in line[:40]:
                continue
            r = json.loads(line)
            out[(r.get('game'), conversation_key(r.get('path') or ''))].append(r)
    return out


def line_nodes(scene, records):
    """[(entry, reply)] of a line's node in its conversation's records: (index, -1) for an entry, (-1, index) for a reply."""
    ids = {u.get('node') for u in scene.get('upstream', []) if isinstance(u.get('node'), int)}
    found = set()
    for r in records or []:
        found |= {(i, -1) for i, x in enumerate(r.get('entryIds') or []) if x in ids}
        found |= {(-1, i) for i, x in enumerate(r.get('replyIds') or []) if x in ids}
    return sorted(found)


def build(scenes, conversations=None):
    """{'conversations': {game: sorted keys}, 'lines': [(game, key, entry, reply)], 'matinees': [(game, package, path)],
    'stats': {...}} of read()'s scenes and read_conversations()'s records (none: every line's node unknown)."""
    convs = collections.defaultdict(set)
    nodes = set()
    unplaced = collections.Counter()
    lines = collections.Counter()
    alone = collections.Counter()
    matinees = set()
    for s in scenes:
        g = s.get('game')
        if g not in GAMES:
            continue
        f = hc.classify(s)
        if not f or f['kind'] != 'other-actor':
            continue
        if not f['others']:
            alone[(g, 'line' if f['conversation'] else 'level')] += 1
        if f['conversation']:
            key = conversation_key(f['conversation'])
            convs[g].add(key)
            lines[g] += 1
            found = line_nodes(s, (conversations or {}).get((g, key)))
            if not found:
                unplaced[g] += 1
                found = [(-1, -1)]
            nodes |= {(g, key, e, r) for e, r in found}
        else:
            matinees.add((g, f['package'] or '', f['path'] or ''))
    out = {g: sorted(convs[g]) for g in GAMES}
    rows = sorted(matinees, key=lambda m: (m[0], m[1].lower(), m[2].lower()))
    stats = {g: {'lines': lines[g], 'conversations': len(out[g]), 'matinees': sum(1 for m in rows if m[0] == g),
                 'linesAlone': alone[(g, 'line')], 'matineesAlone': alone[(g, 'level')], 'unplaced': unplaced[g],
                 'whole': len({k for gg, k, e, r in nodes if gg == g and e < 0 and r < 0})} for g in GAMES}
    return {'conversations': out, 'lines': sorted(nodes), 'matinees': rows, 'stats': stats}


def cstr(text):
    return '"' + str(text).replace('\\', '\\\\').replace('"', '\\"') + '"'


def render(table, source='tools/acted-on-scenes.py table <scans>'):
    st = table['stats']
    out = [
        '// SPDX-License-Identifier: MIT',
        '// The scenes where someone acts on Shepard (cw::OthersActOnPlayer, cw::MatineeActsOnPlayer, core/vr/ConversationWorld.cpp;',
        '// research/76-no-authored-shepard.md section 9): generated by tools/acted-on-scenes.py from the hands census\'s scans',
        f'// (research/74, the kind other-actor). Do not edit by hand: regenerate with `{source}`.',
        '// ' + '; '.join(f'{g} {st[g]["conversations"]} conversations ({st[g]["lines"]} lines), {st[g]["matinees"]} level matinees'
                         for g in GAMES) + '.',
        '// Lines whose node is not known (their conversation whole on the screen): ' + '; '.join(
            f'{g} {st[g].get("unplaced", 0)} ({st[g].get("whole", 0)} conversations)' for g in GAMES) + '.',
        '// clang-format off',
    ]
    for g in GAMES:
        out.append(f'inline constexpr std::string_view kActedOnConversations{g.capitalize()}[] = {{')
        keys = table['conversations'][g]
        out += [f'    {cstr(k)},' for k in keys] or ['    "",  // (none)']
        out.append('};')
    out.append('// The lines by node, sorted (game, conversation, entry, reply): an entry (an m_EntryList index, reply -1), a reply (an')
    out.append("// m_ReplyList index, entry -1), or -1/-1 where a line's node is not known (the whole conversation on the 3D screen).")
    out.append('inline constexpr ActedOnLine kActedOnLines[] = {')
    out += [f'    {{{g[2]}, {cstr(k)}, {e}, {r}}},' for g, k, e, r in table.get('lines', [])] or ['    {0, "", -1, -1},  // (none)']
    out.append('};')
    out.append('inline constexpr ActedOnMatinee kActedOnMatinees[] = {')
    out += [f'    {{{g[2]}, {cstr(p)}, {cstr(m)}}},' for g, p, m in table['matinees']] or ['    {0, "", ""},  // (none)']
    out += ['};', '// clang-format on', '']
    return '\n'.join(out)


def report(table):
    st = table['stats']
    return '\n'.join(f'{g}: {s["conversations"]} conversations with {s["lines"]} such lines ({s["linesAlone"]} of them with no other '
                     f'actor animating; {s["unplaced"]} with no node found, {s["whole"]} conversations whole), {s["matinees"]} '
                     f'level matinees ({s["matineesAlone"]} with no other actor animating)'
                     for g, s in st.items())


def table_cmd(argv):
    write = '--write' in argv
    paths = [a for a in argv if a != '--write']
    if not paths:
        print(__doc__)
        return 2
    scenes, uses, meta, dupes = hc.read(paths)
    table = build(scenes, read_conversations(paths))
    text = render(table, 'tools/acted-on-scenes.py table <le1, le2 and le3 scans> --write')
    if write:
        with open(TABLE, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write(text)
        print(f'wrote {os.path.normpath(TABLE)}', file=sys.stderr)
    else:
        print(text)
    print(report(table), file=sys.stderr)
    return 0


def show(argv):
    path, text = argv[0], argv[1].lower()
    scenes, uses, meta, dupes = hc.read([path])
    for s in scenes:
        if text in ((s.get('package') or '') + '.' + (s.get('path') or '')).lower():
            f = hc.classify(s)
            if f and f['kind'] == 'other-actor':
                print(json.dumps({'package': f['package'], 'path': f['path'], 'conversation': f['conversation'],
                                  'drivers': f['drivers'], 'confidence': f['confidence'], 'others': f['others']}))
    return 0


def main(argv):
    if len(argv) >= 2 and argv[1] == 'table':
        return table_cmd(argv[2:])
    if len(argv) >= 4 and argv[1] == 'show':
        return show(argv[2:])
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))

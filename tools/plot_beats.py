# SPDX-License-Identifier: MIT
"""Story beats in a save's plot, for the three games (the owner, 2026-12-10: "our save editor still isn't as robust as
mass effect 1?"): one design shared by tools/le1-save.py and tools/le2-save.py (tools/le3-save.py once it writes plot values).

A beat (a conversation, a debriefing, a mission's end) sets a few plot values when it plays. A save from just before it and
one from just after give the list (`diff --rewind-out`); putting those values back on any later save (`write --rewind`)
makes the beat's conditions read "not yet played", so it plays again. Where there is no save from before, the values can be
written by hand (`write --int 167=11`): which ones a beat reads is in the game's data (tools/conversation-scan
--sequence / --state-events; research/le2-save-adapter.md "Rewinding a beat").

Each game's tool reads its save and hands this module the plot as plain values (`Plot`); this module says what to change;
the tool writes it its own way (LE1 in place, LE2 through its strict recipe: every edit with its before-value).

The rewind file (JSON): {"format": "mevr-rewind 1", "game": "LE2", "character": ..., "booleans": {"N": bool}, "integers":
{"N": int}, "floats": {"N": float}, "afterIntegers": ..., "afterFloats": ...} (the values before the beat; "after...": the
values it set, for reading only). LE1's older files ("mevr-le1-rewind 1", tools/plot-beats/) are read as LE1's.

Plot names: Trilogy Save Editor's databases (reference/trilogy-save-editor/databases/me<N>_raw_plot_db.ron, fetched by
tools/fetch-references.ps1; CeCILL-2.1, read at run time, nothing copied); without them, numbers only.
"""
from __future__ import annotations

import os
import re
from dataclasses import dataclass, field

FORMAT = 'mevr-rewind 1'
LEGACY = {'mevr-le1-rewind 1': 'LE1'}
GAMES = ('LE1', 'LE2', 'LE3')


class BeatError(ValueError):
    pass


@dataclass
class Plot:
    """A save's plot as plain values: the booleans set, the integers and floats by index."""
    booleans: set[int] = field(default_factory=set)
    integers: dict[int, int] = field(default_factory=dict)
    floats: dict[int, float] = field(default_factory=dict)
    bool_count: int | None = None  # how many booleans the save holds (None: grows on demand)


def plot_from_lists(booleans, integers, floats) -> Plot:
    """From a save's lists: booleans as a list of bools or as 32-bit words (LE1), integers and floats as lists or as
    {key, value} records (LE3's keyed maps)."""
    if booleans and isinstance(booleans[0], bool):
        bits = {i for i, b in enumerate(booleans) if b}
        count = len(booleans)
    else:
        bits = {i * 32 + b for i, word in enumerate(booleans) for b in range(32) if word >> b & 1}
        count = len(booleans) * 32

    def keyed(values):
        if values and isinstance(values[0], dict):
            return {int(row['key']): row['value'] for row in values}
        return dict(enumerate(values))

    return Plot(bits, keyed(integers), keyed(floats), count)


def diff(before: Plot, after: Plot, game: str, character: str = '') -> dict:
    """What changed from `before` to `after`, as a rewind: each changed value with its value in `before`."""
    if game not in GAMES:
        raise BeatError(f'unknown game {game!r}')

    def changed(a: dict, b: dict, empty):
        return {i: a.get(i, empty) for i in sorted(set(a) | set(b)) if a.get(i, empty) != b.get(i, empty)}

    ints = changed(before.integers, after.integers, 0)
    floats = changed(before.floats, after.floats, 0.0)
    return {
        'format': FORMAT,
        'game': game,
        'character': character,
        'booleans': {str(i): i in before.booleans for i in sorted(before.booleans ^ after.booleans)},
        'integers': {str(i): v for i, v in ints.items()},
        'floats': {str(i): v for i, v in floats.items()},
        'afterIntegers': {str(i): after.integers.get(i, 0) for i in ints},
        'afterFloats': {str(i): after.floats.get(i, 0.0) for i in floats},
    }


def check_spec(spec: dict, game: str) -> None:
    fmt = spec.get('format')
    if fmt in LEGACY:
        spec_game = LEGACY[fmt]
    elif fmt == FORMAT:
        spec_game = spec.get('game')
    else:
        raise BeatError(f'not a rewind file ({fmt!r})')
    if spec_game != game:
        raise BeatError(f'a rewind of {spec_game}, not {game}')
    for key in ('booleans', 'integers', 'floats'):
        if not isinstance(spec.get(key, {}), dict):
            raise BeatError(f'the rewind\'s {key} is not an object')


@dataclass
class Edit:
    kind: str          # 'bool', 'int', 'float'
    index: int
    value: object
    was: object

    def line(self, names: dict | None = None) -> str:
        name = (names or {}).get({'bool': 'booleans', 'int': 'integers', 'float': 'floats'}[self.kind], {}).get(self.index, '')
        value = int(self.value) if self.kind == 'bool' else self.value
        was = int(self.was) if self.kind == 'bool' else self.was
        return f'{self.kind} {self.index} = {value} (was {was}){"  " + name if name else ""}'


def rewind_edits(spec: dict, now: Plot, game: str) -> list[Edit]:
    """The edits that put a rewind's values back on a save whose plot is `now` (only those that differ)."""
    check_spec(spec, game)
    edits = []
    for i, v in spec.get('booleans', {}).items():
        was = int(i) in now.booleans
        if was != bool(v):
            edits.append(Edit('bool', int(i), bool(v), was))
    for key, kind, empty in (('integers', 'int', 0), ('floats', 'float', 0.0)):
        values = getattr(now, key)
        for i, v in spec.get(key, {}).items():
            was = values.get(int(i), empty)
            if was != v:
                edits.append(Edit(kind, int(i), int(v) if kind == 'int' else float(v), was))
    return edits


def assignment_edits(now: Plot, bools=(), ints=(), floats=()) -> list[Edit]:
    """`--bool N=0|1`, `--int N=V`, `--float N=V` as edits (each one listed, even when it changes nothing: the tool says so)."""
    edits = []
    for text in bools:
        i, v = parse_assignment(text, 'bool')
        edits.append(Edit('bool', i, bool(v), i in now.booleans))
    for text in ints:
        i, v = parse_assignment(text, 'int')
        edits.append(Edit('int', i, int(v), now.integers.get(i, 0)))
    for text in floats:
        i, v = parse_assignment(text, 'float')
        edits.append(Edit('float', i, float(v), now.floats.get(i, 0.0)))
    return edits


def parse_assignment(text: str, kind: str):
    m = re.fullmatch(r'\s*(\d+)\s*=\s*(\S+)\s*', text)
    if not m:
        raise BeatError(f'--{kind} wants N=VALUE, not {text!r}')
    index, raw = int(m.group(1)), m.group(2)
    try:
        if kind == 'bool':
            if raw not in ('0', '1', 'true', 'false'):
                raise ValueError
            return index, raw in ('1', 'true')
        return index, int(raw) if kind == 'int' else float(raw)
    except ValueError:
        raise BeatError(f'--{kind} {text!r}: not a {kind}') from None


def names_path(game: str) -> str:
    n = {'LE1': 1, 'LE2': 2, 'LE3': 3}[game]
    return os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'reference', 'trilogy-save-editor', 'databases',
                        f'me{n}_raw_plot_db.ron')


def load_names(game: str, path: str | None = None) -> dict[str, dict[int, str]]:
    """{'booleans': {id: name}, 'integers': ..., 'floats': ...}; empty when the database isn't there."""
    names: dict[str, dict[int, str]] = {'booleans': {}, 'integers': {}, 'floats': {}}
    try:
        text = open(path or names_path(game), encoding='utf-8').read()
    except OSError:
        return names
    section = None
    for line in text.splitlines():
        head = re.match(r'^\s*(booleans|integers|floats): \{', line)
        if head:
            section = head.group(1)
            continue
        entry = re.match(r'^\s*(\d+): "(.*)",?\s*$', line)
        if entry and section:
            names[section][int(entry.group(1))] = entry.group(2)
    return names


def describe(spec: dict, names: dict) -> str:
    """A rewind, one line per value: before -> after, and its name."""
    lines = []
    for key, label in (('booleans', 'bool'), ('integers', 'int'), ('floats', 'float')):
        for i, v in spec.get(key, {}).items():
            name = names.get(key, {}).get(int(i), '')
            after = spec.get('after' + key.capitalize(), {}).get(i, '?')
            shown = f'{int(v)} -> {1 - int(v)}' if key == 'booleans' else f'{v} -> {after}'
            lines.append(f'  {label} {i:>5}  {shown:<16} {name}')
    return '\n'.join(lines) or '  nothing changed'


def read_values(now: Plot, names: dict, bools=(), ints=(), floats=(), find: str | None = None) -> list[str]:
    """`plot`: the values asked for by number, or every value whose name contains `find` (case ignored)."""
    out = []
    for i in bools:
        out.append(f"bool  {i:>5} = {int(i in now.booleans)}  {names['booleans'].get(i, '')}")
    for i in ints:
        out.append(f"int   {i:>5} = {now.integers.get(i, 0)}  {names['integers'].get(i, '')}")
    for i in floats:
        out.append(f"float {i:>5} = {now.floats.get(i, 0.0)}  {names['floats'].get(i, '')}")
    if find:
        needle = find.lower()
        for key, label in (('booleans', 'bool'), ('integers', 'int'), ('floats', 'float')):
            for i, name in sorted(names[key].items()):
                if needle in name.lower():
                    value = (int(i in now.booleans) if key == 'booleans' else
                             now.integers.get(i, 0) if key == 'integers' else now.floats.get(i, 0.0))
                    out.append(f'{label:<5} {i:>5} = {value}  {name}')
    return out

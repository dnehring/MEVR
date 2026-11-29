# SPDX-License-Identifier: MIT
"""A canary for every rule of tools/scene_audit.py (docs/scene-confidence-plan.md step 2, lane RULES1; research/98 section 10).

A canary is a deliberately broken run: a scene of a game's regression set played with a test switch that brings a fault back, which
the rule must find. tools/scene-audit-canaries.json says, for each rule and game, which canary of that game's set proves it, or why
none can. This checks the table against the rules, the sets and the baselines (offline, ctest `mevr-scene-canaries`), and judges a
run of the canaries (tools/scene-audit-canaries.ps1): a rule whose canary did not find it stays quiet, and the run fails.

  python -I tools/scene_canaries.py check                        # the table against the rules, the sets, the baselines (no game)
  python -I tools/scene_canaries.py plan --game LE2              # the canaries a game's run plays, and the rules each proves
  python -I tools/scene_canaries.py report --game LE2 --results <file.jsonl> [--log <runner output>] [--only <canary>,...]
                                                                 # the table: rule -> canary -> fired yes/no; exit 1 if any is quiet

The results come from tools/sequel-conversation-audit.ps1 -Canaries -Results <file> (one JSON line per broken run: `canary`,
`caught`, `found`), or for ME1 from tools/conversation-audit.ps1 -Canaries' output (`--log`: its `BROKEN RUN (<breaks>): caught by
<rules>` lines, the breaks text naming the canary).
"""
import importlib.util
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAMES = ('LE1', 'LE2', 'LE3')
TABLE = os.path.join(HERE, 'scene-audit-canaries.json')
SETS = {'LE1': 'conversation-audit-set.json', 'LE2': 'conversation-audit-set-le2.json', 'LE3': 'conversation-audit-set-le3.json'}
BASELINES = {'LE1': 'conversation-audit-baseline.json', 'LE2': 'conversation-audit-baseline-le2.json',
             'LE3': 'conversation-audit-baseline-le3.json'}


def load_audit():
    spec = importlib.util.spec_from_file_location('scene_audit', os.path.join(HERE, 'scene_audit.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def load_json(path):
    with open(path, encoding='utf-8-sig') as f:
        return json.load(f)


def canary_of(entry):
    """A table cell: the canary's name, or None (then `none` says why)."""
    return entry.get('canary') if isinstance(entry, dict) else entry


def baseline_findings(baseline, key, entry_id=None):
    """The rules a baseline holds for a set's scene key (its keys are scene_audit.baseline_key's: a sequel's with its game, a
    conversation's last part, `_dlg` after it, `#<id>` after that for a set entry with an id). `entry_id`: the entry the canary
    plays (another entry's key of the same conversation is not its baseline)."""
    want = key.split(':')[-1].split('.')[-1]
    out = set()
    for name, numbers in (baseline.get('scenes') or {}).items():
        name, _, part = name.partition('#')
        if part and entry_id and part != entry_id:
            continue
        bare = name.split(':', 1)[-1]
        if bare in (want, want + '_dlg') or bare.endswith('.' + want) or (len(want) > 20 and want in bare):
            out |= set(numbers.get('findings') or [])
    return out


def check(table=None, sets=None, baselines=None, rules=None, absolute=None):
    """Problems with the table: [text]. Every rule of scene_audit has a cell for each game; a cell names a canary of that game's set
    whose mustFind has the rule, on a scene whose baseline doesn't already hold it (unless the rule is never excused), or says why
    there is none; no cell for a rule that isn't one."""
    audit = None
    if rules is None or absolute is None:
        audit = load_audit()
    rules = rules if rules is not None else audit.RULES
    absolute = absolute if absolute is not None else audit.ABSOLUTE
    table = table if table is not None else load_json(TABLE)
    sets = sets if sets is not None else {g: load_json(os.path.join(HERE, f)) for g, f in SETS.items()}
    baselines = baselines if baselines is not None else {g: load_json(os.path.join(HERE, f)) for g, f in BASELINES.items()}
    problems = []
    cells = table.get('rules') or {}
    for rule in rules:
        if rule not in cells:
            problems.append(f'{rule}: no row in the table (a rule needs a canary, or a reason per game why none)')
            continue
        for game in GAMES:
            cell = cells[rule].get(game)
            if cell is None:
                problems.append(f'{rule} on {game}: no cell')
                continue
            name = canary_of(cell)
            if not name:
                if not (isinstance(cell, dict) and cell.get('none')):
                    problems.append(f'{rule} on {game}: neither a canary nor why there is none')
                continue
            canary = next((c for c in sets[game].get('canaries') or [] if c.get('name') == name), None)
            if canary is None:
                problems.append(f'{rule} on {game}: the canary {name} is not in {SETS[game]}')
                continue
            if rule not in (canary.get('mustFind') or []):
                problems.append(f'{rule} on {game}: the canary {name} does not list it in mustFind')
            entries = [s for s in sets[game].get('scenes') or [] if s.get('key') == canary.get('key')]
            index = int(canary.get('entry') or 0)
            entry_id = entries[index].get('id') if index < len(entries) else None
            held = baseline_findings(baselines[game], canary.get('key', ''), entry_id)
            if rule in held and rule not in absolute:
                problems.append(f"{rule} on {game}: the canary {name}'s scene has it in its baseline already: it proves nothing")
    for rule in cells:
        if rule not in rules:
            problems.append(f'{rule}: in the table but not a rule of scene_audit.py')
    # Two entries of one conversation each need their own `id` (else the later play hides the other's findings: lane RUNS2).
    for game in GAMES:
        by_key = {}
        for s in (sets.get(game) or {}).get('scenes') or []:
            by_key.setdefault(s.get('key'), []).append(s.get('id'))
        for key, ids in by_key.items():
            if len(ids) > 1 and (None in ids or len(set(ids)) != len(ids)):
                problems.append(f'{SETS[game]}: {len(ids)} entries play {key}: each needs its own `id` (its baseline key)')
    return problems


def plan(game, table=None):
    """{canary: [rules it proves]} for one game, in the table's order."""
    table = table if table is not None else load_json(TABLE)
    out = {}
    for rule, cells in (table.get('rules') or {}).items():
        name = canary_of(cells.get(game))
        if name:
            out.setdefault(name, []).append(rule)
    return out


BROKEN = re.compile(r'BROKEN RUN \((?P<breaks>.*)\): (?:caught by (?P<hits>.*)|BLIND)')


def results_from_log(text, game_set):
    """ME1's runner output into result rows: each `BROKEN RUN (<breaks>): caught by a, b` line, its canary by its breaks text."""
    by_breaks = {c.get('breaks'): c.get('name') for c in game_set.get('canaries') or []}
    rows = []
    for line in text.splitlines():
        m = BROKEN.search(line)
        if not m:
            continue
        hits = [h.strip() for h in (m.group('hits') or '').split(',') if h.strip()]
        rows.append({'canary': by_breaks.get(m.group('breaks'), m.group('breaks')), 'caught': hits, 'found': hits})
    return rows


def report(game, rows, table=None, only=None):
    """(lines, quiet): per rule of the game's table its canary and whether that canary's run found it; quiet are the rules whose
    canary ran and did not find it, or never ran. `only`: the canaries asked for (scene-audit-canaries.ps1 -Rule): the other
    rules' canaries were not asked to run, so they are left out, not counted quiet (lane RUNS1: every -Rule run exited 1)."""
    table = table if table is not None else load_json(TABLE)
    ran = {}
    for row in rows:
        ran.setdefault(row.get('canary'), set()).update(row.get('caught') or [])
        ran[row.get('canary')].update(row.get('found') or [])
    lines, quiet = [], []
    for rule, cells in (table.get('rules') or {}).items():
        cell = cells.get(game)
        name = canary_of(cell)
        if not name:
            why = cell.get('none') if isinstance(cell, dict) else '?'
            lines.append(f'  {rule:22} no canary: {why}')
            continue
        if only is not None and name not in only:
            continue
        if name not in ran:
            lines.append(f'  {rule:22} {name:26} NOT RUN')
            quiet.append(rule)
        elif rule in ran[name]:
            lines.append(f'  {rule:22} {name:26} fired')
        else:
            lines.append(f'  {rule:22} {name:26} QUIET (found: {", ".join(sorted(ran[name])) or "nothing"})')
            quiet.append(rule)
    return lines, quiet


def main(argv):
    if not argv or argv[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    verb = argv[0]
    args = dict(zip(argv[1::2], argv[2::2]))
    if verb == 'check':
        problems = check()
        for p in problems:
            print('PROBLEM:', p)
        table = load_json(TABLE)
        for game in GAMES:
            names = plan(game, table)
            covered = sum(len(r) for r in names.values())
            print(f'{game}: {covered} of {len(table["rules"])} rules have a canary ({len(names)} canaries)')
        return 1 if problems else 0
    game = args.get('--game', 'LE2')
    if verb == 'plan':
        for name, rules in plan(game).items():
            print(f'{name}: {", ".join(rules)}')
        return 0
    if verb == 'report':
        rows = []
        if args.get('--results') and os.path.exists(args['--results']):
            with open(args['--results'], encoding='utf-8-sig') as f:
                rows += [json.loads(line) for line in f if line.strip()]
        if args.get('--log') and os.path.exists(args['--log']):
            with open(args['--log'], encoding='utf-8-sig', errors='replace') as f:
                rows += results_from_log(f.read(), load_json(os.path.join(HERE, SETS[game])))
        only = [n for n in args['--only'].split(',') if n] if args.get('--only') else None
        lines, quiet = report(game, rows, only=only)
        print(f'##### {game}: rule -> canary -> fired')
        for line in lines:
            print(line)
        print(f"{game}: {'every rule with a canary fired' if not quiet else f'{len(quiet)} rules stayed quiet: ' + ', '.join(quiet)}")
        return 1 if quiet else 0
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

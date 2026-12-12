# SPDX-License-Identifier: MIT
"""The first-person scoreboard: per game, by distinct scene, how many judged scenes are playable and clean, and which classes
keep the rest from it (the second first-person block, docs/first-person-quality-block-plan.md section 4).

- judged: a scene with at least one play whose last stance record has the player's eyes.
- playable (the owner's metric, 2026-12-04): some play of the scene with no finding in scene_audit.ABSOLUTE and none of
  severity 3.
- clean: some playable play with none of the composition classes (face-off-you, in-a-line, too-close, speaker-behind).
- repeatedClean: at least two plays, all clean. Mixed results stay visible even after a successful retry.
  Counts describe the selected window, which can contain different builds, starts and deliberate canaries.
- a class's count: the playable scenes with that class in some play; the unplayable scenes by the rule that blocks them.

  python tools/scene-scoreboard.py                       # since 2026-11-28, every game
  python tools/scene-scoreboard.py --after 2026-12-06T02:00 --games LE2   # only plays after a change (an A/B's after side)
  python tools/scene-scoreboard.py --json                # the numbers the session ledger's tick keeps
  python tools/scene-scoreboard.py --list in-a-line      # the scenes of one class, with their plays
"""
import argparse
import collections
import datetime
import importlib.util
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAMES = ('LE1', 'LE2', 'LE3')
COMPOSITION = ('face-off-you', 'in-a-line', 'too-close', 'speaker-behind')
SINCE = datetime.datetime(2026, 11, 28)


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    mod = importlib.util.module_from_spec(spec)
    sys.modules.setdefault(name, mod)
    spec.loader.exec_module(mod)
    return mod


def plays_by_scene(records, audit):
    """{scene name: [(time, {rule: max severity})]} from stance records, judged plays only."""
    scenes = collections.defaultdict(list)
    for key, recs in audit.group(records).items():
        if not recs[-1].get('player', {}).get('eyes'):
            continue
        rules = {}
        for f in audit.findings(recs):
            rules[f['rule']] = max(rules.get(f['rule'], 0), f['severity'])
        people = [p for st in recs for p in st.get('people', [])]
        if any(p.get('light') is not None for p in people):
            rules['_light'] = 0  # (the play's records carry the people's light: relit is judged in it)
        if any((p.get('light') or {}).get('custom') and not p.get('hidden') for p in people):  # ME1 writes null (no light read)
            rules['_custom'] = 0  # (someone stood in a director's light, in sight or not: what an A/B of the light compares)
        scenes[key[2]].append((recs[0].get('_at'), rules))
    return scenes


def blocking(rules, absolute):
    return {r for r, s in rules.items() if r in absolute or s >= 3}


def board(scenes, absolute):
    """The numbers of one game from plays_by_scene's answer."""
    playable, clean = set(), set()
    blocked = collections.Counter()
    classes = collections.Counter()
    repeated_clean = mixed_clean = mixed_blocking = single_clean = 0
    recurring = collections.Counter()
    for name, plays in scenes.items():
        ok = [rules for _, rules in plays if not blocking(rules, absolute)]
        clean_count = sum(not set(COMPOSITION).intersection(rules) for rules in ok)
        repeated_clean += len(plays) >= 2 and clean_count == len(plays)
        single_clean += len(plays) == clean_count == 1
        mixed_clean += 0 < clean_count < len(plays)
        mixed_blocking += 0 < len(ok) < len(plays)
        hits = collections.Counter(rule for _, rules in plays for rule in blocking(rules, absolute))
        recurring.update(rule for rule, count in hits.items() if count >= 2)
        if ok:
            playable.add(name)
            if clean_count:
                clean.add(name)
            seen = set().union(*(set(rules) for _, rules in plays))
            for c in COMPOSITION:
                if c in seen:
                    classes[c] += 1
        else:
            for r in set().union(*(blocking(rules, absolute) for _, rules in plays)):
                blocked[r] += 1
    # The level's light (the block's phase 2): judged scenes whose last play has someone in sight relit (records since 12-06
    # carry each person's light; older plays never show it, so this counts only what was measured).
    # The markers are present-or-absent (their value is 0): test membership, never truth (a .get() counted nothing, 12-06).
    last = [max(plays, key=lambda p: p[0] or 0)[1] for plays in scenes.values()]
    relit = sum(1 for rules in last if 'relit' in rules)
    lit_judged = sum(1 for rules in last if '_light' in rules)
    director_lit = sum(1 for rules in last if '_custom' in rules)
    return {'judged': len(scenes), 'playable': len(playable), 'clean': len(clean), 'relit': relit, 'lightJudged': lit_judged,
            'directorLit': director_lit,
            'repeatedClean': repeated_clean, 'singleClean': single_clean, 'mixedClean': mixed_clean,
            'mixedBlocking': mixed_blocking, 'recurringBlockers': dict(recurring.most_common()),
            'plays': sum(len(p) for p in scenes.values()),
            'unplayable': dict(blocked.most_common()), 'composition': {c: classes.get(c, 0) for c in COMPOSITION}}


def scoreboard(since=SINCE, until=None, games=GAMES):
    sw = _load('scene_sweep', 'scene-sweep.py')
    audit = _load('scene_audit', 'scene_audit.py')
    until = until or datetime.datetime.now()
    out, detail = {}, {}
    for g in games:
        scenes = plays_by_scene(sw.read_stances(sw.STANCES, since, until, g), audit)
        out[g] = board(scenes, audit.ABSOLUTE)
        detail[g] = scenes
    out['all'] = {k: sum(out[g][k] for g in games) for k in
                  ('judged', 'playable', 'clean', 'plays', 'repeatedClean', 'singleClean', 'mixedClean', 'mixedBlocking')}
    return out, detail, audit


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--since', default=SINCE.isoformat())
    p.add_argument('--after', help='count only plays after this time (overrides --since)')
    p.add_argument('--games', nargs='*', default=list(GAMES))
    p.add_argument('--json', action='store_true')
    p.add_argument('--list', help='a class or a blocking rule: list its scenes and their plays')
    a = p.parse_args(argv)
    since = datetime.datetime.fromisoformat(a.after or a.since)
    out, detail, audit = scoreboard(since, None, tuple(a.games))
    if a.json:
        print(json.dumps(out))
        return 0
    print(f'scoreboard since {since.isoformat(timespec="minutes")} (by distinct scene)')
    for g in a.games:
        b = out[g]
        print(f"{g}: judged {b['judged']} ({b['plays']} plays), playable {b['playable']}, clean {b['clean']}")
        print(f"   clean at least once: {b['repeatedClean']} repeated all clean, {b['singleClean']} single play, "
              f"{b['mixedClean']} mixed. Both blocked and playable: {b['mixedBlocking']}")
        print(f"   blockers in two or more plays of the same scene: {b['recurringBlockers'] or 'none'}")
        print(f"   unplayable by rule: {b['unplayable'] or 'none'}")
        print(f"   playable scenes with a composition class: {b['composition']}")
        print(f"   relit in the last play: {b['relit']} of {b['lightJudged']} scenes whose records carry the light "
              f"({b['directorLit']} with someone in a director's light, in sight or not)")
    t = out['all']
    print(f"all: judged {t['judged']}, playable {t['playable']}, clean {t['clean']}")
    if a.list:
        print(f'\nscenes with {a.list}:')
        for g in a.games:
            for name, plays in sorted(detail[g].items()):
                hits = [(at, rules) for at, rules in plays if a.list in rules]
                if hits:
                    when = ', '.join(at.strftime('%m-%d %H:%M') if at else '?' for at, _ in hits)
                    blocked = any(blocking(r, audit.ABSOLUTE) for _, r in plays) and not any(
                        not blocking(r, audit.ABSOLUTE) for _, r in plays)
                    print(f"  {g} {name}: {len(hits)} of {len(plays)} plays ({when}){' UNPLAYABLE' if blocked else ''}")
    return 0


if __name__ == '__main__':
    sys.exit(main())

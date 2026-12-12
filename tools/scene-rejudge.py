# SPDX-License-Identifier: MIT
"""Re-judge every recorded play with the judge before and after a change (tools/scene_audit.py at a git ref against the working
copy), no game: which findings a judge change clears and which it adds, by rule, scene and person. The way to show what a rule
change does before landing it (2026-12-11: the owner's held-pose rule cleared 44 face-off-you findings over the records since
2026-11-20). The records are the stance records (%LOCALAPPDATA%/MEVR/stances; tools/scene-sweep.py read_stances), grouped into
plays by scene_audit.group; a play is judged when its last record has the player's eyes.

  python -I tools/scene-rejudge.py [--old HEAD] [--since 2026-11-20] [--games LE1,LE2,LE3] [--rule face-off-you] [--top 25]
  python -I tools/scene-rejudge.py self-test
"""
import argparse
import collections
import datetime
import importlib.util
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..'))


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def judge_at(ref, folder):
    """scene_audit.py as committed at `ref`, loaded from a copy in `folder`."""
    text = subprocess.run(['git', '-C', REPO, 'show', f'{ref}:tools/scene_audit.py'], capture_output=True, text=True,
                          encoding='utf-8', check=True).stdout
    path = os.path.join(folder, 'scene_audit_at_ref.py')
    with open(path, 'w', encoding='utf-8', newline='') as f:
        f.write(text)
    return _load('scene_audit_at_ref', path)


def compare(old, new, groups, rules=None):
    """{rule: (cleared Counter, added Counter, kept Counter)} keyed by (conversation, who), and the plays judged."""
    out = collections.defaultdict(lambda: (collections.Counter(), collections.Counter(), collections.Counter()))
    plays = 0
    for g in groups.values():
        if not g or not g[-1]['player'].get('eyes'):
            continue
        plays += 1
        conv = g[-1].get('conversation', '?')
        a = {(f['rule'], f['who']) for f in old.findings(g)}
        b = {(f['rule'], f['who']) for f in new.findings(g)}
        for rule, who in a | b:
            if rules and rule not in rules:
                continue
            cleared, added, kept = out[rule]
            if (rule, who) not in b:
                cleared[(conv, who)] += 1
            elif (rule, who) not in a:
                added[(conv, who)] += 1
            else:
                kept[(conv, who)] += 1
    return out, plays


def report(game, out, plays, top, say=print):
    say(f'{game}: {plays} plays judged')
    for rule in sorted(out):
        cleared, added, kept = out[rule]
        if not cleared and not added:
            continue
        say(f'  {rule}: cleared {sum(cleared.values())}, added {sum(added.values())}, kept {sum(kept.values())}')
        for label, c in (('cleared', cleared), ('added', added)):
            for (conv, who), n in c.most_common(top):
                say(f'     {label:8} {conv} {who} x{n}')


def self_test():
    """The same judge on both sides changes nothing; a judge that drops a rule shows it cleared."""
    new = _load('scene_audit', os.path.join(HERE, 'scene_audit.py'))
    eyes = [0.0, 0.0, 160.0]
    person = {'name': 'Chorban', 'at': [150.0, 0.0, 0.0], 'head': [150.0, 0.0, 170.0], 'yaw': 180.0, 'role': 'speaker',
              'squad': False, 'shepard': False, 'hidden': False,
              'face': {'yaw': 180.0, 'toYouDeg': 50.0, 'toShepardDeg': 50.0}, 'gameLook': {'target': 'Shepard', 'rank': 99999}}
    shep = {'name': 'Shepard', 'at': [-8.0, 0.0, 0.0], 'head': [-8.0, 0.0, 165.0], 'yaw': 0.0, 'shepard': True, 'hidden': False,
            'role': 'listener'}
    recs = [{'conversation': 'test_dlg', 'number': 1, 'tag': tag, 'seconds': t, 'opening': 'walk in', 'staged': False,
             '_file': f'2026-11-12_20-00-{int(t):02d}-000-1-test_dlg-{tag}.json',
             'player': {'at': [43.0, 0.0, 18.0], 'yaw': 0.0, 'eyes': eyes, 'bodyFromEyesM': 0.08, 'detached': False, 'turnedDeg': 0.0},
             'people': [shep, dict(person)], 'walkAlong': None} for t, tag in ((0.0, 'begin'), (2.0, 'opening'), (4.0, 'line-1'))]
    groups = new.group(recs)
    out, plays = compare(new, new, groups)
    ok = plays == 1 and all(not c and not a for c, a, _ in out.values()) and 'face-off-you' in out
    lenient = type('Lenient', (), {'findings': staticmethod(lambda g: [f for f in new.findings(g) if f['rule'] != 'face-off-you'])})
    out2, _ = compare(new, lenient, groups)
    ok = ok and sum(out2['face-off-you'][0].values()) == 1
    print('scene-rejudge self-test: ' + ('ok' if ok else 'FAILED'))
    return 0 if ok else 1


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ['self-test']:
        return self_test()
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--old', default='HEAD', help='the git ref of the judge before (default HEAD: the working copy against it)')
    p.add_argument('--since', default='2026-11-20')
    p.add_argument('--games', default='LE1,LE2,LE3')
    p.add_argument('--rule', action='append', help='only these rules (repeatable)')
    p.add_argument('--top', type=int, default=25)
    p.add_argument('--stances', default=os.path.join(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'stances'))
    a = p.parse_args(argv)
    new = _load('scene_audit', os.path.join(HERE, 'scene_audit.py'))
    sw = _load('scene_sweep', os.path.join(HERE, 'scene-sweep.py'))
    since = datetime.datetime.strptime(a.since, '%Y-%m-%d')
    with tempfile.TemporaryDirectory(prefix='mevr-rejudge-') as folder:
        old = judge_at(a.old, folder)
        for game in a.games.split(','):
            recs = sw.read_stances(a.stances, since, datetime.datetime.now(), game)
            out, plays = compare(old, new, new.group(recs), set(a.rule) if a.rule else None)
            report(game, out, plays, a.top)
    return 0


if __name__ == '__main__':
    sys.exit(main())

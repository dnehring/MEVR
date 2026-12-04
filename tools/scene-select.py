# SPDX-License-Identifier: MIT
"""Which first-person scene checks a change calls for (research/114 section 9, 2026-12-03: the owner, "far too slow"): instead of
every game's whole regression set after every change, each game's checks are picked from what changed since its baseline was
written, by rule:

    a change to the judge alone (tools/scene_audit.py, tools/conversation-stance.py)   judge the baseline's own run again, no game
    a change to that game's runners (the players, the sequels' runner scripts)        a smoke: the set's first scene
    a change to that game's set, or to the scene code it runs                         its whole set
    other mod code (src/ outside the scene and body code, CMake, external/)           a smoke on every game
    words and everything else (docs, research, notes, tests, other tools, baselines)  nothing

    python -I tools/scene-select.py [--games LE1,LE2,LE3] [--since <commit>] [--full] [--json]

--since: one commit for every game (default: each game's baseline's last commit, `git log -1 -- <baseline>`); the working tree's
changes count too (staged, unstaged and untracked files). --full: every game's whole set. tools/scene-check.ps1 runs what this picks.
A judge-only change needs the baseline's run (`since` and `written` in the baseline file, conversation-stance.py --baseline-write
since 2026-12-03): a baseline without them is played whole instead. Tests: tests/SceneSelectTests.py (ctest mevr-scene-select).
"""
import argparse
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
GAMES = ('LE1', 'LE2', 'LE3')
SEQUELS = ('LE2', 'LE3')
SET = {'LE1': 'tools/conversation-audit-set.json', 'LE2': 'tools/conversation-audit-set-le2.json',
       'LE3': 'tools/conversation-audit-set-le3.json'}
BASELINE = {'LE1': 'tools/conversation-audit-baseline.json', 'LE2': 'tools/conversation-audit-baseline-le2.json',
            'LE3': 'tools/conversation-audit-baseline-le3.json'}

# The code every game's scenes run (the world mode's shared core, the cinema screen, Thespian, scene actions, the body the player sees
# and the eyes): a change here plays each game's whole set.
SCENE_SHARED = (r'^src/core/vr/(ConversationWorld|ConversationExit|ConversationPresence|SceneAction|SceneContinuity|SceneTrailRing|'
                r'SceneCaptureScope|WalkIn|WalkGuard|StageOnce|CineScreen|Thespian|WheelCrop|TransitionFade|PresentationHold|'
                r'WorldViewHold|Floor|FloorLock|ArmShell)'
                r'|^src/game/(Thespian|SceneAction\.|SceneActionTable|SceneCaptureRig|SceneLighting|SceneWaits|AuthoredMoment|'
                r'ConversationExit|ConversationFlow|ConversationWalk\.|ActedOn|Body|ArmIk|HandContact|HeadTracking|ViewAnchor|Player\.|'
                r'Fingers|FocusPause|DepthOfFieldHold)'
                r'|^src/engine/(ConversationHooks|ScenePose|BonePose|Skeleton|BodyBounds)'
                r'|^src/plugin/(ConversationWorld|ConversationUi|CineScreen|SequelCinema|Thespian|WheelPanel|TransitionFade|'
                r'PresentationHold|FloorLock|CinemaBackdrop)'
                r'|^src/halcyon/MevrSeams')

# (pattern, games, what): the first that matches a path decides it.
RULES = (
    (r'^(docs|research|notes|assets|reference|mods|scratch|tests)/|\.md$|^\.[^/]+(/|$)|^(LICENSE|LICENSES/|NOTICE)', (), 'none'),
    (r'^tools/(scene_audit|conversation-stance)\.py$', GAMES, 'judge'),
    (r'^tools/conversation-audit-set\.json$', ('LE1',), 'full'),
    (r'^tools/conversation-audit-set-le2\.json$', ('LE2',), 'full'),
    (r'^tools/conversation-audit-set-le3\.json$', ('LE3',), 'full'),
    (r'^tools/(conversation-audit|conversation-from-save|fake-headset-session|fake-headset|make-walk-recording|replay|snapshot)'
     r'\.(ps1|py)$', ('LE1',), 'smoke'),
    (r'^tools/(sequel-conversation-audit|steer-common)\.ps1$', SEQUELS, 'smoke'),
    (r'^tools/le2-halcyon-run/(conversation-world|conversation-walk|line-pace|load|load-common|prep|launch|finish|restore|'
     r'session-common|lock-budget|run-lock)\.ps1$', SEQUELS, 'smoke'),
    (r'^tools/(common|console)\.ps1$', GAMES, 'smoke'),
    (r'^tools/', (), 'none'),   # every other tool runs outside the scenes (the baselines themselves included)
    (r'^src/halcyon/le1/', ('LE1',), 'full'),
    (r'^src/halcyon/le2/', ('LE2',), 'full'),
    (r'^src/halcyon/le3/', ('LE3',), 'full'),
    (r'^src/game/(ConversationWorld|ConversationContinuityLe1|ConversationWalkLe1|SceneActionLe1)', ('LE1',), 'full'),
    (r'^src/game/(Sequel(ConversationWorld|Circle|ConversationUi|Look|Walk|Continuity)|SceneActionSequel)', SEQUELS, 'full'),
    (SCENE_SHARED, GAMES, 'full'),
    (r'^src/(install|loader|voice)/', (), 'none'),   # the installer, the bink loader, the voice DLL: not in a scene run
    (r'.', GAMES, 'smoke'),   # other mod code, the build, the submodules: each game's smoke
)
ORDER = ('none', 'judge', 'smoke', 'full')


def classify(path):
    """(games, what) for one changed path (forward slashes, from the repository's root)."""
    path = path.replace('\\', '/')
    for pattern, games, what in RULES:
        if re.search(pattern, path):
            return games, what
    return GAMES, 'smoke'


def git(*args):
    r = subprocess.run(['git', '-C', ROOT] + list(args), capture_output=True, text=True, encoding='utf-8')
    if r.returncode != 0:
        raise RuntimeError(f"git {' '.join(args)}: {r.stderr.strip()}")
    return r.stdout


def changed_since(commit):
    """Paths changed since a commit: its diff with the working tree (staged and not) and the untracked files; a submodule's own
    uncommitted state is not a change (the checkout's dirty external/freetype)."""
    paths = set(git('diff', '--name-only', '--ignore-submodules=dirty', commit).splitlines())
    paths |= {p for p in git('ls-files', '--others', '--exclude-standard').splitlines() if re.match(r'(src|tools|cmake)/|CMakeLists\.txt$', p)}
    return sorted(p for p in paths if p)


def baseline_commit(game):
    out = git('log', '-1', '--format=%H', '--', BASELINE[game]).strip()
    return out or None


def first_scene(game, root=ROOT):
    with open(os.path.join(root, SET[game]), encoding='utf-8') as f:
        s = json.load(f)['scenes'][0]
    return f"{s['key']}#{s['id']}" if s.get('id') else s['key']


def baseline_run(game, root=ROOT):
    """The baseline's own run (since, and until or written) or None (a baseline written before they were kept, or no baseline)."""
    path = os.path.join(root, BASELINE[game])
    if not os.path.exists(path):
        return None
    with open(path, encoding='utf-8') as f:
        doc = json.load(f)
    if not doc.get('since') or not doc.get('written'):
        return None
    # `until`: a baseline written from an earlier run judged again ends its window there, not at the time it was written.
    return {'since': doc['since'], 'until': doc.get('until') or doc['written'], 'pace': doc.get('pace')}


def select(game, changed, run=None, smoke=None, full=False):
    """What one game's checks are: {'what': none|judge|smoke|full|judge+smoke, 'why': [(path, what)], 'judge': run or None,
    'only': the smoke's scene or None}."""
    why = []
    want = set()
    for path in changed:
        games, what = classify(path)
        if game in games and what != 'none':
            want.add(what)
            why.append((path, what))
    if full:
        want = {'full'}
        why.append(('--full', 'full'))
    if 'judge' in want and run is None and 'full' not in want:
        want.discard('judge')
        want.add('full')
        why.append(("(the baseline names no run to judge again: written before 2026-12-03's baselines kept it)", 'full'))
    if 'full' in want:
        return {'what': 'full', 'why': why, 'judge': None, 'only': None}
    what = '+'.join(w for w in ('judge', 'smoke') if w in want) or 'none'
    return {'what': what, 'why': why, 'judge': run if 'judge' in want else None, 'only': smoke if 'smoke' in want else None}


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--games', default='LE1,LE2,LE3')
    ap.add_argument('--since')
    ap.add_argument('--full', action='store_true')
    ap.add_argument('--json', action='store_true')
    a = ap.parse_args(argv)
    games = [g for g in GAMES if g in a.games.upper().replace(' ', '').split(',')]
    out = {}
    for game in games:
        since = a.since or baseline_commit(game)
        if not since:
            out[game] = {'what': 'full', 'why': [('(no baseline committed)', 'full')], 'judge': None, 'only': None, 'since': None}
            continue
        pick = select(game, changed_since(since), baseline_run(game), first_scene(game), a.full)
        pick['since'] = since
        out[game] = pick
    if a.json:
        print(json.dumps(out, indent=1))
        return 0
    for game, pick in out.items():
        print(f"{game}: {pick['what']} (changes since {(pick['since'] or '-')[:10]})"
              + (f"; judge the baseline's run {pick['judge']['since']} to {pick['judge']['until']} again" if pick['judge'] else '')
              + (f"; smoke: {pick['only']}" if pick['only'] else ''))
        for path, what in sorted(pick['why'], key=lambda w: -ORDER.index(w[1]))[:12]:
            print(f"  {what:5} {path}")
        if len(pick['why']) > 12:
            print(f"  ... and {len(pick['why']) - 12} more")
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

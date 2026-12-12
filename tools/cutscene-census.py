# SPDX-License-Identifier: MIT
"""The cutscene census (research/85): every level matinee of ME1 that takes the camera (a SeqAct_Interp with a director track,
outside conversations), what it shows and what it does, sorted into kinds by rule, never per scene, for the first-person
treatments the owner chooses between (the 3D screen, a window in the room, skipped with its effects kept, a live encounter).

Reads the JSON lines the hands census writes (`conversation-scan <BioGame> <out.jsonl> --hands-census --game LE1`;
tools/conversation-scan/README.md): each scene's groups, tracks, director cuts (`cutList`), move tracks' places (`moveAt`,
`moveTo`), an imported cutscene's root positions per animation key (`rootAt`, `rootTo`: ANIMCUTSCENE_* sequences keep their
actors' move tracks at the level's origin and carry their places in the animations), the actors' placed locations (`at`), the
events before it (`upstream`, with a trigger's or a use's `originatorAt`) and what follows it out of its sequence (`after`).

  python tools/cutscene-census.py summarize <hands.jsonl> [--out <folder>] [--top 6]
      (tools/scene_data.py rebuild --only cutscenes runs it into %LOCALAPPDATA%/MEVR/scene-data/<game>/cutscene)
  python tools/cutscene-census.py show <cutscene folder>/cutscenes.jsonl <text>     the classified cutscenes whose path holds it
  python tools/cutscene-census.py --self-test

Outputs (game data: keep them in scratch/, gitignored): cutscenes.jsonl (one record per cutscene), cutscenes.csv, summary.json.

The rules (research/85 "The rules"):
  - camera places: each director cut's group; its place is the key active at the shot's middle: an imported cutscene's root
    position (a CamNCamera's boom is CamNBoom), else its move track's, else the camera actor's placed location.
  - the place in play: the trigger's or use's originator, the player group's place (not the level's origin), the people the
    scene binds as placed in the level (not at the origin). A shot is far when its camera is more than FAR_M from all of them.
  - kinds, first match: transition (a ride, a drop, a door, an arrival: by name or by a vehicle/streaming/teleport after it
    with no lines), remote footage (far shots fill REMOTE_SHARE of the cut time), story (lines, a plot transition, a
    conversation, the party, an autosave, a codex entry after it), flavour (no lines, no story: an enemy's entrance, an
    effect), other.
"""
import csv, collections, json, math, os, re, sys

FAR_M = 30.0            # ME1's [Cinematics] worldRemoteShotM
REMOTE_SHARE = 0.6
UNITS_PER_M = 100.0
TRANSITION_WORDS = re.compile(r'drop|land(?!mark)|takeoff|take_off|elevator|lift|tram|door|mako|shuttle|flyby|fly_by|dock|arriv|depart|'
                              r'travel|ride|vehicle|airlock|exit|enter|launch|leave|escape|hatch|ramp|transport', re.I)
ENEMY_WORDS = re.compile(r'geth|husk|krogan|thresher|drone|rachni|hopper|stalker|armature|colossus|juggernaut|trooper|destroyer|'
                         r'merc|pirate|cultist|varren|turian_merc|batarian|creeper|sovereign|saren|monster|enemy|ambush|intro', re.I)
STORY_AFTER = re.compile(r'PMExecuteTransition|StartConversation|AddToParty|RemoveFromParty|AutoSave|Codex|Journal|ShowIntroText|EndGame|Credits')
WORLD_AFTER = re.compile(r'StreamingState|LevelStreaming|Teleport|Mako|Vehicle|LoadingMovie')
SPAWN_AFTER = re.compile(r'ActorFactory|Spawn|SetActive|ChangeAI|ChangeStrategy')
PLAYER_GROUP = re.compile(r'^(HMM_|HMF_)?(PC|Player|Shepard)(_|$)', re.I)


def dist(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b))) / UNITS_PER_M


def origin(p):
    return p is None or sum(abs(x) for x in p) < 2.0


def director_cuts(scene):
    for g in scene['groups']:
        if g['class'] != 'InterpGroupDirector':
            continue
        for t in g.get('tracks', []):
            if t['class'] == 'InterpTrackDirector' and t.get('cuts'):
                return t.get('cutList') or []
    return None


def group_places(g, imported, t_mid):
    """The camera's (or an actor's) place at t_mid: (place, how), or (None, why)."""
    if imported:
        for t in g.get('tracks', []):
            keys = [k for k in t.get('anims') or [] if k.get('rootAt') and not origin(k['rootAt'])]
            if keys:
                at = [k for k in keys if k['t'] <= t_mid] or keys[:1]
                k = at[-1]
                f = 0.0 if k['end'] <= k['t'] else min(1.0, max(0.0, (t_mid - k['t']) / (k['end'] - k['t'])))
                return [a + (b - a) * f for a, b in zip(k['rootAt'], k['rootTo'])], 'animation'
    for t in g.get('tracks', []):
        if t['class'] == 'InterpTrackMove' and t.get('moveAt') and not origin(t['moveAt']) and t.get('moveFrame') != 'IMF_RelativeToInitial':
            return t['moveAt'], 'move track'
    for b in g.get('bound') or []:
        if b.get('at') and not origin(b['at']):
            return b['at'], 'placed'
    return None, 'unknown'


def classify(scene):
    cuts = director_cuts(scene)
    if cuts is None:
        return None
    imported = 'ANIMCUTSCENE' in scene['path'].upper()
    groups = {str(g.get('name')).lower(): g for g in scene['groups'] if g.get('name')}
    length = float(scene.get('length') or 0.0)

    # Where it starts.
    ups = scene.get('upstream') or []
    starts = sorted({u['class'].replace('BioSeqEvt_', '').replace('SeqEvent_', '') for u in ups if u['class'] != 'SeqEvent_Console'})
    console_only = bool(ups) and not starts
    refs = [u['originatorAt'] for u in ups if u.get('originatorAt') and not origin(u['originatorAt'])]
    # Shepard: the player's group.
    shepard = {'bound': False, 'animated': False, 'animKeys': 0, 'movedM': 0.0, 'parked': False, 'filmedAt': None}
    people = 0
    enemies = []
    for g in scene['groups']:
        name = str(g.get('name') or '')
        bound = g.get('bound') or []
        player = any(b.get('var') == 'SeqVar_Player' for b in bound) or bool(PLAYER_GROUP.match(name))
        keys = [k for t in g.get('tracks', []) for k in (t.get('anims') or [])]
        moves = [t for t in g.get('tracks', []) if t['class'] == 'InterpTrackMove']
        if player:
            shepard['bound'] = True
            shepard['animKeys'] += len(keys)
            shepard['animated'] = shepard['animated'] or bool(keys)
            for t in moves:
                shepard['movedM'] = max(shepard['movedM'], (t.get('movePathUnits') or 0) / UNITS_PER_M)
                if t.get('moveAt') and not origin(t['moveAt']):
                    refs.append(t['moveAt'])
                elif t.get('moveAt') and imported:
                    shepard['parked'] = True
            for k in keys:
                if imported and k.get('rootAt') and not origin(k['rootAt']):
                    refs.append(k['rootAt'])
                    shepard['filmedAt'] = k['rootAt']
            continue
        for b in bound:
            if b.get('objClass') in ('BioPawn', 'SFXPawn', 'BioPawnBehavior') or (b.get('objClass') or '').endswith('Pawn'):
                people += 1
                if b.get('at') and not origin(b['at']):
                    refs.append(b['at'])
            blob = ' '.join(str(b.get(k) or '') for k in ('tag', 'obj', 'actorType')) + ' ' + ' '.join(b.get('meshes') or [])
            if ENEMY_WORDS.search(name + ' ' + blob) and not re.search(r'cam|boom|light|sound', name, re.I):
                enemies.append(name)
    # The shots: each cut's camera place against the place in play.
    shots = []
    for i, c in enumerate(cuts):
        t0 = float(c.get('t') or 0.0)
        t1 = float(cuts[i + 1]['t']) if i + 1 < len(cuts) else length
        if t1 <= t0:
            continue
        gname = str(c.get('group') or '').lower()
        g = groups.get(gname)
        if imported and gname.endswith('camera') and gname[:-6] + 'boom' in groups:
            g = groups[gname[:-6] + 'boom']
        place, how = group_places(g, imported, (t0 + t1) / 2) if g is not None else (None, 'no group')
        far = None
        nearest = None
        if place is not None and refs:
            nearest = min(dist(place, r) for r in refs)
            far = nearest > FAR_M
        shots.append({'t': round(t0, 2), 's': round(t1 - t0, 2), 'group': c.get('group'), 'how': how,
                      'nearestM': None if nearest is None else round(nearest, 1), 'far': far})
    known = sum(s['s'] for s in shots if s['far'] is not None)
    far_s = sum(s['s'] for s in shots if s['far'])
    remote_share = far_s / known if known > 0 else None
    # Lines and story.
    subtitles = sum(t.get('keyCount') or 0 for g in scene['groups'] for t in g.get('tracks', []) if t['class'] == 'BioEvtSysTrackSubtitles')
    faces = sum(1 for g in scene['groups'] for t in g.get('tracks', []) if t['class'] == 'InterpTrackFaceFX')
    after = scene.get('after') or []
    down = scene.get('downstream') or []
    face_vo = sum(1 for d in down if d['class'] == 'BioSeqAct_FaceOnlyVO')
    movies = sorted({d['class'] for d in down + after if 'Movie' in d['class']})
    story = sorted({a['class'].replace('BioSeqAct_', '') for a in after if STORY_AFTER.search(a['class'])})
    world = sorted({a['class'].replace('BioSeqAct_', '').replace('SeqAct_', '') for a in after if WORLD_AFTER.search(a['class'])})
    spawns = sorted({a['class'].replace('BioSeqAct_', '').replace('SeqAct_', '') for a in after if SPAWN_AFTER.search(a['class'])})
    next_matinee = sum(1 for a in after if a['class'] == 'SeqAct_Interp')
    vo = sum(1 for g in scene['groups'] for t in g.get('tracks', []) if t['class'] == 'InterpTrackSound' and re.search(r'(^|_)vo$', str(t.get('title') or ''), re.I))
    face_lines = sum(t.get('faceSounds') or 0 for g in scene['groups'] for t in g.get('tracks', []) if t['class'] == 'InterpTrackFaceFX')
    lines = max(subtitles, face_lines) + face_vo + vo
    carries = bool(lines or story or spawns or next_matinee)
    # The kind.
    name = cutscene_name(scene)
    words = name + ' ' + scene['package']
    if (TRANSITION_WORDS.search(name) and lines == 0) or (world and lines == 0 and not story):
        kind = 'transition'
    elif remote_share is not None and remote_share >= REMOTE_SHARE:
        kind = 'remote footage'
    elif lines > 0 or story:
        kind = 'story'
    else:
        kind = 'flavour'  # no lines, no story after it: an enemy's entrance (`enemies`), an effect, a look at the place
    return {
        'name': name, 'package': scene['package'], 'path': scene['path'], 'imported': imported, 'lengthS': round(length, 1),
        'starts': starts or (['Console only (a test hook)'] if console_only else ['?']), 'cuts': len(cuts),
        'remoteShare': None if remote_share is None else round(remote_share, 2), 'farthestM': max([s['nearestM'] or 0 for s in shots], default=0),
        'shots': shots, 'subtitles': subtitles, 'faceFx': faces, 'faceOnlyVO': face_vo, 'movies': movies,
        'story': story, 'world': world, 'spawns': spawns, 'nextMatinee': next_matinee, 'people': people,
        'enemies': sorted(set(enemies))[:8], 'enemyEntrance': bool(enemies or ENEMY_WORDS.search(words)), 'voTracks': vo, 'faceLines': face_lines,
        'lines': lines, 'carriesStory': carries, 'shepard': shepard, 'kind': kind,
        'shows': 'footage elsewhere' if kind == 'remote footage' else ('Shepard, animated' if shepard['animated'] and (shepard['filmedAt'] or not shepard['parked']) else 'the place in play'),
    }


def cutscene_name(scene):
    parts = scene['path'].replace('TheWorld.PersistentLevel.Main_Sequence.', '').split('.')
    for p in parts:
        if p.upper().startswith('ANIMCUTSCENE_'):
            return p
    return '.'.join(parts[-3:])


def summarize(argv):
    src = argv[0]
    out = option(argv, '--out', os.path.dirname(src) or '.')
    top = int(option(argv, '--top', '6'))
    seen, rows = set(), []
    for line in open(src, encoding='utf-8'):
        if '"kind":"scene"' not in line.replace(' ', '') or '"inConversation":false' not in line.replace(' ', ''):
            continue
        r = json.loads(line)
        if re.search(r'_QAP$|_TEST|_DEBUG', r['package'], re.I):
            continue  # the QA packages' metrics cameras and test levels
        key = (r['package'].upper(), r['path'])
        if key in seen:
            continue
        seen.add(key)
        c = classify(r)
        if c:
            rows.append(c)
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'cutscenes.jsonl'), 'w', encoding='utf-8') as f:
        for c in rows:
            f.write(json.dumps(c) + '\n')
    with open(os.path.join(out, 'cutscenes.csv'), 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f)
        w.writerow(['kind', 'shows', 'name', 'package', 'lengthS', 'starts', 'cuts', 'remoteShare', 'farthestM', 'subtitles', 'faceOnlyVO',
                    'story', 'world', 'spawns', 'shepardAnimated', 'shepardParked', 'enemies'])
        for c in rows:
            w.writerow([c['kind'], c['shows'], c['name'], c['package'], c['lengthS'], ' '.join(c['starts']), c['cuts'], c['remoteShare'], c['farthestM'],
                        c['subtitles'], c['faceOnlyVO'], ' '.join(c['story']), ' '.join(c['world']), ' '.join(c['spawns']),
                        c['shepard']['animated'], c['shepard']['parked'], ' '.join(c['enemies'])])
    kinds = collections.Counter(c['kind'] for c in rows)
    summary = {'cutscenes': len(rows), 'imported': sum(c['imported'] for c in rows), 'kinds': dict(kinds),
               'shepardAnimated': sum(c['shepard']['animated'] for c in rows),
               'shows': dict(collections.Counter(c['shows'] for c in rows)),
               'carriesStory': {k: sum(1 for c in rows if c['kind'] == k and c['carriesStory']) for k in kinds},
               'enemyEntrance': {k: sum(1 for c in rows if c['kind'] == k and c['enemyEntrance']) for k in kinds},
               'starts': dict(collections.Counter(s for c in rows for s in c['starts']).most_common(12)),
               'withLines': sum(1 for c in rows if c['subtitles'] or c['faceOnlyVO']),
               'consoleOnly': sum(1 for c in rows if c['starts'][0].startswith('Console')),
               'seconds': {k: round(sum(c['lengthS'] for c in rows if c['kind'] == k)) for k in kinds},
               'examples': {k: [f"{c['name']} ({c['package']}, {c['lengthS']} s)" for c in sorted((c for c in rows if c['kind'] == k), key=lambda c: -c['lengthS'])[:top]] for k in kinds}}
    with open(os.path.join(out, 'summary.json'), 'w', encoding='utf-8') as f:
        json.dump(summary, f, indent=1)
    print(json.dumps({k: v for k, v in summary.items() if k != 'examples'}, indent=1))
    for k, ex in summary['examples'].items():
        print(f"{k}:")
        for e in ex:
            print(f"   {e}")
    return 0


def show(argv):
    for line in open(argv[0], encoding='utf-8'):
        c = json.loads(line)
        if argv[1].lower() in (c['path'] + c['package']).lower():
            print(json.dumps({k: v for k, v in c.items() if k != 'shots'}))
            for s in c['shots']:
                print('   ', s)
    return 0


def option(argv, name, default=None):
    return argv[argv.index(name) + 1] if name in argv and argv.index(name) + 1 < len(argv) else default


def self_test():
    cam = lambda name, at: {'class': 'InterpGroup', 'name': name, 'tracks': [{'class': 'InterpTrackMove', 'moveAt': at, 'moveTo': at}]}
    director = {'class': 'InterpGroupDirector', 'tracks': [{'class': 'InterpTrackDirector', 'cuts': 2,
                                                             'cutList': [{'t': 0, 'group': 'Near'}, {'t': 4, 'group': 'Far'}]}]}
    person = {'class': 'InterpGroup', 'name': 'Anderson', 'bound': [{'var': 'SeqVar_Object', 'objClass': 'BioPawn', 'at': [1000, 0, 0]}], 'tracks': []}
    base = {'kind': 'scene', 'package': 'BIOA_TEST', 'path': 'TheWorld.PersistentLevel.Main_Sequence.Test.SeqAct_Interp_0', 'length': 10,
            'upstream': [{'class': 'SeqEvent_Touch', 'originatorAt': [1000, 100, 0]}], 'after': [], 'downstream': []}
    # Mostly a camera 50 m off: remote footage (6 s of 10 far).
    s = dict(base, groups=[director, person, cam('Near', [1100, 0, 0]), cam('Far', [6000, 0, 0])])
    c = classify(s)
    assert c['kind'] == 'remote footage' and c['remoteShare'] == 0.6, c
    # Near cameras with a plot transition after: story.
    s = dict(base, groups=[director, person, cam('Near', [1100, 0, 0]), cam('Far', [1200, 0, 0])],
             after=[{'class': 'BioSeqAct_PMExecuteTransition'}])
    assert classify(s)['kind'] == 'story'
    # No lines, no story, a geth: flavour.
    geth = {'class': 'InterpGroup', 'name': 'Geth01', 'bound': [{'var': 'SeqVar_Object', 'objClass': 'BioPawn', 'at': [1500, 0, 0], 'tag': 'geth'}], 'tracks': []}
    s = dict(base, groups=[director, geth, cam('Near', [1100, 0, 0]), cam('Far', [1200, 0, 0])])
    assert classify(s)['kind'] == 'flavour'
    # A streaming change after it and no lines: a transition.
    s = dict(base, groups=[director, cam('Near', [1100, 0, 0]), cam('Far', [1200, 0, 0])], after=[{'class': 'BioSeqAct_SetStreamingState'}])
    assert classify(s)['kind'] == 'transition'
    # An imported cutscene: the boom's root carries the camera; the player parked at the origin is no place in play.
    boom = {'class': 'InterpGroup', 'name': 'Cam0Boom', 'tracks': [{'class': 'InterpTrackAnimControl', 'anims': [
        {'t': 0, 'end': 10, 'rootAt': [9000, 0, 0], 'rootTo': [9000, 0, 0]}]}]}
    pc = {'class': 'InterpGroup', 'name': 'PC_', 'bound': [{'var': 'SeqVar_Player'}], 'tracks': [
        {'class': 'InterpTrackMove', 'moveAt': [0, 0, 0], 'moveTo': [0, 0, 0]},
        {'class': 'InterpTrackAnimControl', 'anims': [{'t': 0, 'end': 10}]}]}
    d2 = {'class': 'InterpGroupDirector', 'tracks': [{'class': 'InterpTrackDirector', 'cuts': 1, 'cutList': [{'t': 0, 'group': 'Cam0Camera'}]}]}
    s = dict(base, path='TheWorld.PersistentLevel.Main_Sequence.X.ANIMCUTSCENE_TEST.SeqAct_Interp_0', groups=[d2, pc, person, boom])
    c = classify(s)
    assert c['kind'] == 'remote footage' and c['shepard']['animated'] and c['shepard']['parked'], c
    print('cutscene-census self-test: 5 of 5 passed')
    return 0


def main(argv):
    if argv[1:2] == ['--self-test']:
        return self_test()
    if len(argv) < 3 or argv[1] not in ('summarize', 'show'):
        print(__doc__)
        return 2
    return {'summarize': summarize, 'show': show}[argv[1]](argv[2:])


if __name__ == '__main__':
    sys.exit(main(sys.argv))

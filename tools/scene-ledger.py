# SPDX-License-Identifier: MIT
"""The scene ledger (research/98, lane SCN1, 2026-11-28): every first-person scene of a game in one table, what the mod's own rules
predict of it without playing it, what every run and session that played it observed, how far the prediction can be trusted,
and what to play next. The owner's question: "which scenes are troublesome, without playing them".

    python -I tools/scene-ledger.py inventory [--stances <dir>] [--logs <log> ...] [--keep-canaries]
    python -I tools/scene-ledger.py run --game LE1|LE2|LE3 --scans <folder or .jsonl ...> [--doors <class dump>] [--out <folder>]
                                        [--exe <mevr-scene-predict.exe>] [--stances <dir>] [--logs <log> ...] [--top N] [--keep-canaries] [--squad-range]
                                        [--pose-census <conversation-scan --pose-census .jsonl> [--trails <ring folder>]
                                         [--rigs <conversation-scan --rig-census .jsonl ...>] [--composition]]

The broken runs' plays (the canaries: tools/scene-audit-canaries.ps1, sequel-conversation-audit.ps1 -Canaries) are left out of the
observed plays, records and logs alike, by the windows the canary runner writes (canary_windows; lane RUNS2); --keep-canaries keeps
them.
    python -I tools/scene-ledger.py diff <before ledger.jsonl> <after ledger.jsonl>
    python -I tools/scene-ledger.py plays --game LE2|LE3 --since <time> [--until <time>] [--json <file>] [--keep-canaries]
                                        a stretch's plays (step 3's tables): per kind the plays and the share with a finding no
                                        baseline excuses, by A / fallback / set (the reach runner's results.jsonl, the set's entry
                                        windows); per rule the per-scene frequency; one line per play with its run

`run` writes into --out (default the durable home's <game>\\ledger, tools/scene_data.py; game data: never commit it):
  scenes.jsonl       the predictor's input per scene (tools/scene-predict: the census's places, the conversation's graph)
  predictions.jsonl  the predictor's answer per scene (the mod's own functions: core/vr/ConversationWorld)
  squad-range.jsonl  optional (--squad-range) findings by hypothetical squad count, from zero to the forecast
  ledger.jsonl/.csv  one row per scene: the census's facts, the predicted findings and risk, every observed play
  report.txt         the predicted error rates per kind and rule, the calibration per rule, the play-next list (also printed)
`diff` lists the scenes whose predicted findings rose or fell between two runs (before and after a change to the mod's rules:
rebuild mevr-scene-predict, run again into another --out).

The scans are tools/conversation-scan's plain scan (base game and each DLC, one file each; the `pawn` records and the starts'
`stageNodes` since research/98). The doors: `conversation-scan <cooked> <out.txt> --class-dump SFXDoor` (ME2, ME3) or `BioDoor`
(ME1). The observed plays: the stance records (%LOCALAPPDATA%\\MEVR\\stances, `mevr convo stances on`) judged by tools/scene_audit.py,
and the mod's logs (default: the game folders' Logs\\LE?MEVR*.log and every le2-halcyon-run stretch's logs) judged by
tools/conversation-session.py (ME1's summary `audit`; the sequels' since research/98). The predicted rules, from the geometry:
  too-close       someone's place once the circle formed within 0.5 m of the player's place (scene_audit's TOO_CLOSE_M)
  speaker-hidden  someone within 0.4 m of the line from the player's place to a speaker (cw::LineOfSightBlocked)
  in-a-line       the player and the group within 6 m stand in a line (cw::SeeEachOther with cw::FormationLineDeg)
  doorway         the circle walks someone to within 1 m of a placed door
  unreachable     Shepard's mark more than 4 m (the walking area) from where the player engages, or a door between
  walk-out        a line walks Shepard past the 4 m circle (the census's `far`)
  face-off-you    a speaker's face ends past 35 degrees off the player's eyes: by the scene-intent model (core/vr/SceneIntent,
                  research/117), it can't turn (seated: `walks` false; `fixed`) or the player stands on Shepard's mark, and its
                  facing is past the neck's reach (85 degrees, fitted to the stance records); never one the scene faces to another
  speaker-behind  a speaker owed a look more than 120 degrees from where the player faces (toward the one he talks to)
and the opening (cw::DecideOpening: stay, walk in, cut; a cut is a dip). With --pose-census (research/103, tools/pose-census.py):
  pose-jump       after the continuity layer at its defaults (research/103 section 9), a line after the first where the player still
                  sees its limits: a pop drawn as is, a blend over 1 s, or a facing eased in view past 15 degrees; calibrated per play
                  with the layer on (the trail ring's absorbed events, the logs' eased facings)
  pose-raw        a line after the first makes a pop the layer must absorb (a root lock or wider, a facing at once past 15 degrees),
                  calibrated per play over the lines it showed against raw plays (the layer off, or the trail ring)
Every other audit rule (faces, looks, drawing, vanishing, the body) needs the game: the report gives its observed frequency per
scene instead.
With --composition (needs --pose-census; research/115, tools/scene-composition.py): each scene's composition timeline from its
lines' stage-node keys and matinee moves, as columns (compositions, dominantShare, openingIsDominant, finalIsDominant,
compChanges by cause, shepardMoves, anchor, and the composition distance compDistM, compDistMedianM, compBearingDeg, compClass:
the predictions against the dominant composition; compPlayerM, compWorldM: the player's place and the people's apart), its report
section, and compositions.jsonl.
Tests: tests/ScenePredictTests.py (ctest mevr-scene-predict).
"""
import collections
import csv
import datetime
import glob
import importlib.util
import json
import math
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


SD = _load('mevr_scene_data', 'scene_data.py')   # the scene tools' durable data (scans, ledger, routes, results)
census = _load('sequel_scene_census', 'sequel-scene-census.py')
me1 = _load('conversation_scan_sorter', 'conversation-scan.py')
audit = _load('scene_audit', 'scene_audit.py')
session = _load('conversation_session', 'conversation-session.py')
presence = census.presence

SEVERITY = {'face-off-you': 2, 'speaker-behind': 2, 'too-close': 2, 'speaker-hidden': 2, 'in-a-line': 2, 'doorway': 2, 'unreachable': 2, 'walk-out': 1, 'cut': 1, 'pose-jump': 1,
            'pose-raw': 0}
PREDICTED = ('too-close', 'speaker-hidden', 'in-a-line', 'doorway', 'unreachable', 'walk-out', 'cut', 'face-off-you', 'speaker-behind')
# Rules the records observe that the geometry predicts (the calibration's rows); the rest are observed only.
CALIBRATED = ('too-close', 'speaker-hidden', 'in-a-line', 'unreachable', 'walk-out', 'cut', 'face-off-you', 'speaker-behind')
# With --pose-census (research/103, the continuity census: tools/pose-census.py), two rules on the lines after the first:
# `pose-jump`, what the player still sees with the continuity layer at its defaults (lane CENSUS2, research/103 section 9: a pop drawn
# as is, a blend over 1 s, a facing eased in view past 15 degrees), calibrated against plays with the layer on (the trail ring's
# absorbed events, the logs' eased facings); and `pose-raw`, a pop the layer has to absorb at all (a root lock or wider, a facing set
# at once past 15 degrees), calibrated against the raw jumps of plays with the layer off and the ring's absorbed events. (The live
# audit's own `pose-jump` counts drawn jumps only, in sight; it stays in "observed only".)
POSE_RULE = 'pose-jump'
POSE_RAW_RULE = 'pose-raw'
USE_UNITS = 250.0      # the player stands this far in front of a stage (or 150 of an owner) when he engages it
STEP_UNITS = 300.0     # ... or this far past an event's originator that stands away from the owner (a door, a console)
# How a sequel scene starts decides where a player engages it (research/117 section 6): the scan's `via` names the Kismet event
# before the start. A on a person (the event on the owner): he stands within reach of it, and in every played A scene the owner
# stood 1.0-3.8 m from Shepard's mark where the level put it (the game moved it at most 0.6 m), so the mark is his place when it is
# within USE_REACH_UNITS of the owner, else 1.5 m from the owner toward it (the opening's walk judged from there). An event
# no player sets off where he stands (a remote event, a level's load, a console, a death): no place of his to predict from;
# `engageKnown` false, the engage place the mark, and the place rules (unreachable, cut) are not calibrated on the scene.
A_EVENTS = ('OnPlayerActivate', 'Used')
NOT_THE_PLAYERS = ('RemoteEvent', 'LevelLoaded', 'LevelIsLive', 'PersistentLevelStarted', 'Console', 'Death', 'Conversation',
                   'GalaxyMap', 'LoadingScreenClosed')  # a start with no event found ('none') keeps the census's rule: unknown is not "no player"
USE_REACH_UNITS = 300.0
OWNER_REACH_UNITS = 3000.0  # an owner farther from its own mark is not where a player talks to it (a scan's bad place, a far set)
ENGAGE_MATCH_UNITS = 150.0  # a play begun this near the predicted engage place answers the place rules (else: the runner's place)
NODE = re.compile(r'^node(\d+)$', re.IGNORECASE)
# Which stage node is whose (research/98 section 3, measured against the records' places at the opening): `order` the owner on
# Node2 and the conversation's speakers on the next nodes in the list's order (ME2: 82% within 1.5 m, median 0); `level` where the
# level stands them (ME1: 69%, the nodes' order no better); `nearest` the free node nearest that. MEVR_LEDGER_NODE_RULE overrides.
NODE_RULES = {'LE1': 'level', 'LE2': 'order', 'LE3': 'order'}
NODE_RULE = os.environ.get('MEVR_LEDGER_NODE_RULE')
SQUAD_SIZE = 2         # the squadmates beside Shepard: a scene with more squad tags still has two
DOOR_REACH = 2000.0    # doors this near the scene are the predictor's
GAMES = ('LE1', 'LE2', 'LE3')


def flat(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def ahead(at, yaw_deg, units):
    r = math.radians(yaw_deg or 0.0)
    return [at[0] + math.cos(r) * units, at[1] + math.sin(r) * units, at[2]]


def toward(a, b, units):
    d = flat(a, b)
    if d < 1.0:
        return list(a)
    return [a[0] + (b[0] - a[0]) / d * units, a[1] + (b[1] - a[1]) / d * units, a[2]]


# ---- The census ------------------------------------------------------------------------------------------------------------

def scan_files(args):
    out = []
    for a in args:
        out.extend(sorted(glob.glob(os.path.join(a, '*.jsonl'))) if os.path.isdir(a) else [a])
    return out


def load_pawns(paths):
    """Placed people by package: [(name, tag, at, yaw, class)] (the scan's `pawn` records)."""
    pawns = collections.defaultdict(list)
    for path in paths:
        for text in open(path, encoding='utf-8'):
            if text.startswith('{"kind":"pawn"'):
                r = json.loads(text)
                pawns[r['package']].append((r['name'].split('.')[-1], (r.get('tag') or '').lower(),
                                            r['at'], r.get('yaw') or 0.0, r.get('class')))
    return pawns


def load_teleports(paths):
    teleports = {}
    for path in paths:
        for text in open(path, encoding='utf-8'):
            if '"kind":"teleport"' in text[:20]:
                r = json.loads(text)
                if r.get('destinationAt') and any('Player' in t for t in r.get('targets') or []):
                    teleports[r['path']] = r['destinationAt']
    return teleports


def sequel_census(game, paths, doors):
    """{key: {name, key, kind, verdict, sequel, hold, start, facts, world, conv, starts}} by the sequels' sorter's rules."""
    convs, lines, starts, _matinees, triggers = census.load(paths)
    out = census.classify(convs, lines, starts, game, load_teleports(paths), doors)
    census.triggers_near(out, starts, triggers)
    scenes = {}
    for name, c in out.items():
        if c['kind'] == 'ambient':
            continue
        best = max(convs[name], key=lambda r: len(r.get('nodes', [])))
        row = dict(c)
        row['world'] = c['sequel'] == 'world'
        row['conv'] = best
        row['starts'] = starts.get(name, [])
        scenes.setdefault(c['key'], row)
    return scenes


def me1_census(paths, doors):
    """ME1's sorter (tools/conversation-scan.py: kind, verdict) over each scan file; shown in the world unless the 3D screen's."""
    scenes = {}
    for path in paths:
        convs, starts, nodes = me1.load(path)
        for k, conv in convs.items():
            m = me1.measure(k, conv, starts.get(k, []), nodes.get(k, []))
            kd = me1.kind(m)
            if kd == 'ambient' or k in scenes:
                continue
            v = me1.verdict(kd, m, k)
            hold = ['wheel'] if me1.has_wheel(conv, me1.reachable(conv, conv['starting'][0]) if conv.get('starting') else []) else []
            scenes[k] = {'name': conv['name'], 'key': k, 'kind': kd, 'verdict': v, 'sequel': '-', 'hold': hold, 'start': [],
                         'facts': {f: m[f] for f in ('nodes', 'authoredCamera', 'shepardMove', 'actorMove') if m.get(f)},
                         'world': v != 'screen', 'conv': conv, 'starts': starts.get(k, [])}
    return scenes


# ---- The predictor's input ---------------------------------------------------------------------------------------------------

def best_start(starts):
    def rank(s):
        return (bool(s.get('stageNodes')), bool(s.get('stageAt')), bool(s.get('ownerAt')), bool((s.get('via') or {}).get('originatorAt')))
    return max(starts, key=rank) if starts else None


def start_event(via):
    """The Kismet event before a sequel scene's start, without its class prefix ('Used', 'RemoteEvent', 'Touch'...; 'none')."""
    ev = (via or {}).get('eventClass') or 'none'
    return re.sub(r'^(BioSeqEvt_|SFXSeqEvt_|SeqEvent_)', '', ev)


def find_pawn(pawns, package, tag, near):
    if not tag:
        return None
    found = [p for p in pawns.get(package, []) if p[1] == tag.lower()]
    if not found and near is not None:
        found = [p for pkg, ps in pawns.items() if census.map_token(pkg) == census.map_token(package) for p in ps if p[1] == tag.lower()]
    if not found:
        return None
    return min(found, key=lambda p: flat(p[2], near) if near is not None else 0.0)


def missing_slots(conv):
    """Nonnegative speaker and listener indices must address the scanned tag array."""
    tags = conv.get('speakers') or []
    return {index for n in conv.get('nodes') or [] for index in (n.get('speaker'), n.get('listener'))
            if isinstance(index, int) and index >= 0 and
            (index >= len(tags) or not tags[index] or tags[index] == '?')}


def party_from_speakers(scenes, party_maps, slots):
    """The squadmates' tags by rule from the data (research/115's rule, tools/scene-composition.py party_tags, from the speakers
    alone): a hench_ tag speaking in party_maps maps or more. ME2's Wilson (1 map), Joker (9) and EDI (8) speak with hench_ tags
    and are people of their scenes. Older ME3 scans omitted the speaker list."""
    maps = collections.defaultdict(set)
    for row in scenes.values():
        conv = row.get('conv') or {}
        packages = {s.get('package') for s in row.get('starts') or []} | {conv.get('package')}
        for tag in conv.get('speakers') or []:
            t = (tag or '').lower()
            if t.startswith('hench_') and not slots.match(t):
                maps[t].update(census.map_token(p) for p in packages if p)
    return {t for t, m in maps.items() if len(m) >= party_maps}


def squad_from_tracks(lines, party, slots, norm, scene_key):
    """{scene key: the squadmates' tags} from its lines' tracks (gestures and facings), including silent bystanders.
    lines: the pose census's {(conversation, export): line}; party: the
    squadmates' tags (scene-composition.py party_tags: speakers and tracks), with the slot tags (slots); norm and scene_key the
    pose census's."""
    out = collections.defaultdict(set)
    for (conv, _export), line in lines.items():
        for t in (line.get('gestures') or []) + (line.get('facings') or []):
            a = norm(t.get('actor'))
            if a and not t.get('disabled') and (a in party or slots.match(a)):
                out[scene_key(conv)].add(a)
    return dict(out)


def scene_input(game, row, pawns, doors, party=None, slots=None, track_squad=None):
    """The predictor's input for one scene (tools/scene-predict/Main.cpp's header), or None without a place to judge from.
    party: the squadmates' tags (party_from_speakers), counted and not placed, with the squad's slot tags (slots); any other speaker
    is a person of the scene. None: every tag with 'hench' in it is the squad (the rule before research/115). track_squad: the
    squadmates the scene's tracks name (squad_from_tracks), counted with the speakers' (each tag once)."""
    st = best_start(row['starts'])
    if st is None:
        return None
    conv = row['conv']
    package = st['package']
    stage = st.get('stageAt')
    stage_yaw = st.get('stageYaw')
    nodes = sorted(((int(NODE.match(n['name']).group(1)), n['at']) for n in st.get('stageNodes') or [] if NODE.match(n['name'])))
    node_at = {i: at for i, at in nodes}
    mark = node_at.get(1) or stage
    owner_at = st.get('ownerAt')
    owner_name = (st.get('owner') or '').rsplit('.', 1)[-1]
    owner_tag = (st.get('ownerTag') or '').lower()
    owner_yaw = st.get('ownerYaw')
    owner_class = st.get('ownerClass')
    if owner_at is None and owner_tag:
        p = find_pawn(pawns, package, owner_tag, mark)
        if p:
            owner_at, owner_yaw = p[2], p[3]
            owner_name = p[0]
            if len(p) > 4 and p[4]:
                owner_class = p[4]
    mark_from = 'node1' if 1 in node_at else 'stage' if stage else None
    if mark_from == 'stage' and owner_at is not None and stage_yaw is not None and flat(owner_at, stage) < 60.0:
        # A stage on its owner's own place (ME3's talk-to stages, no node mesh): Shepard's mark 1 m before it along its facing
        # (research/98 section 3: Avina's measured to 1 unit; a stage away from its owner is the mark itself, Sommers').
        mark, mark_from = ahead(stage, stage_yaw, 100.0), 'before the stage'
    via = st.get('via') or {}
    origin = via.get('originatorAt')
    focus = mark or owner_at
    if focus is None:
        return None
    # Where the player engages: by how the scene starts on the sequels (start_event, research/117 section 6), else the census's
    # rule (calibrated against the records' `start.from`, research/98 section 3).
    if origin and owner_at and flat(origin, owner_at) > STEP_UNITS:
        engage, how = toward(origin, focus, STEP_UNITS), 'past the event'
    elif mark is not None and stage_yaw is not None:
        engage, how = ahead(mark, stage_yaw, USE_UNITS), 'before the stage'
    elif owner_at is not None:
        engage, how = ahead(owner_at, owner_yaw, 150.0), 'before the owner'
    else:
        engage, how = list(mark), 'at the mark'
    event = start_event(via) if game != 'LE1' else None
    known = event not in NOT_THE_PLAYERS
    # The owner where the level stands it (the nodes are given below), when it is a place a player could talk to it from: within
    # OWNER_REACH_UNITS of its own mark (a scan's owner place can be a rotator, [180, 0, 0], or a set far away: profre_illusive_d).
    owner_ok = owner_at is not None and (mark is None or flat(mark, owner_at) <= OWNER_REACH_UNITS)
    on_owner = origin is None or (owner_at is not None and flat(origin, owner_at) <= STEP_UNITS)  # A on the owner, not a console
    if not known:
        if mark is not None:
            engage = list(mark)
        how = "not the player's"
    elif event in A_EVENTS and mark is not None and on_owner:
        far = owner_ok and flat(mark, owner_at) > USE_REACH_UNITS
        engage, how = (toward(owner_at, mark, 150.0) if far else list(mark)), 'by A'
    speakers = [s.lower() for s in conv.get('speakers') or []]
    squad_tags = set(track_squad or ())
    people = []
    for i, tag in enumerate(speakers):
        if owner_at is not None and tag == owner_tag:
            squad_tags.discard(tag)
            continue
        if ('hench' in tag) if party is None else (tag in party or bool(slots and slots.match(tag))):
            squad_tags.add(tag)
            continue
        p = find_pawn(pawns, package, tag, focus)
        if p is None:
            continue
        people.append({'id': i + 1, 'speakerIndex': i, 'name': p[0], 'tag': tag, 'at': p[2], 'yaw': p[3]})
        if len(p) > 4 and p[4]:
            people[-1]['class'] = p[4]
    owner = None
    if owner_at is not None:
        owner = {'id': 0, 'speakerIndex': -1, 'at': owner_at, 'tag': owner_tag}
        # The owner is a speaker too. Preserve both direct export identity and tag-resolved identity.
        if owner_name:
            owner['name'] = owner_name
        if owner_class:
            owner['class'] = owner_class
        if owner_yaw is not None:
            owner['yaw'] = owner_yaw
        if owner_tag in speakers:
            owner['also'] = speakers.index(owner_tag)
    # On a stage with nodes the opening puts them on its nodes (Node1 is Shepard's: the records measured it to the unit). Which
    # node is whose is the game's (not in the scan): NODE_RULE, chosen by the calibration (research/98 section 3).
    free = [(i, at) for i, at in nodes if i != 1]
    rule = NODE_RULE or NODE_RULES[game]
    for who in ([owner] if owner else []) + people:
        if not free or rule == 'level':
            break
        if rule == 'order':  # the owner Node2, the speakers after it in the list's order
            i, at = free[0]
        else:                     # the free node nearest where it stands in the level
            i, at = min(free, key=lambda n: flat(n[1], who['at']))
        who['level'] = who['at']
        who['at'] = [at[0], at[1], who['at'][2]]
        who['node'] = i
        free.remove((i, at))
    # The director's placement (the owner, 2026-12-06: "If someone has a fixed animation state ... trust the game's director";
    # game/SequelCircle.inc PutBackSquad): a hench_ tag outside the party is one of the scene's people the game lends to the squad
    # for a mission (ME2's Wilson): where the scene stands it, it stays (not walked into the circle). The party's squadmates are
    # counted in the squad's formation as before: kept at the stage's nodes too, the sequels' scene checks regressed in every play
    # (2026-12-06). Offline, whether such a person is in the squad at runtime is not known (Joker and EDI on the Normandy are not;
    # Liara on the Shadow Broker's mission is): the candidates are listed (`directorKept`), the predictor's `kept` left to an input
    # that knows the roster.
    kept = [p['tag'] for p in people if party is not None and p['tag'].startswith('hench') and p['tag'] not in party]
    near_doors = [d for d in doors.get(census.map_token(package), []) if flat(d[1:3], focus) <= DOOR_REACH]
    door_between = False
    if mark is not None:
        for (_n, x, y, z) in near_doors:
            d, between = census.near_segment((x, y), engage, mark)
            if between and d <= census.DOOR_NEAR and abs(z - engage[2]) < 400.0 and flat(engage, mark) > census.MOVE_UNITS:
                door_between = True
    graph = {'entries': [{'speaker': n.get('speaker', -1), 'listener': n.get('listener', -1), 'replies': n.get('replies') or []}
                         for n in conv.get('nodes') or []],
             'replyEntries': [r.get('entries') or [] for r in conv.get('replyNodes') or []]}
    return {'id': f"{game}:{row['key']}", 'game': game, 'package': package, 'start': engage, 'engageHow': how,
            'engageKnown': known, 'startEvent': event,
            'mark': mark if mark_from else None, 'markFrom': mark_from,
            'sightToMark': not door_between, 'owner': owner, 'people': people, 'squad': min(SQUAD_SIZE, len(squad_tags)),
            'directorKept': kept,
            'doors': [[x, y, z] for (_n, x, y, z) in near_doors], 'startPlace': 'scene', 'graph': graph,
            'entry': (conv.get('starting') or [0])[0]}


def predictor_exe(arg):
    if arg:
        return os.path.abspath(arg)
    # The newest build of it (a tree not rebuilt since a rule changed predicts with the old rule: 2026-12-04, build-mono's
    # predictor stood first and was a day old).
    exes = [os.path.join(ROOT, tree, 'Release', 'mevr-scene-predict.exe') for tree in ('build', 'build-mono', 'build-trilogy')]
    exes = [e for e in exes if os.path.exists(e)]
    if exes:
        return max(exes, key=os.path.getmtime)
    sys.exit('mevr-scene-predict.exe not found: build it (tools/build.ps1 -Tree build -Target mevr-scene-predict) or pass --exe')


SEATED_EVIDENCE = re.compile(r'sit|seat|chair|bench|couch|_pilot|kneel|\(pelvis \d+ cm\)', re.IGNORECASE)  # scene-composition seat_of


def mark_fixed(inputs):
    """ME3's stunt actors keep their place and facing (the mod: "no pawn to move (a stunt actor): the authored composition stays"):
    `fixed`, so the predictor's circle leaves them (cw::JoinsCircle, research/117 "who moves")."""
    for i in inputs:
        for p in [i.get('owner')] + i.get('people', []):
            if p and (p.get('class') == 'SFXStuntActor' or str(p.get('name', '')).startswith('SFXStuntActor')):
                p['fixed'] = True


def add_intent(inputs, path):
    """The scene-intent model's inputs from the composition census (research/115's compositions.jsonl, `--intent`; research/117):
    each person's place and facing in the scene's dominant composition (the stage's facing keys, not where the level stood it),
    who sits (its anchor evidence: a seat pose by name, a pose with a low pelvis: `walks` false), and the facing the stage gives
    Shepard (`playerYaw`, `playerAt`). Returns how many scenes it changed. (2026-12-04: no gain in the calibration yet; the player's
    place is the input it waits for, research/117.)"""
    comps = {}
    for t in open(path, encoding='utf-8'):
        c = json.loads(t)
        comps[c['key']] = c
    changed = 0
    for i in inputs:
        c = comps.get(i['id'].split(':', 1)[1])
        if not c:
            continue
        dom = next((x for x in c.get('comps') or [] if x.get('id') == c.get('dominant')), None)
        if not dom:
            continue
        seated = {e.split(':', 1)[0].strip().lower() for e in c.get('anchorEvidence') or [] if SEATED_EVIDENCE.search(e)}
        for who, p in [('owner', i.get('owner'))] + [(q.get('tag'), q) for q in i.get('people', [])]:
            if not p:
                continue
            d = (dom.get('people') or {}).get(who)
            if d and d.get('yaw') is not None:
                p['yaw'], p['stageYaw'] = d['yaw'], True
                if d.get('at'):
                    p['at'] = d['at']
            if who in seated:
                p['walks'] = False
        if dom.get('shepardYaw') is not None:
            i['playerYaw'] = dom['shepardYaw']
        if dom.get('shepard'):
            i['playerAt'] = dom['shepard']
        changed += 1
    return changed


def squad_range(inputs, predictions, exe, folder):
    """A cast list can span mutually exclusive branches. Vary only the generic formation
    slots. This measures sensitivity, without claiming a particular party is present."""
    import tempfile
    variants = [dict(s, id=f"{s['id']}#{n}", squad=n) for s in inputs for n in range(s['squad'])]
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        alternatives = predict(variants, exe, tmp) if variants else {}
    rows = []
    for s in inputs:
        key, size = s['id'], s['squad']
        if not size:
            continue
        attempts = [alternatives[f'{key}#{n}'] for n in range(size)] + [predictions[key]]
        rules = [{f['rule'] for f in p['findings']} for p in attempts]
        common = set.intersection(*rules)
        rows.append(dict(id=key, byCount=[sorted(r) for r in rules], common=sorted(common),
                         conditional=sorted(set.union(*rules) - common)))
    return rows


def predict(inputs, exe, folder):
    src = os.path.join(folder, 'scenes.jsonl')
    dst = os.path.join(folder, 'predictions.jsonl')
    with open(src, 'w', encoding='utf-8', newline='\n') as f:
        for s in inputs:
            f.write(json.dumps(s) + '\n')
    subprocess.run([exe, src, dst], check=True, stdout=subprocess.DEVNULL)
    return {p['id']: p for p in (json.loads(t) for t in open(dst, encoding='utf-8'))}


# ---- What was observed -----------------------------------------------------------------------------------------------------

def scene_key(conversation):
    return presence.key(conversation or '')


CANARY_TAIL_MIN = 5    # a broken run's window when its results line has no `until` and no later line follows (they took 2-4 min)


def canary_windows(local=None):
    """[(since, until)] of the broken runs (lane RUNS2, research/98 section 12): a canary's plays are no scene's own, so the plays
    leave them out. From the set entries' windows the runner writes (scene_audit.ENTRIES: `canary` named) and every canary results
    file (%LOCALAPPDATA%\\MEVR\\canaries\\*.jsonl: `since`, `until` since 2026-11-29; before that, until the next line's `since`)."""
    local = local if local is not None else os.environ.get('LOCALAPPDATA', '')
    out = [(e['since'], e['until']) for e in audit.load_entries(os.path.join(local, 'MEVR', 'audit-entries.jsonl')) if e.get('canary')]
    for path in sorted(glob.glob(os.path.join(local, 'MEVR', 'canaries', '*.jsonl'))):
        rows = []
        try:
            with open(path, encoding='utf-8-sig') as f:
                for line in f:
                    try:
                        row = json.loads(line)
                        rows.append((datetime.datetime.fromisoformat(row['since']),
                                     datetime.datetime.fromisoformat(row['until']) if row.get('until') else None))
                    except (ValueError, KeyError, TypeError):
                        continue
        except OSError:
            continue
        rows.sort(key=lambda r: r[0])
        for i, (since, until) in enumerate(rows):
            if until is None:
                tail = since + datetime.timedelta(minutes=CANARY_TAIL_MIN)
                until = min(rows[i + 1][0], tail) if i + 1 < len(rows) else tail
            out.append((since, until))
    return out


def in_windows(when, windows):
    return when is not None and any(a <= when <= b for a, b in windows)


def observed_records(folder, windows=()):
    """{(game, key): [play]} from the stance records: each play judged by tools/scene_audit.py's rules. A record within a broken
    run's window (`windows`, canary_windows) is left out."""
    stances = []
    for path in glob.glob(os.path.join(folder, '*.json')):
        if windows:
            try:
                if in_windows(audit.stamp_of(path), windows):
                    continue
            except ValueError:
                pass
        try:
            st = json.load(open(path, encoding='utf-8'))
        except (OSError, ValueError):
            continue
        if not isinstance(st, dict) or 'player' not in st or 'people' not in st or 'number' not in st:
            continue
        st['_file'] = path
        stances.append(st)
    plays = collections.defaultdict(list)
    for (_day, _number, _name, _part), records in audit.group(stances).items():
        records.sort(key=lambda s: s['_file'])
        last = records[-1]
        game = last.get('game', 'LE1')
        moment = last.get('opening') == 'moment'
        key = ('moment:' + last['conversation'].split('.')[-1]) if moment else scene_key(last['conversation'])
        try:
            rules = sorted({f['rule'] for f in audit.findings(records)})
        except (KeyError, TypeError, ValueError):
            rules = []
        first = next((r for r in records if r.get('start')), records[0])
        opening = records[0].get('opening')
        start = first.get('start') or {}
        people = [{'id': p.get('id') or p.get('name'), 'owner': bool(p.get('owner')), 'squad': bool(p.get('squad')),
                   'at': p.get('start') or p.get('at')} for p in first.get('people') or []
                  if not p.get('shepard') and (p.get('start') or p.get('at'))]
        walks = [(r.get('start') or {}).get('walkM') for r in records if (r.get('start') or {}).get('walkM') is not None]
        try:
            stamp = audit.stamp_of(records[0]['_file'])
        except ValueError:
            stamp = None
        plays[(game, key)].append({'source': 'records', 'when': os.path.basename(records[0]['_file'])[:23], 'stamp': stamp,
                                   'records': len(records),
                                   'rules': rules, 'opening': opening, 'start': start, 'people': people,
                                   'walkM': max(walks) if walks else None})
    return plays


SEQUEL_BEGAN = re.compile(r'conversation world: conversation (\d+) \((.+?)\) begins: shown in the world')


def default_logs():
    game = r'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition\Game'
    logs = []
    for n in (1, 2, 3):
        logs += glob.glob(os.path.join(game, f'ME{n}', 'Binaries', 'Win64', 'Logs', f'LE{n}MEVR*.log'))
    local = os.environ.get('LOCALAPPDATA', '')
    logs += glob.glob(os.path.join(local, 'MEVR', 'sessions', '*', 'logs', 'LE?MEVR*.log'))   # the sequels' stretches
    logs += glob.glob(os.path.join(local, 'MEVR', 'sessions', '*', 'LE?MEVR*.log'))           # ME1's fake-headset sessions
    logs += glob.glob(os.path.join(local, 'MEVR', 'LE?MEVR*.log'))
    return logs


SESSION_STAMP = re.compile(r'[\\/](\d{8})-(\d{2})(\d{2})(\d{2})-\d+-LE\d')


def log_day(path):
    """(date, seconds of day it starts) for a log whose lines carry only the clock: a stretch's log by its session folder's stamp
    (its lines past midnight are the next day's), else the file's last write (its lines later than that clock, the day before)."""
    m = SESSION_STAMP.search(path)
    if m:
        day = datetime.datetime.strptime(m.group(1), '%Y%m%d').date()
        return day, int(m.group(2)) * 3600 + int(m.group(3)) * 60 + int(m.group(4)), True
    try:
        t = datetime.datetime.fromtimestamp(os.path.getmtime(path))
    except OSError:
        return None, 0, False
    return t.date(), t.hour * 3600 + t.minute * 60 + t.second, False


def log_when(path_day, seconds):
    """The datetime of a log line `seconds` into its day (log_day's answer)."""
    day, mark, from_start = path_day
    if day is None:
        return None
    if from_start and seconds < mark:
        day = day + datetime.timedelta(days=1)
    elif not from_start and seconds > mark + 60:
        day = day - datetime.timedelta(days=1)
    return datetime.datetime.combine(day, datetime.time()) + datetime.timedelta(seconds=seconds)


def observed_logs(paths, windows=()):
    """{(game, key): [play]} from the mod's logs, judged by tools/conversation-session.py (its `audit:` findings are the summary's).
    A conversation that began within a broken run's window (`windows`) is left out."""
    plays = collections.defaultdict(list)
    seen = set()
    for path in paths:
        m = re.search(r'LE([123])MEVR', os.path.basename(path))
        if not m:
            continue
        game = 'LE' + m.group(1)
        try:
            with open(path, encoding='utf-8', errors='replace') as f:
                mod = session.parse(f, session.LINE)
        except OSError:
            continue
        day = log_day(path) if windows else (None, 0, False)
        for s in session.judge(mod):
            if s['kind'] != 'conversation':
                continue
            if windows and in_windows(log_when(day, s['start']), windows):
                continue
            key = scene_key(s['name'])
            stamp = (game, key, round(s['start']), len(mod))
            if stamp in seen:
                continue
            seen.add(stamp)
            judged = bool(s['summary'].get('audit'))
            rules = sorted({code[len('audit:'):] for code, _ in s['findings'] if code.startswith('audit:')})
            plays[(game, key)].append({'source': 'log', 'when': session.clock(s['start']), 'judged': judged, 'rules': rules,
                                       'opening': s['summary'].get('opening'), 'others': sorted({c for c, _ in s['findings']
                                                                                                 if not c.startswith('audit:')})})
    return plays


def merge(*sources):
    out = collections.defaultdict(list)
    for src in sources:
        for k, v in src.items():
            out[k].extend(v)
    return out


PLACE_RULES = ('unreachable', 'cut')
PLAYER_STARTS = ('A', 'the trigger')  # tools/scene-reach.ps1's `by` when the game started the scene from the player's own act


def player_engaged(play, inp, reach):
    """Whether a play answers the place rules (research/117 section 6): it began where a player engages, either by the player's
    own act (a scene-reach run's A or walk into the trigger) or from within ENGAGE_MATCH_UNITS of the predicted engage place. A
    console start from a save's place, or the runner firing the scene's event from where its walk stopped, is the runner's place."""
    if play.get('source') != 'records':
        return False
    when = play.get('stamp')
    run = next((r for a, b, r in reach if when is not None and a <= when <= b), None)
    if run is not None and run.get('by') in PLAYER_STARTS:
        return True
    f = (play.get('start') or {}).get('from')
    return bool(f and inp and inp.get('start') and flat(f, inp['start']) <= ENGAGE_MATCH_UNITS)


def observed_unreachable(play):
    s = play.get('start') or {}
    if s.get('markM') is None:
        return None
    return s['markM'] > 4.0 or (s['markM'] > 1.5 and s.get('sight') is False)


# ---- The ledger, the rates, the calibration ---------------------------------------------------------------------------------

def predicted_rules(row, pred):
    rules = sorted({f['rule'] for f in (pred or {}).get('findings', [])})
    # A line walks him past the circle with his walking gesture (a walk he is shown doing); a move without one is a place for a shot
    # (ME3's lines place him per shot: research/97 section 3 item 3), which the player never follows.
    if 'far' in row.get('hold', []) and (row.get('facts') or {}).get('shepWalked'):
        rules.append('walk-out')
    if (pred or {}).get('opening') == 'cut':
        rules.append('cut')
    if row.get('posePredicted'):
        rules.append(POSE_RULE)
    if row.get('poseRawPredicted'):
        rules.append(POSE_RAW_RULE)
    return sorted(set(rules))


def build_rows(game, scenes, preds, plays):
    rows = []
    for key, row in sorted(scenes.items()):
        pid = f'{game}:{key}'
        pred = preds.get(pid)
        rules = predicted_rules(row, pred)
        obs = plays.get((game, key), [])
        rows.append({
            'id': pid, 'key': key, 'kind': row['kind'], 'verdict': row['verdict'], 'sequel': row['sequel'], 'world': row['world'],
            'hold': row.get('hold', []), 'start': row.get('start', []), 'geometry': pred is not None,
            'opening': (pred or {}).get('opening'), 'markM': (pred or {}).get('markM'), 'shape': (pred or {}).get('shape'),
            'authored': (pred or {}).get('authored'), 'predicted': rules,
            'risk': sum(SEVERITY.get(r, 1) for r in rules),
            'plays': len(obs), 'judged': sum(1 for p in obs if p['source'] == 'records' or p.get('judged')),
            'observed': sorted({r for p in obs for r in p['rules']}),
            'observedFreq': {r: round(sum(1 for p in obs if r in p['rules']) / len(obs), 2) for r in sorted({r for p in obs for r in p['rules']})},
            'observedOpenings': sorted({p['opening'] for p in obs if p.get('opening')}),
        })
    return rows


def rates(rows, predicted=PREDICTED):
    lines = []
    world = [r for r in rows if r['world']]
    geo = [r for r in world if r['geometry']]
    lines.append(f'scenes: {len(rows)} played in the conversation mode, {len(world)} shown in the world, {len(geo)} with the geometry to '
                 f'predict from (a stage or an owner placed in the level)')
    kinds = sorted({r['kind'] for r in world})
    lines.append('predicted error rate (share of the scenes shown in the world with each finding), by kind:')
    lines.append('  ' + 'kind'.ljust(8) + ''.join(r.rjust(15) for r in predicted) + '   any'.rjust(8) + '   n'.rjust(6))
    for kd in kinds + ['all']:
        group = [r for r in world if kd in ('all', r['kind'])]
        if not group:
            continue
        cells = ''.join(f"{sum(1 for r in group if p in r['predicted']) / len(group) * 100:14.0f}%" for p in predicted)
        anyp = sum(1 for r in group if set(r['predicted']) - {'cut'}) / len(group) * 100
        lines.append('  ' + kd.ljust(8) + cells + f'{anyp:7.0f}%' + f'{len(group):6d}')
    openings = collections.Counter(r['opening'] for r in geo)
    lines.append('predicted openings: ' + ', '.join(f'{k} {v}' for k, v in sorted(openings.items(), key=lambda kv: str(kv[0]))))
    return lines


def pose_calibration(game, pose_plays, rule=POSE_RAW_RULE, what='raw plays: the layer off, or the trail ring'):
    """A census rule's row: per scene, the census over the lines each play showed against what it measured or absorbed (a scene has
    it when half its plays or more do; research/103)."""
    tp = fp = fn = tn = 0
    for (g, key), verdicts in sorted(pose_plays.items()):
        vs = [v for v in verdicts if v is not None and v[1] is not None]
        if g != game or not vs:
            continue
        said = sum(1 for v in vs if v[0]) * 2 >= len(vs)
        seen = sum(1 for v in vs if v[1]) * 2 >= len(vs)
        tp += said and seen
        fp += said and not seen
        fn += seen and not said
        tn += not said and not seen
    hit = f'{tp / (tp + fn) * 100:5.0f}%' if tp + fn else '    -'
    fa = f'{fp / (fp + tn) * 100:5.0f}%' if fp + tn else '    -'
    return f'  {rule:<14} {tp:3d} {fp:3d} {fn:3d} {tn:3d}   {hit}        {fa}   ({what})'


def calibration(rows, scenes, preds, plays, game, pose_plays=None):
    """Per rule: over the scenes with an observed play, how often the prediction and the plays agree."""
    lines = []
    observed = [r for r in rows if r['plays'] and r['geometry']]
    lines.append(f'calibration: {len(observed)} scenes with both a prediction and an observed play '
                 f'({sum(r["plays"] for r in observed)} plays; records {sum(1 for r in observed for p in plays[(game, r["key"])] if p["source"] == "records")})')
    lines.append('  rule            TP  FP  FN  TN   hit rate  false alarms  (per scene: a rule in half its plays or more)')
    if pose_plays is not None:
        lines.append(pose_calibration(game, pose_plays['after'], POSE_RULE, 'plays with the layer on: the ring, the eased facings'))
        lines.append(pose_calibration(game, pose_plays['raw']))
    reach = reach_windows(game)
    place_skipped = collections.Counter()
    for rule in CALIBRATED:
        tp = fp = fn = tn = 0
        for r in observed:
            obs = plays[(game, r['key'])]
            if rule in PLACE_RULES:
                # The place rules ask what the game does from where a player engages: not on a scene no player starts where he
                # stands, and only over the plays begun there (research/117 section 6).
                inp = scenes.get(r['id'])
                if inp and inp.get('engageKnown') is False:
                    place_skipped[(rule, "scenes no player starts where he stands")] += 1
                    continue
                kept = [p for p in obs if player_engaged(p, inp, reach)]
                place_skipped[(rule, "plays begun at the runner's place")] += len(obs) - len(kept)
                obs = kept
            if rule == 'unreachable':
                vals = [v for v in (observed_unreachable(p) for p in obs) if v is not None]
                if not vals:
                    continue
                seen = any(vals)
            elif rule == 'cut':
                # Only plays where the player's place before the opening was known (a play begun from a save, around a load, is a cut
                # whatever the scene: the runner's, not the scene's).
                ops = [p['opening'] for p in obs if p.get('opening') and p['opening'] != 'moment' and (p.get('start') or {}).get('known')]
                if not ops:
                    continue
                seen = 'cut' in ops
            elif rule == 'walk-out':
                vals = [p['walkM'] for p in obs if p.get('walkM') is not None]
                if not vals:
                    continue
                seen = max(vals) > 4.0  # the scene's own moves of Shepard took his place past the circle (records' start.walkM)
            else:
                recs = [p for p in obs if p['source'] == 'records' or (p.get('judged') and rule in ('too-close',))]
                if not recs:
                    continue
                # A scene's own fault, not a run's: the rule in half its plays or more (a rule seen once in ten plays is the run's
                # AI arrivals or the test stick: research/96 2.1, "judge a change near the circle by two runs").
                seen = sum(1 for p in recs if rule in p['rules']) * 2 >= len(recs)
            said = rule in r['predicted']
            tp += said and seen
            fp += said and not seen
            fn += seen and not said
            tn += not said and not seen
        hit = f'{tp / (tp + fn) * 100:5.0f}%' if tp + fn else '    -'
        fa = f'{fp / (fp + tn) * 100:5.0f}%' if fp + tn else '    -'
        lines.append(f'  {rule:<14} {tp:3d} {fp:3d} {fn:3d} {tn:3d}   {hit}        {fa}')
    if place_skipped:
        lines.append('  the place rules left out: ' + '; '.join(f'{rule} {n} {what}' for (rule, what), n in sorted(place_skipped.items())))
    # The places: the predictor's against what the records measured at the opening.
    errs = collections.defaultdict(list)
    for r in observed:
        pred = preds.get(r['id'])
        inp = scenes.get(r['id'])
        for p in plays[(game, r['key'])]:
            s = p.get('start') or {}
            if p['source'] != 'records':
                continue
            if s.get('mark') and inp and inp.get('mark'):
                errs['mark'].append(flat(s['mark'], inp['mark']))
            if s.get('from') and inp:
                errs['engage'].append(flat(s['from'], inp['start']))
                run = next((x for a, b, x in reach if p.get('stamp') is not None and a <= p['stamp'] <= b), None)
                if run is not None and run.get('by') in PLAYER_STARTS:
                    errs['engage-own'].append(flat(s['from'], inp['start']))
            if inp:
                for who in ([inp['owner']] if inp.get('owner') else []) + inp.get('people', []):
                    match = next((q for q in p['people'] if q['owner']), None) if who.get('id') == 0 else \
                        next((q for q in p['people'] if who.get('name') and q['id'] == who['name']), None)
                    if match:
                        errs['person'].append(flat(match['at'], who['at']))
    for what, why in (('mark', "Shepard's mark (a stage's Node1, else the stage's place)"),
                      ('engage', "where the player engages (every play: mostly the runner's starts)"),
                      ('engage-own', 'where the player engages (plays begun by his own act: A, the trigger)'),
                      ('person', 'a named person at the opening')):
        e = sorted(errs[what])
        if e:
            lines.append(f'  place of {why}: {len(e)} measured, median {e[len(e) // 2] / 100:.2f} m, 90th percentile '
                         f'{e[int(0.9 * (len(e) - 1))] / 100:.2f} m, within 1.5 m {sum(1 for x in e if x <= 150) / len(e) * 100:.0f}%')
    # What only the game can show: each rule's observed frequency over the scenes that were played.
    seen = collections.defaultdict(list)
    for r in rows:
        if not r['plays']:
            continue
        for rule, freq in r['observedFreq'].items():
            if rule not in CALIBRATED:
                seen[rule].append((freq, r['plays']))
    if seen:
        lines.append('  observed only (the geometry can not predict it): rule, scenes where seen, share of their plays')
        for rule, v in sorted(seen.items(), key=lambda kv: -len(kv[1])):
            lines.append(f'    {rule:<22} {len(v):3d} scenes, in {sum(f * n for f, n in v) / max(1, sum(n for _, n in v)) * 100:3.0f}% of their plays '
                         f'(repeated: {sum(1 for f, n in v if n >= 2)} scenes played twice or more, '
                         f'{sum(1 for f, n in v if n >= 2 and f < 1.0)} of them not every time)')
    return lines


def play_next(rows, top):
    """Scenes shown in the world, the riskiest unplayed first: the predicted risk, never played, a kind with few observed scenes."""
    observed_kinds = collections.Counter(r['kind'] for r in rows if r['plays'])
    cand = []
    for r in rows:
        if not r['world']:
            continue
        score = 2 * r['risk'] + (3 if not r['plays'] else 0) + (2 if observed_kinds[r['kind']] < 2 else 0) - (0 if r['geometry'] else 2)
        why = ', '.join(r['predicted']) or 'nothing predicted'
        cand.append((score, r['id'], r['kind'], why, r['plays']))
    cand.sort(key=lambda c: (-c[0], c[1]))
    return [f'  {i + 1:2d}. {c[1]} ({c[2]}; predicted: {c[3]}; played {c[4]}x; score {c[0]})' for i, c in enumerate(cand[:top])]


def write(rows, folder, report, extra_cols=()):
    with open(os.path.join(folder, 'ledger.jsonl'), 'w', encoding='utf-8', newline='\n') as f:
        for r in rows:
            f.write(json.dumps(r) + '\n')
    with open(os.path.join(folder, 'ledger.csv'), 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f)
        cols = ('id', 'kind', 'verdict', 'sequel', 'world', 'hold', 'start', 'geometry', 'opening', 'markM', 'shape', 'authored',
                'predicted', 'risk', 'plays', 'judged', 'observed', 'observedOpenings') + tuple(extra_cols)
        w.writerow(cols)
        for r in rows:
            w.writerow(['|'.join(r[c]) if isinstance(r[c], list) else r[c] for c in cols])
    with open(os.path.join(folder, 'report.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(report) + '\n')


def load_doors(game, path):
    if not path:
        return {}
    if game == 'LE1':
        doors = collections.defaultdict(list)
        package = name = None
        for text in open(path, encoding='utf-8'):
            m = re.match(r'# \d+ x, first (\S+?)\.pcc:TheWorld\.PersistentLevel\.(\S+)', text)
            if m:
                package, name = m.group(1), m.group(2)
                continue
            m = re.match(r'\s+Location = \{X=(-?[\d.]+), Y=(-?[\d.]+), Z=(-?[\d.]+)\}', text)
            if m and package:
                doors[census.map_token(package)].append((name, float(m.group(1)), float(m.group(2)), float(m.group(3))))
                package = None
        return doors
    return census.load_doors(path)


def option(argv, name, default=None):
    return argv[argv.index(name) + 1] if name in argv and argv.index(name) + 1 < len(argv) else default


def options(argv, name):
    """Every value after `name` up to the next --option."""
    if name not in argv:
        return []
    out = []
    for a in argv[argv.index(name) + 1:]:
        if a.startswith('--'):
            break
        out.append(a)
    return out


def stances_dir(argv):
    return option(argv, '--stances', os.path.join(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'stances'))


def pose_census(game, scenes, census_path, scan_paths, logs, trails, rig_paths=None):
    """The continuity census's two rules (research/103): marks each scene it predicts for (`posePredicted`: what the layer still lets
    the player see; `poseRawPredicted`: what it must absorb) and returns the plays' verdicts by (game, key) for the calibration
    ({'after': ..., 'raw': ...}: tools/pose-census.py's play_verdict_after and play_verdict)."""
    pc = _load('pose_census', 'pose-census.py')
    convs, lines, anims, _ = pc.load(census_path)
    stages = pc.load_stages(scan_paths)
    owners = pc.load_owners(scan_paths)
    rigs = pc.load_rigs(rig_paths) if rig_paths else None
    by_key = {pc.scene_key(n): c for n, c in convs.items()}
    for key, row in scenes.items():
        conv = by_key.get(key)
        if conv is None:
            continue
        pops, nodes, starts = pc.predict_conversation(conv, lines, anims, stage=stages.get(key), rigs=rigs, owner_tag=owners.get(key))
        pops = pc.counted(pops)
        row['poseRawPredicted'] = any(p['line'] not in starts for p in pc.raw_pops(pops))
        row['poseAfter'] = pc.after_counts([p for p in pops if p['line'] not in starts])
        row['posePredicted'] = pc.visible_after(row['poseAfter'])
    ring = trails or os.path.join(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'scene-trails')
    plays = pc.read_logs(logs) + (pc.read_trails(ring) if os.path.isdir(ring) else [])
    verdicts = {'after': collections.defaultdict(list), 'raw': collections.defaultdict(list)}
    for play in plays:
        conv = by_key.get(play['key'])
        if conv is None or play['key'] not in scenes:
            continue
        verdicts['raw'][(game, play['key'])].append(pc.play_verdict(play, conv, lines, anims, stage=stages.get(play['key'])))
        verdicts['after'][(game, play['key'])].append(pc.play_verdict_after(play, conv, lines, anims, stage=stages.get(play['key'])))
    return verdicts


def run(argv):
    game = option(argv, '--game')
    if game not in GAMES:
        sys.exit('--game LE1, LE2 or LE3')
    paths = scan_files(options(argv, '--scans'))
    if not paths:
        sys.exit('--scans: no scan files')
    folder = option(argv, '--out', SD.ledger(game))
    os.makedirs(folder, exist_ok=True)
    doors = load_doors(game, option(argv, '--doors'))
    scenes = me1_census(paths, doors) if game == 'LE1' else sequel_census(game, paths, doors)
    pawns = load_pawns(paths)
    # Who is the squad: a hench_ tag in many maps or a slot tag (research/115 "Surprises" 1), not every hench_ tag.
    comp_rules = _load('scene_composition', 'scene-composition.py')
    party = party_from_speakers(scenes, comp_rules.PARTY_MAPS, comp_rules.SQUAD_SLOTS)
    track_squad = {}
    if option(argv, '--pose-census'):
        # With the lines' tracks: the composition's own party rule (speakers and tracks), and each scene's squad from its tracks
        # too, so the predictor stands the squad the composition measures.
        pc = _load('pose_census', 'pose-census.py')
        pc_convs, pc_lines, _anims, _ = pc.load(option(argv, '--pose-census'))
        party = comp_rules.party_tags(pc_convs, pc_lines)
        track_squad = squad_from_tracks(pc_lines, party, comp_rules.SQUAD_SLOTS, pc.norm, pc.scene_key)
    inputs = [i for i in (scene_input(game, row, pawns, doors, party, comp_rules.SQUAD_SLOTS, track_squad.get(row['key']))
                          for row in scenes.values()) if i is not None]
    mark_fixed(inputs)
    if option(argv, '--intent'):
        print(f'intent: {add_intent(inputs, option(argv, "--intent"))} scenes with their dominant composition\'s facings and seats')
    exe = predictor_exe(option(argv, '--exe'))
    preds = predict(inputs, exe, folder)
    if '--squad-range' in argv:
        sensitivity = squad_range(inputs, preds, exe, folder)
        with open(os.path.join(folder, 'squad-range.jsonl'), 'w', encoding='utf-8') as out:
            for row in sensitivity:
                print(json.dumps(row), file=out)
        print(f"squad count changes finding classes in {sum(bool(r['conditional']) for r in sensitivity)} of {len(sensitivity)} scenes with formation slots")
    by_id = {i['id']: i for i in inputs}
    logs = options(argv, '--logs') or default_logs()
    windows = [] if '--keep-canaries' in argv else canary_windows()
    plays = merge(observed_records(stances_dir(argv), windows), observed_logs(logs, windows))
    pose_plays, predicted = None, PREDICTED
    if option(argv, '--pose-census'):
        pose_plays = pose_census(game, scenes, option(argv, '--pose-census'), paths, logs, option(argv, '--trails'), options(argv, '--rigs'))
        predicted = PREDICTED + (POSE_RULE, POSE_RAW_RULE)
    rows = build_rows(game, scenes, preds, plays)
    report = [f'{game}: the scene ledger ({len(paths)} scan files; {len(logs)} logs; records from {stances_dir(argv)}; '
              f'{len(windows)} broken runs\' windows left out)']
    incomplete = sum(bool(missing_slots(s.get('conv') or {})) for s in scenes.values())
    if incomplete:
        report.append(f'WARNING: {incomplete} conversations reference missing speaker slots. '
                      'Check scan freshness before trusting cast, squad and gaze predictions.')
    report += rates(rows, predicted)
    report += calibration(rows, by_id, preds, plays, game, pose_plays)
    report.append(f'play next (the riskiest scenes shown in the world, the unplayed first):')
    report += play_next(rows, int(option(argv, '--top', '15')))
    extra = ()
    if '--composition' in argv:
        # The composition timeline (research/115): the lines' stage-node keys and matinee moves, the dominant composition and the
        # distance of the predictions from it, as columns and a report section.
        if not option(argv, '--pose-census'):
            sys.exit('--composition needs --pose-census (the lines\' facing keys and gestures)')
        comp = comp_rules
        results = comp.compose_game(game, option(argv, '--pose-census'), paths, doors, by_id, preds, scenes, pawns)
        comp.add_columns(rows, results)
        comp.write_jsonl(results, folder)
        report += comp.report(game, results, int(option(argv, '--top', '15')))
        extra = comp.COLUMNS
    write(rows, folder, report, extra)
    print('\n'.join(report))
    print(f'-> {folder} (ledger.csv, ledger.jsonl, report.txt, scenes.jsonl, predictions.jsonl'
          f'{", compositions.jsonl" if extra else ""}{", squad-range.jsonl" if "--squad-range" in argv else ""}: game data, keep private)')
    return 0


def diff(argv):
    if len(argv) < 2:
        sys.exit(__doc__)
    before = {r['id']: r for r in (json.loads(t) for t in open(argv[0], encoding='utf-8'))}
    after = {r['id']: r for r in (json.loads(t) for t in open(argv[1], encoding='utf-8'))}
    rose, fell = [], []
    per_rule = collections.Counter()
    for k in sorted(set(before) | set(after)):
        a = set((before.get(k) or {}).get('predicted', []))
        b = set((after.get(k) or {}).get('predicted', []))
        for r in b - a:
            per_rule[(r, '+')] += 1
        for r in a - b:
            per_rule[(r, '-')] += 1
        if b - a:
            rose.append(f'  + {k}: {", ".join(sorted(b - a))}' + (f' (gone: {", ".join(sorted(a - b))})' if a - b else ''))
        elif a - b:
            fell.append(f'  - {k}: {", ".join(sorted(a - b))}')
    print(f'{len(before)} scenes before, {len(after)} after; {len(rose)} rose, {len(fell)} fell')
    for rule in PREDICTED:
        if per_rule[(rule, '+')] or per_rule[(rule, '-')]:
            print(f'  {rule}: +{per_rule[(rule, "+")]} -{per_rule[(rule, "-")]}')
    print('\n'.join(rose + fell))
    return 1 if rose else 0


def inventory(argv):
    windows = [] if '--keep-canaries' in argv else canary_windows()
    plays = observed_records(stances_dir(argv), windows)
    logs = options(argv, '--logs') or default_logs()
    log_plays = observed_logs(logs, windows)
    for game in GAMES:
        rec = {k: v for k, v in plays.items() if k[0] == game}
        lg = {k: v for k, v in log_plays.items() if k[0] == game}
        conv_r = [k for k in rec if not k[1].startswith('moment:')]
        both = set(conv_r) | set(lg)
        judged = {k for k in conv_r} | {k for k, v in lg.items() if any(p.get('judged') for p in v)}
        print(f'{game}: records {sum(len(v) for v in rec.values())} plays of {len(conv_r)} conversations and '
              f'{len(rec) - len(conv_r)} moments; logs {sum(len(v) for v in lg.values())} plays of {len(lg)} conversations '
              f'({sum(1 for v in lg.values() if any(p.get("judged") for p in v))} with the audit summary); distinct conversations '
              f'played {len(both)}, judged {len(judged)}; played twice or more {sum(1 for k in both if len(rec.get(k, [])) + len(lg.get(k, [])) >= 2)}')
    print(f'({len(logs)} log files read)')
    return 0


def reach_windows(game):
    """[(since, until, result)] of tools/scene-reach.ps1's runs (results.jsonl: the run's folder time to its line's `when`)."""
    path = SD.results(game)
    out = []
    if not os.path.exists(path):
        return out
    for text in open(path, encoding='utf-8'):
        try:
            r = json.loads(text)
            end = datetime.datetime.fromisoformat(r['when'])
            m = re.search(r'(\d\d)(\d\d)(\d\d)$', r.get('folder') or '')
        except (ValueError, KeyError):
            continue
        if not m:
            continue
        start = end.replace(hour=int(m.group(1)), minute=int(m.group(2)), second=int(m.group(3)))
        if start > end:
            start -= datetime.timedelta(days=1)
        out.append((start, end, r))
    return out


def plays_table(game, groups, entries, reach, kinds, base):
    """One row per play of a game's scenes (records grouped by tools/scene_audit.py): its kind, how it started (the set's route, A,
    or a fallback the reach runner fired), its findings and which of them no baseline excuses (a rule the scene's baseline holds,
    under the entry's own key, and not one of scene_audit.ABSOLUTE)."""
    rows = []
    for (_day, _number, _name, _part), records in sorted(groups.items(), key=lambda kv: kv[1][0]['_file']):
        records.sort(key=lambda s: s['_file'])
        last = records[-1]
        if last.get('game', 'LE1') != game or not last['player'].get('eyes'):
            continue
        moment = last.get('opening') == 'moment'
        key = audit.baseline_key(records, entries)
        census_key = scene_key(last['conversation'])
        at = audit.stamp_of(records[0]['_file'])
        entry = audit.entry_of(records, entries)
        run = next((r for a, b, r in reach if a <= at <= b), None)
        if entry:
            by, run_id = 'set', f"set-{entry['since'].strftime('%H%M%S')}"
        elif run:
            by, run_id = ('A' if run.get('by') == 'A' else 'fallback'), run.get('folder', '').replace('conversation-walk-', '')
        else:
            by, run_id = 'other', ''
        try:
            found = audit.findings(records)
        except (KeyError, TypeError, ValueError):
            found = []
        rules = sorted({f['rule'] for f in found})
        held = set((base.get(key) or {}).get('findings') or [])
        open_rules = [r for r in rules if r not in held or r in audit.ABSOLUTE]
        rows.append({'game': game, 'key': key, 'scene': census_key, 'kind': 'moment' if moment else kinds.get(census_key, '?'),
                     'at': at.isoformat(timespec='seconds'), 'by': by, 'run': run_id, 'records': len(records), 'rules': rules,
                     'open': open_rules, 'baseline': key in base,
                     'severity': {r: audit.RULES[r][0] for r in rules if r in audit.RULES}})
    return rows


def plays_report(rows):
    """Per kind: plays, the share with a finding no baseline excuses, and by A / fallback / set; per rule and scene, how often."""
    lines = ['| Kind | Scenes | Plays | With an un-excused finding | By A / fallback / set |', '|---|---|---|---|---|']
    for kind in sorted({r['kind'] for r in rows}) + ['all']:
        rs = [r for r in rows if kind in ('all', r['kind'])]
        bad = [r for r in rs if r['open']]
        by = collections.Counter(r['by'] for r in rs)
        bad_by = collections.Counter(r['by'] for r in bad)
        lines.append(f"| {kind} | {len({r['key'] for r in rs})} | {len(rs)} | {len(bad)} ({len(bad) * 100 // max(1, len(rs))}%) | "
                     + ' / '.join(f"{by[b]} ({bad_by[b]})" for b in ('A', 'fallback', 'set')) + (f", other {by['other']}" if by['other'] else '') + ' |')
    lines += ['', '| Rule (severity) | Scene: un-excused plays of its plays | Excused by a baseline |', '|---|---|---|']
    rules = sorted({x for r in rows for x in r['rules']}, key=lambda x: (-audit.RULES.get(x, (0,))[0], x))
    for rule in rules:
        opened, excused = [], []
        for key in sorted({r['key'] for r in rows}):
            rs = [r for r in rows if r['key'] == key]
            n_open = sum(1 for r in rs if rule in r['open'])
            n_exc = sum(1 for r in rs if rule in r['rules'] and rule not in r['open'])
            short = key.split(':', 1)[-1].split('.')[-1]
            if n_open:
                opened.append(f'`{short}` {n_open} of {len(rs)}')
            if n_exc:
                excused.append(f'`{short}` {n_exc} of {len(rs)}')
        lines.append(f"| {rule} ({audit.RULES.get(rule, ('?',))[0]}) | {'; '.join(opened) or '-'} | {'; '.join(excused) or '-'} |")
    return lines


def plays_cmd(argv):
    """`plays --game LE3 --since <time> [--until <time>] [--json <file>]`: the plays of a stretch, broken runs left out (lane RUNS2)."""
    game = option(argv, '--game')
    if game not in GAMES:
        sys.exit('--game LE1, LE2 or LE3')
    since = datetime.datetime.fromisoformat(option(argv, '--since', '2000-01-01T00:00:00'))
    until = datetime.datetime.fromisoformat(option(argv, '--until', '2100-01-01T00:00:00'))
    windows = [] if '--keep-canaries' in argv else canary_windows()
    entries = [e for e in audit.load_entries() if not e.get('canary')]
    stances = []
    for path in glob.glob(os.path.join(stances_dir(argv), '*.json')):
        try:
            t = audit.stamp_of(path)
        except ValueError:
            continue
        if not (since <= t <= until) or in_windows(t, windows):
            continue
        try:
            st = json.load(open(path, encoding='utf-8'))
        except (OSError, ValueError):
            continue
        if isinstance(st, dict) and 'player' in st and 'people' in st and 'number' in st:
            st['_file'] = path
            stances.append(st)
    ledger_file = option(argv, '--ledger', os.path.join(SD.ledger(game), 'ledger.jsonl'))
    kinds = {}
    if os.path.exists(ledger_file):
        for text in open(ledger_file, encoding='utf-8'):
            row = json.loads(text)
            kinds[row['key']] = row['kind']
    with open(os.path.join(HERE, f'conversation-audit-baseline-{game.lower()}.json'), encoding='utf-8') as f:
        base = json.load(f)['scenes']
    rows = plays_table(game, audit.group(stances), entries, reach_windows(game), kinds, base)
    print('\n'.join(plays_report(rows)))
    print()
    for r in rows:
        print(f"{r['at']} {r['run']:>22} {r['by']:8} {r['kind']:7} {r['key'].split(':', 1)[-1][:60]:60} open: {', '.join(r['open']) or '-'}"
              f"{'; excused: ' + ', '.join(sorted(set(r['rules']) - set(r['open']))) if set(r['rules']) - set(r['open']) else ''}")
    if option(argv, '--json'):
        with open(option(argv, '--json'), 'w', encoding='utf-8', newline='\n') as f:
            json.dump(rows, f, indent=1)
    return 0


def main(argv):
    if not argv or argv[0] not in ('run', 'diff', 'inventory', 'plays'):
        print(__doc__)
        return 2
    return {'run': run, 'diff': diff, 'inventory': inventory, 'plays': plays_cmd}[argv[0]](argv[1:])


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

# SPDX-License-Identifier: MIT
"""Every first-person scene of a sequel, sorted by ME1's kinds and verdicts, and by what holds the player still (research/97,
lane AUD3, 2026-11-28; the sequels' twin of tools/conversation-scan.py, ME1's sorter of research/59 "The scan").

Reads the plain scan of `tools/conversation-scan <CookedPCConsole> <new.jsonl> --game LE2|LE3` (the base game's folder and each
DLC's, one file each; tools/conversation-scan/README.md), which records per conversation its graph, per line (a conversation
node's matinee) each group's tracks, move tracks' first and last keys (`moves`), walking gestures (`walkGestures`), sitting poses
(`seatPoses`) and whom its tracks act on (`actors`), per start its stage, owner, black-out and fade-in flags and the script that
leads to it (`via`), every level matinee (`matinee`) and every placed trigger (`trigger`).

    python -I tools/sequel-scene-census.py --game LE3 <scan.jsonl> [<dlc scan.jsonl> ...] [--list <class>] [--json <out>]

The output is game data (conversation names, counts): keep --list and --json output in scratch/. The counts are ours.

ME1's kinds, its rule unchanged (conversation-scan.py `kind`), with the sequels' readings:
  ambient   every starting entry ambient (the sequels' controller decides by the first start entry that holds: never the
            conversation mode; conversation-presence.py's rule)
  framed    authored camera work (a director track, or a moving camera group) on a quarter or more of its lines
  remote    a transmission stage, a name for one (transmission, distress) or a video call (the sequels' `_v` names)
  walks     someone other than Shepard moves more than 1.5 m in a line (a move track; the sequels key every actor with one-key
            move tracks, which are placements, not walks)
  stage     started on a stage
  free      the rest
ME1's verdict, its rule unchanged (conversation-scan.py `verdict`): screen (framed, or the game walks Shepard in a line), check
(a wide stage, or someone walks), world. On the sequels the 3D screen is decided otherwise (research/le3-conversations-in-world.md
5.1: framing is no reason there): the sequels' verdict is the module's own, offline: `noplace` (the presence table,
cw::NoPlaceForPlayer), `actedon` (the acted-on table, cw::OthersActOnPlayer), else `world`.

What holds the player still (the owner's walking rule for the sequels, 2026-11-28, research/97 section 5.6: no walk with the wheel
up, seated, in the game's black, on a moving lift or ride, or while a scene action has his hands; the circle follows a walk-and-talk):
per conversation shown in the world, from its lines,
  seat       Shepard sits in a line (a sitting pose on the player's gesture track): the stick never walks a seat
  ride       a shuttle, car, lift, tram or a door the scene runs moves more than 1.5 m in a line (what he stands on moves: held)
  black      a line holds a black-screen track, or the start comes out of black (the game's black moves the player: held)
  pace       the game walks Shepard more than 1.5 m in a line (a walk-and-talk: his track withheld, the scene sets where he goes)
  far        ... and the line's walk ends past the circle (4 m from where it began): the circle follows a continuous walk since 2026-11-28
  trigger    a placed trigger within the circle and 3 m of the stage (the walk's guard: on ME1, and on the sequels since research/97)
  wheel      a wheel (a standard reply): the stick is the wheel's while it is up (the rule)
Moments (level matinees, not a conversation's lines, that move Shepard more than 1.5 m): counted by director, seat and black.
Start positions (lane AUD2's question, research/96 section 1.4, counted here for each sequel): a start whose script teleports the
player before it, from an event at a door (its originator a door: the scene's people beyond the door he opens) or a teleport over
4 m from where the event's originator stands; `sceneDoor` a line animates the scene's own door (a door, gate, hatch or shutter
group that moves or plays an animation: Miranda's first meeting on ME2, a door-shaped point of interest whose line slides it open);
`beyondLeash` the owner or the stage more than 4 m from where the player engages (the event's originator: a use, a touch, a talk);
`doorBetween` (with `--doors <conversation-scan --class-dump SFXDoor output>`) a placed door within 1 m of the line between where he
engages and the owner or the stage, on the same map. "Out of reach" is any of the door ones or beyondLeash.

    python -I tools/sequel-scene-census.py --game LE2 <scans> [--doors scratch/<folder>/all-SFXDoor.txt]

Tests: tests/SequelSceneCensusTests.py (ctest mevr-sequel-scene-census) on synthetic records.
"""
import collections
import importlib.util
import json
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
INC_DIR = os.path.join(HERE, '..', 'src', 'core', 'vr')


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


presence = _load('conversation_presence', 'conversation-presence.py')

CAMERA_GROUP = re.compile(r'cam|flyer|shot', re.IGNORECASE)          # ME1's (conversation-scan.py)
SHEPARD_GROUP = re.compile(r'^(player|shepard|shep|pc|pc_.*|hm[mf]_pc.*)$', re.IGNORECASE)
RIDE_GROUP = re.compile(r'shuttle|kodiak|car$|^car|skycar|lift|elevator|tram|train|vehicle|door', re.IGNORECASE)
MOVE_UNITS = 150.0       # "moves": more than 1.5 m in one line (research/le3-conversations-in-world.md section 4)
CIRCLE_UNITS = 400.0     # today's circle (worldMoveLeashM 4)
TRIGGER_REACH = 700.0    # the circle and 3 m (ME1's TriggersNear reach)
TELEPORT_FAR = 400.0
WIDE_STAGE = 400         # ME1's wide stage (its type's size in units)
DOOR_GROUP = re.compile(r'door|gate|hatch|shutter', re.IGNORECASE)  # a line's group that is the scene's own door
DOOR_NEAR = 100.0        # a placed door within 1 m of the line from the engage point (research/96)


def map_token(package):
    """BioD_ProCer_300ShuttleBay -> procer (the level's map, shared by its BioA_/BioD_/BioP_ packages)."""
    parts = (package or '').split('_')
    return parts[1].lower() if len(parts) > 1 else (package or '').lower()


def load_doors(path):
    """Every placed SFXDoor's place by map, from `conversation-scan <cooked> <out> --game LE2 --class-dump SFXDoor`."""
    doors = collections.defaultdict(list)
    if not path:
        return doors
    package = name = None
    for text in open(path, encoding='utf-8'):
        m = re.match(r'# \d+ x, first (\S+?)\.pcc:TheWorld\.PersistentLevel\.(\S+)', text)
        if m:
            package, name = m.group(1), m.group(2)
            continue
        m = re.match(r'\s+Location = \{X=(-?[\d.]+), Y=(-?[\d.]+), Z=(-?[\d.]+)\}', text)
        if m and package:
            doors[map_token(package)].append((name, float(m.group(1)), float(m.group(2)), float(m.group(3))))
            package = None
    return doors


def near_segment(p, a, b):
    """How far p is from the segment a-b (flat), and whether it lies between its ends."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    length2 = dx * dx + dy * dy
    if length2 < 1.0:
        return math.hypot(p[0] - a[0], p[1] - a[1]), False
    t = ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / length2
    between = 0.05 < t < 0.95
    t = max(0.0, min(1.0, t))
    return math.hypot(p[0] - (a[0] + t * dx), p[1] - (a[1] + t * dy)), between


def reach_facts(start_records, doors):
    """Where the drawn scene stands from where the player engages (research/96): the owner or the stage past the 4 m circle, a placed
    door on the way."""
    f = collections.Counter()
    for s in start_records:
        engage = (s.get('via') or {}).get('originatorAt')
        targets = [t for t in (s.get('ownerAt'), s.get('stageAt')) if t]
        if not engage or not targets:
            continue
        if any(math.hypot(t[0] - engage[0], t[1] - engage[1]) > CIRCLE_UNITS for t in targets):
            f['beyondLeash'] = 1
        for (_name, x, y, z) in doors.get(map_token(s.get('package')), []):
            for t in targets:
                d, between = near_segment((x, y), engage, t)
                if between and d <= DOOR_NEAR and abs(z - engage[2]) < 400.0 and math.hypot(t[0] - engage[0], t[1] - engage[1]) > MOVE_UNITS:
                    f['doorBetween'] = 1
    return f


def key(name):
    return presence.key(name)


def moves_of(group):
    best = 0.0
    for mv in group.get('moves') or []:
        best = max(best, float(mv.get('netUnits') or 0.0), float(mv.get('pathUnits') or 0.0))
    return best


def net_of(group):
    return max([float(mv.get('netUnits') or 0.0) for mv in group.get('moves') or []] or [0.0])


def is_shepard(group):
    return bool(group.get('name')) and bool(SHEPARD_GROUP.match(group['name']))


def line_facts(matinees):
    """One line (a conversation node's matinees): what its groups do."""
    f = collections.Counter()
    groups = [g for m in matinees for g in m.get('groups') or []]
    director = any(g.get('class') == 'InterpGroupDirector' for g in groups)
    camera_move = any(moves_of(g) > 0 and CAMERA_GROUP.search(g.get('name') or '') for g in groups)
    f['director'] = director
    f['authoredCamera'] = director or camera_move
    shep_walk = 0.0
    shep_net = 0.0
    other_walk = 0.0
    for g in groups:
        name = g.get('name') or ''
        tracks = g.get('tracks') or []
        if g.get('class') == 'InterpGroupDirector' or CAMERA_GROUP.search(name):
            continue
        # The scene's own door (research/96): a door group the line moves or animates, whatever the distance.
        if DOOR_GROUP.search(name) and (g.get('moves') or 'InterpTrackAnimControl' in tracks):
            f['sceneDoor'] = 1
        d = moves_of(g)
        if is_shepard(g):
            shep_walk = max(shep_walk, d)
            shep_net = max(shep_net, net_of(g))
        elif RIDE_GROUP.search(name):
            if d > MOVE_UNITS:
                f['ride'] = 1
        elif d > MOVE_UNITS:
            other_walk = max(other_walk, d)
        for w in g.get('walkGestures') or []:
            actor = w.get('actor') or name
            if actor == 'Player' or SHEPARD_GROUP.match(actor or ''):
                f['shepGesture'] = 1
            else:
                f['otherGesture'] = 1
        for s in g.get('seatPoses') or []:
            actor = s.get('actor') or name
            if actor == 'Player' or SHEPARD_GROUP.match(actor or ''):
                f['shepSeat'] = 1
            else:
                f['otherSeat'] = 1
        if 'SFXInterpTrackBlackScreen' in tracks:
            f['black'] = 1
        if 'InterpTrackFade' in tracks:
            f['fade'] = 1
        if 'SFXInterpTrackSetPlayerNearClipPlane' in tracks:
            f['nearClip'] = 1
        if 'Player' in (g.get('actors') or []) or is_shepard(g):
            f['player'] = 1
    # a black-screen track can sit on a group of its own (no actor)
    if any('SFXInterpTrackBlackScreen' in (g.get('tracks') or []) for g in groups):
        f['black'] = 1
    f['shepWalkUnits'] = shep_walk
    f['shepNetUnits'] = shep_net
    f['otherWalkUnits'] = other_walk
    # His move with a walking gesture in the same line is a walk he is shown doing (a walk-and-talk); without one it is a place
    # the line puts him at for its shot (a cut within the scene).
    f['shepWalked'] = 1 if shep_walk > MOVE_UNITS and f['shepGesture'] else 0
    return f


def load(paths):
    convs = collections.defaultdict(list)
    lines = collections.defaultdict(list)       # (package, Node_Data_Sequence prefix) -> [(node id, matinees)]
    starts = collections.defaultdict(list)      # conversation name -> start records
    matinees = []                               # level matinees that move Shepard
    triggers = collections.defaultdict(list)    # package -> trigger places
    for path in paths:
        for text in open(path, encoding='utf-8'):
            r = json.loads(text)
            kind = r.get('kind')
            if kind == 'conversation':
                convs[r['name']].append(r)
            elif kind == 'cinematic' and '.Node_Data_Sequence.' in r['path']:
                prefix = r['path'].split('.Node_Data_Sequence.')[0] + '.Node_Data_Sequence'
                lines[(r['package'], prefix)].append(((r.get('props') or {}).get('m_nNodeID'), r.get('matinees') or []))
            elif kind == 'start' and r.get('conv'):
                starts[r['conv']].append(r)
            elif kind == 'matinee' and '.Node_Data_Sequence.' not in r['path']:
                groups = r.get('groups') or []
                shep = max([moves_of(g) for g in groups if is_shepard(g) and not CAMERA_GROUP.search(g.get('name') or '')] or [0.0])
                if shep > MOVE_UNITS or any(s.get('actor') == 'Player' or is_shepard(g) for g in groups for s in g.get('seatPoses') or []):
                    matinees.append({'path': r['path'], 'package': r['package'], 'shepUnits': shep, 'length': r.get('length', 0.0),
                                     'director': any(g.get('class') == 'InterpGroupDirector' for g in groups),
                                     'seat': any((s.get('actor') or g.get('name') or '') == 'Player' or is_shepard(g)
                                                 for g in groups for s in g.get('seatPoses') or []),
                                     'black': any('SFXInterpTrackBlackScreen' in (g.get('tracks') or []) or 'InterpTrackFade' in (g.get('tracks') or [])
                                                  for g in groups),
                                     'via': r.get('via')})
            elif kind == 'trigger' and r.get('at'):
                triggers[r['package']].append(r['at'])
    return convs, lines, starts, matinees, triggers


def read_table(file, game):
    """The keys of one game's array in a generated .inc (ConversationPresence's block, ActedOn's array)."""
    path = os.path.join(INC_DIR, file)
    if not os.path.exists(path):
        return set()
    text = open(path, encoding='utf-8').read()
    if f'// BEGIN {game}' in text:
        block = text.split(f'// BEGIN {game}')[1].split(f'// END {game}')[0]
    else:
        m = re.search(r'kActedOnConversations' + game.capitalize() + r'\[\] = \{(.*?)\};', text, re.S)
        block = m.group(1) if m else ''
    return set(re.findall(r'"([a-z0-9_]+)"', block))


def acted_on_whole(game):
    """The acted-on conversations shown on the 3D screen whole (cw::ActedOnWhole): a line whose node is not known (-1, -1 in
    ActedOnTable.inc's kActedOnLines). Every other acted-on conversation is held in the world until its first acted-on line since
    2026-12-02 (docs/systems/conversations-world.md "First person until the acted-on line")."""
    path = os.path.join(INC_DIR, 'ActedOnTable.inc')
    if not os.path.exists(path):
        return set()
    n = {'LE1': 1, 'LE2': 2, 'LE3': 3}.get(game)
    text = open(path, encoding='utf-8').read()
    return {k for g, k in re.findall(r'\{(\d), "([a-z0-9_]+)", -1, -1\}', text) if int(g) == n}


def scene_action_keys(game):
    """The conversations with a scene action's row (SceneActionTable.inc: a line where the player performs a hand action at a place)."""
    path = os.path.join(INC_DIR, 'SceneActionTable.inc')
    if not os.path.exists(path):
        return set()
    keys = set()
    for m in re.finditer(r'\{Game::' + game + r', "[^"]*", "([^"]+)\.Node_Data_Sequence\.', open(path, encoding='utf-8').read()):
        keys.add(key(m.group(1)))
    return keys


def start_facts(start_records):
    f = collections.Counter()
    spreads = []
    for s in start_records:
        if s.get('stage'):
            f['stage'] = 1
        if s.get('blackOut') or s.get('fadeIn'):
            f['startBlack'] = 1
        if 'transmission' in (s.get('stageType') or '').lower():
            f['transmission'] = 1
        m = re.search(r'_(\d{3,4})(_|$)', (s.get('stageType') or '').split('.')[-1])
        if m:
            spreads.append(int(m.group(1)))
        via = s.get('via') or {}
        chain = [c.get('class') or '' for c in via.get('chain') or []]
        if any(c == 'SeqAct_Teleport' for c in chain):
            f['teleport'] = 1
            if 'door' in (via.get('originatorClass') or '').lower():
                f['doorTeleport'] = 1
        if 'door' in (via.get('originatorClass') or '').lower():
            f['doorEvent'] = 1
    f['stageSpread'] = max(spreads) if spreads else 0
    return f


def near_triggers(start_records, triggers):
    best = 0
    for s in start_records:
        at = s.get('stageAt') or s.get('ownerAt')
        if not at:
            continue
        n = sum(1 for t in triggers.get(s.get('package'), []) if math.hypot(t[0] - at[0], t[1] - at[1]) <= TRIGGER_REACH and abs(t[2] - at[2]) <= 400)
        best = max(best, n)
    return best


def teleport_far(start_records, teleports):
    """A teleport of the player in the start's script over TELEPORT_FAR from the event's originator (the scene starts him past it)."""
    for s in start_records:
        via = s.get('via') or {}
        origin = via.get('originatorAt')
        if not origin:
            continue
        for c in via.get('chain') or []:
            if c.get('class') == 'SeqAct_Teleport':
                dest = teleports.get(c.get('op'))
                if dest and math.hypot(dest[0] - origin[0], dest[1] - origin[1]) > TELEPORT_FAR:
                    return True
    return False


def has_wheel(conv):
    replies = conv.get('replyNodes') or []
    return any(r.get('type') == 'REPLY_STANDARD' for r in replies)


def classify(convs, lines, starts, game, teleports=None, doors=None):
    teleports = teleports or {}
    doors = doors or {}
    noplace = read_table('ConversationPresence.inc', game)
    actedon = read_table('ActedOnTable.inc', game)
    actedon_whole = acted_on_whole(game)
    actions = scene_action_keys(game)
    presence_kinds = presence.classify(convs, {k: [m for _, m in v] for k, v in lines.items()})
    out = {}
    for name, copies in convs.items():
        best = max(copies, key=lambda r: len(r.get('nodes', [])))
        k = key(name)
        c = {'name': name, 'key': k, 'lines': best.get('entries', 0) + best.get('replies', 0)}
        if presence_kinds.get(name) == 'ambient':
            c['kind'] = 'ambient'
            c['verdict'] = '-'
            c['sequel'] = '-'
            out[name] = c
            continue
        seen = set()
        nodes = 0
        m = collections.Counter()
        shep_lines = []
        for copy in copies:
            for node_id, mats in lines.get((copy['package'], (copy.get('matineeSequence') or {}).get('path')), []):
                if node_id in seen:
                    continue
                seen.add(node_id)
                nodes += 1
                lf = line_facts(mats)
                for f in ('director', 'authoredCamera', 'ride', 'shepGesture', 'otherGesture', 'shepSeat', 'otherSeat', 'black', 'fade',
                          'nearClip', 'player', 'shepWalked', 'sceneDoor'):
                    m[f] += lf[f]
                if lf['shepWalkUnits'] > MOVE_UNITS:
                    m['shepWalkLines'] += 1
                    shep_lines.append(lf['shepNetUnits'])
                if lf['otherWalkUnits'] > MOVE_UNITS:
                    m['otherWalkLines'] += 1
                m['shepWalkMax'] = max(m['shepWalkMax'], lf['shepWalkUnits'])
        st = start_facts(starts.get(name, []))
        c['nodes'] = nodes
        c['facts'] = {**{f: v for f, v in m.items() if v}, **{f: v for f, v in st.items() if v}}
        # ME1's kind and verdict (conversation-scan.py), with the sequels' readings above.
        remote = st['transmission'] or re.search(r'transmission|distress', k) or k.endswith('_v') or '_v_' in k
        if nodes and m['authoredCamera'] * 4 >= nodes:
            kind = 'framed'
        elif remote:
            kind = 'remote'
        elif m['otherWalkLines']:
            kind = 'walks'
        elif st['stage']:
            kind = 'stage'
        else:
            kind = 'free'
        c['kind'] = kind
        shep_move = m['shepWalkLines'] > 0
        if kind == 'framed' or shep_move:
            c['verdict'] = 'screen'
        elif st['stageSpread'] >= WIDE_STAGE or kind == 'walks':
            c['verdict'] = 'check'
        else:
            c['verdict'] = 'world'
        # An acted-on conversation is on the 3D screen whole only when a line's node is not known; the others are held in the world
        # until their first acted-on line (2026-12-02), so they count as shown in the world, `actedOnLine` saying they switch.
        c['sequel'] = 'noplace' if k in noplace else 'actedon' if k in actedon_whole else 'world'
        c['actedOnLine'] = c['sequel'] == 'world' and k in actedon
        # What holds the player still (or would), for a scene shown in the world.
        hold = []
        if m['shepSeat']:
            hold.append('seat')
        if m['ride']:
            hold.append('ride')
        if m['black'] or st['startBlack']:
            hold.append('black')
        if shep_move:
            hold.append('pace')
            # The walk's end past the circle: one line's own net move (first key to last) over 4 m. Lines are branches, so their
            # sum is no walk; the longest line is the least the scene walks him.
            c['shepWalkM'] = round(max(shep_lines or [0.0]) / 100.0, 2)
            if max(shep_lines or [0.0]) > CIRCLE_UNITS:
                hold.append('far')
        if k in actions:
            hold.append('action')
        if has_wheel(best):
            hold.append('wheel')
        c['hold'] = hold
        reach = reach_facts(starts.get(name, []), doors)
        c['start'] = [f for f in ('teleport', 'doorEvent', 'doorTeleport') if st[f]] + (['sceneDoor'] if m['sceneDoor'] else []) + \
            [f for f in ('beyondLeash', 'doorBetween') if reach[f]]
        out[name] = c
    return out


def triggers_near(out, starts, triggers):
    for name, c in out.items():
        if c['kind'] == 'ambient':
            continue
        n = near_triggers(starts.get(name, []), triggers)
        c['triggersNear'] = n
        if n and 'trigger' not in c['hold']:
            c['hold'].append('trigger')


def summary(out, matinees, game):
    full = [c for c in out.values() if c['kind'] != 'ambient']
    world = [c for c in full if c['sequel'] == 'world']
    rows = []
    rows.append(f'{game}: {len(out)} conversations, {len(full)} played in the conversation mode, {len(out) - len(full)} ambient')
    rows.append('ME1 kinds: ' + ', '.join(f'{k} {n}' for k, n in sorted(collections.Counter(c["kind"] for c in full).items())))
    rows.append('ME1 verdicts: ' + ', '.join(f'{k} {n}' for k, n in sorted(collections.Counter(c["verdict"] for c in full).items())))
    rows.append('the sequels\' verdicts: ' + ', '.join(f'{k} {n}' for k, n in sorted(collections.Counter(c["sequel"] for c in full).items())))
    kinds_by = collections.defaultdict(collections.Counter)
    for c in full:
        kinds_by[c['kind']][c['sequel']] += 1
    rows.append('kind x the sequels\' verdict: ' + '; '.join(f'{k}: ' + ', '.join(f'{v} {n}' for v, n in sorted(cnt.items())) for k, cnt in sorted(kinds_by.items())))
    holds = collections.Counter(h for c in world for h in c['hold'])
    rows.append(f'shown in the world ({len(world)}): ' + ', '.join(f'{h} {holds[h]}' for h in ('wheel', 'seat', 'ride', 'black', 'action', 'pace', 'far', 'trigger')))
    imperative = {'seat', 'ride', 'black', 'action'}
    rows.append(f'  held still somewhere by an imperative class (seat, ride, black, action): {sum(1 for c in world if set(c["hold"]) & imperative)}; '
                f'never: {sum(1 for c in world if not set(c["hold"]) & imperative)} (of which a walk-and-talk {sum(1 for c in world if not set(c["hold"]) & imperative and "pace" in c["hold"])})')
    walks = sorted(c.get('shepWalkM', 0.0) for c in world if 'pace' in c['hold'])
    if walks:
        rows.append(f'  pace: the longest line walks him {walks[len(walks) // 2]:.1f} m (median); within 4 m {sum(1 for w in walks if w <= 4)}, '
                    f'4-8 m {sum(1 for w in walks if 4 < w <= 8)}, past 8 m {sum(1 for w in walks if w > 8)}; with his walking gesture in the '
                    f'line (a walk-and-talk) {sum(1 for c in world if "pace" in c["hold"] and c["facts"].get("shepWalked"))}, without (a place '
                    f'for a shot) {sum(1 for c in world if "pace" in c["hold"] and not c["facts"].get("shepWalked"))}; by a gesture only (no move '
                    f'track): {sum(1 for c in world if c["facts"].get("shepGesture") and "pace" not in c["hold"])}')
    none = sum(1 for c in world if not set(c['hold']) & {'seat', 'ride', 'black', 'pace', 'trigger'})
    rows.append(f'  none of seat, ride, black, pace, trigger: {none}; seat or ride (held still by the rule or what he stands on): '
                f'{sum(1 for c in world if set(c["hold"]) & {"seat", "ride"})}')
    facts = collections.Counter()
    for c in world:
        for f in ('otherSeat', 'shepGesture', 'otherGesture', 'nearClip', 'fade'):
            facts[f] += 1 if c['facts'].get(f) else 0
    rows.append('  also: ' + ', '.join(f'{f} {n}' for f, n in facts.items()))
    starts = collections.Counter(s for c in full for s in c['start'])
    rows.append('start positions (lane AUD2\'s question): ' + ', '.join(f'{s} {starts[s]}' for s in ('teleport', 'doorEvent', 'doorTeleport',
                                                                                                    'sceneDoor', 'beyondLeash', 'doorBetween')))
    shown = collections.Counter(s for c in world for s in c['start'])
    reach = ('doorEvent', 'sceneDoor', 'doorBetween', 'beyondLeash')
    by_door = sum(1 for c in world if set(c['start']) & {'doorEvent', 'sceneDoor', 'doorBetween'})
    rows.append(f'  shown in the world: ' + ', '.join(f'{s} {shown[s]}' for s in reach) +
                f'; the drawn scene out of reach from where he engages (any of them): {sum(1 for c in world if set(c["start"]) & set(reach))} '
                f'({by_door} by a door)')
    far_tp = sum(1 for c in full if c.get('teleportFar'))
    rows.append(f'  a teleport over {TELEPORT_FAR / 100:.0f} m from the event\'s originator: {far_tp}')
    moved = [m for m in matinees if m['shepUnits'] > MOVE_UNITS]
    rows.append(f'moments (level matinees moving Shepard over 1.5 m): {len(moved)}; with a director {sum(1 for m in moved if m["director"])}, '
                f'seat {sum(1 for m in moved if m["seat"])}, black or fade {sum(1 for m in moved if m["black"])}, over 4 m '
                f'{sum(1 for m in moved if m["shepUnits"] > CIRCLE_UNITS)}; level matinees seating him: {sum(1 for m in matinees if m["seat"])}')
    return rows


def main(argv):
    if '--game' not in argv:
        sys.exit(__doc__)
    game = argv[argv.index('--game') + 1]
    if game not in ('LE2', 'LE3'):
        sys.exit('--game LE2 or LE3')
    paths = [a for a in argv if a.endswith('.jsonl')]
    convs, lines, starts, matinees, triggers = load(paths)
    teleports = {}
    for path in paths:
        for text in open(path, encoding='utf-8'):
            if '"kind":"teleport"' in text[:20]:
                r = json.loads(text)
                if r.get('destinationAt') and any('Player' in t for t in r.get('targets') or []):
                    teleports[r['path']] = r['destinationAt']
    doors = load_doors(argv[argv.index('--doors') + 1]) if '--doors' in argv else {}
    out = classify(convs, lines, starts, game, teleports, doors)
    triggers_near(out, starts, triggers)
    for name, c in out.items():
        if c['kind'] != 'ambient':
            c['teleportFar'] = teleport_far(starts.get(name, []), teleports)
    for row in summary(out, matinees, game):
        print(row)
    if '--list' in argv:
        what = argv[argv.index('--list') + 1]
        for c in sorted(out.values(), key=lambda c: c['key']):
            if what in (c['kind'], c['verdict'], c['sequel']) or what in c.get('hold', []) or what in c.get('start', []):
                print(f"{c['key']}\t{c['kind']}\t{c['verdict']}\t{c['sequel']}\t{','.join(c.get('hold', []))}\t{c.get('nodes', 0)}")
    if '--json' in argv:
        with open(argv[argv.index('--json') + 1], 'w', encoding='utf-8') as f:
            json.dump({'conversations': out, 'moments': matinees}, f)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

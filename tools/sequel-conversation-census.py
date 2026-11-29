# SPDX-License-Identifier: MIT
"""Every conversation of ME2 (or ME3), sorted by ME1's kinds and verdicts, with the facts the first-person audit asks of each
(research/96-me2-first-person-audit.md; ME1's sorter is tools/conversation-scan.py, research/59 "The scan").

    python -I tools/sequel-conversation-census.py --game LE2 <scan.jsonl> [<dlc scan.jsonl> ...]
        [--hands <hands census jsonl>] [--doors <class-dump SFXDoor txt>] [--list <kind|verdict|flag>] [--json <out.json>]

The scans are tools/conversation-scan's (`--game LE2`, the plain scan of CookedPCConsole and of each DLC's CookedPCConsole);
`--hands` is its `--hands-census` scan of the game's BioGame folder (the gesture and pose names: who sits); `--doors` its
`--class-dump SFXDoor` of CookedPCConsole (every placed door's Location). All three are the player's game data: keep them and
this tool's --json under scratch/ (gitignored); the counts and conversation keys are ours.

The kinds are ME1's, in ME1's order (conversation-scan.py's kind(); the first that fits):

  ambient   every starting entry ambient: barks, never the conversation mode
  framed    authored camera work (a director group, or a camera group's move track) on a quarter or more of its lines
  remote    no line acts on the player (tools/conversation-presence.py's rule: the sequels' presence table), or a transmission's
            stage or name
  walks     someone other than Shepard walks during a line: a move track on an actor group (1.5 m or more), or a walking gesture
            (ME2's root-motion walks: WalktoNode_*, Wander_*, DL_Wander*, the scan's `walkGestures`)
  stage     played on a stage (a start with a Stage): the game puts the actors on its marks
  free      no stage, no authored camera, nobody walking

ME1's verdict for First person (conversation-scan.py's verdict(), its rule, the sequels' data): screen = framed, or the game walks
Shepard himself during a line; check = a stage 4 m or wider (its type's size) or an NPC's walk; world = the rest. `today` is what the
sequels' module does with the conversation now: screen when the presence table or the acted-on table names it (the 3D screen at its
start: cw::NoPlaceForPlayer, cw::OthersActOnPlayer), else world (the run-time rules at the opening come on top).

The flags (research/96, the audit's questions):

  shepardGesture  lines with a walking gesture on Shepard's track (on ME2 they never moved his pawn: research/96 section 1.5)
  shepardTrack    lines where a move track takes Shepard's group 1.5 m or more (withheld at the source)
  seatedShepard   a line's gesture or pose sits Shepard (needs --hands): his place is a seat
  seatedOther     ... sits someone else (Joker's chair, a bar)
  sceneDoor       a line animates a door-like group (door, gate, hatch, shutter): a door that is the scene's, not the player's
  wheel           a reply on the wheel is reachable (REPLY_STANDARD): the left stick is the wheel's while it is up
  startShape      per start with an engage point (the event's originator: a use, a touch, a talk to the owner): how far the
                  owner and the stage stand from it, and the nearest placed door (--doors, the same level by its name's map token)
                  within 1 m of the line between them: `doorBetween` (the drawn scene behind a door from where the player engages);
                  `beyondLeash` the owner or the stage more than 4 m from the engage point (worldMoveLeashM: the stick can't reach it
                  from where the conversation began)

Without --list it prints the counts. --list <name> prints the conversation keys of one kind, verdict or flag (keys only).
"""
import collections
import json
import math
import re
import sys

CAMERA_GROUP = re.compile(r'cam|flyer|shot', re.IGNORECASE)  # ME1's (conversation-scan.py)
PLAYER_GROUP = re.compile(r'^(player|shepard|pc_?|hm[mf]_pc.*)$', re.IGNORECASE)  # conversation-presence.py's
SHEPARD_PREFIX = re.compile(r'^(player|shepard|pc(_|$)|hm[mf]_pc)', re.IGNORECASE)  # a level cutscene's group for him
DOOR_GROUP = re.compile(r'door|gate|hatch|shutter|blast', re.IGNORECASE)
SIT = re.compile(r'sit|seat|chair|couch|stool|bench|pilot', re.IGNORECASE)
NOT_SIT = re.compile(r'exit|stand(ing)?up|getup|_to_wi_stand', re.IGNORECASE)  # a transition out of the seat
REMOTE = re.compile(r'transmission|distress|hologram', re.IGNORECASE)
MOVE_UNITS = 150.0   # 1.5 m: ME3's census and ME1's opening limit ("where he stands")
LEASH_UNITS = 400.0  # worldMoveLeashM 4
DOOR_NEAR = 100.0    # a door within 1 m of the line from the engage point


def key(name):
    """cw::ConversationKey: after the last dot, lower case, without one _dlg or _d (conversation-presence.py's)."""
    k = name[name.rfind('.') + 1:].lower()
    for suffix in ('_dlg', '_d'):
        if len(k) > len(suffix) and k.endswith(suffix):
            return k[:-len(suffix)]
    return k


def seq_key(path):
    """A line matinee's conversation: 'procer_vixen_intro_d_D.Node_Data_Sequence.SeqAct_Interp_0' -> 'procer_vixen_intro_d'."""
    head = path.split('.Node_Data_Sequence')[0].lower()
    return head[:-2] if head.endswith('_d') else head


def map_token(package):
    """BioD_ProCer_300ShuttleBay -> procer (the level's map, shared by its BioA_/BioD_/BioP_ packages)."""
    parts = package.split('_')
    return parts[1].lower() if len(parts) > 1 else package.lower()


MOMENTS = collections.Counter()  # level matinees (not a conversation's lines): those that move Shepard's group 1.5 m or more


def load_scans(paths):
    convs, lines, starts = {}, collections.defaultdict(list), collections.defaultdict(list)
    seen_matinees = set()
    for path in paths:
        for text in open(path, encoding='utf-8'):
            r = json.loads(text)
            kind = r.get('kind')
            if kind == 'matinee' and '.Node_Data_Sequence.' not in r.get('path', ''):
                ident = (r.get('package'), r.get('path'))
                if ident in seen_matinees:
                    continue
                seen_matinees.add(ident)
                MOMENTS['level matinees'] += 1
                # A level cutscene's Shepard is its group PC_, HMF_PC_, Player... (ME2's ANIMCUTSCENEs play a stand-in on it).
                his = [g for g in r.get('groups', []) if SHEPARD_PREFIX.match(g.get('name') or '')]
                MOMENTS['a group of Shepard\'s'] += bool(his)
                MOMENTS['a move track on it'] += any(g.get('moves') for g in his)
                MOMENTS['moving him 1.5 m or more'] += any((mv.get('netUnits') or 0) >= MOVE_UNITS for g in his for mv in g.get('moves') or [])
                continue
            if kind == 'conversation':
                k = key(r['name'])
                if k not in convs or len(r.get('nodes', [])) > len(convs[k].get('nodes', [])):
                    convs[k] = r
            elif kind == 'cinematic' and '.Node_Data_Sequence.' in r.get('path', ''):
                lines[seq_key(r['path'])].append(r)
            elif kind == 'start' and r.get('conv'):
                starts[key(r['conv'])].append(r)
    return convs, lines, starts


def load_seats(path):
    """Who sits in each conversation's lines (the hands census: each line track's gesture and pose names, by its actor)."""
    seated = collections.defaultdict(lambda: {'shepard': False, 'other': False})
    if not path:
        return seated
    for text in open(path, encoding='utf-8'):
        r = json.loads(text)
        if r.get('kind') != 'scene' or not r.get('inConversation'):
            continue
        k = seq_key(r['path'])
        for g in r.get('groups', []):
            for t in g.get('tracks', []):
                actor = t.get('actor') or g.get('name') or ''
                for key_ in t.get('gestures') or []:
                    names = [key_.get(f) or '' for f in ('nmPoseSet', 'nmPoseAnim', 'nmGestureSet', 'nmGestureAnim', 'nmTransitionAnim')]
                    if any(SIT.search(n) for n in names) and not NOT_SIT.search(key_.get('nmTransitionAnim') or ''):
                        who = 'shepard' if PLAYER_GROUP.match(actor) or actor.lower() == 'player' else 'other'
                        seated[k][who] = True
    return seated


def load_doors(path):
    doors = collections.defaultdict(list)
    if not path:
        return doors
    package = None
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


def flat(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def near_segment(p, a, b):
    """How far p is from the segment a-b (flat), and whether it lies between them (not past an end)."""
    ax, ay, bx, by = a[0], a[1], b[0], b[1]
    dx, dy = bx - ax, by - ay
    length2 = dx * dx + dy * dy
    if length2 < 1.0:
        return flat(p, a), False
    t = ((p[0] - ax) * dx + (p[1] - ay) * dy) / length2
    between = 0.05 < t < 0.95
    t = max(0.0, min(1.0, t))
    return math.hypot(p[0] - (ax + t * dx), p[1] - (ay + t * dy)), between


def measure(k, conv, lines, starts, presence, acted_on, seats, doors):
    m = collections.Counter()
    seen = set()
    for n in lines:
        node = n.get('props', {}).get('m_nNodeID')
        if node in seen:
            continue
        seen.add(node)
        m['lines'] += 1
        groups = [g for mt in n.get('matinees') or [] for g in mt.get('groups', [])]
        director = any(g.get('class') == 'InterpGroupDirector' for g in groups)
        def moved(g):
            return any((mv.get('netUnits') or 0) >= MOVE_UNITS for mv in g.get('moves') or [])
        camera_move = any(g.get('moves') and CAMERA_GROUP.search(g.get('name') or '') for g in groups)
        m['authoredCamera'] += director or camera_move
        actor_groups = [g for g in groups if g.get('class') != 'InterpGroupDirector' and not CAMERA_GROUP.search(g.get('name') or '')
                        and not DOOR_GROUP.search(g.get('name') or '')]
        m['shepardTrack'] += any(moved(g) and PLAYER_GROUP.match(g.get('name') or '') for g in actor_groups)
        m['otherTrack'] += any(moved(g) and not PLAYER_GROUP.match(g.get('name') or '') for g in actor_groups)
        walkers = [w.get('actor') or '' for g in groups for w in g.get('walkGestures') or []]
        m['shepardGesture'] += any(PLAYER_GROUP.match(a) or a.lower() == 'player' for a in walkers)
        m['otherGesture'] += any(not (PLAYER_GROUP.match(a) or a.lower() == 'player') for a in walkers)
        m['sceneDoor'] += any(DOOR_GROUP.search(g.get('name') or '') and (g.get('moves') or 'InterpTrackAnimControl' in g.get('tracks', []))
                              for g in groups)
        m['fade'] += any('InterpTrackFade' in g.get('tracks', []) for g in groups)
    nodes = conv.get('nodes') or []
    replies = conv.get('replyNodes') or []
    starting = [i for i in conv.get('starting') or [] if 0 <= i < len(nodes)]
    m['ambient'] = bool(nodes) and (all(nodes[i].get('ambient') for i in starting) if starting else all(n.get('ambient') for n in nodes))
    m['wheel'] = any(replies[r].get('type') == 'REPLY_STANDARD' for n in nodes for r in n.get('replies', []) if 0 <= r < len(replies))
    m['stage'] = any(s.get('stage') for s in starts)
    sizes = [int(x.group(1)) for s in starts if s.get('stageType') for x in [re.search(r'_(\d{3,4})(_|$)', s['stageType'].split('.')[-1])] if x]
    m['stageSpread'] = max(sizes) if sizes else 0
    m['remote'] = presence.get(k) == 'noplayer' or any(REMOTE.search(s.get('stageType') or '') for s in starts) or bool(REMOTE.search(k))
    m['seatedShepard'] = seats[k]['shepard'] if k in seats else False
    m['seatedOther'] = seats[k]['other'] if k in seats else False
    m['starts'] = len(starts)
    shapes = []
    for s in starts:
        via = s.get('via') or {}
        engage = via.get('originatorAt')
        owner, stage = s.get('ownerAt'), s.get('stageAt')
        if not engage:
            continue
        shape = {'event': via.get('eventClass'), 'originator': via.get('originator')}
        targets = [t for t in (owner, stage) if t]
        if not targets:
            continue
        shape['ownerM'] = round(flat(engage, owner) / 100.0, 2) if owner else None
        shape['stageM'] = round(flat(engage, stage) / 100.0, 2) if stage else None
        shape['beyondLeash'] = any(flat(engage, t) > LEASH_UNITS for t in targets)
        between = []
        for (name, x, y, z) in doors.get(map_token(s.get('package', '')), []):
            for t in targets:
                d, inside = near_segment((x, y), engage, t)
                if inside and d <= DOOR_NEAR and abs(z - engage[2]) < 400.0 and flat(engage, t) > MOVE_UNITS:
                    between.append(name)
        shape['doorBetween'] = sorted(set(between))
        # The scene starts as the player opens a door (SFXSeqEvt_SFXDoorInteraction on it): its people stand beyond it.
        shape['doorStart'] = 'DoorInteraction' in (via.get('eventClass') or '')
        shapes.append(shape)
    m['shapes'] = shapes
    m['doorBetween'] = any(s['doorBetween'] for s in shapes)
    m['doorStart'] = any(s['doorStart'] for s in shapes)
    m['beyondLeash'] = any(s['beyondLeash'] for s in shapes)
    m['engaged'] = bool(shapes)
    m['actedOn'] = k in acted_on
    m['noPlace'] = presence.get(k) == 'noplayer'
    return m


def kind(m):
    if m['ambient']:
        return 'ambient'
    if m['lines'] and m['authoredCamera'] * 4 >= m['lines']:
        return 'framed'
    if m['remote']:
        return 'remote'
    if m['otherTrack'] or m['otherGesture']:
        return 'walks'
    if m['stage']:
        return 'stage'
    return 'free'


def verdict(k, m):
    """ME1's rule (conversation-scan.py's verdict) on the sequels' data."""
    if k == 'ambient':
        return '-'
    if k == 'framed' or m['shepardTrack'] or m['shepardGesture']:
        return 'screen'
    if m['stageSpread'] >= 400 or k == 'walks':
        return 'check'
    return 'world'


def today(k, m):
    if k == 'ambient':
        return '-'
    return 'screen' if m['noPlace'] or m['actedOn'] else 'world'


def presence_kinds(paths):
    """tools/conversation-presence.py's classes, by key (imported so the rule is one)."""
    import importlib.util
    import os
    spec = importlib.util.spec_from_file_location('presence', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'conversation-presence.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    convs, lines = module.load(paths)
    return {key(n): c for n, c in module.classify(convs, lines).items()}


def acted_on_keys(game):
    import os
    inc = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src', 'core', 'vr', 'ActedOnTable.inc')
    text = open(inc, encoding='utf-8').read()
    m = re.search(r'kActedOnConversations' + ('Le2' if game == 'LE2' else 'Le3') + r'\[\] = \{(.*?)\};', text, re.S)
    return set(re.findall(r'"([^"]+)"', m.group(1))) if m else set()


def main(argv):
    if '--game' not in argv:
        sys.exit(__doc__)
    game = argv[argv.index('--game') + 1]
    def opt(name):
        return argv[argv.index(name) + 1] if name in argv else None
    skip = {opt(n) for n in ('--hands', '--doors', '--list', '--json', '--game') if opt(n)}
    paths = [a for a in argv if a.endswith('.jsonl') and a not in skip]
    convs, lines, starts = load_scans(paths)
    presence = presence_kinds(paths)
    acted_on = acted_on_keys(game)
    seats = load_seats(opt('--hands'))
    doors = load_doors(opt('--doors'))
    rows = {}
    for k, conv in convs.items():
        m = measure(k, conv, lines.get(k, []), starts.get(k, []), presence, acted_on, seats, doors)
        kd = kind(m)
        rows[k] = {'kind': kd, 'verdict': verdict(kd, m), 'today': today(kd, m), **{f: m[f] for f in (
            'lines', 'wheel', 'stage', 'stageSpread', 'starts', 'engaged', 'shepardGesture', 'shepardTrack', 'otherGesture', 'otherTrack',
            'sceneDoor', 'seatedShepard', 'seatedOther', 'doorBetween', 'doorStart', 'beyondLeash', 'actedOn', 'noPlace', 'fade')},
            'shapes': m['shapes']}
    listing = opt('--list')
    if listing:
        for k in sorted(rows):
            r = rows[k]
            if r['kind'] == listing or r['verdict'] == listing or (listing in r and r[listing] and not isinstance(r[listing], str)):
                print(k)
        return 0
    full = {k: r for k, r in rows.items() if r['kind'] != 'ambient'}
    print(f'{game}: {len(rows)} conversations ({len(paths)} scans; seats {"read" if opt("--hands") else "not read"}, doors '
          f'{sum(len(v) for v in doors.values()) if doors else "not read"})')
    print('kinds:', dict(collections.Counter(r['kind'] for r in rows.values()).most_common()))
    print("ME1's verdicts:", dict(collections.Counter(r['verdict'] for r in full.values()).most_common()))
    print("the sequels' module today:", dict(collections.Counter(r['today'] for r in full.values()).most_common()))
    print('kind x verdict:', dict(collections.Counter((r['kind'], r['verdict']) for r in full.values()).most_common()))
    def count(f, pool=full):
        return sum(1 for r in pool.values() if r[f])
    world = {k: r for k, r in full.items() if r['today'] == 'world'}
    print(f'of the {len(full)} played in the conversation mode ({len(world)} held in the world today):')
    for f, what in (('wheel', 'a wheel (the left stick is the wheel\'s while it is up)'),
                    ('shepardGesture', 'a walking gesture on Shepard\'s track (measured on ME2: it never moved his pawn)'),
                    ('shepardTrack', 'a move track takes Shepard 1.5 m or more in a line (withheld)'),
                    ('otherGesture', 'someone else walks by a gesture'), ('otherTrack', 'someone else moved by a track 1.5 m or more'),
                    ('seatedShepard', 'Shepard sits in a line'), ('seatedOther', 'someone else sits'),
                    ('sceneDoor', 'a line animates a door of the scene'), ('engaged', 'a start with an engage point'),
                    ('beyondLeash', 'the owner or the stage more than 4 m from the engage point'),
                    ('doorBetween', 'a placed door between the engage point and the owner or the stage'),
                    ('doorStart', 'the scene starts as the player opens a door (its people beyond it)')):
        print(f'  {f}: {count(f)} ({count(f, world)} held in the world)  {what}')
    # The owner's Miranda shape (research/96): the drawn scene out of the player's reach from where he engages: beyond a door
    # (the scene's own, a placed one, or the one whose opening starts it) or beyond the leash.
    shape = {k for k, r in world.items() if r['doorBetween'] or r['sceneDoor'] or r['doorStart'] or r['beyondLeash']}
    print(f'  the drawn scene out of reach from where the player engages (a door: the scene\'s, placed or opened, or beyond '
          f'the leash), held in the world: {len(shape)}; of them with a walking gesture on Shepard\'s track: '
          f'{sum(1 for k in shape if world[k]["shepardGesture"])}')
    print('level matinees (moments when they walk Shepard):', dict(MOMENTS))
    if opt('--json'):
        with open(opt('--json'), 'w', encoding='utf-8') as out:
            json.dump(rows, out, indent=1, sort_keys=True)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

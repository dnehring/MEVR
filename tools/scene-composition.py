# SPDX-License-Identifier: MIT
"""The composition timeline of every first-person scene (research/115, 2026-12-03): who stands where, line by line, as the game's
own data stages it; the scene's dominant composition (where it spends most of its line time); how each change happens; and how far
the mod's staging (the scene ledger's predictions: the circle and the squad's formation) is from that composition. The owner's
goal: "the trick is to try to get into the ideal composition ... it's really where the scene ends up being placed".

    python -I tools/scene-composition.py run --game LE1|LE2|LE3 --census <pose census .jsonl> --scans <plain scans ...>
                                             --ledger <scene ledger folder> [--doors <class dump>] [--out <folder>] [--top N]
    python -I tools/scene-composition.py scene <key> --game LE2 --census <...> --scans <...> [--ledger <folder>] [--doors <...>]
    python -I tools/scene-ledger.py run ... --pose-census <it> --composition      (the same, as the ledger's columns)

`--ledger` is a scene-ledger run's folder (its scenes.jsonl: the opening places; predictions.jsonl: the mod's staging;
ledger.jsonl: each scene's kind and whether it is shown in the world). `run` writes compositions.jsonl and composition.txt into
--out (default the ledger folder): game data, keep it in scratch.

The model (research/115 section 2; every constant below names its reason):
  1. The opening places (the ledger's scene input, research/98 section 3): Shepard on his mark (the stage's Node1, else the
     ledger's mark, else where he engages); the owner and the speakers where the ledger stands them (ME2, ME3: the owner on Node2
     and the speakers on the next nodes in the list's order; ME1: where the level stands them). The squad has no opening place:
     the game's at run time (research/69 section 4).
  2. Each line, in time: a `BioEvtSysTrackSetFacing` key that names a stage node puts its person on that node (ABioStage's
     SetPositionRotator, research/69 section 4; bApplyOrientation also turns them to the node's heading plus fOrientation); a
     matinee move track on a person's group (the plain scan's `moves`: world frame, or relative to the initial place) puts them
     where it ends. A person's first place from a key is a join, not a change.
  3. A composition: the places of everyone placed but Shepard (he is the reference: the player never follows the game's moves of
     him; they are counted as Shepard's moves). Two arrangements are one composition when everyone placed in both stands within
     KEEP_M. Line time is split at each change; the dominant composition holds the most line time over every line of the scene
     (each line once); the opening is the first main-path line's, the final the main path's last line's (tools/scene-flow.py's
     cover run from the first start).
  4. Each change's cause, first that applies: `scene` (someone moves SCENE_M or more, or the movers shift together at a cut:
     the same group, another place), `walk` (a mover's gesture walks its root WALK_M or more in this line or the one before),
     `restage` (a facing key onto another node), `moved` (a matinee move track), else `unexplained` (counted, not guessed).
  5. World-anchored or free (the dominant composition): `seat` (a seated pose by the scanner's seat names), `low pose` (a human
     pose whose pelvis stands under SEATED_PELVIS_CM: sitting, kneeling, lying), `world interaction` (a WI_ set: a desk, a
     railing, a console), `door` (a person within DOOR_ANCHOR_M of a placed door), `formation` (cw::AuthoredFormation's rule over
     its people and the level's pawns within 12 m of the owner, as the mod judges it); else free. The squad never anchors.
  6. The composition distance: the ledger's predicted spots (owner, speakers, squad) against the dominant composition, both
     taken about Shepard (the predicted place on his place in it); a free composition may turn about him (the rotation that fits
     best), an anchored one may not. Per person the metres off and the bearing off; per scene the worst and the median.
Tests: tests/SceneCompositionTests.py (ctest mevr-scene-composition).
"""
import collections
import importlib.util
import json
import math
import os
import re
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


pc = _load('pose_census', 'pose-census.py')
flow = _load('scene_flow', 'scene-flow.py')

UNITS_PER_M = 100.0
KEEP_M = 0.5              # worldRestageKeepM (tools/stage-once-plan.py): a re-stage this near is no move, the same place
WALK_M = 1.0              # the brief's walk: a gesture whose root travels this far is a walk-in or walk-out
SCENE_M = 10.0            # pose census FAR_ELSEWHERE_CM: a jump this far is another place
TOGETHER_S = 0.15         # pose census FAR_TOGETHER_S: moves this near in time (and to a cut) are one change
SHIFT_M = 2.0             # movers at a cut that all shift this far in the same way (each within SHIFT_SPREAD_M of the mean)
SHIFT_SPREAD_M = 1.0      # ... are the same group taken to another place: a scene change, not a re-stage
START_S = 0.1             # keys this near a line's start take effect as it starts (no segment before them)
BODY_TICK_S = 0.2         # the body's walks are sampled this often (a walk of 1 m takes about a second: five samples)
DOOR_ANCHOR_M = 1.0       # a person this near a placed door stands at it (the doorway rule's 1 m, research/98)
DOOR_DZ_UNITS = 200.0     # ... on the same floor
BYSTANDER_UNITS = 1200.0  # cw::AuthoredFormation's bystanders: the level's pawns within 12 m of the owner (SequelCircle.inc) ...
BYSTANDER_MAX = 24        # ... at most this many
PARTY_MAPS = 15           # a hench_ tag in this many maps or more is a squadmate: the squadmates are in 19 or more on every game,
#                           every other hench_ tag in 12 or fewer (ME1's pilot; ME2's Joker 9, EDI 8, Wilson 1; ME3's Aria 6)
SEATED_PELVIS_CM = 70.0   # a pose whose pelvis stands this low sits (Veetor at his desk: 59 cm; a standing pelvis about 95)
# The metric's thresholds: a person within DIST_NEAR_M of the authored place stands where the scene put them (a step: the re-stage
# keep and the walk-in's arrival tolerance are both under it); past DIST_FAR_M they stand elsewhere in the room (the circle's
# radius is about 1.5-2 m: another side of it); BEARING_OFF_DEG is a third of the headset's ~100 degree view: past it the person
# is in another part of the view than the scene drew them.
DIST_NEAR_M = 1.0
DIST_FAR_M = 2.0
BEARING_OFF_DEG = 30.0
CAUSES = ('scene', 'walk', 'restage', 'moved', 'unexplained')
KINDS = ('framed', 'stage', 'free', 'walks', 'remote')
SEAT_NAME = re.compile(r'sit|seat|chair|bench|couch|_pilot|kneel', re.IGNORECASE)   # the scanner's IsSeatPose (Le2Inspection.cs)
CAMERA_GROUP = re.compile(r'cam|flyer|shot|light|director', re.IGNORECASE)


def flat(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def bearing(a, b):
    return math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))


def wrap(deg):
    return (deg + 180.0) % 360.0 - 180.0


def r2(x):
    return None if x is None else round(x, 2)


# ---- Who is who --------------------------------------------------------------------------------------------------------------

def party_tags(convs, lines):
    """The squadmates' tags, by rule from the data: a hench_ tag that speaks, or has a track, in PARTY_MAPS maps or more (ME3's
    speaker lists hold no squadmate: their tracks do)."""
    maps = collections.defaultdict(set)
    for c in convs.values():
        for s in c.get('speakers') or []:
            if pc.norm(s).startswith('hench_'):
                maps[pc.norm(s)].add(pc.map_token(c.get('package')))
    for line in lines.values():
        m = pc.map_token(line.get('package'))
        for t in (line.get('gestures') or []) + (line.get('facings') or []):
            a = pc.norm(t.get('actor'))
            if a.startswith('hench_'):
                maps[a].add(m)
    return {t for t, m in maps.items() if len(m) >= PARTY_MAPS}


SQUAD_SLOTS = re.compile(r'^hench(man)?_?[12]?$')   # the squad by its slot, not its name (Hench1, hench_2, Henchman1, hench)


class Cast:
    """A conversation's people: track actors and matinee groups to person keys ('player', 'owner', a speaker's tag, 'squad:<tag>')."""

    def __init__(self, conv, owner_tag, party):
        self.speakers = [pc.norm(s) for s in conv.get('speakers') or []]
        self.owner_tag = pc.norm(owner_tag)
        self.party = party

    def person(self, actor):
        a = pc.norm(actor)
        if not a:
            return None
        if pc.is_shepard(a):
            return 'player'
        if a == 'owner' or (self.owner_tag and a == self.owner_tag):
            return 'owner'
        if a in ('speaker', 'none'):
            return None   # (ME1's tag-less tracks; the sequels' "actor unknown")
        if a in self.party or SQUAD_SLOTS.match(a):
            return 'squad:' + a
        return a

    def group_person(self, name):
        """A matinee group's person by its name ('Player', 'Owner', 'Hench1', a tag or a tag's last part), or None (a camera, a
        prop, someone not in the scene)."""
        g = pc.norm(name)
        if not g or CAMERA_GROUP.search(g):
            return None
        if g in ('player', 'shepard', 'shep') or pc.is_shepard(g):
            return 'player'
        if g == 'owner' or g == self.owner_tag:
            return 'owner'
        if SQUAD_SLOTS.match(g):
            return 'squad:' + g
        for t in self.speakers + sorted(self.party):
            if t == g or t.endswith('_' + g):
                return self.person(t)
        return None

    def speaker_person(self, index):
        return self.person(self.speakers[index]) if 0 <= index < len(self.speakers) else None


def squad(p):
    return p is not None and p.startswith('squad:')


# ---- The game's data per line ----------------------------------------------------------------------------------------------

def cine_key(path):
    head = (path or '').split('.')[0].lower()
    for suffix in ('_d', '_n'):
        if head.endswith(suffix):
            return head[:-len(suffix)]
    return head


def load_moves(scan_paths):
    """{(scene key, line export id): [(group name, move or None)]} from the plain scan's `cinematic` records: each matinee group
    with a move track (a move None: the track without its keys, ME1's records)."""
    out = collections.defaultdict(list)
    seen = set()
    for path in scan_paths:
        with open(path, encoding='utf-8') as f:
            for text in f:
                if not text.startswith('{"kind":"cinematic"') or 'InterpTrackMove' not in text:
                    continue
                r = json.loads(text)
                node = (r.get('props') or {}).get('m_nNodeID')
                k = (cine_key(r.get('path')), node)
                if node is None or k in seen:
                    continue
                seen.add(k)
                for m in r.get('matinees') or []:
                    for g in m.get('groups') or []:
                        if g.get('class') == 'InterpGroupDirector' or not any('Move' in t for t in g.get('tracks') or []):
                            continue
                        for mv in g.get('moves') or [None]:
                            out[k].append((g.get('name') or '', mv))
    return out


def load_stages(scan_paths):
    """{scene key: [{node: (x, y, z, yaw)}]}: every start's stage (a conversation used in several places has several)."""
    out = collections.defaultdict(list)
    for path in scan_paths:
        with open(path, encoding='utf-8') as f:
            for text in f:
                if not text.startswith('{"kind":"start"'):
                    continue
                r = json.loads(text)
                nodes = r.get('stageNodes') or []
                if not nodes or not r.get('conv'):
                    continue
                stage = {pc.norm(n['name']): (n['at'][0], n['at'][1], n['at'][2], n.get('yaw')) for n in nodes}
                if stage not in out[pc.scene_key(r['conv'])]:
                    out[pc.scene_key(r['conv'])].append(stage)
    return out


def stage_for(stages, inp):
    """The stage of the start the ledger judged the scene from (its nodes nearest its mark, else its owner), else the one with the
    most nodes."""
    if not stages:
        return None
    focus = (inp or {}).get('mark') or ((inp or {}).get('owner') or {}).get('at')
    if focus is None:
        return max(stages, key=len)
    return min(stages, key=lambda s: (min(flat(v, focus) for v in s.values()), -len(s)))


def line_poses(track):
    """The pose names a gesture track stands its person in: [(set, pose)]."""
    out = []
    if track.get('startSet'):
        out.append((track.get('startSet'), track.get('startPose')))
    for k in track.get('keys') or []:
        if k.get('poseSet') or k.get('pose'):
            out.append((k.get('poseSet'), k.get('pose')))
    return out


def seat_of(poses, anims=None):
    """Whether a person's poses anchor them to the world: 'seat' (a seated pose by its name), 'low pose' (a human set's pose whose
    pelvis stands under SEATED_PELVIS_CM: sitting, kneeling, lying), 'world interaction' (a WI_ set: a desk, a railing, a console,
    a wall), else None; with the pose's name."""
    low = None
    for s, p in poses:
        name = f'{s or ""} {p or ""}'
        clean = re.sub('transition|position', '', name, flags=re.IGNORECASE)
        if SEAT_NAME.search(clean):
            return 'seat', name.strip()
        if low is None and anims is not None and s and p:
            a = anims.get((pc.norm(s), pc.norm(p)))
            if a is not None and a.pelvis and pc.norm(s).split('_')[0] in pc.HUMAN_SETS and a.pelvis[0][2] < SEATED_PELVIS_CM:
                low = ('low pose', f'{name.strip()} (pelvis {a.pelvis[0][2]:.0f} cm)')
    if low is not None:
        return low
    for s, p in poses:
        parts = pc.norm(s).split('_')
        if len(parts) > 1 and parts[1] == 'wi':
            return 'world interaction', f'{s} {p or ""}'.strip()
    return None


def body_walk(track, length, anims, state):
    """One actor's body over a line from its incoming state: (the walk or None, the line-start jump in metres or None, the
    outgoing state). A walk: the body's root travels WALK_M or more from where it began the line; 'in' when it ends that much
    nearer its pawn, 'out' when farther. The jump: the body at the line's first tick against where the line before left it (on
    the same pawn: the component space does not move with a re-stage)."""
    first, sim, out = pc.run_line(track, length, anims, BODY_TICK_S, state)
    jump = None
    if first is not None and state is not None and state[0] is not None:
        jump = math.hypot(first[0] - state[0][0], first[1] - state[0][1]) / UNITS_PER_M
    pts = [p for _, p in sim if p is not None]
    if first is not None:
        pts.insert(0, first)
    if len(pts) < 2:
        return None, jump, out
    p0 = pts[0]
    extent = max(math.hypot(p[0] - p0[0], p[1] - p0[1]) for p in pts)
    if extent < WALK_M * UNITS_PER_M:
        return None, jump, out
    r0, r1 = math.hypot(p0[0], p0[1]), math.hypot(pts[-1][0], pts[-1][1])
    way = 'in' if r0 - r1 >= WALK_M * UNITS_PER_M else 'out' if r1 - r0 >= WALK_M * UNITS_PER_M else 'there and back'
    return {'m': r2(extent / UNITS_PER_M), 'way': way}, jump, out


# ---- The timeline ---------------------------------------------------------------------------------------------------------

class Registry:
    """The scene's compositions, in order of first appearance: [{person: (x, y, z)}]."""

    def __init__(self):
        self.comps = []

    def find(self, arr):
        """The composition `arr` ({person: place}) is (everyone placed in both within KEEP_M; the one sharing the most people),
        else a new one; a person it places that the composition had not yet is added to it."""
        best, best_common = None, 0
        for i, c in enumerate(self.comps):
            common = [p for p in arr if p in c]
            if not common:
                continue
            if all(flat(arr[p], c[p]) <= KEEP_M * UNITS_PER_M for p in common) and len(common) > best_common:
                best, best_common = i, len(common)
        if best is None:
            self.comps.append(dict(arr))
            return len(self.comps) - 1
        for p, at in arr.items():
            self.comps[best].setdefault(p, at)
        return best


def arrangement(state):
    return {p: s['at'] for p, s in state.items() if p != 'player' and s.get('at') is not None}


def place(at, yaw, node, how):
    return {'at': tuple(at) if at is not None else None, 'yaw': yaw, 'node': node, 'how': how}


def line_events(line, label, cast, stage, moves_here, state):
    """The line's place events in time: [(t, person, new place or None (unresolved), source, detail)]."""
    events = []
    for actor, keys in pc.facing_tracks(line).items():
        p = cast.person(actor)
        if p is None:
            continue
        for k in keys:
            node = pc.norm(k.get('node'))
            t = float(k.get('t') or 0.0)
            if not node or node == 'none':   # (nmStageNode None: a key that names no node places nobody)
                continue
            if node not in stage:
                events.append((t, p, None, 'key', node))
                continue
            x, y, z, nyaw = stage[node]
            yaw = wrap(nyaw + float(k.get('ori') or 0.0)) if k.get('apply') and nyaw is not None else None
            events.append((t, p, place((x, y, z), yaw, node, 'key'), 'key', node))
    length = float(line.get('length') or 0.0)
    for gname, mv in moves_here:
        p = cast.group_person(gname)
        if p is None:
            continue
        if mv is None or mv.get('frame') == 'IMF_AnchorObject':
            if mv is None or (mv.get('netUnits') or 0.0) >= WALK_M * UNITS_PER_M:
                events.append((length, p, None, 'moved', gname))
            continue
        if (mv.get('netUnits') or 0.0) < KEEP_M * UNITS_PER_M and mv.get('frame') == 'IMF_RelativeToInitial':
            continue
        if mv.get('frame') == 'IMF_RelativeToInitial':
            cur = (state.get(p) or {}).get('at')
            if cur is None:
                events.append((length, p, None, 'moved', gname))
                continue
            to = (cur[0] + mv['to'][0], cur[1] + mv['to'][1], cur[2] + mv['to'][2])
        else:
            to = tuple(mv['to'])
            if stage.get('_several') and min((flat(to, v) for k, v in stage.items() if k != '_several'),
                                             default=0.0) >= SCENE_M * UNITS_PER_M:
                # A world-frame move of a conversation staged in several places can serve only one of them: another place's.
                events.append((length, p, None, 'moved', gname))
                continue
        events.append((length, p, place(to, None, None, 'moved'), 'moved', gname))
    events.sort(key=lambda e: e[0])
    return events


def yaws_of(state):
    return {p: s.get('yaw') for p, s in state.items()}


def run_line(line, label, cast, stage, moves_here, state_in, walks_here, walks_before, registry, opening_line):
    """One line from its incoming places: (segments [(t0, t1, composition, {person: yaw})], the outgoing places, the changes,
    Shepard's moves, the joins, the unresolved). `walks_*`: {person: walk} of this line and the line before (the cause `walk`);
    `opening_line`: a start's line, whose keys at its start are the opening (no join). Unresolved: a key onto a node the scan's
    stage does not have, or a move whose place the scan does not give (ME1's move tracks, an anchor's frame): counted, the
    person's place left as it was."""
    length = max(float(line.get('length') or 0.0), 0.0)
    state = {p: dict(s) for p, s in state_in.items()}
    events = line_events(line, label, cast, stage, moves_here, state)
    changes, shep, joins, unresolved, segments = [], [], [], [], []
    t_seg = 0.0
    arr, snap = arrangement(state), yaws_of(state)   # (registered as a composition only once it holds some time)
    i = 0
    while i < len(events):
        t = events[i][0]
        group = [e for e in events[i:] if e[0] - t <= TOGETHER_S]
        i += len(group)
        at_start = t <= START_S
        movers = []
        for _, p, new, source, detail in group:
            cur = state.get(p)
            if new is None:
                if source == 'key':
                    if cur is None or cur.get('node') != detail:
                        unresolved.append({'line': label, 't': r2(t), 'who': p, 'source': source, 'detail': detail})
                    state[p] = dict(cur or {'at': None, 'yaw': None, 'how': 'key'}, node=detail)
                else:
                    unresolved.append({'line': label, 't': r2(t), 'who': p, 'source': source, 'detail': detail})
                continue
            if cur is None or cur.get('at') is None:
                state[p] = new
                if p != 'player' and not (opening_line and at_start):
                    joins.append({'line': label, 't': r2(t), 'who': p, 'node': new['node']})
                continue
            if flat(cur['at'], new['at']) > KEEP_M * UNITS_PER_M and not (opening_line and at_start):
                movers.append((p, cur['at'], new['at'], source, detail))   # (a start's own keys at its start: the opening)
            if p == 'player' and source == 'moved':
                continue   # (a matinee's place for Shepard in a shot: counted, never his mark; the player never follows it)
            yaw = new['yaw'] if new['yaw'] is not None else cur.get('yaw')
            state[p] = dict(new, yaw=yaw)
        others = [m for m in movers if m[0] != 'player']
        for m in movers:
            if m[0] == 'player':
                shep.append({'line': label, 't': r2(t), 'm': r2(flat(m[1], m[2]) / UNITS_PER_M), 'source': m[3]})
        if others:
            changes.append({'line': label, 't': r2(t), 'cause': change_cause(movers, others, line, t, walks_here, walks_before),
                            'who': [{'who': m[0], 'm': r2(flat(m[1], m[2]) / UNITS_PER_M), 'source': m[3], 'detail': m[4]}
                                    for m in others]})
        if at_start:
            arr, snap = arrangement(state), yaws_of(state)
            continue
        if others:
            if arr and min(t, length) > t_seg:
                segments.append((t_seg, min(t, length), registry.find(arr), snap))
            t_seg = min(t, length)
            arr, snap = arrangement(state), yaws_of(state)
        else:
            arr = arrangement(state)   # (a join or a turn: the same composition, its new people added)
    if arr and length > t_seg:   # (a change at or past the line's end holds no time here: the next line shows it)
        segments.append((t_seg, length, registry.find(arr), snap))
    return segments, state, changes, shep, joins, unresolved


def change_cause(movers, others, line, t, walks_here, walks_before):
    """A change's cause, the first that applies: scene (a move of SCENE_M or more; or, at a cut, the movers all shifted the same
    way SHIFT_M or more), walk (a mover walks in this line or the one before), restage (a facing key), moved (a matinee move),
    else unexplained."""
    if any(flat(m[1], m[2]) >= SCENE_M * UNITS_PER_M for m in movers):
        return 'scene'
    if any(m[0] in walks_here or m[0] in walks_before for m in others):
        return 'walk'
    if len(movers) >= 2 and pc.near_cut(line, t, TOGETHER_S):
        dx = [(m[2][0] - m[1][0], m[2][1] - m[1][1]) for m in movers]
        mean = (sum(d[0] for d in dx) / len(dx), sum(d[1] for d in dx) / len(dx))
        if math.hypot(*mean) >= SHIFT_M * UNITS_PER_M and \
                all(math.hypot(d[0] - mean[0], d[1] - mean[1]) <= SHIFT_SPREAD_M * UNITS_PER_M for d in dx):
            return 'scene'
    sources = {m[3] for m in others}
    if 'key' in sources:
        return 'restage'
    if 'moved' in sources:
        return 'moved'
    return 'unexplained'


def main_path(conv, nodes):
    """The cover run's lines from the first start (tools/scene-flow.py), as census labels with a matinee."""
    record = {'name': conv.get('name'), 'speakers': conv.get('speakers') or [], 'starting': conv.get('starting') or [],
              'nodes': conv.get('entries') or [], 'replyNodes': conv.get('replies') or []}
    if not record['nodes'] or not record['starting']:
        return []
    g = flow.Graph(record)
    start = record['starting'][0]
    if not 0 <= start < len(g.entries):
        return []
    lines, picks = flow.simulate(g, start, None, g.ends())
    picked = collections.deque(r for _, _, r in picks)
    labels = []
    for e in lines:
        labels.append(f'E{e}')
        rs = g.entries[e]['replies']
        if not rs:
            continue
        r = picked.popleft() if g.wheel(e) and picked else rs[0]
        labels.append(f'R{r}')
    return [x for x in labels if x in nodes]


def opening_state(inp, stage, cast):
    """The places before the first line (the ledger's scene input), {person: place}, and Shepard's facing at his mark."""
    state = {}
    if not inp:
        return state
    mark = inp.get('mark') or inp.get('start')
    yaw = stage.get('node1', (0, 0, 0, None))[3] if stage else None
    owner = inp.get('owner')
    if yaw is None and mark is not None and owner and owner.get('at'):
        yaw = bearing(mark, owner['at'])
    if mark is not None:
        state['player'] = place(mark, yaw, 'node1' if 'node1' in (stage or {}) else None, 'opening')
    for who in ([owner] if owner else []) + list(inp.get('people') or []):
        if not who or who.get('at') is None:
            continue
        p = 'owner' if who.get('id') == 0 else cast.speaker_person(who.get('speakerIndex', -9))
        if p is None or p in state:
            continue
        node = f"node{who['node']}" if who.get('node') is not None else None
        nyaw = (stage or {}).get(node, (0, 0, 0, None))[3] if node else None
        state[p] = place(who['at'], nyaw if nyaw is not None else who.get('yaw'), node, 'opening')
    return state


def compose_scene(key, conv, lines, anims, stage, inp, cast, moves, doors=None, bystanders=None):
    """One scene's timeline: its compositions, their line time, the dominant, opening and final, the changes and their causes,
    Shepard's moves, the walks, the anchoring. None when nobody but Shepard has a place (no geometry)."""
    nodes, starts = pc.graph(conv, lines)
    if not nodes:
        return None
    stage = stage or {}
    order = _order(nodes, starts)
    registry = Registry()
    state0 = opening_state(inp, stage, cast)
    out_state, body_out, walks_of = {}, {}, {}
    time = collections.Counter()
    changes, shep, joins, walks, unresolved, body_jumps = [], [], [], [], [], []
    comp_lines = collections.defaultdict(set)
    comp_yaws = {}
    poses = collections.defaultdict(list)   # person -> [(composition, set, pose)]
    for n, before in order:
        line = nodes[n]['line']
        length = float(line.get('length') or 0.0)
        tracks = pc.actor_tracks(line)
        body_in = body_out.get(before, {})
        body_now, walks_here, jumps = {}, {}, {}
        for actor in set(body_in) | set(tracks):
            p = cast.person(actor)
            if actor in tracks:
                if p is None or p == 'player':
                    continue
                w, jump, body_now[actor] = body_walk(tracks[actor], length, anims, body_in.get(actor))
                if w is not None:
                    walks_here[p] = w
                    walks.append(dict(w, line=n, who=p))
                if jump is not None and jump >= WALK_M:
                    jumps[p] = jump
            else:
                body_now[actor] = pc.pass_through(body_in.get(actor), length, anims)
        body_out[n], walks_of[n] = body_now, walks_here
        # A body that starts its line WALK_M or more from where the line before left it, with no walk of its own in either line
        # to say why: the drawn body jumps with its place unchanged (the continuity layer's, research/103), counted here.
        for p, m in jumps.items():
            if p not in walks_here and p not in walks_of.get(before, {}):
                body_jumps.append({'line': n, 'who': p, 'm': r2(m)})
        moves_here = moves.get((key, line.get('node')), [])
        segs, state, ch, sh, jo, un = run_line(line, n, cast, stage, moves_here, out_state.get(before, state0), walks_here,
                                               walks_of.get(before, {}), registry, n in starts)
        out_state[n] = state
        changes += ch
        shep += sh
        joins += jo
        unresolved += un
        for t0, t1, c, snap in segs:
            time[c] += max(0.0, t1 - t0)
            comp_lines[c].add(n)
            comp_yaws.setdefault(c, snap)
        for actor, tr in tracks.items():
            p = cast.person(actor)
            if p is not None and p != 'player':
                for c in {s[2] for s in segs}:
                    poses[p].extend((c, s, q) for s, q in line_poses(tr))
    if not registry.comps or not time or sum(time.values()) <= 0.0:
        return None
    # Shepard's place in each composition: where he stood at the ends of its lines, the most common.
    shep_at = {}
    for c, ls in comp_lines.items():
        places = collections.Counter(tuple(round(v) for v in out_state[n]['player']['at']) for n in ls
                                     if out_state[n].get('player') and out_state[n]['player'].get('at') is not None)
        shep_at[c] = places.most_common(1)[0][0] if places else None
    total = sum(time.values())
    dominant = max(time, key=lambda c: (time[c], -c))
    path = main_path(conv, nodes)
    opening = final = None
    path_changes = collections.Counter()
    state, prev = state0, None
    for i, n in enumerate(path):
        line = nodes[n]['line']
        segs, state, ch, _, _, _ = run_line(line, n, cast, stage, moves.get((key, line.get('node')), []), state,
                                            walks_of.get(n, {}), walks_of.get(prev, {}) if prev else {}, registry, i == 0)
        for c in ch:
            path_changes[c['cause']] += 1
        if segs and opening is None:
            opening = segs[0][2]
        if segs:
            final = segs[-1][2]
        prev = n
    comps = []
    for c, arr in enumerate(registry.comps):
        # (the main path can reach an arrangement the every-line pass never held: its lines came there from another line; it
        # is listed, with no time, when it is the opening or the final)
        if time.get(c, 0.0) <= 0.0 and c not in (opening, final):
            continue
        sp = shep_at.get(c) or (state0.get('player') or {}).get('at')
        syaw = (comp_yaws.get(c) or {}).get('player')
        if syaw is None:
            syaw = (state0.get('player') or {}).get('yaw')
        comps.append({'id': c, 'seconds': round(time[c], 2), 'share': round(time[c] / total, 3), 'lines': len(comp_lines[c]),
                      'shepard': list(sp) if sp else None, 'shepardYaw': None if syaw is None else round(syaw),
                      'people': {p: dict(relative(at, sp, syaw), yaw=None if (comp_yaws.get(c) or {}).get(p) is None
                                         else round(comp_yaws[c][p])) for p, at in sorted(arr.items())}})
    result = {
        'key': key, 'lines': len(order), 'seconds': round(total, 2), 'compositions': sum(1 for c in comps if c['seconds'] > 0.0),
        'dominant': dominant, 'dominantShare': round(time[dominant] / total, 3), 'opening': opening, 'final': final,
        'openingIsDominant': opening == dominant if opening is not None else None,
        'finalIsDominant': final == dominant if final is not None else None,
        'changes': dict(collections.Counter(c['cause'] for c in changes)), 'changeList': changes,
        'mainPathChanges': dict(path_changes), 'mainPathLines': len(path),
        'shepardMoves': len(shep), 'shepardMoveList': shep, 'joins': joins, 'walks': walks,
        'unresolved': len(unresolved), 'unresolvedList': unresolved[:20], 'bodyJumps': len(body_jumps), 'bodyJumpList': body_jumps[:20],
        'comps': comps,
    }
    yaws = dict((state0 and yaws_of(state0)) or {})
    yaws.update({p: y for p, y in (comp_yaws.get(dominant) or {}).items() if y is not None})
    result.update(anchoring(registry.comps[dominant], dominant, poses, anims, cast, shep_at.get(dominant), doors, bystanders, yaws))
    return result


def _order(nodes, starts):
    seen, out, todo = set(), [], [(s, None) for s in sorted(starts, key=lambda n: (n[0], int(n[1:])))]
    while todo:
        n, before = todo.pop(0)
        if n in seen or n not in nodes:
            continue
        seen.add(n)
        out.append((n, before))
        for m in sorted(nodes[n]['next'], key=lambda k: (k[0], int(k[1:]))):
            if m not in seen:
                todo.append((m, n))
    return out


def relative(at, shep, shep_yaw):
    """A place seen from Shepard's: metres from him and the bearing from his facing (degrees; positive to his right: Unreal's
    yaw turns from X toward Y)."""
    if at is None or shep is None:
        return {'at': list(at) if at else None}
    d = flat(at, shep) / UNITS_PER_M
    b = wrap(bearing(shep, at) - shep_yaw) if shep_yaw is not None and d > 0.05 else None
    return {'at': [round(v) for v in at], 'm': r2(d), 'deg': None if b is None else round(b)}


# ---- World-anchored or free -------------------------------------------------------------------------------------------------

def authored_formation(people, player, members=3, face_deg=20.0, focus_units=1200.0, rank_units=500.0, facing_you_units=500.0):
    """cw::AuthoredFormation (src/core/vr/ConversationWorld.cpp), line for line: people [{at, yaw, squad, focus, seated, owner}];
    (kind, focus index, members) or None."""
    n = len(people)

    def counts(p):
        return not p['squad'] and not p['seated']

    def faces_player(p):
        return player is not None and flat(p['at'], player) > 50.0 and abs(wrap(p['yaw'] - bearing(p['at'], player))) <= face_deg

    if player is not None:
        group = [j for j, p in enumerate(people) if counts(p) and not p['owner'] and flat(p['at'], player) <= facing_you_units
                 and faces_player(p)]
        if len(group) >= members:
            return 'a group facing you', -1, group
    best = None
    for f in range(n):
        if not people[f]['focus']:
            continue
        group = []
        for j, p in enumerate(people):
            at = people[f]['at']
            away = flat(p['at'], at)
            if j == f or not counts(p) or away < 50.0 or away > focus_units:
                continue
            off = abs(wrap(p['yaw'] - bearing(p['at'], at)))
            if faces_player(p) and flat(p['at'], player) <= facing_you_units and abs(wrap(p['yaw'] - bearing(p['at'], player))) < off:
                continue
            if off <= face_deg:
                group.append(j)
        if len(group) >= members and (best is None or len(group) > len(best[2])):
            best = ('an audience', f, group)
    if best is not None:
        return best
    for seed in range(n):
        if not counts(people[seed]):
            continue
        yaw = people[seed]['yaw']
        group = [seed]
        q = 0
        while q < len(group):
            for j, p in enumerate(people):
                if not counts(p) or j in group or abs(wrap(p['yaw'] - yaw)) > face_deg or flat(p['at'], people[group[q]]['at']) > rank_units:
                    continue
                group.append(j)
            q += 1
        with_focus = any(people[j]['focus'] for j in group)
        mid = (sum(people[j]['at'][0] for j in group) / len(group), sum(people[j]['at'][1] for j in group) / len(group))
        for f, p in enumerate(people):
            if with_focus:
                break
            with_focus = p['focus'] and f not in group and flat(p['at'], mid) <= focus_units and \
                abs(wrap(yaw - bearing(mid, p['at']))) <= 2.0 * face_deg
        if with_focus and len(group) >= members and (best is None or len(group) > len(best[2])):
            best = ('a rank', -1, sorted(group))
    return best


def anchoring(arr, comp, poses, anims, cast, shep, doors, bystanders, yaws):
    """Whether the dominant composition is anchored to the world, why, and its evidence. `yaws`: {person: facing} in it."""
    why, evidence = [], []
    seated = set()
    for p in arr:
        if squad(p):
            continue
        hit = seat_of([(s, q) for c, s, q in poses.get(p, []) if c == comp], anims)
        if hit:
            seated.add(p)
            why.append(hit[0])
            evidence.append(f'{p}: {hit[1]}')
    for p, at in arr.items():
        if squad(p):
            continue
        for (name, x, y, z) in doors or []:
            if flat(at, (x, y)) <= DOOR_ANCHOR_M * UNITS_PER_M and abs(at[2] - z) <= DOOR_DZ_UNITS:
                why.append('door')
                evidence.append(f'{p}: {r2(flat(at, (x, y)) / UNITS_PER_M)} m from {name}')
                break
    people, names = [], []
    for p, at in arr.items():
        yaw = yaws.get(p)
        if yaw is None and shep is not None:
            yaw = bearing(at, shep)   # (no facing in the data: taken as facing Shepard's place)
        people.append({'at': at, 'yaw': yaw or 0.0, 'squad': squad(p), 'focus': p == 'owner' or p in cast.speakers,
                       'seated': p in seated, 'owner': p == 'owner'})
        names.append(p)
    for (name, at, yaw) in bystanders or []:
        people.append({'at': at, 'yaw': yaw, 'squad': False, 'focus': False, 'seated': False, 'owner': False})
        names.append(name)
    f = authored_formation(people, shep) if people else None
    if f is not None:
        why.append('formation')
        evidence.append(f"{f[0]}{' facing ' + names[f[1]] if f[1] >= 0 else ''}: {', '.join(names[j] for j in f[2])}")
    kinds = sorted(set(why))
    return {'anchored': bool(kinds), 'anchor': '+'.join(kinds) if kinds else 'free', 'anchorEvidence': evidence}


# ---- The composition distance -------------------------------------------------------------------------------------------

def fit(pairs, pred_player, auth_player, rotate):
    """The predicted places (about the predicted player) against the authored (about Shepard's): the rotation about him that fits
    best when `rotate` (a 2D Procrustes: the angle of the summed cross over the summed dot products), none otherwise; per pair
    (metres off, bearing off in degrees)."""
    vs = [((p[0] - pred_player[0], p[1] - pred_player[1]), (a[0] - auth_player[0], a[1] - auth_player[1])) for p, a in pairs]
    theta = 0.0
    if rotate and vs:
        cross = sum(p[0] * a[1] - p[1] * a[0] for p, a in vs)
        dot = sum(p[0] * a[0] + p[1] * a[1] for p, a in vs)
        if abs(cross) + abs(dot) > 1e-9:
            theta = math.atan2(cross, dot)
    c, s = math.cos(theta), math.sin(theta)
    out = []
    for p, a in vs:
        q = (p[0] * c - p[1] * s, p[0] * s + p[1] * c)
        off = math.hypot(q[0] - a[0], q[1] - a[1]) / UNITS_PER_M
        b = abs(wrap(math.degrees(math.atan2(q[1], q[0])) - math.degrees(math.atan2(a[1], a[0])))) \
            if math.hypot(*q) > 5.0 and math.hypot(*a) > 5.0 else 0.0
        out.append((off, b))
    return math.degrees(theta), out


def distance(result, pred, cast):
    """The composition distance of one scene: the prediction's spots against the dominant composition."""
    if not result or not pred or not pred.get('place'):
        return None
    comp = next((c for c in result['comps'] if c['id'] == result['dominant']), None)
    if comp is None or not comp.get('shepard'):
        return None
    authored = {p: tuple(v['at']) for p, v in comp['people'].items() if v.get('at')}
    pairs, who = [], []
    squad_pred = []
    for s in pred.get('spots') or []:
        sid = s.get('id')
        if sid is None or s.get('at') is None:
            continue
        if sid >= 900:
            squad_pred.append(s['at'])
            continue
        p = 'owner' if sid == 0 else cast.speaker_person(sid - 1)
        if p in authored and p not in who:
            pairs.append((s['at'], authored[p]))
            who.append(p)
    squad_auth = [(p, at) for p, at in authored.items() if squad(p)]
    if squad_pred and squad_auth:
        best = None
        for perm in _perms(len(squad_pred), len(squad_auth)):
            cost = sum(flat(squad_pred[i], squad_auth[j][1]) for i, j in perm)
            if best is None or cost < best[0]:
                best = (cost, perm)
        for i, j in best[1]:
            pairs.append((squad_pred[i], squad_auth[j][1]))
            who.append(squad_auth[j][0])
    if not pairs:
        return None
    theta, offs = fit(pairs, pred['place'], comp['shepard'], not result['anchored'])
    ms = [o[0] for o in offs]
    worst = max(ms)
    return {'compDistM': r2(worst), 'compDistMedianM': r2(statistics.median(ms)), 'compBearingDeg': round(max(o[1] for o in offs)),
            'compTurnDeg': round(theta), 'compPeople': len(pairs),
            # The same people where they stand in the world, no fit: near here but far above, the player's place is what differs.
            'compWorldM': r2(max(flat(p, a) for p, a in pairs) / UNITS_PER_M),
            'compPlayerM': r2(flat(pred['place'], comp['shepard']) / UNITS_PER_M),
            'compClass': 'near' if worst <= DIST_NEAR_M else 'off' if worst <= DIST_FAR_M else 'far',
            'compOff': {w: {'m': r2(o[0]), 'deg': round(o[1])} for w, o in zip(who, offs)}}


def _perms(n, m):
    """Every one-to-one pairing of n predicted squad spots with m authored places: [[(i, j)]]."""
    import itertools
    k = min(n, m)
    out = []
    for js in itertools.permutations(range(m), k):
        for is_ in itertools.combinations(range(n), k):
            out.append(list(zip(is_, js)))
    return out


# ---- A game ------------------------------------------------------------------------------------------------------------

def bystanders_near(pawns, package, owner_at, people_tags):
    if not pawns or owner_at is None:
        return []
    near = [(flat(at, owner_at), name, at, yaw) for (name, tag, at, yaw) in pawns.get(package, [])
            if tag not in people_tags and not tag.startswith('hench') and 50.0 < flat(at, owner_at) <= BYSTANDER_UNITS]
    near.sort(key=lambda x: x[0])
    return [(name, tuple(at), yaw) for _, name, at, yaw in near[:BYSTANDER_MAX]]


def compose_game(game, census_path, scan_paths, doors_by_map, inputs_by_id, preds, scenes_meta, pawns=None, keys=None):
    """{key: result} for every scene of a game the ledger knows (`scenes_meta`: {key: {kind, world, ...}}), with the metric."""
    convs, lines, anims, _ = pc.load(census_path)
    stages = load_stages(scan_paths)
    owners = pc.load_owners(scan_paths)
    moves = load_moves(scan_paths)
    party = party_tags(convs, lines)
    by_key = {pc.scene_key(n): c for n, c in convs.items()}
    out = {}
    for key, meta in sorted(scenes_meta.items()):
        if keys and key not in keys:
            continue
        conv = by_key.get(key)
        if conv is None:
            continue
        inp = inputs_by_id.get(f'{game}:{key}')
        cast = Cast(conv, owners.get(key) or ((inp or {}).get('owner') or {}).get('tag'), party)
        package = (inp or {}).get('package')
        doors = doors_by_map.get(pc.map_token(package), []) if package and doors_by_map else []
        owner_at = ((inp or {}).get('owner') or {}).get('at')
        tags = set(cast.speakers) | {cast.owner_tag}
        bys = bystanders_near(pawns, package, owner_at, tags)
        stage = stage_for(stages.get(key), inp)
        if stage is not None and len(stages.get(key)) > 1:
            stage = dict(stage, _several=True)
        res = compose_scene(key, conv, lines, anims, stage, inp, cast, moves, doors, bys)
        if res is None:
            continue
        res['kind'] = meta.get('kind')
        res['world'] = meta.get('world')
        d = distance(res, preds.get(f'{game}:{key}'), cast)
        if d:
            res.update(d)
        out[key] = res
    return out


COLUMNS = ('compositions', 'dominantShare', 'openingIsDominant', 'finalIsDominant', 'compChanges', 'shepardMoves', 'anchor',
           'compDistM', 'compDistMedianM', 'compBearingDeg', 'compClass', 'compPlayerM', 'compWorldM')


def columns(res):
    """The ledger's columns for one scene."""
    if res is None:
        return {}
    ch = res.get('changes') or {}
    return {'compositions': res['compositions'], 'dominantShare': res['dominantShare'],
            'openingIsDominant': res['openingIsDominant'], 'finalIsDominant': res['finalIsDominant'],
            'compChanges': [f'{c}:{ch[c]}' for c in CAUSES if ch.get(c)], 'shepardMoves': res['shepardMoves'],
            'anchor': res['anchor'], 'compDistM': res.get('compDistM'), 'compDistMedianM': res.get('compDistMedianM'),
            'compBearingDeg': res.get('compBearingDeg'), 'compClass': res.get('compClass'), 'compPlayerM': res.get('compPlayerM'),
            'compWorldM': res.get('compWorldM')}


def add_columns(rows, results):
    for r in rows:
        r.update({c: None for c in COLUMNS})
        r.update(columns(results.get(r['key'])))


def write_jsonl(results, folder):
    path = os.path.join(folder, 'compositions.jsonl')
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        for key in sorted(results):
            f.write(json.dumps(results[key]) + '\n')
    return path


def pct(n, d):
    return f'{n / d * 100:3.0f}%' if d else '   -'


def median(xs):
    return statistics.median(xs) if xs else None


def report(game, results, top=15):
    """The distributions per kind (scenes shown in the world) and the scenes farthest from their composition."""
    shown = [r for r in results.values() if r.get('world')]
    lines = [f'{game}: scene compositions (research/115): {len(results)} scenes with places, {len(shown)} shown in the world']
    lines.append('  kind     scenes  one comp  comps(med/max)  dominant share(med)  opening=dominant  final=dominant  '
                 'with changes  Shepard moved')
    for kd in KINDS + ('all',):
        g = [r for r in shown if kd in ('all', r.get('kind'))]
        if not g:
            continue
        cs = [r['compositions'] for r in g]
        od = [r for r in g if r['openingIsDominant'] is not None]
        fd = [r for r in g if r['finalIsDominant'] is not None]
        lines.append(f"  {kd:<8} {len(g):6d}  {pct(sum(1 for r in g if r['compositions'] == 1), len(g)):>8}  "
                     f"{median(cs):6.1f} / {max(cs):<5d}  {median([r['dominantShare'] for r in g]):19.2f}  "
                     f"{pct(sum(1 for r in od if r['openingIsDominant']), len(od)):>16}  "
                     f"{pct(sum(1 for r in fd if r['finalIsDominant']), len(fd)):>14}  "
                     f"{pct(sum(1 for r in g if r['changes']), len(g)):>12}  {pct(sum(1 for r in g if r['shepardMoves']), len(g)):>13}")
    lines.append('  changes by cause (every line once; main path in brackets): kind, ' + ', '.join(CAUSES))
    for kd in KINDS + ('all',):
        g = [r for r in shown if kd in ('all', r.get('kind'))]
        if not g:
            continue
        cells = ', '.join(f"{sum(r['changes'].get(c, 0) for r in g)} ({sum(r['mainPathChanges'].get(c, 0) for r in g)})" for c in CAUSES)
        lines.append(f'    {kd:<8} {cells}')
    lines.append('  anchored (the dominant composition): kind, anchored, then each reason (a scene can have several)')
    for kd in KINDS + ('all',):
        g = [r for r in shown if kd in ('all', r.get('kind'))]
        if not g:
            continue
        cnt = collections.Counter(a for r in g for a in r['anchor'].split('+'))
        lines.append(f"    {kd:<8} {pct(sum(1 for r in g if r['anchored']), len(g))}  seat {cnt['seat']}, low pose {cnt['low pose']}, "
                     f"world interaction {cnt['world interaction']}, door {cnt['door']}, formation {cnt['formation']}, free {cnt['free']}")
    lines.append(f'  composition distance (the prediction against the dominant composition; near <= {DIST_NEAR_M:g} m, far > '
                 f'{DIST_FAR_M:g} m, a bearing off past {BEARING_OFF_DEG:g} degrees):')
    lines.append('    kind     measured  worst(med)  median(med)  near   off   far  bearing off  player off  far by the player alone')
    for kd in KINDS + ('all',):
        g = [r for r in shown if kd in ('all', r.get('kind')) and r.get('compDistM') is not None]
        if not g:
            continue
        lines.append(f"    {kd:<8} {len(g):8d}  {median([r['compDistM'] for r in g]):9.2f}  {median([r['compDistMedianM'] for r in g]):11.2f}  "
                     f"{pct(sum(1 for r in g if r['compClass'] == 'near'), len(g))} {pct(sum(1 for r in g if r['compClass'] == 'off'), len(g))} "
                     f"{pct(sum(1 for r in g if r['compClass'] == 'far'), len(g))}  "
                     f"{pct(sum(1 for r in g if r['compBearingDeg'] > BEARING_OFF_DEG), len(g)):>11}  "
                     f"{pct(sum(1 for r in g if r['compPlayerM'] > DIST_NEAR_M), len(g)):>10}  "
                     f"{pct(sum(1 for r in g if r['compClass'] == 'far' and r['compWorldM'] <= DIST_NEAR_M), len(g)):>23}")
    lines.append(f"    (player off: the mod's place for the player more than {DIST_NEAR_M:g} m from Shepard's in the dominant composition; "
                 f"far by the player alone: far, while everyone stands within {DIST_NEAR_M:g} m of their place in the world)")
    far = sorted((r for r in shown if r.get('compDistM') is not None), key=lambda r: (-r['compDistM'], r['key']))[:top]
    lines.append(f'  farthest from their composition (top {top}):')
    for i, r in enumerate(far):
        worst = max(r['compOff'].items(), key=lambda kv: kv[1]['m'])
        lines.append(f"    {i + 1:2d}. {r['key']} ({r['kind']}, {r['anchor']}): worst {r['compDistM']} m ({worst[0]}), median "
                     f"{r['compDistMedianM']} m, bearing {r['compBearingDeg']} deg; the player {r['compPlayerM']} m off, the people "
                     f"{r['compWorldM']} m in the world; {r['compositions']} compositions, dominant {r['dominantShare'] * 100:.0f}%")
    return lines


# ---- The command line -----------------------------------------------------------------------------------------------------

def option(argv, name, default=None):
    return argv[argv.index(name) + 1] if name in argv and argv.index(name) + 1 < len(argv) else default


def options(argv, name):
    if name not in argv:
        return []
    out = []
    for a in argv[argv.index(name) + 1:]:
        if a.startswith('--'):
            break
        out.append(a)
    return out


def read_jsonl(path):
    if not path or not os.path.exists(path):
        return []
    with open(path, encoding='utf-8') as f:
        return [json.loads(t) for t in f if t.strip()]


def inputs(argv):
    game = option(argv, '--game')
    census = option(argv, '--census')
    if game not in ('LE1', 'LE2', 'LE3') or not census:
        sys.exit('--game LE1|LE2|LE3 and --census <pose census .jsonl> are needed')
    ledger = _load('scene_ledger', 'scene-ledger.py')
    paths = ledger.scan_files(options(argv, '--scans'))
    if not paths:
        sys.exit('--scans: no scan files')
    folder = option(argv, '--ledger')
    scenes = {s['id']: s for s in read_jsonl(os.path.join(folder, 'scenes.jsonl'))} if folder else {}
    preds = {p['id']: p for p in read_jsonl(os.path.join(folder, 'predictions.jsonl'))} if folder else {}
    meta = {r['key']: r for r in read_jsonl(os.path.join(folder, 'ledger.jsonl'))} if folder else {}
    if not meta:
        meta = {k.split(':', 1)[1]: {'kind': None, 'world': True} for k in scenes}
    doors = ledger.load_doors(game, option(argv, '--doors'))
    pawns = ledger.load_pawns(paths)
    return game, census, paths, folder, scenes, preds, meta, doors, pawns


def run(argv):
    game, census, paths, folder, scenes, preds, meta, doors, pawns = inputs(argv)
    if not folder:
        sys.exit('--ledger <scene ledger folder> is needed (scenes.jsonl, predictions.jsonl, ledger.jsonl)')
    results = compose_game(game, census, paths, doors, scenes, preds, meta, pawns)
    out = option(argv, '--out', folder)
    os.makedirs(out, exist_ok=True)
    write_jsonl(results, out)
    text = report(game, results, int(option(argv, '--top', '15')))
    with open(os.path.join(out, 'composition.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(text) + '\n')
    print('\n'.join(text))
    print(f'-> {out} (compositions.jsonl, composition.txt: game data, keep it in scratch)')
    return 0


def scene(argv):
    if len(argv) < 1:
        sys.exit('scene <key> --game ... --census ... --scans ... [--ledger <folder>] [--doors ...]')
    key = argv[0].lower()
    game, census, paths, folder, scenes, preds, meta, doors, pawns = inputs(argv[1:])
    meta = {key: meta.get(key) or {'kind': None, 'world': True}}
    results = compose_game(game, census, paths, doors, scenes, preds, meta, pawns, keys={key})
    r = results.get(key)
    if r is None:
        print(f'{key}: no places to compose (not in the census, or nobody but Shepard has a place)')
        return 1
    print(f"{game}:{key} ({r['kind']}): {r['lines']} lines, {r['seconds']} s; {r['compositions']} compositions, dominant C{r['dominant']} "
          f"{r['dominantShare'] * 100:.0f}% of the line time; opening C{r['opening']}, final C{r['final']} (main path {r['mainPathLines']} lines)")
    for c in r['comps']:
        print(f"  C{c['id']}: {c['seconds']} s ({c['share'] * 100:.0f}%), {c['lines']} lines; Shepard at {c['shepard']}")
        for p, v in c['people'].items():
            print(f"      {p:<28} {v.get('m')} m, {v.get('deg')} deg from his facing  at {v.get('at')}")
    print(f"  changes (every line once): {r['changes'] or 'none'}; on the main path: {r['mainPathChanges'] or 'none'}")
    for c in r['changeList']:
        print(f"    {c['line']} at {c['t']} s: {c['cause']}: " + ', '.join(f"{w['who']} {w['m']} m ({w['source']} {w['detail']})" for w in c['who']))
    if r['joins']:
        print('  joins (a first place from a key): ' + ', '.join(f"{j['who']} on {j['node']} ({j['line']})" for j in r['joins']))
    if r['shepardMoves']:
        print(f"  Shepard moved {r['shepardMoves']}x: " + ', '.join(f"{s['line']} {s['m']} m ({s['source']})" for s in r['shepardMoveList'][:12]))
    if r['walks']:
        print('  walks (a gesture root past 1 m): ' + ', '.join(f"{w['who']} {w['m']} m {w['way']} ({w['line']})" for w in r['walks'][:16]))
    if r['unresolved']:
        print(f"  unresolved {r['unresolved']}x (a node the stage lacks, a move without its place): " +
              ', '.join(f"{u['who']} {u['source']} {u['detail']} ({u['line']})" for u in r['unresolvedList'][:12]))
    if r['bodyJumps']:
        print(f"  body jumps {r['bodyJumps']}x (a line's body {WALK_M:g} m or more from the last, no walk to say why): " +
              ', '.join(f"{j['who']} {j['m']} m ({j['line']})" for j in r['bodyJumpList'][:12]))
    print(f"  anchored: {r['anchor']}" + (f" ({'; '.join(r['anchorEvidence'])})" if r['anchorEvidence'] else ''))
    if r.get('compDistM') is not None:
        print(f"  composition distance: worst {r['compDistM']} m, median {r['compDistMedianM']} m, bearing {r['compBearingDeg']} deg "
              f"({r['compClass']}; the prediction turned {r['compTurnDeg']} deg about Shepard to fit; the player's place "
              f"{r['compPlayerM']} m from Shepard's, the people {r['compWorldM']} m from theirs in the world)")
        for p, o in r['compOff'].items():
            print(f"      {p:<28} {o['m']} m off, {o['deg']} deg")
    else:
        print('  composition distance: none (no prediction, or no person both predicted and placed)')
    return 0


def main(argv):
    if not argv or argv[0] not in ('run', 'scene'):
        print(__doc__)
        return 2
    return run(argv[1:]) if argv[0] == 'run' else scene(argv[1:])


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

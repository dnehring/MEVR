# SPDX-License-Identifier: MIT
"""Stage once, offline (lane STAGE1, 2026-11-30): what the rule "each person gets one stable place for the whole conversation"
does to every re-stage of every ME2 and ME3 conversation shown in the world, from the continuity census's facts (research/103,
tools/pose-census.py, imported read-only) and the plain scans' stage nodes (their places, yaws and cameras).

    python -I tools/stage-once-plan.py run --game LE2|LE3 --census <pose census .jsonl> --scans <scan folder ...> [--doors <dump>]
                                           [--out <folder>] [--tick S] [--similar M] [--margin M] [--sweep]
    python -I tools/stage-once-plan.py scene --game LE2 --census <.jsonl> --scans <...> [--doors <dump>] <scene key>

The rule (core cw::JudgeRestage in src/core/vr/StageOnce, the sequels' adapter game/SequelContinuity.inc; its keys under
[Cinematics]). A re-stage is a facing key that puts someone onto another stage node (the census's `restage` pops). Each is:
  - camera: the director's cheat (lane POSE1's cw::JudgeCameraCheat): a move of at most worldCheatPlaceM (0.6 m) at a cut whose
    new facing points worldCheatGainDeg (10) nearer the new shot's camera and no nearer the one the person attends to. POSE1's
    layer already drops these.
  - shuffle: the new node within worldStageOnceSimilarM of where the person stands (a similar location: the owner's "remove jumps
    if it means they end up in a similar location") and inside the conversation's space (the people's opening places, centre and
    radius, plus worldStageOnceMarginM), with no placed door on the way: dropped (the person keeps its place and its facing; the
    stage's facings for a place it doesn't stand at are dropped after it).
  - real: farther, out of the space, or past a door: the person walks there with the game's AI or is put there out of the
    player's sight (POSE1's re-stage rule), now for anyone the scene sends (not only bystanders).
  - unknown: no stage nodes in the scans (ME3: the scans carry no stage type) and no walk-in pose pop to measure it by.
What the player would see, per re-stage, before (POSE1's layer alone) and after (stage once on top), and the pose pops that come
with re-stages (a line's walk-in from the old node to the new one, which the root lock plays on the spot). Game data out: keep the
output in scratch\\stage-once (never committed).
"""
import collections
import csv
import importlib.util
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


pc = _load('pose_census', 'pose-census.py')

# The game's defaults (game/SequelContinuity.inc; [Cinematics] keys).
KEEP_M = 0.5            # worldRestageKeepM: a re-stage this near is no move (the same place)
SIMILAR_M = 2.0         # worldStageOnceSimilarM
MARGIN_M = 1.5          # worldStageOnceMarginM
MIN_RADIUS_M = 2.0      # the space is never smaller than this about its centre
CHEAT_PLACE_M = 0.6     # worldCheatPlaceM
CHEAT_GAIN_DEG = 10.0   # worldCheatGainDeg
PARTNER_GAIN_DEG = 10.0
KEEP_DEG = 10.0         # worldTurnKeepDeg
DOOR_M = 0.75           # a placed door this near the way to the new node: another space
TIE_S = 0.5             # a pose pop of the same person this near the re-stage in time is its walk-in
LOCK_CM = 30.0          # worldPoseRootLockM
RELEASE_CM = 5.0        # the root lock's release
STEP_CMS = 30.0         # the animation's pelvis moving faster than this under the lock: legs stepping on the spot
WALK_CMS = 80.0         # ... faster than this: a walk's pace (a walk-in at about 3 m/s, a slow walk 1 m/s)
POP_CMS = 400.0         # ... faster than this is a pop, not a walk (the layer's worldPoseSpeedMS)
HOLD_MAX_S = 2.0        # engine/ScenePose's hold: at most this long (worldPoseWalkIn hold)
WALKIN_MIN_RATIO = 0.6  # worldWalkInRatioMin (cw::WalkInLimits): the way to the mark over the walk's length at least this ...
WALKIN_MAX_RATIO = 1.6  # worldWalkInRatioMax: ... and at most this, else the legs and the travel part company
WALKIN_MIN_CM = 40.0    # a walk shorter than this is a step: stood
CLEAR_CM = 50.0         # a way this near the player passes him (WalkPassesPlayer's clearance)


def flat(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def bearing(a, b):
    return math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))


def near_segment(p, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    l2 = dx * dx + dy * dy
    if l2 < 1.0:
        return math.hypot(p[0] - a[0], p[1] - a[1]), False
    t = ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / l2
    between = 0.05 < t < 0.95
    t = max(0.0, min(1.0, t))
    return math.hypot(p[0] - (a[0] + t * dx), p[1] - (a[1] + t * dy)), between


def map_token(package):
    parts = (package or '').split('_')
    return parts[1].lower() if len(parts) > 1 else (package or '').lower()


# ---- One scene: the first way through (each line from the first line that reaches it) ------------------------------------------

def order_of(nodes, starts):
    """Breadth-first from the starts: [(line, the line before it or None)], each line once."""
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


def line_people(conv, label):
    """The line's speaker and listener as track actors ('owner', 'player', a speaker's tag), from the conversation's lists."""
    speakers = [pc.norm(s) for s in conv.get('speakers') or []]

    def actor(index):
        if index == -2:
            return 'player'
        if index == -1:
            return 'owner'
        return speakers[index] if 0 <= index < len(speakers) else None

    i = int(label[1:])
    if label[0] == 'E':
        entries = conv.get('entries') or []
        if 0 <= i < len(entries):
            return actor(entries[i].get('speaker', -1)), actor(entries[i].get('listener', -2))
    return 'player', 'owner'


def camera_at(line, t, places):
    best = None
    for c in line.get('cameras') or []:
        if c.get('disabled') or not c.get('cam'):
            continue
        if float(c.get('t') or 0.0) <= t + 0.05 and (best is None or float(c['t']) >= float(best['t'])):
            best = c
    if best is None:
        return None
    return places.get(pc.norm(best['cam']))


def walk_scene(conv, lines, anims, tick, stage):
    """The first way through the scene: each facing key with the person's state before it, each actor's first node (the opening
    composition), the root locks and how long each plays a walk on the spot."""
    nodes, starts = pc.graph(conv, lines)
    yaws = {k: v[3] for k, v in (stage or {}).items() if v[3] is not None}
    order = order_of(nodes, starts)
    face_out, body_out = {}, {}
    keys, first_node, locks = [], {}, []
    for n, before in order:
        line = nodes[n]['line']
        length = float(line.get('length') or 0.0)
        tracks = pc.actor_tracks(line)
        facings = pc.facing_tracks(line)
        prev_face = face_out.get(before, {})
        prev_body = body_out.get(before, {})
        face_now, body_now = dict(prev_face), {}
        for actor, ks in facings.items():
            state = prev_face.get(actor)
            for k in ks:
                new, turn, moved, left = pc.face_step(state, k, yaws)
                node = pc.norm(k.get('node'))
                if node and actor not in first_node:
                    first_node[actor] = node
                keys.append({'line': n, 'actor': actor, 't': float(k.get('t') or 0.0), 'node': node, 'ori': float(k.get('ori') or 0.0),
                             'apply': bool(k.get('apply')), 'before': state, 'after': new, 'turn': turn, 'moved': moved,
                             'opening': n in starts and float(k.get('t') or 0.0) <= 0.1})
                state = new
            face_now[actor] = state
        actors = set(prev_body) | {a for a in tracks if not pc.is_shepard(a)}
        for actor in actors:
            state = prev_body.get(actor)
            if actor in tracks and not pc.is_shepard(actor):
                first, sim, out = pc.run_line(tracks[actor], length, anims, tick, state)
                locks.extend(root_locks(n, actor, state, first, sim, tick))
                body_now[actor] = out
            else:
                body_now[actor] = pc.pass_through(state, length, anims)
        face_out[n], body_out[n] = face_now, body_now
    return {'nodes': nodes, 'starts': starts, 'order': order, 'keys': keys, 'first': first_node, 'locks': locks}


def root_locks(line, actor, state, first, sim, tick):
    """The root lock (ik::inertial::StepRootLock) over one line's ticks: a horizontal pelvis jump past LOCK_CM in one tick locks the
    body where it stood until the animation's pelvis is back within RELEASE_CM; the time it holds and how far the animation walks
    meanwhile (the legs stepping on the spot)."""
    out = []
    track = [(0.0, state[0] if state and state[0] else None)] + [(t, p) for t, p in sim]
    lock = None
    for (t0, a), (t1, b) in zip(track, track[1:]):
        if a is None or b is None:
            continue
        if lock is None and flat(a, b) > LOCK_CM:
            lock = {'line': line, 'actor': actor, 't': round(t1 if t0 > 0 else 0.0, 3), 'anchor': a, 'cm': round(flat(a, b), 1), 'walk': 0.0,
                    'last': b, 'start': t1}
            continue
        if lock is not None:
            step = flat(lock['last'], b)
            lock['walk'] += step
            speed = step / (t1 - t0) if t1 > t0 else 0.0
            if STEP_CMS <= speed <= POP_CMS:  # (faster is another pop under the lock, not legs walking)
                lock['stepping'] = lock.get('stepping', 0.0) + (t1 - t0)
            if WALK_CMS <= speed <= POP_CMS:
                lock['walking'] = lock.get('walking', 0.0) + (t1 - t0)
            lock['last'] = b
            if flat(b, lock['anchor']) <= RELEASE_CM:
                lock['held'] = round(t1 - lock['start'], 3)
                lock['released'] = True
                out.append(lock)
                lock = None
    if lock is not None:
        lock['held'] = round(track[-1][0] - lock['start'], 3)
        lock['released'] = False
        out.append(lock)
    for l in out:
        l['walk'] = round(l['walk'], 1)
        l['stepping'] = round(l.get('stepping', 0.0), 3)  # seconds the legs walk on the spot (the animation's pelvis moving)
        l['walking'] = round(l.get('walking', 0.0), 3)    # ... at a walk's pace
        l['stepCms'] = round(l['walk'] / l['stepping'], 1) if l['stepping'] > 0 else 0.0
        for k in ('anchor', 'last', 'start'):
            l.pop(k, None)
    return out


# ---- The rule --------------------------------------------------------------------------------------------------------------------

def space_of(walk, places):
    """The conversation's space: where its people and Shepard stand as it opens (the stage nodes of the starting lines' first keys,
    and each person's first node): their centre and the farthest of them from it, or None without two places."""
    names = {k['node'] for k in walk['keys'] if k['opening']} | set(walk['first'].values())
    pts = [places[n][:2] for n in names if n in places]
    if len(pts) < 2:
        return None
    c = (sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts))
    return {'centre': c, 'radius': max(flat(p, c) for p in pts), 'people': len(pts)}


def stand_pass(walk, judge_key):
    """Stage once along the graph (the first way through): where each person stands (its first node, then only where a real move took
    it), each re-stage judged from there (`judge_key(key, stand_node)` -> verdict), and each later facing key marked when it is for a
    place the person doesn't stand at. Returns {(line, actor, t): verdict} and the facing keys' marks (and in `walk['standBefore']`
    where each person stands as each line begins: the walk-ins' rule)."""
    by_line = collections.defaultdict(list)
    for k in walk['keys']:
        by_line[k['line']].append(k)
    stand_out, verdicts, marks = {}, {}, []
    walk['standBefore'] = {}
    for n, before in walk['order']:
        stand = dict(stand_out.get(before, {}))
        walk['standBefore'][n] = dict(stand)
        for k in sorted(by_line.get(n, []), key=lambda k: k['t']):
            actor = k['actor']
            if pc.is_shepard(actor):
                continue
            if k['before'] is None:
                stand.setdefault(actor, k['node'])
                continue
            if k['moved']:
                v = judge_key(k, stand.get(actor, k['before'][0]))
                verdicts[(n, actor, round(k['t'], 3))] = v
                if v['kind'] == 'real':
                    stand[actor] = k['node']
                continue
            if k['apply']:
                marks.append((k, stand.get(actor)))
        stand_out[n] = stand
    return verdicts, marks


def judge(restage, walk, places, yaws, conv, lines_by_label, space, doors, pose_pops, similar_m=SIMILAR_M, margin_m=MARGIN_M,
          stand_node=None, key=None):
    """One re-stage's class and why (the rule above): `restage` {line, actor, t, node, from, cut}, `stand_node` where the person
    stands under stage once (else its first node), `key` its facing key on the first way through."""
    to = places.get(restage['node'])
    froms = [places[f] for f in restage.get('from') or [] if f in places]
    actor = restage['actor'] if restage['actor'] != 'hench_*' else (restage.get('actors') or ['hench_*'])[0]
    stand_node = stand_node or walk['first'].get(actor)
    stand = places.get(stand_node) if stand_node else (froms[0] if froms else None)
    verdict = {'line': restage['line'], 'actor': restage['actor'], 't': restage['t'], 'node': restage['node'], 'cut': restage.get('cut'),
               'stand': stand_node}
    # The walk-in that comes with it: a pose pop of the same person at about the same time (its size the authored walk).
    tied = [p for p in pose_pops if p['line'] == restage['line'] and p['actor'] == restage['actor'] and abs(p['t'] - restage['t']) <= TIE_S]
    verdict['walkInCm'] = max((p['cm'] for p in tied), default=None)
    if to is None or (not froms and stand is None):
        if verdict['walkInCm'] is not None:
            d = verdict['walkInCm'] / 100.0
            far = d > similar_m and not actor.startswith('hench_')
            verdict.update(kind='real' if far else 'shuffle', why='far (by its walk-in)' if far else 'near (by its walk-in)',
                           moveM=round(d, 2), proxy=True)
        else:
            verdict.update(kind='unknown', why='no stage places', moveM=None)
        return verdict
    move = max(flat(f, to) for f in froms) / 100.0 if froms else flat(stand, to) / 100.0
    away = flat(stand, to) / 100.0 if stand is not None else move
    verdict['moveM'] = round(move, 2)
    verdict['awayM'] = round(away, 2)
    # The camera's cheat (POSE1's rule): a small move at a cut turning toward the new shot's lens, no nearer its partner.
    if restage.get('cut') and move <= CHEAT_PLACE_M:
        if key is None:
            key = next((k for k in walk['keys'] if k['line'] == restage['line'] and k['actor'] == actor and abs(k['t'] - restage['t']) < 1e-3), None)
        line = lines_by_label.get(restage['line'])
        cam = camera_at(line, restage['t'], places) if line else None
        if key and key['apply'] and to[3] is not None and cam is not None:
            new_yaw = pc.wrap(to[3] + key['ori'])
            old_yaw = key['before'][2] if key['before'] and key['before'][2] is not None else (
                pc.wrap(froms[0][3] + key['ori']) if froms and froms[0][3] is not None else None)
            if old_yaw is not None:
                cb = bearing(to, cam)
                gain = abs(pc.wrap(cb - old_yaw)) - abs(pc.wrap(cb - new_yaw))
                speaker, listener = line_people(conv, restage['line'])
                partner = listener if actor == speaker else speaker
                pgain = 0.0
                pn = walk['first'].get(partner) if partner else None
                if pn in places:
                    pb = bearing(to, places[pn])
                    pgain = abs(pc.wrap(pb - old_yaw)) - abs(pc.wrap(pb - new_yaw))
                if gain >= CHEAT_GAIN_DEG and pgain < PARTNER_GAIN_DEG:
                    verdict.update(kind='camera', why=f'turns {gain:.0f} deg nearer the lens, moves {move:.2f} m')
                    return verdict
    if away <= KEEP_M:
        verdict.update(kind='shuffle', why='its own place (within worldRestageKeepM)')
        return verdict
    if stand is not None:
        for d in doors:
            gap, between = near_segment((d[1], d[2]), stand, to)
            if between and gap <= DOOR_M * 100.0:
                verdict.update(kind='real', why=f'past a door ({d[0]})')
                return verdict
    # A similar location stays one wherever it lies (a step near the space's edge is no way out of it).
    if away > similar_m:
        if space is not None:
            edge = max(space['radius'] / 100.0, MIN_RADIUS_M) + margin_m
            verdict['fromCentreM'] = round(flat(space['centre'], to) / 100.0, 2)
            if verdict['fromCentreM'] > edge:
                verdict.update(kind='real', why=f'out of the space ({verdict["fromCentreM"]:.1f} m from its centre, its edge {edge:.1f})')
                return verdict
        if not actor.startswith('hench_'):  # (the squad's formation is the player's: far alone never moves it)
            verdict.update(kind='real', why=f'far ({away:.1f} m from where it stands)')
            return verdict
    verdict.update(kind='shuffle', why=f'a similar location ({away:.1f} m from where it stands)')
    return verdict


def off_place_facings(marks, places):
    """The facings stage once drops after a dropped re-stage: a key that turns someone 10 deg or more on the node the stage has it
    on while it stands elsewhere (more than worldRestageKeepM away: a re-aim for a place it doesn't stand at)."""
    off = collections.Counter()
    for k, stand_node in marks:
        if (k['turn'] or 0.0) < KEEP_DEG:
            continue
        here = k['node']
        if here and stand_node and here in places and stand_node in places and flat(places[here], places[stand_node]) > KEEP_M * 100.0:
            off['dropped'] += 1
        else:
            off['kept'] += 1
    return off


def walkin_way(walk_cm, mark_cm, blocked, past_player, pawn=True):
    """cw::JudgeLineWalkIn without the sight test (offline nobody looks): ('carry' | 'stand', why, ratio). A Stand plays as the game made
    it in the game whenever the person and the walk's start are out of the player's sight."""
    if mark_cm is None or mark_cm <= KEEP_M * 100.0:
        return 'stand', 'no mark', None
    ratio = mark_cm / walk_cm if walk_cm >= WALKIN_MIN_CM else float('inf')
    if not pawn:
        return 'stand', 'no pawn', ratio
    if blocked:
        return 'stand', 'blocked', ratio
    if past_player:
        return 'stand', 'past the player', ratio
    if ratio < WALKIN_MIN_RATIO:
        return 'stand', 'way short', ratio
    if ratio > WALKIN_MAX_RATIO:
        return 'stand', 'way long', ratio
    return 'carry', 'mark', ratio


def walkin_ways(walk, verdicts, places, doors):
    """Each walk-in (a root lock whose animation walks) under worldPoseWalkIn = walk (research/110, cw::JudgeLineWalkIn): its mark (the
    stage's node for the person when that isn't where it stands: the re-stage that came with it, else its last facing key's node),
    the way's length over the walk's, a door on the way, the way past Shepard's node; the lock gains walkIn, walkInWhy, markCm,
    ratio."""
    pos = {n: i for i, (n, _) in enumerate(walk['order'])}
    keys = collections.defaultdict(list)
    for k in walk['keys']:
        if k['node']:
            keys[k['actor']].append((pos.get(k['line'], -1), k['t'], k['node']))
    for v in keys.values():
        v.sort()
    shepard = sorted((pos.get(k['line'], -1), k['t'], k['node']) for k in walk['keys'] if k['node'] and pc.is_shepard(k['actor']))

    def latest(entries, p, t):
        best = None
        for e in entries:
            if (e[0], e[1]) <= (p, t):
                best = e
        return best

    for l in walk['locks']:
        if l['stepping'] < 0.1:
            continue  # a pop the lock held, no walk
        p = pos.get(l['line'], -1)
        v = next((v for v in verdicts if v['line'] == l['line'] and v['actor'] == l['actor'] and abs(v['t'] - l['t']) <= TIE_S), None)
        stand_node = (v or {}).get('stand') or walk.get('standBefore', {}).get(l['line'], {}).get(l['actor'])
        if v and v['kind'] == 'real':
            node = v['node']
        elif v and v['kind'] in ('shuffle', 'camera'):
            node = stand_node  # dropped: the person keeps its place, so the walk ends where it stands (the game's "no mark")
        else:
            node = (latest(keys[l['actor']], p, l['t'] + TIE_S) or (None, None, None))[2]
        mark_cm = None
        blocked = past = False
        if node and stand_node and node in places and stand_node in places:
            a, b = places[stand_node], places[node]
            mark_cm = flat(a, b)
            blocked = any(between and gap <= DOOR_M * 100.0 for gap, between in (near_segment((d[1], d[2]), a, b) for d in doors))
            s = latest(shepard, p, l['t'] + TIE_S)
            if s and s[2] in places:
                past = near_segment(places[s[2]], a, b)[0] < CLEAR_CM
        elif v and v.get('proxy') and v.get('moveM') is not None:
            mark_cm = v['moveM'] * 100.0  # (no stage places: the walk-in's own length stands for the move: a carry at ratio 1)
        elif not places:
            l.update(walkIn='unknown', walkInWhy='no stage places', markCm=None, ratio=None)
            continue
        way, why, ratio = walkin_way(l['cm'], mark_cm, blocked, past)
        l.update(walkIn=way, walkInWhy=why, markCm=round(mark_cm, 1) if mark_cm is not None else None,
                 ratio=round(ratio, 2) if ratio not in (None, float('inf')) else ratio and 99.0)


# ---- Every scene ---------------------------------------------------------------------------------------------------------------

def judge_scene(conv, pops, walk, stage, doors, similar_m, margin_m):
    """Every re-stage of the census judged (stage once from where the first way through has each person stand), the facing keys'
    marks, the space."""
    places = {k: v for k, v in (stage or {}).items()}
    yaws = {k: v[3] for k, v in places.items()}
    lines_by_label = {n: v['line'] for n, v in walk['nodes'].items()}
    space = space_of(walk, places)
    pose = [p for p in pops if p['kind'] in ('start', 'key')]
    restages = [p for p in pops if p['kind'] == 'restage']

    def judge_key(k, stand_node):
        r = {'line': k['line'], 'actor': k['actor'], 't': round(k['t'], 3), 'node': k['node'], 'from': [k['before'][0]],
             'cut': pc.near_cut(lines_by_label[k['line']], k['t'])}
        return judge(r, walk, places, yaws, conv, lines_by_label, space, doors, pose, similar_m, margin_m, stand_node=stand_node, key=k)

    walked, marks = stand_pass(walk, judge_key)
    # The census's re-stages (every way in) judged from where the first way through has the person stand.
    verdicts = []
    for r in restages:
        actors = r.get('actors') or [r['actor']]
        v = next((walked[(r['line'], a, round(r['t'], 3))] for a in actors if (r['line'], a, round(r['t'], 3)) in walked), None)
        if v is None:
            v = judge(r, walk, places, yaws, conv, lines_by_label, space, doors, pose, similar_m, margin_m)
        v = dict(v, actor=r['actor'], node=r['node'])
        verdicts.append(v)
    return verdicts, marks, space


def plan_scene(game, name, conv, lines, anims, tick, stage, doors, similar_m, margin_m):
    key = pc.scene_key(name)
    pops, _, _ = pc.predict_conversation(conv, lines, anims, tick, stage=stage)
    walk = walk_scene(conv, lines, anims, tick, stage)
    places = dict(stage or {})
    pose = [p for p in pops if p['kind'] in ('start', 'key')]
    restages = [p for p in pops if p['kind'] == 'restage']
    verdicts, marks, space = judge_scene(conv, pops, walk, stage, doors, similar_m, margin_m)
    facings = [p for p in pops if p['kind'] == 'facing']
    off = off_place_facings(marks, places)
    # What the player sees per re-stage. Before (POSE1): the person keeps its place (the owner, the squad, the circle) and turns to
    # the new node's facing (eased in view or carried out of sight; a camera cheat dropped), or a bystander is put on the new node
    # out of sight or walked there. After: a camera cheat or a shuffle nothing; a real move walked or put there out of sight.
    before_turns = before_moves = after_moves = after_turns = 0
    for v in verdicts:
        f = next((p for p in facings if p['line'] == v['line'] and p['actor'] == v['actor'] and abs(p['t'] - v['t']) < 1e-3), None)
        turned = f is not None and f['deg'] >= KEEP_DEG
        bystander = v['actor'] not in ('owner',) and not v['actor'].startswith('hench')
        if v['kind'] != 'camera' and turned:
            before_turns += 1
        if bystander and (v.get('moveM') or 0.0) > KEEP_M:
            before_moves += 1
        if v['kind'] == 'real':
            after_moves += 1
        if v['kind'] == 'unknown' and turned:
            after_turns += 1
    # The pose pops over 3 m (the census's "as is") tied to a re-stage, by its kind.
    big = [p for p in pose if p['class'] == 'as-is']
    tied = collections.Counter()
    for p in big:
        v = next((v for v in verdicts if v['line'] == p['line'] and v['actor'] == p['actor'] and abs(v['t'] - p['t']) <= TIE_S), None)
        tied[v['kind'] if v else 'none'] += 1
    # Each root lock's re-stage (the walk-in of a dropped one plays on the spot; a real one's is walked by the AI instead).
    for l in walk['locks']:
        v = next((v for v in verdicts if v['line'] == l['line'] and v['actor'] == l['actor'] and abs(v['t'] - l['t']) <= TIE_S), None)
        l['restage'] = v['kind'] if v else 'none'
    walkin_ways(walk, verdicts, places, doors)
    return {
        'id': f'{game}:{key}', 'key': key, 'lines': len(walk['nodes']), 'space': space and {'radiusM': round(space['radius'] / 100.0, 2), 'people': space['people']},
        'restages': len(restages), 'kinds': dict(collections.Counter(v['kind'] for v in verdicts)),
        'why': dict(collections.Counter(v['why'].split(' (')[0] for v in verdicts)),
        'beforeTurns': before_turns, 'beforeMoves': before_moves, 'afterMoves': after_moves, 'afterTurns': after_turns,
        'offPlaceFacings': off['dropped'], 'facingsKept': off['kept'],
        'over3m': len(big), 'over3mTied': dict(tied), 'censusClasses': dict(collections.Counter(p['class'] for p in pose)),
        'locks': walk['locks'], 'verdicts': verdicts,
    }


def summarise(rows):
    out = []
    n = sum(r['restages'] for r in rows)
    kinds = collections.Counter()
    why = collections.Counter()
    for r in rows:
        kinds.update(r['kinds'])
        why.update(r['why'])
    out.append(f'scenes {len(rows)} (shown in the world); re-stages onto another stage node {n} in '
               f'{sum(1 for r in rows if r["restages"])} scenes')
    for k in ('camera', 'shuffle', 'real', 'unknown'):
        sc = sum(1 for r in rows if r['kinds'].get(k))
        out.append(f'  {k:<8} {kinds[k]:6d} in {sc:4d} scenes' + {
            'camera': ': the director\'s camera cheats (POSE1 drops them)', 'shuffle': ': dropped (the person keeps its place and facing)',
            'real': ': kept (walked with the game\'s AI or put there out of the player\'s sight)', 'unknown': ': no places to judge'}[k])
    out.append('  why: ' + ', '.join(f'{w} {c}' for w, c in why.most_common()))
    dropped = kinds['camera'] + kinds['shuffle']
    out.append(f'  dropped {dropped} ({100.0 * dropped / max(1, n):.0f}%), kept {kinds["real"]} ({100.0 * kinds["real"] / max(1, n):.0f}%), '
               f'unknown {kinds["unknown"]}')
    bt = sum(r['beforeTurns'] for r in rows)
    bm = sum(r['beforeMoves'] for r in rows)
    am = sum(r['afterMoves'] for r in rows)
    at = sum(r['afterTurns'] for r in rows)
    out.append(f'what shows: before (POSE1) {bt} re-stage turns of 10 deg or more (eased in view or carried out of sight) and {bm} '
               f'bystander moves (out of sight or walked) in {sum(1 for r in rows if r["beforeTurns"] or r["beforeMoves"])} scenes; '
               f'after (stage once) {am} real moves (walked or out of sight) in {sum(1 for r in rows if r["afterMoves"])} scenes and '
               f'{at} turns of unknown re-stages')
    out.append(f'  facings for a place the person doesn\'t stand at, dropped after a dropped re-stage (first way through): '
               f'{sum(r["offPlaceFacings"] for r in rows)} (other facings of 10 deg or more left to POSE1: {sum(r["facingsKept"] for r in rows)})')
    big = sum(r['over3m'] for r in rows)
    tied = collections.Counter()
    for r in rows:
        tied.update(r['over3mTied'])
    out.append(f'pose pops over 3 m (the census\'s "as is"): {big} in {sum(1 for r in rows if r["over3m"])} scenes; with a re-stage of the '
               f'same person within {TIE_S} s: ' + ', '.join(f'{k} {v}' for k, v in tied.most_common()))
    out.append(f'  after stage once (the census\'s classes): those with a camera or shuffle re-stage played on the spot by the root lock, '
               f'those with a real one walked; left as the census draws them: {tied["none"] + tied["unknown"]} in '
               f'{sum(1 for r in rows if r["over3mTied"].get("none", 0) + r["over3mTied"].get("unknown", 0))} scenes')
    locks = [l for r in rows for l in r['locks']]
    stepping = [l for l in locks if l['stepping'] >= 0.1]
    held = sorted(l['stepping'] for l in stepping)
    q = (lambda f: held[min(len(held) - 1, int(f * len(held)))]) if held else (lambda f: 0.0)
    out.append(f'the root lock (first way through): {len(locks)} locks in {sum(1 for r in rows if r["locks"])} scenes; the legs walking on '
               f'the spot under it (the animation\'s pelvis moving {STEP_CMS:.0f} cm/s or more, 0.1 s or longer) {len(stepping)} times in '
               f'{sum(1 for r in rows if any(l["stepping"] >= 0.1 for l in r["locks"]))} scenes, {sum(held):.0f} s in all; each '
               f'median {q(0.5):.2f} s, 90% {q(0.9):.2f} s, longest {held[-1] if held else 0:.2f} s; over 1 s: {sum(1 for h in held if h > 1.0)}, '
               f'over 2 s: {sum(1 for h in held if h > 2.0)}; the walk played on the spot median '
               f'{sorted(l["walk"] for l in stepping)[len(stepping) // 2] if stepping else 0:.0f} cm')
    walking = [l for l in locks if l['walking'] >= 0.1]
    wh = sorted(l['walking'] for l in walking)
    out.append(f'  at a walk\'s pace ({WALK_CMS:.0f} cm/s or more): {len(walking)} times in '
               f'{sum(1 for r in rows if any(l["walking"] >= 0.1 for l in r["locks"]))} scenes, {sum(wh):.0f} s in all; median '
               f'{wh[len(wh) // 2] if wh else 0:.2f} s, over 1 s {sum(1 for h in wh if h > 1.0)}, over 2 s {sum(1 for h in wh if h > 2.0)}')
    by = collections.defaultdict(lambda: [0, 0.0])
    for l in walking:
        by[l['restage']][0] += 1
        by[l['restage']][1] += l['walking']
    out.append('  ... by the re-stage that came with it: ' + ', '.join(f'{k} {n} ({s:.0f} s)' for k, (n, s) in sorted(by.items())) +
               ' (a real one\'s walk-in is walked by the AI under stage once; the rest stay on the spot)')
    # worldPoseWalkIn hold: the body held still while the walk-in walks (at most HOLD_MAX_S), then blended into its arrival.
    still = sum(min(l['stepping'], HOLD_MAX_S) for l in stepping)
    left = [l['walking'] - min(l['walking'], HOLD_MAX_S) for l in walking]
    out.append(f'  worldPoseWalkIn hold instead: the body held still {still:.0f} s in all (each at most {HOLD_MAX_S:.0f} s), then blended into '
               f'its arrival; walking on the spot left past the cap {sum(left):.0f} s in {sum(1 for x in left if x > 0)} walk-ins (lock: '
               f'{sum(wh):.0f} s in {len(walking)})')
    # worldPoseWalkIn walk (research/110): each walk-in carried to its mark, or stood (played as made when out of sight).
    judged = [l for l in stepping if l.get('walkIn')]
    ways = collections.defaultdict(lambda: [0, 0.0])
    for l in judged:
        k = 'carry' if l['walkIn'] == 'carry' else f'{l["walkIn"]}: {l["walkInWhy"]}'
        ways[k][0] += 1
        ways[k][1] += l['stepping']
    carried = sorted(l['ratio'] for l in judged if l['walkIn'] == 'carry')
    qr = (lambda f: carried[min(len(carried) - 1, int(f * len(carried)))]) if carried else (lambda f: 0.0)
    marked = sorted(l['ratio'] for l in judged if l.get('ratio') is not None)
    out.append(f'worldPoseWalkIn walk: {len(judged)} walk-ins judged; ' + ', '.join(f'{k} {n} ({s:.0f} s)' for k, (n, s) in
               sorted(ways.items(), key=lambda kv: -kv[1][0])) + f'; the legs on the spot 0 s (lock: {sum(held):.0f} s)')
    out.append(f'  carried: the way over the walk median {qr(0.5):.2f} (10% {qr(0.1):.2f}, 90% {qr(0.9):.2f}), the ways '
               f'{sum(l["markCm"] for l in judged if l["walkIn"] == "carry") / 100.0:.0f} m in all; every walk-in with a mark: the ratio '
               + ', '.join(f'{lo}-{hi} {sum(1 for r in marked if lo <= r < hi)}' for lo, hi in ((0, 0.3), (0.3, 0.6), (0.6, 1.0), (1.0, 1.6),
                                                                                                (1.6, 3.0), (3.0, 99.5))))
    return out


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


def load_all(argv):
    game = option(argv, '--game')
    census = option(argv, '--census')
    if game not in ('LE2', 'LE3') or not census:
        sys.exit('--game LE2|LE3 --census <pose census .jsonl> --scans <scan folder> [--doors <dump>]')
    scans = options(argv, '--scans')
    convs, lines, anims, _ = pc.load(census)
    stages = pc.load_stages(scans)
    world = pc.world_keys(game, scans, option(argv, '--doors')) if scans else None
    doors = collections.defaultdict(list)
    if option(argv, '--doors'):
        ledger = _load('scene_ledger', 'scene-ledger.py')
        doors = ledger.load_doors(game, option(argv, '--doors'))
    return game, convs, lines, anims, stages, world, doors


def run(argv):
    game, convs, lines, anims, stages, world, doors = load_all(argv)
    tick = float(option(argv, '--tick', pc.TICK_S))
    similar = float(option(argv, '--similar', SIMILAR_M))
    margin = float(option(argv, '--margin', MARGIN_M))
    folder = option(argv, '--out', os.path.join(ROOT, 'scratch', 'stage-once', game.lower()))
    os.makedirs(folder, exist_ok=True)
    rows = []
    for name, conv in sorted(convs.items()):
        key = pc.scene_key(name)
        if world is not None and world.get(key) is False:
            continue
        rows.append(plan_scene(game, name, conv, lines, anims, tick, stages.get(key), doors.get(map_token(conv.get('package')), []),
                               similar, margin))
    report = [f'{game}: stage once over the continuity census (worldStageOnceSimilarM {similar}, worldStageOnceMarginM {margin}; '
              f'tick {tick * 1000:.0f} ms; {sum(1 for r in rows if r["space"])} scenes with a space from the stage nodes)']
    report += summarise(rows)
    if '--sweep' in argv:
        report.append('the thresholds across every scene (worldStageOnceSimilarM x worldStageOnceMarginM: re-stages dropped / kept):')
        for s in (1.0, 1.5, 2.0, 2.5, 3.0, 4.0):
            cells = []
            for m in (0.5, 1.5, 3.0):
                kinds = collections.Counter()
                for name, conv in sorted(convs.items()):
                    key = pc.scene_key(name)
                    if world is not None and world.get(key) is False:
                        continue
                    r = sweep_scene(conv, lines, anims, tick, stages.get(key), doors.get(map_token(conv.get('package')), []), s, m)
                    kinds.update(r)
                cells.append(f'margin {m}: {kinds["camera"] + kinds["shuffle"]} / {kinds["real"]}')
            report.append(f'  similar {s} m: ' + '; '.join(cells))
    with open(os.path.join(folder, 'plan.jsonl'), 'w', encoding='utf-8', newline='\n') as f:
        for r in rows:
            f.write(json.dumps(r) + '\n')
    with open(os.path.join(folder, 'plan.csv'), 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f)
        w.writerow(('id', 'restages', 'camera', 'shuffle', 'real', 'unknown', 'beforeTurns', 'beforeMoves', 'afterMoves', 'offPlaceFacings',
                    'over3m', 'over3mUntied', 'locks', 'steppingS'))
        for r in rows:
            w.writerow((r['id'], r['restages'], r['kinds'].get('camera', 0), r['kinds'].get('shuffle', 0), r['kinds'].get('real', 0),
                        r['kinds'].get('unknown', 0), r['beforeTurns'], r['beforeMoves'], r['afterMoves'], r['offPlaceFacings'], r['over3m'],
                        r['over3mTied'].get('none', 0) + r['over3mTied'].get('unknown', 0), len(r['locks']),
                        round(sum(l['stepping'] for l in r['locks']), 2)))
    with open(os.path.join(folder, 'report.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(report) + '\n')
    print('\n'.join(report))
    print(f'-> {folder} (plan.jsonl, plan.csv, report.txt: game data, keep it in scratch)')
    return 0


_sweep_cache = {}


def sweep_scene(conv, lines, anims, tick, stage, doors, similar, margin):
    name = conv['name']
    if name not in _sweep_cache:
        pops, _, _ = pc.predict_conversation(conv, lines, anims, tick, stage=stage)
        _sweep_cache[name] = (pops, walk_scene(conv, lines, anims, tick, stage))
    pops, walk = _sweep_cache[name]
    verdicts, _, _ = judge_scene(conv, pops, walk, stage, doors, similar, margin)
    return collections.Counter(v['kind'] for v in verdicts)


def scene(argv):
    game, convs, lines, anims, stages, world, doors = load_all(argv)
    tick = float(option(argv, '--tick', pc.TICK_S))
    skip = {option(argv, o) for o in ('--game', '--census', '--doors', '--tick', '--similar', '--margin')} | set(options(argv, '--scans'))
    want = [a for a in argv[1:] if not a.startswith('--') and a not in skip]
    if not want:
        sys.exit('scene --game LE2 --census <.jsonl> --scans <...> <scene key>')
    for name, conv in sorted(convs.items()):
        if pc.scene_key(name) != want[0].lower():
            continue
        key = pc.scene_key(name)
        r = plan_scene(game, name, conv, lines, anims, tick, stages.get(key), doors.get(map_token(conv.get('package')), []),
                       float(option(argv, '--similar', SIMILAR_M)), float(option(argv, '--margin', MARGIN_M)))
        print(f'{name}: {r["lines"]} lines; the space {r["space"]}; re-stages {r["restages"]}: {r["kinds"]}')
        for v in sorted(r['verdicts'], key=lambda v: (v['line'][0], int(v['line'][1:]), v['t'])):
            print(f'  {v["line"]:>4} {v["t"]:6.2f} s {v["actor"]:<22} onto {v["node"]:<10} {v["kind"]:<8} {v["why"]}'
                  + (f'; its walk-in {v["walkInCm"]:.0f} cm' if v.get('walkInCm') else ''))
        for l in r['locks']:
            print(f'  root lock {l["line"]:>4} {l["t"]:6.2f} s {l["actor"]:<22} {l["cm"]:.0f} cm: held {l["held"]:.2f} s, the legs walking on '
                  f'the spot {l["stepping"]:.2f} s ({l["walk"]:.0f} cm, {l["stepCms"]:.0f} cm/s){"" if l["released"] else ", still held at the line end"}')
        print(f'  shows before: {r["beforeTurns"]} re-stage turns, {r["beforeMoves"]} bystander moves; after: {r["afterMoves"]} real moves; '
              f'facings for another place dropped {r["offPlaceFacings"]}; pose pops over 3 m {r["over3m"]} ({r["over3mTied"]})')
    return 0


def main(argv):
    if len(argv) < 2 or argv[1] not in ('run', 'scene'):
        sys.exit(__doc__)
    return {'run': run, 'scene': scene}[argv[1]](argv[1:])


if __name__ == '__main__':
    sys.exit(main(sys.argv))

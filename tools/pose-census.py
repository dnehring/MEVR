# SPDX-License-Identifier: MIT
"""The continuity census (research/103, lane CENSUS1, 2026-11-29): where the people of ME2's and ME3's first-person conversations
jump, predicted from the installed game files alone, and how far the prediction can be trusted. Lane POSE1's continuity layer
(research/le2-conversations-in-world.md section 21) absorbs these jumps in the game; the census says, for every scene and line,
what it has to absorb, so motion lanes can tune and rank their work without holding the game.

    python -I tools/pose-census.py run --game LE2|LE3 --census <pose census .jsonl> [--out <folder>] [--tick S] [--top N]
                                       [--scans <scan folder or .jsonl ...>] [--doors <class dump>]
    python -I tools/pose-census.py scene --census <.jsonl> <scene key> [--tick S]
    python -I tools/pose-census.py calibrate --census <.jsonl> [--logs <LE?MEVR.log ...>] [--trails <dir>] [--tick S]

The census (the facts) is `conversation-scan <BioGame> <out.jsonl> --pose-census --game LE2|LE3` (tools/conversation-scan,
PoseCensus.cs): each conversation's graph, each line matinee's gesture, facing and camera tracks, and the pelvis curve of every
animation a line names. Everything it and this tool write is game data: keep it in scratch/pose-census (never committed).

The model (calibrated in research/103 against lane POSE1's measured jumps, everything off):
  - A person's body (their mesh's pelvis in component space, the space engine/ScenePose samples) at a line's time t is the
    gesture track's pose layer (the starting pose from its m_fStartPoseOffset, looping; a key's new pose after its transition
    animation) with the latest gesture over it (from its start offset at its rate until its end offset, or the next key with
    bPlayUntilNext; blended in over fStartBlendDuration and out over fEndBlendDuration; full body).
  - A line's start pop: the body at the new line's first tick (its animations advanced one tick) against the body at the end of
    the line before it (the person's last line with a gesture track on the way there; a line can follow several, so a pop has a
    best and a worst path). In a line: two ticks' bodies further apart than a body moves (cw::MotionLimits: 8 cm, 3 m/s).
  - A facing pop: a BioEvtSysTrackSetFacing key that applies an orientation: on the same stage node, the change of fOrientation
    (degrees); onto another node, a re-stage (the place withheld in the world; its turn is the nodes' own, not in these facts).
Each pop is sorted by what lane POSE1's layer does with it (its defaults): under 8 cm no jump; 8-30 cm blended (worldPoseBlendS
0.4 s, stretched to worldPoseGlideMS 2.5 m/s); 30 cm-3 m the root lock (worldPoseRootLockM: the body held where it stood, the
walk-in played in place); over 3 m drawn as the game draws it (no blend: a visible teleport); a facing under worldTurnKeepDeg
10 kept as drawn, else eased at 60 deg/s or carried out out of the player's sight.
Tests: tests/PoseCensusTests.py (ctest mevr-pose-census).
"""
import collections
import csv
import glob
import importlib.util
import json
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


# The layer's defaults (game/SequelContinuity.inc, core/ik/Inertial): the census sorts each pop by them.
TICK_S = 1.0 / 30.0          # the calibration runs' tick (the fake headset at about 30 fps); --tick for another
JUMP_CM = 8.0                # cw::MotionLimits: a bone past max(8 cm, 3 m/s x the tick) in one tick is a jump
JUMP_SPEED_CMS = 300.0
TURN_DEG = 15.0              # ... a yaw past max(15 deg, 240 deg/s x the tick)
TURN_SPEED_DEGS = 240.0
ROOT_LOCK_CM = 30.0          # worldPoseRootLockM
GLIDE_CMS = 250.0            # worldPoseGlideMS
MAX_GAP_CM = 300.0           # ik::inertial::Settings::maxGapUnits: drawn as is
KEEP_DEG = 10.0              # worldTurnKeepDeg
BLEND_S, MAX_BLEND_S = 0.4, 2.0
CLASSES = ('blend', 'root-lock', 'as-is')
FACING_CLASSES = ('kept', 'eased', 'jump')


def jump_limit_cm(tick):
    return max(JUMP_CM, JUMP_SPEED_CMS * tick)


def turn_limit_deg(tick):
    return max(TURN_DEG, TURN_SPEED_DEGS * tick)


def pose_class(cm, tick=TICK_S):
    """What the continuity layer does with a pose pop of `cm` (None: not a jump)."""
    if cm is None or cm <= jump_limit_cm(tick):
        return None
    if cm > MAX_GAP_CM:
        return 'as-is'
    if cm > ROOT_LOCK_CM:
        return 'root-lock'
    return 'blend'


def blend_seconds(cm):
    """The blend time the layer chooses for a gap of `cm` (ik::inertial::Advance: 1.74 x gap / glide, within 0.4 and 2 s)."""
    return min(MAX_BLEND_S, max(BLEND_S, 1.74 * cm / GLIDE_CMS))


def facing_class(deg, tick=TICK_S):
    if deg is None:
        return None
    if deg < KEEP_DEG:
        return 'kept'
    if deg <= turn_limit_deg(tick):
        return 'eased'
    return 'jump'


def wrap(deg):
    return (deg + 180.0) % 360.0 - 180.0


def dist(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def norm(name):
    return (name or '').lower()


def scene_key(conversation):
    """cw::ConversationKey (tools/conversation-presence.py's key): after the last dot, lower case, without one _dlg or _d."""
    k = conversation[conversation.rfind('.') + 1:].lower()
    for suffix in ('_dlg', '_d'):
        if len(k) > len(suffix) and k.endswith(suffix):
            return k[:-len(suffix)]
    return k


# ---- Animations ---------------------------------------------------------------------------------------------------------------

class Anim:
    """An animation's pelvis curve (component space, units) and heading (degrees), from the census's `anim` record."""

    def __init__(self, r):
        self.key = (norm(r['set']), norm(r['seq']))
        self.length = max(float(r.get('length') or 0.0), 0.0)
        frames = max(1, int(r.get('frames') or 1))
        step = max(1, int(r.get('step') or 1))
        fps = float(r.get('fps') or 30.0) or 30.0
        idx = list(range(0, frames, step))
        if idx[-1] != frames - 1:
            idx.append(frames - 1)
        self.times = [i / fps for i in idx]
        p = r.get('pelvis') or []
        self.pelvis = [tuple(p[3 * j:3 * j + 3]) for j in range(len(p) // 3)]
        self.heading = list(r.get('heading') or [0.0] * len(self.pelvis))
        n = min(len(self.times), len(self.pelvis))
        self.times, self.pelvis, self.heading = self.times[:n], self.pelvis[:n], self.heading[:n]

    def _at(self, values, t, loop, angle=False):
        if not values:
            return None
        if len(values) == 1 or self.length <= 0.0:
            return values[0]
        if loop:
            t = t % self.length
        t = min(max(t, 0.0), self.times[-1])
        lo, hi = 0, len(self.times) - 1
        while hi - lo > 1:
            mid = (lo + hi) // 2
            if self.times[mid] <= t:
                lo = mid
            else:
                hi = mid
        span = self.times[hi] - self.times[lo]
        f = 0.0 if span <= 0 else (t - self.times[lo]) / span
        a, b = values[lo], values[hi]
        if angle:
            return a + wrap(b - a) * f
        return tuple(x + (y - x) * f for x, y in zip(a, b))

    def pelvis_at(self, t, loop=False):
        return self._at(self.pelvis, t, loop)

    def heading_at(self, t, loop=False):
        return self._at(self.heading, t, loop, angle=True)


def lerp(a, b, w):
    return tuple(x + (y - x) * w for x, y in zip(a, b))


# ---- One gesture track's body ---------------------------------------------------------------------------------------------------

def _keys(track):
    keys = []
    for i, k in enumerate(track.get('keys') or []):
        t = k.get('t')
        keys.append(dict(k, t=float(t if t is not None else 0.0), index=k.get('index', i), _orig=k.get('_orig', k)))
    keys.sort(key=lambda k: (k['t'], k['index']))
    return keys


def pose_layer(layer, t, anims):
    """The pose layer's pelvis at line time t: (set, anim, since, transition) where the transition, if any, is (from, anim, rate)."""
    pset, pname, since, trans = layer
    if trans is not None:
        t0, tr, rate = trans
        rate = rate if rate > 0 else 1.0
        if t - t0 < tr.length / rate:
            return tr.pelvis_at((t - t0) * rate)
        since = t0 + tr.length / rate
    anim = anims.get((pset, pname))
    return anim.pelvis_at(t - since, loop=True) if anim is not None else None


def gesture_span(key, anim, keys):
    """[start, end) of a gesture key's play (line time), or None without its animation."""
    if anim is None:
        return None
    rate = key.get('rate') or 1.0
    rate = rate if rate > 0 else 1.0
    play = max(0.0, anim.length - (key.get('startOffset') or 0.0) - (key.get('endOffset') or 0.0)) / rate
    end = key['t'] + play
    if key.get('untilNext'):
        later = [k['t'] for k in keys if k['t'] > key['t'] + 1e-6]
        end = later[0] if later else float('inf')
    if key.get('cutAt') is not None:
        end = min(end, key['cutAt'])
    return key['t'], end


def active_gesture(keys, t, anims):
    """The latest gesture key whose play covers line time t: (key, anim, its local time, weight, span), or None."""
    found = None
    for k in keys:
        if k['t'] > t + 1e-9 or not k.get('gesture'):
            continue
        anim = anims.get((norm(k.get('gestureSet')), norm(k['gesture'])))
        span = gesture_span(k, anim, keys)
        if span is None or not (span[0] - 1e-9 <= t < span[1]):
            continue
        rate = k.get('rate') or 1.0
        local = (k.get('startOffset') or 0.0) + (t - k['t']) * (rate if rate > 0 else 1.0)
        w = float(k.get('weight') if k.get('weight') is not None else 1.0)
        bi, bo = k.get('blendIn') or 0.0, k.get('blendOut') or 0.0
        if bi > 0:
            w *= min(1.0, (t - k['t']) / bi)
        if bo > 0 and span[1] != float('inf') and t > span[1] - bo:
            w *= max(0.0, (span[1] - t) / bo)
        found = (k, anim, local, max(0.0, min(1.0, w)), span)
    return found


def body_at(track, t, anims, base_only=False):
    """The pelvis (component space) the track draws at line time t, or None when an animation it needs is not in the census.
    The pose layer: the starting pose from its offset (looping), then each key's pose after its transition, blended from the one
    before over the key's max(fStartBlendDuration, fTransBlendTime) (bSnapToPose: at once); over it the latest gesture."""
    keys = _keys(track)
    layer = (norm(track.get('startSet')), norm(track.get('startPose')), -(track.get('startOffset') or 0.0), None)
    change = None
    for k in keys:
        if k['t'] > t + 1e-9:
            break
        if k.get('pose'):
            pset = norm(k.get('poseSet'))
            trans = anims.get((norm(k.get('transSet')) or pset, norm(k.get('trans')))) if k.get('trans') else None
            new = (pset, norm(k['pose']), k['t'], (k['t'], trans, k.get('rate') or 1.0) if trans is not None else None)
            blend = 0.0 if k.get('snap') else max(k.get('blendIn') or 0.0, k.get('transBlend') or 0.0)
            change = (k['t'], blend, layer)
            layer = new
    base = pose_layer(layer, t, anims)
    if base is None:
        return None
    if change is not None and change[1] > 0 and t - change[0] < change[1]:
        before = pose_layer(change[2], t, anims)
        if before is not None:
            base = lerp(before, base, (t - change[0]) / change[1])
    if base_only:
        return base
    g = active_gesture(keys, t, anims)
    if g is None or g[3] <= 0.0:
        return base
    k, anim, local, w, _ = g
    at = anim.pelvis_at(local, loop=not k.get('oneShot') and anim.length > 0 and local > anim.length)
    if mirrored(k, anim, track, anims):
        at = (at[0], -at[1], at[2])
    return lerp(base, at, w)


MIRROR_CM = 20.0


def mirrored(key, anim, track, anims):
    """Whether a gesture plays mirrored onto its pose (research/103 "Mirrored gestures" [verify]: a desk's WI_DeskIdle_B pose has its
    root at y +82 cm and the set's own WI_DeskTwitch01 at y -82; the flat game shows no 1.6 m flip, so the gesture is taken as
    mirrored to the pose it plays on): its first frame's pelvis, y flipped, at least MIRROR_CM nearer the pose's than as it is."""
    if key.get('carried'):
        return bool(key.get('mirrored'))
    orig = key.get('_orig', key)
    if '_mirror' not in orig:
        base = body_at(track, key['t'], anims, base_only=True)
        start = anim.pelvis_at(key.get('startOffset') or 0.0)
        orig['_mirror'] = bool(base and start and abs(start[1]) >= MIRROR_CM / 2
                               and dist(base, (start[0], -start[1], start[2])) + MIRROR_CM < dist(base, start))
    return orig['_mirror']


def carried_key(carry, cut_at=None):
    """A gesture still playing as a line ends goes on in the next line until it ends or the new line's first key (research/103:
    Jacob's 7.8 s walk-in on Lazarus crossed a line with no key and no pop; his cover twitch did not outlast the next line's pose
    change): as a key at the new line's start."""
    gset, gname, local, rate, end_offset, weight, blend_out, one_shot, until_next, mirror = carry
    return {'t': 0.0, 'index': -1, 'gestureSet': gset, 'gesture': gname, 'startOffset': local, 'endOffset': end_offset, 'rate': rate,
            'weight': weight, 'blendIn': 0.0, 'blendOut': blend_out, 'oneShot': one_shot, 'untilNext': until_next, 'carried': True,
            'cutAt': cut_at, 'mirrored': mirror}


def with_carry(track, carry):
    if carry is None:
        return track
    keys = [dict(k, index=i, _orig=k.get('_orig', k)) for i, k in enumerate(track.get('keys') or [])]
    first = min((float(k.get('t') or 0.0) for k in keys), default=None)
    return dict(track, keys=[carried_key(carry, first)] + keys)


def carry_out(track, t, anims):
    """The gesture still playing at line time t, as the next line will see it, or None."""
    g = active_gesture(_keys(track), t - 1e-6, anims)
    if g is None:
        return None
    k, anim, local, w, span = g
    if w <= 0.0:
        return None
    local = (k.get('startOffset') or 0.0) + (t - k['t']) * ((k.get('rate') or 1.0) if (k.get('rate') or 1.0) > 0 else 1.0)
    return (norm(k.get('gestureSet')), norm(k['gesture']), round(local, 3), k.get('rate') or 1.0, k.get('endOffset') or 0.0,
            float(k.get('weight') if k.get('weight') is not None else 1.0), k.get('blendOut') or 0.0, bool(k.get('oneShot')),
            bool(k.get('untilNext')), mirrored(k, anim, track, anims))


def track_needs(track):
    out = []
    if track.get('startSet') and track.get('startPose'):
        out.append((norm(track['startSet']), norm(track['startPose'])))
    for k in track.get('keys') or []:
        for s, a in (('poseSet', 'pose'), ('gestureSet', 'gesture')):
            if k.get(s) and k.get(a):
                out.append((norm(k[s]), norm(k[a])))
        if k.get('trans'):
            out.append((norm(k.get('transSet') or k.get('poseSet')), norm(k['trans'])))
    return out


def simulate(track, length, anims, tick):
    """The body each tick of a line: [(t, pelvis or None)] from the first tick (t = tick) to the line's end."""
    out = []
    n = max(1, int(math.ceil(max(length, tick) / tick)))
    for i in range(1, n + 1):
        t = min(i * tick, max(length, tick))
        out.append((t, body_at(track, t, anims)))
    return out


def r1(p):
    return None if p is None else tuple(round(x, 1) for x in p)


def jump_runs(sim, limit, tick):
    """A line's jumps inside it: each run of consecutive ticks that move the body past `limit` is one event (a short authored blend
    across a gap is several such ticks, one pop for the layer): its first tick, its last, how many, the largest tick's move and the
    body's whole move across the run (cm)."""
    events, run = [], None
    for i in range(1, len(sim)):
        (t0, a), (t1, b) = sim[i - 1], sim[i]
        moved = dist(a, b) if a is not None and b is not None else 0.0
        if moved > limit:
            if run is None:
                run = {'t': round(t1, 3), 'from': a, 'ticks': 0, 'tickCm': 0.0}
            run['ticks'] += 1
            run['tickCm'] = max(run['tickCm'], moved)
            run['tEnd'], run['to'] = round(t1, 3), b
        elif run is not None:
            events.append(run)
            run = None
    if run is not None:
        events.append(run)
    for ev in events:
        ev['cm'] = round(dist(ev.pop('from'), ev.pop('to')), 1)
        ev['tickCm'] = round(ev['tickCm'], 1)
    return events


def run_line(track, length, anims, tick, state):
    """One actor's line from an incoming state (pelvis at the end of the line before, the pose layer's, the gesture carried):
    (the first tick's body, the ticks [(t, pelvis)], the outgoing state)."""
    carry = state[2] if state else None
    keys = _keys(track)
    if carry is not None and any(k['t'] <= tick + 1e-9 for k in keys):
        carry = None  # the new line's own key at its start replaces it
    tr = with_carry(track, carry)
    sim = simulate(tr, length, anims, tick)
    end_t = max(length, tick)
    end = body_at(tr, end_t, anims)
    base = body_at(tr, end_t, anims, base_only=True)
    out = (r1(end), r1(base), carry_out(tr, end_t, anims)) if end is not None else None
    return (sim[0][1] if sim else None), sim, out


def pass_through(state, length, anims):
    """An actor with no gesture track in a line: its pose goes on, and a gesture it carries plays on for the line's length."""
    if state is None or state[2] is None:
        return state
    end, base, carry = state
    gset, gname, local, rate, end_offset, weight, blend_out, one_shot, until_next, mirror = carry
    anim = anims.get((gset, gname))
    local2 = local + length * (rate if rate > 0 else 1.0)
    if anim is None or (not until_next and local2 >= anim.length - end_offset):
        return (base, base, None)
    g = anim.pelvis_at(local2, loop=not one_shot and anim.length > 0 and local2 > anim.length)
    if g is not None and mirror:
        g = (g[0], -g[1], g[2])
    return (r1(lerp(base, g, weight)) if base and g else end, base, (gset, gname, round(local2, 3), rate, end_offset, weight, blend_out,
                                                                      one_shot, until_next, mirror))


# ---- The census ---------------------------------------------------------------------------------------------------------------

def load(path):
    convs, lines, anims, summary = {}, {}, {}, None
    with open(path, encoding='utf-8') as f:
        for text in f:
            if not text.strip():
                continue
            r = json.loads(text)
            kind = r.get('kind')
            if kind == 'conversation':
                convs.setdefault(r['name'], r)
            elif kind == 'line':
                lines.setdefault((r['conversation'], r['node']), r)
            elif kind == 'anim':
                a = Anim(r)
                anims.setdefault(a.key, a)
            elif kind == 'summary':
                summary = r
    return convs, lines, anims, summary


def graph(conv, lines):
    """The conversation's lines that have a matinee, with their successors through the lines that have none (an auto-continue
    reply, an entry without a matinee): {id: {'label', 'line', 'next': set(ids)}}, ids 'E<n>' and 'R<n>'; and the starting ids."""
    entries = conv.get('entries') or []
    replies = conv.get('replies') or []
    nodes = {}
    for i, e in enumerate(entries):
        nodes[f'E{i}'] = {'label': f'E{i}', 'line': lines.get((conv['name'], e.get('exportId'))),
                          'raw': [f'R{r}' for r in e.get('replies') or [] if 0 <= r < len(replies)]}
    for i, r in enumerate(replies):
        nodes[f'R{i}'] = {'label': f'R{i}', 'line': lines.get((conv['name'], r.get('exportId'))),
                          'raw': [f'E{e}' for e in r.get('entries') or [] if 0 <= e < len(entries)]}

    def through(start):
        seen, out, todo = {start}, set(), list(nodes[start]['raw'])
        while todo:
            n = todo.pop()
            if n in seen:
                continue
            seen.add(n)
            if nodes[n]['line'] is not None:
                out.add(n)
            else:
                todo.extend(nodes[n]['raw'])
        return out

    for n in nodes:
        nodes[n]['next'] = through(n)
    starts = set()
    for s in conv.get('starting') or []:
        if 0 <= s < len(entries):
            sid = f'E{s}'
            starts.update([sid] if nodes[sid]['line'] is not None else through(sid))
    return {k: v for k, v in nodes.items() if v['line'] is not None}, starts


def actor_tracks(line):
    tracks = {}
    for g in line.get('gestures') or []:
        if g.get('disabled') or not g.get('actor'):
            continue
        tracks.setdefault(norm(g['actor']), g)
    return tracks


def facing_tracks(line):
    tracks = {}
    for f in line.get('facings') or []:
        if f.get('disabled') or not f.get('actor'):
            continue
        keys = sorted(f.get('keys') or [], key=lambda k: float(k.get('t') or 0.0))
        tracks.setdefault(norm(f['actor']), keys)
    return tracks


def is_shepard(actor):
    return actor in ('player', 'pc', 'shepard') or actor.startswith('pc_') or actor.startswith('hmm_pc') or actor.startswith('hmf_pc')


def near_cut(line, t, window=0.1):
    cuts = [float(c) for c in line.get('cuts') or []] + [float(c['t']) for c in line.get('cameras') or [] if not c.get('disabled')]
    return any(abs(c - t) <= window for c in cuts)


def predict_conversation(conv, lines, anims, tick=TICK_S, max_states=6, stage=None, path=None):
    """Every predicted pop of one conversation: [{line, actor, kind, t, cm|deg, best, class, cut, paths}], its lines, its starts.
    `stage`: {node: (x, y, z, yaw)} of the conversation's stage (the plain scan's start record; without it a re-stage onto another
    node has no turn and no distance). `path`: the lines a play showed, in order (only those, each following the one before)."""
    nodes, starts = graph(conv, lines)
    preds = collections.defaultdict(set)
    if path:
        path = [n for n in path if n in nodes]
        nodes = {n: nodes[n] for n in dict.fromkeys(path)}
        starts = {path[0]} if path else set()
        for a, b in zip(path, path[1:]):
            preds[b].add(a)
    else:
        for n, v in nodes.items():
            for m in v['next']:
                preds[m].add(n)
    yaws = {k: v[3] for k, v in (stage or {}).items() if v[3] is not None}
    nodes_at = {k: v[:3] for k, v in (stage or {}).items()}
    # Per line: each actor's gesture track and facing keys.
    facts = {}
    pops = []
    for n, v in nodes.items():
        line = v['line']
        tracks = {a: t for a, t in actor_tracks(line).items() if not is_shepard(a)}
        facings = {a: k for a, k in facing_tracks(line).items() if not is_shepard(a)}
        facts[n] = {'tracks': tracks, 'facings': facings, 'length': float(line.get('length') or 0.0)}
    # Each actor's state as each line begins (the body at the end of the line before, its pose layer's, the gesture it carries),
    # over every way into the line (a fixpoint over the graph, its loops included; at most max_states ways kept).
    incoming = collections.defaultdict(dict)   # line -> actor -> set of states
    incoming_face = collections.defaultdict(dict)
    actors = sorted({a for f in facts.values() for a in list(f['tracks']) + list(f['facings'])})
    runs = {}                                  # (line, actor, state) -> run_line's answer

    def run(n, actor, state):
        key = (n, actor, state)
        if key not in runs:
            runs[key] = run_line(facts[n]['tracks'][actor], facts[n]['length'], anims, tick, state)
        return runs[key]

    def out_body(n, actor):
        came = incoming[n].get(actor, set())
        if actor not in facts[n]['tracks']:
            return {pass_through(s, facts[n]['length'], anims) for s in came}
        outs = set()
        for s in (came or {None}):
            o = run(n, actor, s)[2]
            if o is not None:
                outs.add(o)
        return outs

    def out_face(n, actor):
        keys = facts[n]['facings'].get(actor, [])
        states = set(incoming_face[n].get(actor, set()))
        if not keys:
            return states
        states = states or {None}
        for k in keys:
            states = {face_step(s, k, yaws)[0] for s in states}
        return {s for s in states if s is not None}

    for _ in range(len(nodes) + 2):     # a fixpoint over the graph (its loops included)
        changed = False
        for n in nodes:
            for actor in actors:
                body, face = set(), set()
                for p in preds[n]:
                    body |= out_body(p, actor)
                    face |= out_face(p, actor)
                body = set(sorted((b for b in body if b is not None), key=repr)[:max_states])
                face = set(sorted(face, key=repr)[:max_states])
                if body != incoming[n].get(actor, set()):
                    incoming[n][actor] = body
                    changed = True
                if face != incoming_face[n].get(actor, set()):
                    incoming_face[n][actor] = face
                    changed = True
        if not changed:
            break
    limit = jump_limit_cm(tick)
    for n in nodes:
        line = nodes[n]['line']
        for actor in facts[n]['tracks']:
            came = incoming[n].get(actor, set())
            starts_at, inside = [], {}
            for s in (came or {None}):
                first, sim, _ = run(n, actor, s)
                if s is not None and s[0] is not None and first is not None:
                    starts_at.append(dist(first, s[0]))
                for ev in jump_runs(sim, limit, tick):
                    k = round(ev['t'], 2)
                    if k not in inside or ev['tickCm'] > inside[k]['tickCm']:
                        inside[k] = ev
            if starts_at:
                worst, best = max(starts_at), min(starts_at)
                if worst > limit:
                    pops.append({'line': n, 'actor': actor, 'kind': 'start', 't': 0.0, 'cm': round(worst, 1), 'best': round(best, 1),
                                 'tickCm': round(worst, 1), 'class': pose_class(worst, tick), 'cut': near_cut(line, 0.0, 0.1 + tick),
                                 'paths': len(starts_at)})
            for _, ev in sorted(inside.items()):
                cls = pose_class(ev['tickCm'], tick)  # what the layer does is decided pose by pose
                pops.append({'line': n, 'actor': actor, 'kind': 'key', 't': ev['t'], 'tEnd': ev['tEnd'], 'ticks': ev['ticks'],
                             'cm': ev['cm'], 'best': ev['cm'], 'tickCm': ev['tickCm'], 'class': cls,
                             'cut': near_cut(line, ev['t'], 0.1 + tick), 'paths': 1})
        for actor, keys in facts[n]['facings'].items():
            states = set(incoming_face[n].get(actor, set())) or {None}
            for k in keys:
                t = float(k.get('t') or 0.0)
                steps = [face_step(s, k, yaws) for s in states]
                degs = sorted(d for _, d, _, _ in steps if d is not None)
                moved = sorted({f for _, _, r, f in steps if r and f})
                if degs and degs[-1] >= 1.0 and not (n in starts and t <= 0.1 and all(s is None for s in states)):
                    pops.append({'line': n, 'actor': actor, 'kind': 'facing', 't': round(t, 3), 'deg': round(degs[-1], 1),
                                 'best': round(degs[0], 1), 'class': facing_class(degs[-1], tick), 'cut': near_cut(line, t),
                                 'paths': len(degs), 'assumed': any(s is None for s in states)})
                if moved:
                    pops.append({'line': n, 'actor': actor, 'kind': 'restage', 't': round(t, 3), 'node': norm(k.get('node')), 'from': moved,
                                 'cut': near_cut(line, t), 'paths': len(moved),
                                 'm': place_distance(nodes_at, moved, norm(k.get('node')))})
                states = {s for s, _, _, _ in steps}
    return merge_squad(pops), nodes, starts


def merge_squad(pops):
    """A line that acts on every squadmate (hench_garrus, hench_tali, ... one track each: whoever the player brought) is one person's
    pop in any play: the squadmates' identical pops become one, actor 'hench_*' (research/103)."""
    out, seen = [], {}
    for p in pops:
        if not p['actor'].startswith('hench_'):
            out.append(p)
            continue
        key = (p['line'], p['kind'], p['t'], p.get('cm'), p.get('deg'), p.get('node'))
        if key in seen:
            seen[key]['squad'] = seen[key].get('squad', 1) + 1
            if seen[key]['squad'] == 2:
                seen[key]['actors'] = [seen[key]['actor']]
                seen[key]['actor'] = 'hench_*'
            seen[key]['actors'].append(p['actor'])
            continue
        seen[key] = p
        out.append(p)
    return out


def face_step(state, key, yaws):
    """One facing key from a state (node, fOrientation, the world yaw or None; None: no key yet): (the new state, the turn it sets
    at once in degrees or None, whether it puts the person on another node, the node it leaves). The facing a key sets is its node's
    heading plus fOrientation (research/103: Jacob's 50, 40 and 23 degrees on the catwalk's Node1, Miranda's 25 and 45 at the
    shuttle bay; Jacob's 31 from the squad's place onto Node3); a person's first key turns them by its fOrientation from their node's
    own heading (Miranda's 25, the stage having put her on Node4 as she was); bApplyOrientation false moves them, not their facing."""
    node, ori = norm(key.get('node')), float(key.get('ori') or 0.0)
    ny = (yaws or {}).get(node)
    if not key.get('apply'):
        if state is None:
            return (node, None, None), None, False, None
        yaw = state[2]
        keep = wrap(yaw - ny) if yaw is not None and ny is not None else (state[1] if node == state[0] else None)
        return (node or state[0], keep, yaw), None, bool(node) and node != state[0], state[0]
    yaw = wrap(ny + ori) if ny is not None else None
    if state is None:
        return (node, ori, yaw), abs(wrap(ori)), False, None
    if node == state[0] and state[1] is not None:
        return (node, ori, yaw), abs(wrap(ori - state[1])), False, None
    turn = abs(wrap(yaw - state[2])) if yaw is not None and state[2] is not None else None
    return (node, ori, yaw), turn, bool(node) and node != state[0], state[0]


def place_distance(nodes_at, froms, to):
    """How far a re-stage asks a person to go (metres, the stage's nodes in the world), or None without the stage's places."""
    if not nodes_at or to not in nodes_at:
        return None
    ds = [dist(nodes_at[to][:2], nodes_at[f][:2]) / 100.0 for f in froms if f in nodes_at]
    return round(max(ds), 2) if ds else None


# ---- The summary, the play-next list ------------------------------------------------------------------------------------------

WEIGHT = {'as-is': 5, 'root-lock': 3, 'blend': 1, 'jump': 2, 'eased': 1}


def scene_score(pops):
    """How much the player would see with the layer off, weighted by what the layer can do: a gap it draws as is (5), a root
    lock's walk played in place (3), a blend (1), a facing at once past the measure (2) or eased (1)."""
    return sum(WEIGHT.get(p.get('class'), 0) for p in pops if p['kind'] in ('start', 'key', 'facing'))


def summarise(game, convs, lines, anims, tick, world=None, stages=None):
    rows = []
    for name, conv in sorted(convs.items()):
        key = scene_key(name)
        pops, nodes, starts = predict_conversation(conv, lines, anims, tick, stage=(stages or {}).get(key))
        pose = [p for p in pops if p['kind'] in ('start', 'key')]
        facing = [p for p in pops if p['kind'] == 'facing']
        rows.append({
            'id': f'{game}:{key}', 'key': key, 'conversation': name, 'package': conv.get('package'), 'lines': len(nodes),
            'world': None if world is None else world.get(key),
            'pops': pops, 'score': scene_score(pops),
            'start': sum(1 for p in pose if p['kind'] == 'start'), 'inLine': sum(1 for p in pose if p['kind'] == 'key'),
            'classes': dict(collections.Counter(p['class'] for p in pose)),
            'facings': dict(collections.Counter(p['class'] for p in facing)),
            'restages': sum(1 for p in pops if p['kind'] == 'restage'),
            'maxCm': max((p['cm'] for p in pose), default=0.0), 'maxDeg': max((p['deg'] for p in facing), default=0.0),
            'atCut': sum(1 for p in pose + facing if p.get('cut')),
        })
    return rows


def distribution(rows, tick):
    lines = []
    shown = [r for r in rows if r['world'] is not False]
    pose = [p for r in shown for p in r['pops'] if p['kind'] in ('start', 'key')]
    start = [p for p in pose if p['kind'] == 'start']
    facing = [p for r in shown for p in r['pops'] if p['kind'] == 'facing']
    lines.append(f'scenes: {len(rows)} conversations, {len(shown)} counted ({"shown in the world" if any(r["world"] is not None for r in rows) else "all: no ledger"}); '
                 f'{sum(r["lines"] for r in shown)} lines with a matinee')
    lines.append(f'pose pops (a body faster than {jump_limit_cm(tick):.0f} cm a tick of {tick * 1000:.0f} ms): {len(pose)}, '
                 f'{len(start)} at a line start, {len(pose) - len(start)} inside a line; {sum(1 for p in pose if p.get("cut"))} at a camera cut')
    edges = [0, 8, 15, 30, 60, 100, 150, 200, 300, 600, 1e9]
    labels = ['8-15', '15-30', '30-60', '60-100', '100-150', '150-200', '200-300', '300-600', '600+']
    hist = collections.Counter()
    for p in pose:
        for lo, hi, lab in zip(edges[1:], edges[2:], labels):
            if lo < p['cm'] <= hi or (lab == '8-15' and p['cm'] <= 15):
                hist[lab] += 1
                break
    lines.append('  size (cm):     ' + '  '.join(f'{lab}: {hist[lab]}' for lab in labels))
    for cls, what in (('blend', f'blended ({JUMP_CM:.0f}-{ROOT_LOCK_CM:.0f} cm: worldPoseBlendS, glide worldPoseGlideMS {GLIDE_CMS / 100:.1f} m/s)'),
                      ('root-lock', f'root lock ({ROOT_LOCK_CM / 100:.1f}-{MAX_GAP_CM / 100:.0f} m: worldPoseRootLockM; the walk-in played in place)'),
                      ('as-is', f'drawn as is (over {MAX_GAP_CM / 100:.0f} m: no body moves so; a visible teleport)')):
        ps = [p for p in pose if p['class'] == cls]
        sc = {r['key'] for r in shown for p in r['pops'] if p['kind'] in ('start', 'key') and p['class'] == cls}
        ln = {(r['key'], p['line']) for r in shown for p in r['pops'] if p['kind'] in ('start', 'key') and p['class'] == cls}
        lines.append(f'  {cls:<10} {len(ps):6d} pops in {len(ln):5d} lines of {len(sc):4d} scenes: {what}')
    glide = [p for p in pose if p['class'] in ('blend', 'root-lock') and blend_seconds(p['cm']) > 1.0]
    lines.append(f'  blends longer than 1 s (a gap past {GLIDE_CMS / 1.74:.0f} cm glided at {GLIDE_CMS / 100:.1f} m/s): {len(glide)}')
    for cls, what in (('kept', f'kept (under worldTurnKeepDeg {KEEP_DEG:.0f})'), ('eased', f'eased ({KEEP_DEG:.0f}-{turn_limit_deg(tick):.0f} deg: under the measure)'),
                      ('jump', f'at once past the measure ({turn_limit_deg(tick):.0f} deg): eased at 60 deg/s or carried out of sight')):
        ps = [p for p in facing if p['class'] == cls]
        sc = {r['key'] for r in shown for p in r['pops'] if p['kind'] == 'facing' and p['class'] == cls}
        lines.append(f'  facing {cls:<6} {len(ps):6d} in {len(sc):4d} scenes: {what}')
    lines.append(f'  facings set at once of {KEEP_DEG:.0f} deg or more (the layer acts on them): {sum(1 for p in facing if p["class"] != "kept")}; '
                 f're-stages onto another stage node (the place withheld; the turn not in the facts): '
                 f'{sum(1 for r in shown for p in r["pops"] if p["kind"] == "restage")}')
    return lines


def play_next(rows, top):
    shown = [r for r in rows if r['world'] is not False and r['score'] > 0]
    shown.sort(key=lambda r: (-r['score'], -r['maxCm'], r['key']))
    out = []
    for i, r in enumerate(shown[:top]):
        c = r['classes']
        out.append(f'  {i + 1:2d}. {r["id"]}: score {r["score"]}; as-is {c.get("as-is", 0)}, root locks {c.get("root-lock", 0)}, '
                   f'blends {c.get("blend", 0)}, facings {sum(v for k, v in r["facings"].items() if k != "kept")}; '
                   f'largest {r["maxCm"] / 100:.2f} m, {r["maxDeg"]:.0f} deg; {r["lines"]} lines')
    return out


def load_stages(scans):
    """{scene key: {node: (x, y, z, yaw)}} from the plain scan's start records (their stageNodes; the yaw since research/103): the
    start with the most nodes for each conversation."""
    stages = {}
    paths = []
    for a in scans or []:
        paths.extend(sorted(glob.glob(os.path.join(a, '*.jsonl'))) if os.path.isdir(a) else [a])
    for path in paths:
        with open(path, encoding='utf-8') as f:
            for text in f:
                if not text.startswith('{"kind":"start"'):
                    continue
                r = json.loads(text)
                nodes = r.get('stageNodes') or []
                if not nodes or not r.get('conv'):
                    continue
                key = scene_key(r['conv'])
                stage = {norm(n['name']): (n['at'][0], n['at'][1], n['at'][2], n.get('yaw')) for n in nodes}
                if len(stage) > len(stages.get(key, {})):
                    stages[key] = stage
    return stages


def world_keys(game, scans, doors):
    """{scene key: shown in the world?} from the scene ledger's census (tools/scene-ledger.py), or None without scans."""
    if not scans:
        return None
    ledger = _load('scene_ledger', 'scene-ledger.py')
    paths = ledger.scan_files(scans)
    doors_by_map = ledger.load_doors(game, doors)
    scenes = ledger.me1_census(paths, doors_by_map) if game == 'LE1' else ledger.sequel_census(game, paths, doors_by_map)
    return {k: bool(v['world']) for k, v in scenes.items()}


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


def run(argv):
    game = option(argv, '--game')
    census = option(argv, '--census')
    if game not in ('LE1', 'LE2', 'LE3') or not census:
        sys.exit('run: --game LE1|LE2|LE3 --census <pose census .jsonl>')
    tick = float(option(argv, '--tick', TICK_S))
    folder = option(argv, '--out', os.path.join(ROOT, 'scratch', 'pose-census', game.lower()))
    os.makedirs(folder, exist_ok=True)
    convs, lines, anims, summary = load(census)
    world = world_keys(game, options(argv, '--scans'), option(argv, '--doors'))
    stages = load_stages(options(argv, '--scans'))
    rows = summarise(game, convs, lines, anims, tick, world, stages)
    report = [f'{game}: the continuity census ({len(convs)} conversations, {len(lines)} lines, {len(anims)} animations; '
              f'{(summary or {}).get("missingCount", "?")} animations named but not found; tick {tick * 1000:.0f} ms)']
    report += distribution(rows, tick)
    report.append(f'play next (the scenes with the most predicted pops, weighted by what the layer can do with them):')
    report += play_next(rows, int(option(argv, '--top', '30')))
    with open(os.path.join(folder, 'census.jsonl'), 'w', encoding='utf-8', newline='\n') as f:
        for r in rows:
            f.write(json.dumps(r) + '\n')
    with open(os.path.join(folder, 'census.csv'), 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f)
        cols = ('id', 'world', 'lines', 'score', 'start', 'inLine', 'restages', 'maxCm', 'maxDeg', 'atCut')
        w.writerow(cols + ('blend', 'root-lock', 'as-is', 'facing-eased', 'facing-jump'))
        for r in rows:
            w.writerow([r[c] for c in cols] + [r['classes'].get(c, 0) for c in CLASSES] + [r['facings'].get('eased', 0), r['facings'].get('jump', 0)])
    with open(os.path.join(folder, 'pops.csv'), 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f)
        w.writerow(('id', 'line', 'actor', 'kind', 't', 'cm', 'best', 'deg', 'class', 'cut', 'paths'))
        for r in rows:
            for p in r['pops']:
                w.writerow([r['id'], p['line'], p['actor'], p['kind'], p['t'], p.get('cm', ''), p.get('best', ''), p.get('deg', ''),
                            p.get('class', ''), p.get('cut', ''), p.get('paths', '')])
    with open(os.path.join(folder, 'report.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(report) + '\n')
    print('\n'.join(report))
    print(f'-> {folder} (census.jsonl, census.csv, pops.csv, report.txt: game data, keep it in scratch)')
    return 0


def scene(argv):
    census = option(argv, '--census')
    scans = options(argv, '--scans')
    want = [a for a in argv if not a.startswith('--') and a not in (census, option(argv, '--tick')) and a not in scans]
    if not census or not want:
        sys.exit('scene --census <.jsonl> <scene key> [--scans <scan folder>]')
    tick = float(option(argv, '--tick', TICK_S))
    convs, lines, anims, _ = load(census)
    stages = load_stages(scans)
    for name, conv in sorted(convs.items()):
        if scene_key(name) != want[0].lower():
            continue
        pops, nodes, starts = predict_conversation(conv, lines, anims, tick, stage=stages.get(scene_key(name)))
        print(f'{name}: {len(nodes)} lines with a matinee, starts {sorted(starts)}')
        order = sorted(nodes, key=lambda n: (n[0], int(n[1:])))
        for n in order:
            mine = [p for p in pops if p['line'] == n]
            nxt = ', '.join(sorted(nodes[n]['next'], key=lambda m: (m[0], int(m[1:]))))
            print(f'  {n} ({nodes[n]["line"]["length"]:.2f} s; next {nxt or "-"})')
            for p in sorted(mine, key=lambda p: p['t']):
                size = f"{p['cm']:.0f} cm (best path {p['best']:.0f})" if 'cm' in p else f"{p['deg']:.0f} deg (best {p['best']:.0f})" if 'deg' in p \
                    else f"onto {p['node']} from {'/'.join(p['from'])}" + (f" ({p['m']:.2f} m)" if p.get('m') is not None else '')
                print(f"     {p['t']:6.2f} s {p['actor']:<20} {p['kind']:<8} {size}  {p.get('class') or ''}{'  at a cut' if p.get('cut') else ''}")
    return 0


# ---- Calibration: the census against what the game measured -------------------------------------------------------------------

LOG_LINE = re.compile(r'^\[(\d\d):(\d\d):(\d\d)\.(\d\d\d)\] \[\w+\] ?(.*)$')
BEGINS = re.compile(r'conversation world: conversation (\d+) \(BioConversation (\S+)\) begins: shown in the world')
ENDS = re.compile(r'conversation world: conversation (\d+) ends')
JUMP = re.compile(r'conversation world: pose jump: (\S+) (.+?) in one tick of (\d+) ms \(at ([\d.]+) s, entry (-?\d+) \(([\d.]+) s into it\), shot (\d+)')
PART = re.compile(r'(yaw|place|pelvis|head) (\d+) (deg|cm)')
CONTINUITY = re.compile(r'conversation world: continuity: conversation (\d+): .*?the facing (on|off) \(worldTurn\).*?the pose blend (on|off)')
FACING = re.compile(r'conversation world: facing: (\S+) at ([\d.]+) s \(entry (-?\d+), shot (\d+)\): (facing kept|facing held|facing eased|facing cheat dropped|facing deferred): '
                    r"the scene's facing (-?[\d.]+) deg(?: at once)?, (-?[\d.]+) deg from the one drawn")

# Who a log's display name is in a conversation's tracks (the sequels' names: DisplayName, else the pawn's object name). A trail
# from the ring names the tag itself (its people's `tag`).
NAME_TAGS = {
    'jacob': ('hench_leading', 'procer_leading', 'leading'),
    'wilson': ('hench_wilson', 'procer_wilson', 'wilson'),
    'miranda': ('hench_vixen', 'procer_vixen', 'vixen'),
    # The catwalk's sabotaged mech (procer_leading_intro_d's cin_SecurityMech3: lane POSE1's 12-22 cm at each of its lines).
    'sabotagedmech': ('cin_securitymech3', 'cin_securitymech2', 'cin_securitymech1'),
}


def actor_candidates(name, conv_key, tag=None):
    """The census actors (a track's m_nmFindActor, lower case) a measured person may be: the trail's tag first, then the names'
    tags, then the conversation's owner when one of those tags begins its key (procer_vixen_intro_d's owner is procer_vixen)."""
    n = norm(name)
    out = []
    if tag:
        out.append(norm(tag))
    for who, tags in NAME_TAGS.items():
        if who in n:
            out.extend(tags)
            if any(conv_key.startswith(t) for t in tags):
                out.append('owner')
    if tag and conv_key.startswith(norm(tag)):
        out.append('owner')
    return out


def read_logs(paths):
    """Each conversation of the logs: {'conversation', 'key', 'facingOn', 'blendOn', 'jumps': [...], 'facings': [...]}."""
    plays = []
    for path in paths:
        current = {}
        try:
            text = open(path, encoding='utf-8', errors='replace').read().splitlines()
        except OSError:
            continue
        for line in text:
            m = LOG_LINE.match(line)
            if not m:
                continue
            msg = m.group(5)
            if b := BEGINS.search(msg):
                current[b.group(1)] = {'source': os.path.basename(os.path.dirname(os.path.dirname(path))) or path, 'number': b.group(1),
                                       'conversation': b.group(2), 'key': scene_key(b.group(2)), 'facingOn': None, 'blendOn': None,
                                       'jumps': [], 'facings': [], 'entries': set()}
                plays.append(current[b.group(1)])
                last = b.group(1)
                continue
            if c := CONTINUITY.search(msg):
                if c.group(1) in current:
                    current[c.group(1)]['facingOn'] = c.group(2) == 'on'
                    current[c.group(1)]['blendOn'] = c.group(3) == 'on'
                continue
            if not current:
                continue
            play = current[max(current, key=int)]
            if j := JUMP.search(msg):
                parts = {p: float(v) for p, v, _ in PART.findall(j.group(2))}
                play['jumps'].append({'who': j.group(1), 'parts': parts, 'tickMs': float(j.group(3)), 'at': float(j.group(4)),
                                      'entry': int(j.group(5)), 'intoLine': float(j.group(6)), 'shot': int(j.group(7))})
                play['entries'].add(int(j.group(5)))
            elif f := FACING.search(msg):
                play['facings'].append({'who': f.group(1), 'at': float(f.group(2)), 'entry': int(f.group(3)), 'what': f.group(5),
                                        'deg': abs(float(f.group(7)))})
                play['entries'].add(int(f.group(3)))
    for play in plays:
        began = collections.defaultdict(lambda: float('inf'))
        for j in play['jumps']:
            began[j['entry']] = min(began[j['entry']], j['at'] - j['intoLine'])
        for f in play['facings']:
            began[f['entry']] = min(began[f['entry']], f['at'])
        play['order'] = [e for e, _ in sorted(began.items(), key=lambda kv: kv[1]) if e >= 0]
    return plays


def read_trails(folder):
    """The trail ring's scenes (%LOCALAPPDATA%\\MEVR\\scene-trails, written by game/SequelContinuity.inc): their absorbed events."""
    plays = []
    for path in sorted(glob.glob(os.path.join(folder, '*.json'))):
        try:
            t = json.load(open(path, encoding='utf-8'))
        except (OSError, ValueError):
            continue
        if t.get('kind') != 'mevr-scene-trail':
            continue
        tags = {p.get('name'): p.get('tag') for p in t.get('people') or []}
        for s in t.get('scenes') or []:
            if s.get('scene') != t.get('ended'):
                continue
            play = {'source': os.path.basename(path), 'conversation': s.get('conversation') or '', 'key': scene_key(s.get('conversation') or ''),
                    'facingOn': t.get('facing'), 'blendOn': t.get('poseBlend'), 'jumps': [], 'facings': [], 'entries': set(),
                    'absorbed': []}
            for e in t.get('absorbed') or []:
                if e.get('scene') != s.get('scene'):
                    continue
                e = dict(e)
                e['tag'] = e.get('tag') or tags.get(e.get('who'))
                play['absorbed'].append(e)
                if e.get('entry') is not None:
                    play['entries'].add(int(e['entry']))
            order = []
            for line in t.get('lines') or []:
                if line.get('scene') == s.get('scene') and line.get('entry') is not None and int(line['entry']) >= 0:
                    play['entries'].add(int(line['entry']))
                    if not order or order[-1] != int(line['entry']):
                        order.append(int(line['entry']))
            play['order'] = order or sorted(play['entries'])
            plays.append(play)
    return plays


def predicted_for(pops, entry, actor_names, kind):
    line = f'E{entry}'
    return [p for p in pops if p['line'] == line and p['actor'] in actor_names and p['kind'] in kind]


def resolve_actor(pops, entry, name, tag=None, conv_key=''):
    """The census actor a measured name stands for in this line: the first candidate with a pop there, else the first present."""
    cands = actor_candidates(name, conv_key, tag)
    actors = {p['actor'] for p in pops if p['line'] == f'E{entry}'}
    squad = {a for p in pops if p['line'] == f'E{entry}' for a in p.get('actors', [])}
    for c in cands:
        if c in actors:
            return c
        if c in squad:
            return 'hench_*'
    return None


def calibrate(argv):
    census = option(argv, '--census')
    if not census:
        sys.exit('calibrate --census <.jsonl> [--logs ...] [--trails <dir>]')
    tick = float(option(argv, '--tick', TICK_S))
    convs, lines, anims, _ = load(census)
    by_key = {scene_key(n): c for n, c in convs.items()}
    plays = read_logs(options(argv, '--logs'))
    trails = option(argv, '--trails', os.path.join(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'scene-trails'))
    plays += read_trails(trails) if trails and os.path.isdir(trails) else []
    stages = load_stages(options(argv, '--scans'))
    rows, alarms = [], []
    for play in plays:
        conv = by_key.get(play['key'])
        if conv is None:
            continue
        rs, al = calibrate_play(play, conv, lines, anims, tick, stages.get(play['key']))
        rows += rs
        alarms += al
    tolerance = {'pose': float(option(argv, '--tol-cm', '10')), 'facing': float(option(argv, '--tol-deg', '5'))}
    big = {'pose': ROOT_LOCK_CM, 'facing': TURN_DEG}
    print(f'calibration: {len(plays)} plays read ({sum(1 for p in plays if p.get("blendOn") is False)} with the pose blend off, '
          f'{sum(1 for p in plays if p.get("absorbed"))} from the trail ring); tolerance {tolerance["pose"]:.0f} cm, {tolerance["facing"]:.0f} deg')
    summary = calibration_summary(rows, tolerance, big)
    for line in summary:
        print(line)
    for r in sorted(rows, key=lambda r: (r['kind'], r['scene'], r['entry'], r['at'], r['who'])):
        unit = 'cm' if r['kind'] == 'pose' else 'deg'
        pred = '-' if r['predicted'] is None else f"{r['predicted']:.0f}"
        print(f"    {r['kind']:<6} {r['scene']} E{r['entry']} +{r['at']:.2f} s {r['who']} ({r['actor'] or '?'}): measured {r['measured']:.0f} {unit}, "
              f"predicted {pred}" + (f"  [{r['absorbed']}]" if r.get('absorbed') else '') + ('  (the first line)' if r['first'] else '')
              + f"  ({r['source']})")
    # The predicted pops of the lines each play showed that nothing measured (the census's false alarms).
    for a in alarms:
        print(f"    not measured: {a['scene']} {a['line']} {a['actor']} at {a['t']:.2f} s: predicted {a['size']} ({a['source']})")
    print(f'  predicted pops past the measure on the lines the plays showed, not measured: {len(alarms)} '
          f'(pose {sum(1 for a in alarms if a["kind"] == "pose")}, facing {sum(1 for a in alarms if a["kind"] == "facing")})')
    return 0


def raw_pops(pops, first=None):
    """The pops the layer has to act on (the ledger's `pose-jump`): a pose pop it root-locks or draws as is, or a facing set at once
    past the measure; the first line's left out (the opening's: never measured)."""
    return [p for p in pops if p['line'] != first and ((p['kind'] in ('start', 'key') and p['class'] in ('root-lock', 'as-is'))
                                                        or (p['kind'] == 'facing' and p['class'] == 'jump'))]


def play_verdict(play, conv, lines, anims, tick=TICK_S, stage=None):
    """One observed play's `pose-jump` against the census over the lines it showed: (predicted, observed), each True or False, or
    None when the play can't say (the layer was on and no trail ring recorded what it absorbed)."""
    path = played_path(conv, lines, play.get('order') or [])
    if not path:
        return None
    pops, _, _ = predict_conversation(conv, lines, anims, tick, stage=stage, path=path)
    pose_seen = play.get('blendOn') is False or bool(play.get('absorbed'))
    face_seen = play.get('facingOn') is False or bool(play.get('absorbed'))
    said = any((p['kind'] == 'facing' and face_seen) or (p['kind'] != 'facing' and pose_seen) for p in raw_pops(pops, path[0]))
    first = int(path[0][1:]) if path[0].startswith('E') else None
    seen = None
    if play.get('blendOn') is False or play.get('facingOn') is False:
        seen = any(j['entry'] != first and ((play.get('blendOn') is False and j['parts'].get('pelvis', 0) > ROOT_LOCK_CM)
                                            or (play.get('facingOn') is False and j['parts'].get('yaw', 0) > TURN_DEG))
                   for j in play.get('jumps', []))
    if play.get('absorbed'):
        seen = bool(seen) or any(e.get('entry') != first and ((e.get('kind') in ('root lock', 'refused')) or
                                                              (str(e.get('kind', '')).startswith('facing') and (e.get('deg') or 0) > TURN_DEG))
                                 for e in play['absorbed'])
    return said, seen


def calibration_summary(rows, tolerance, big):
    """Per kind: how many measured jumps the census reproduced within the tolerance, over the lines after the first."""
    out = []
    for kind in ('pose', 'facing'):
        rs = [r for r in rows if r['kind'] == kind and not r['first']]
        unit = 'cm' if kind == 'pose' else 'deg'
        hit = [r for r in rs if r['predicted'] is not None and abs(r['predicted'] - r['measured']) <= tolerance[kind]]
        bigs = [r for r in rs if r['measured'] >= big[kind]]
        errs = sorted(abs(r['predicted'] - r['measured']) for r in rs if r['predicted'] is not None)
        out.append(f'  {kind}: {len(rs)} measured past the first line; within {tolerance[kind]:.0f} {unit} on {len(hit)} of them'
                   + (f' (median error {errs[len(errs) // 2]:.1f} {unit}, largest {errs[-1]:.1f})' if errs else '')
                   + f'; of the {len(bigs)} of {big[kind]:.0f} {unit} or more, {sum(1 for r in bigs if r in hit)} within it, '
                   f'{sum(1 for r in bigs if r["predicted"] is None)} not predicted')
    return out


def played_path(conv, lines, order):
    """The lines a play showed: its entries in the order seen, joined by the shortest way through the graph (the replies and the
    entries in between that logged nothing), from a starting line."""
    nodes, starts = graph(conv, lines)

    def between(a, b):
        """The lines after a up to b on the shortest way, or None when b can't follow a."""
        seen, todo = {a: None}, collections.deque([a])
        while todo:
            n = todo.popleft()
            for m in sorted(nodes.get(n, {}).get('next', ())):
                if m == b:
                    out = [b]
                    while n != a:
                        out.append(n)
                        n = seen[n]
                    return list(reversed(out))
                if m not in seen:
                    seen[m] = n
                    todo.append(m)
        return None

    want = [f'E{e}' for e in order if f'E{e}' in nodes]
    if not want:
        return []
    path = [want[0]]
    if want[0] not in starts:
        # From the nearest start (its first line is the opening's, never judged).
        leads = [[s] + w for s in sorted(starts) for w in [between(s, want[0])] if w]
        if leads:
            path = min(leads, key=len)
    for nxt in want[1:]:
        path += between(path[-1], nxt) or [nxt]
    return path


def calibrate_play(play, conv, lines, anims, tick, stage):
    """One play's measured jumps against the census over the lines it showed: (rows, false alarms)."""
    path = played_path(conv, lines, play['order'])
    if not path:
        return [], []
    pops, _, _ = predict_conversation(conv, lines, anims, tick, stage=stage, path=path)
    rows, used = [], set()
    measured = []
    if play.get('blendOn') is False:
        for j in play['jumps']:
            if j['parts'].get('pelvis') is not None:
                measured.append(('pose', j['who'], None, j['entry'], j['intoLine'], j['parts']['pelvis'], j['tickMs'] / 1000.0, None))
    if play.get('facingOn') is False:
        for j in play['jumps']:
            if j['parts'].get('yaw') is not None:
                measured.append(('facing', j['who'], None, j['entry'], j['intoLine'], j['parts']['yaw'], j['tickMs'] / 1000.0, None))
    for e in play.get('absorbed', []):
        if e.get('entry') is None:
            continue
        if e.get('kind') in ('root lock', 'pose blend', 'refused') and e.get('cm') is not None:
            measured.append(('pose', e.get('who') or '', e.get('tag'), int(e['entry']), float(e.get('intoLine') or 0.0), float(e['cm']),
                             tick, e['kind']))
        elif str(e.get('kind', '')).startswith('facing') and e.get('deg') is not None and float(e['deg']) >= KEEP_DEG:
            measured.append(('facing', e.get('who') or '', e.get('tag'), int(e['entry']), float(e.get('intoLine') or 0.0), float(e['deg']),
                             tick, e['kind']))
    for kind, who, tag, entry, into, size, mtick, absorbed in measured:
        mine = [p for p in pops if p['line'] == f'E{entry}' and (p['kind'] in ('start', 'key') if kind == 'pose' else p['kind'] == 'facing')]
        actor = resolve_actor(mine, entry, who, tag, play['key'])
        window = 1.5 * max(mtick, tick)
        if kind == 'pose':
            # A measured jump is one tick's: a line's start, or one tick of a run of them inside the line (its largest tick's size).
            cand = [p for p in mine if p['actor'] == actor and ((p['kind'] == 'start' and into <= window) or
                                                                 (p['kind'] == 'key' and p['t'] - window <= into <= p.get('tEnd', p['t']) + window))]
        else:
            cand = [p for p in mine if p['actor'] == actor and abs(p['t'] - into) <= 0.15]
        best = min(cand, key=lambda p: abs((p.get('tickCm', p.get('cm')) if kind == 'pose' else p.get('deg')) - size), default=None)
        if best is not None:
            used.add(id(best))
        rows.append({'source': play['source'], 'scene': play['key'], 'entry': entry, 'who': who, 'actor': actor, 'kind': kind,
                     'at': into, 'measured': size,
                     'predicted': None if best is None else (best.get('tickCm', best.get('cm')) if kind == 'pose' else best.get('deg')),
                     'absorbed': absorbed, 'first': entry == int(path[0][1:]) if path[0].startswith('E') else False})
    alarms = []
    pose_on = play.get('blendOn') is False or bool(play.get('absorbed'))
    face_on = play.get('facingOn') is False or bool(play.get('absorbed'))
    first = path[0]
    for p in pops:
        if id(p) in used or p['line'] == first:
            continue  # the first line's (the opening's: the measure begins once the scene is placed)
        if p['kind'] in ('start', 'key') and pose_on and p['class'] in ('root-lock', 'as-is'):
            alarms.append({'scene': play['key'], 'line': p['line'], 'actor': p['actor'], 't': p['t'], 'kind': 'pose',
                           'size': f"{p['cm']:.0f} cm", 'source': play['source']})
        elif p['kind'] == 'facing' and face_on and p['class'] == 'jump':
            alarms.append({'scene': play['key'], 'line': p['line'], 'actor': p['actor'], 't': p['t'], 'kind': 'facing',
                           'size': f"{p['deg']:.0f} deg", 'source': play['source']})
    return rows, alarms


def main(argv):
    if not argv or argv[0] not in ('run', 'scene', 'calibrate'):
        print(__doc__)
        return 2
    return {'run': run, 'scene': scene, 'calibrate': calibrate}[argv[0]](argv[1:])


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

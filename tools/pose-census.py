# SPDX-License-Identifier: MIT
"""The continuity census (research/103, lane CENSUS1, 2026-11-29): where the people of ME2's and ME3's first-person conversations
jump, predicted from the installed game files alone, and how far the prediction can be trusted. Lane POSE1's continuity layer
(research/le2-conversations-in-world.md section 21) absorbs these jumps in the game; the census says, for every scene and line,
what it has to absorb, so motion lanes can tune and rank their work without holding the game.

    python -I tools/pose-census.py run --game LE1|LE2|LE3 --census <pose census .jsonl> [--out <folder>] [--tick S] [--top N]
                                       [--scans <scan folder or .jsonl ...>] [--doors <class dump>] [--rigs <rig census .jsonl ...>]
    python -I tools/pose-census.py scene --census <.jsonl> <scene key> [--tick S] [--scans ...] [--rigs ...]
    python -I tools/pose-census.py calibrate --census <.jsonl> [--logs <LE?MEVR.log ...>] [--trails <dir>] [--tick S] [--scans ...] [--rigs ...]
    (an ME1 log, LE1MEVR.log, is read too since lane TOOLS1: its `convo:` lines, the absorbed events in it where the sequels have the
    ring, the scene's facing words measured against each other, a seated person's and an undrawn scene's pops listed, not counted)

Since lane CENSUS2 (research/103 sections 3.1, 9-11): what the player still sees after the layer (a port of its C++, per line:
`after` pops, `walkins.csv`), each person's mesh from the rig census (`conversation-scan --rig-census`: the pelvis composed on it, a
rig the census can't compose listed and not counted), the jumps past 3 m sorted (`far.csv`, `far-scenes.csv`), and two refits from
the out-of-sample plays (a pose's transition carried into the next line; a still dialogue gesture above the pelvis only).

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
0.4 s, stretched to worldPoseGlideMS 1.4 m/s); 30 cm-3 m the root lock (worldPoseRootLockM: the body held where it stood, the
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
GLIDE_CMS = 140.0            # worldPoseGlideMS (a walking pace since 2026-12-10)
MAX_GAP_CM = 300.0           # ik::inertial::Settings::maxGapUnits: drawn as is
KEEP_DEG = 10.0              # worldTurnKeepDeg
BLEND_S, MAX_BLEND_S = 0.4, 5.0  # (worldPoseBlendS; Inertial.hpp maxBlendS since 2026-12-10)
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
        self.fps, self.frames = fps, frames
        idx = list(range(0, frames, step))
        if idx[-1] != frames - 1:
            idx.append(frames - 1)
        self.times = [i / fps for i in idx]
        p = r.get('pelvis') or []
        self.pelvis = [tuple(p[3 * j:3 * j + 3]) for j in range(len(p) // 3)]
        self.heading = list(r.get('heading') or [0.0] * len(self.pelvis))
        n = min(len(self.times), len(self.pelvis))
        self.times, self.pelvis, self.heading = self.times[:n], self.pelvis[:n], self.heading[:n]
        # The chain's own links at each sample (the scanner since lane CENSUS2: research/103 section 10), to compose the pelvis on
        # another mesh: [(translation, rotation) per link] per sample.
        self.chain = [norm(c) for c in r.get('chain') or []]
        self.track0 = norm(r.get('track0') or (self.chain[0] if self.chain else ''))
        self.translation_bones = {norm(b) for b in r.get('translationBones') or [] if b and b != 'None'}
        self.rotation_only = bool(r.get('rotationOnly')) if r.get('rotationOnlySet') else None  # None: the class default's
        links = r.get('linksAt') or []
        k = len(self.chain)
        self.links = []
        if k and len(links) >= 7 * k * n:
            for j in range(n):
                row = links[7 * k * j:7 * k * (j + 1)]
                self.links.append([(tuple(row[7 * i:7 * i + 3]), tuple(row[7 * i + 3:7 * i + 7])) for i in range(k)])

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


# ---- Rigs: whose mesh each person's body is, and the pelvis on it (research/103 section 10, lane CENSUS2) ----------------------
# The engine composes a bone's place from the animation's rotation and, where the set takes only rotations (BioAnimSetData's
# bAnimRotationOnly: the class default is true, so a set that doesn't serialize it has it), the MESH's reference translation, but for
# the set's root track (God) and its UseTranslationBoneNames (Root, the props, the IK helpers). The census's pelvis (God, Root, Pelvis
# composed from the animation) is the engine's wherever the mesh's chain is God -> Root -> Pelvis with the animation's own Pelvis
# translation (every human mesh: Pelvis at Root's origin). The rig census (`conversation-scan --rig-census`) says each placed person's
# mesh and chain; a person on another chain, without a Pelvis (engine/ScenePose's root lock and the measure find it by name), or a
# machine playing a human set (the catwalk's sabotaged mech: physics-driven parts, 12-22 cm off in POSE1's runs) is "rig unknown":
# predicted, kept out of the totals.
ROTATION_ONLY_DEFAULT = True    # Default__BioAnimSetData.bAnimRotationOnly (ME2's Engine.pcc; the rig census's rigdefaults)
HUMAN_SETS = ('hmm', 'hmf')     # the sets authored on the human rigs
# Mesh families whose body a human set does not drive as it drives a person: the mechs (MCH: the catwalk's sabotaged mech, its
# parts physics-driven, 12-22 cm off the census in POSE1's runs; its chain God -> Root -> Pelvis is a human's). The geth (GTH),
# krogan, turians and the rest share the human chain and Pelvis and are composed (not measured yet: research/103 section 10).
MACHINES = ('mch',)
UNCOUNTED = ('rig unknown', 'actor unknown')  # verdicts whose body pops are listed, never counted


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def qrot(q, v):
    x, y, z, w = q
    vx, vy, vz = v
    # v + 2 w (u x v) + 2 u x (u x v), u = (x, y, z)
    cx, cy, cz = y * vz - z * vy, z * vx - x * vz, x * vy - y * vx
    ccx, ccy, ccz = y * cz - z * cy, z * cx - x * cz, x * cy - y * cx
    return (vx + 2 * (w * cx + ccx), vy + 2 * (w * cy + ccy), vz + 2 * (w * cz + ccz))


def compose(links, chain, ref=None, translation_bones=(), track0='', rotation_only=False):
    """The pelvis at one sample: the chain's links composed from the root (the scanner's order: Matrix4x4 row vectors, a child's place
    its parent's plus the parent's rotation of its own translation). With `ref` ({bone: (translation, rotation)}, a mesh's reference
    pose) and `rotation_only`, a link's translation is the mesh's unless it is the root track or in `translation_bones`."""
    q, t = (0.0, 0.0, 0.0, 1.0), (0.0, 0.0, 0.0)
    for (lt, lq), name in zip(links, chain):
        if ref is not None and rotation_only and name != track0 and name not in translation_bones and name in ref:
            lt = ref[name][0]
        r = qrot(q, lt)
        t = (t[0] + r[0], t[1] + r[1], t[2] + r[2])
        q = qmul(q, lq)
    return t


def rig_family(mesh):
    """A mesh's family from its name (BIOG_<FAMILY>_..., else its object name's first token): hmm, hmf, kro, tur, mch ..."""
    if not mesh:
        return None
    m = re.match(r'(?i)biog_([a-z]+)_', mesh)
    if m:
        return m.group(1).lower()
    return mesh.split('.')[-1].split('_')[0].lower()


class RigAnims:
    """The census's animations as one mesh's body draws them (a mapping with get(), what body_at and friends use): each animation's
    pelvis composed with the mesh's reference translations where the set takes only rotations; the same Anim where nothing changes."""

    def __init__(self, anims, mesh, rotation_only_default=ROTATION_ONLY_DEFAULT):
        self.anims, self.mesh, self.default = anims, mesh, rotation_only_default
        self.ref = {norm(c['name']): (tuple(c['t']), tuple(c['q'])) for c in (mesh or {}).get('chain') or []}
        self.cache = {}

    def get(self, key, fallback=None):
        a = self.anims.get(key, fallback)
        if a is None or not getattr(a, 'links', None) or not self.ref:
            return a
        if key not in self.cache:
            ro = self.default if a.rotation_only is None else a.rotation_only
            moved = ro and any(n != a.track0 and n not in a.translation_bones and n in self.ref
                               and dist(self.ref[n][0], a.links[0][i][0]) > 0.5 for i, n in enumerate(a.chain))
            if not moved:
                self.cache[key] = a
            else:
                b = Anim.__new__(Anim)
                b.__dict__.update(a.__dict__)
                b.pelvis = [compose(ls, a.chain, self.ref, a.translation_bones, a.track0, True) for ls in a.links]
                self.cache[key] = b
        return self.cache[key]

    def __contains__(self, key):
        return key in self.anims


def load_rigs(paths):
    """The rig census (`conversation-scan --rig-census`): {'pawns': {tag: [(package, class, mesh)]}, 'meshes': {mesh: record},
    'rotationOnly': the class default's flag}."""
    out = {'pawns': collections.defaultdict(list), 'meshes': {}, 'rotationOnly': ROTATION_ONLY_DEFAULT}
    for path in paths or []:
        with open(path, encoding='utf-8') as f:
            for text in f:
                if not text.strip():
                    continue
                r = json.loads(text)
                if r.get('kind') == 'rigpawn' and r.get('tag'):
                    out['pawns'][norm(r['tag'])].append((r.get('package') or '', r.get('class') or '', r.get('mesh')))
                elif r.get('kind') == 'rigmesh' and r.get('found'):
                    out['meshes'][norm(r['mesh'])] = r
                elif r.get('kind') == 'rigdefaults' and (r.get('BioAnimSetData') or {}).get('bAnimRotationOnly') is not None:
                    out['rotationOnly'] = bool(r['BioAnimSetData']['bAnimRotationOnly'])
    return out


def map_token(package):
    """A package's map (BioD_ProCer_350BriefRoom_LOC_INT -> procer)."""
    parts = (package or '').lower().split('_')
    return parts[1] if len(parts) > 1 else ''


def actor_rig(actor, rigs, owner_tag=None, package=None):
    """(mesh record or None, the person's class, the verdict) for a conversation's actor: its tag's placed pawn (the owner's tag for
    'owner'), the one in the conversation's map first."""
    if rigs is None:
        return None, None, None
    tag = norm(owner_tag) if actor == 'owner' and owner_tag else actor
    cands = rigs['pawns'].get(tag) or []
    if not cands:
        return None, None, 'mesh unknown'
    token = map_token(package)
    cands = sorted(cands, key=lambda c: (map_token(c[0]) != token, c[2] is None))
    package_, cls, mesh = cands[0]
    rec = rigs['meshes'].get(norm(mesh)) if mesh else None
    if rec is None:
        return None, cls, 'mesh unknown'
    chain = [norm(c['name']) for c in rec.get('chain') or []]
    if not rec.get('hasPelvis') or chain != ['god', 'root', 'pelvis']:
        return rec, cls, 'rig unknown'
    return rec, cls, 'known'


def track_sets(track):
    return {norm(s).split('_')[0] for s, _ in track_needs(track)}


NON_HUMANOID = ('rpr', 'sov', 'nca', 'rbt', 'cbt', 'lmch', 'yah')  # set families of rigs not on the human chain (section 10)


def non_humanoid(set_name):
    """A set authored on a rig other than the human chain's (reapers, Sovereign, the NCA aliens, robots, creatures and mechs)."""
    parts = norm(set_name).split('_')
    return parts[0] in NON_HUMANOID or (parts[0] == 'amb' and len(parts) > 1 and parts[1] in NON_HUMANOID) or 'sov' == parts[0]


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


STILL_GESTURE_CM = 10.0      # a gesture whose pelvis stays within this through its play moves no body (rule 8)
FULL_BODY_GESTURES = False   # --full-body-gestures: rule 8 off (CENSUS1's reading: every gesture moves the body), for an A/B


def moves_body(gesture_set, anim=None):
    """Whether a gesture moves the body (its pelvis) or only what stands above it (research/103 rule 8, lane CENSUS2, [verify]:
    Veetor at his desk in profre_veetor_door_d played six HMM_DL_HeadGesture and HMM_DL_StandingDefault gestures over a seated pose
    with no pelvis jump in the game, where a full-body gesture would have stood him up 39-95 cm a tick; every pelvis pop POSE1
    measured came from a DP, FC or WI set). A dialogue set's gesture (HMM_DL_*, HMF_DL_*) whose own pelvis stays put (a nod, a
    shake, a look) is taken as the upper body's; one whose pelvis travels (DL_RifleMove's walk-ins) moves the body."""
    parts = norm(gesture_set).split('_')
    if FULL_BODY_GESTURES or not (len(parts) > 1 and parts[0] in HUMAN_SETS and parts[1] == 'dl'):
        return True
    if anim is None or not anim.pelvis:
        return False
    if getattr(anim, '_still', None) is None:
        p0 = anim.pelvis[0]
        anim._still = max(dist(p0, p) for p in anim.pelvis) <= STILL_GESTURE_CM
    return not anim._still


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
    if track.get('_trans') is not None:
        # A pose's transition the line before left playing goes on (research/103 section 3.1, lane CENSUS2: Jacob's crouch in
        # procer_wilson_intro_d went on into the next line, whose starting pose is the crouch it led to).
        tkey, local, rate = track['_trans']
        tr = anims.get(tkey)
        if tr is not None:
            rate = rate if rate > 0 else 1.0
            layer = (layer[0], layer[1], layer[2], (-local / rate, tr, rate))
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
    if g is None or g[3] <= 0.0 or not moves_body(g[0].get('gestureSet'), g[1]):
        return base  # (a dialogue set's gesture takes the slot, and leaves the pelvis to the pose)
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


def transition_out(track, t, anims):
    """The pose transition still playing at line time t (the line's end), as the next line will see it: (the transition's key, its
    local time, its rate, the pose it leads to), or None."""
    keys = _keys(track)
    last = None
    for k in keys:
        if k['t'] <= t + 1e-9 and k.get('pose'):
            last = k
    if track.get('_trans') is not None and last is None:
        tkey, local, rate = track['_trans']
        tr = anims.get(tkey)
        rate = rate if rate > 0 else 1.0
        if tr is not None and local + t * rate < tr.length:
            return (tkey, round(local + t * rate, 3), rate, (norm(track.get('startSet')), norm(track.get('startPose'))))
        return None
    if last is None or not last.get('trans'):
        return None
    pset = norm(last.get('poseSet'))
    tkey = (norm(last.get('transSet')) or pset, norm(last['trans']))
    tr = anims.get(tkey)
    rate = last.get('rate') or 1.0
    rate = rate if rate > 0 else 1.0
    local = (t - last['t']) * rate
    if tr is None or local >= tr.length:
        return None
    return (tkey, round(local, 3), rate, (pset, norm(last['pose'])))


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


def line_track(track, state, tick=TICK_S):
    """The line's track as it plays from an incoming state: with the gesture the line before carries, unless the line's own key at
    its start replaces it."""
    carry = state[2] if state else None
    keys = _keys(track)
    if carry is not None and any(k['t'] <= tick + 1e-9 for k in keys):
        carry = None
    out = with_carry(track, carry)
    trans = state[3] if state and len(state) > 3 else None
    if trans is not None and trans[3] == (norm(track.get('startSet')), norm(track.get('startPose'))) \
            and not any(k['t'] <= tick + 1e-9 and k.get('pose') for k in keys):
        out = dict(out, _trans=trans[:3])  # the transition goes on into a line that starts in the pose it leads to
    return out


def run_line(track, length, anims, tick, state):
    """One actor's line from an incoming state (pelvis at the end of the line before, the pose layer's, the gesture carried):
    (the first tick's body, the ticks [(t, pelvis)], the outgoing state)."""
    tr = line_track(track, state, tick)
    sim = simulate(tr, length, anims, tick)
    end_t = max(length, tick)
    end = body_at(tr, end_t, anims)
    base = body_at(tr, end_t, anims, base_only=True)
    out = (r1(end), r1(base), carry_out(tr, end_t, anims), transition_out(tr, end_t, anims)) if end is not None else None
    return (sim[0][1] if sim else None), sim, out


def pass_through(state, length, anims):
    """An actor with no gesture track in a line: its pose goes on, and a gesture it carries plays on for the line's length."""
    if state is None:
        return state
    end, base, carry = state[:3]
    trans = state[3] if len(state) > 3 else None
    if trans is not None:
        tr = anims.get(trans[0])
        local = trans[1] + length * trans[2]
        trans = (trans[0], round(local, 3), trans[2], trans[3]) if tr is not None and local < tr.length else None
    if carry is None:
        return (end, base, None, trans)
    gset, gname, local, rate, end_offset, weight, blend_out, one_shot, until_next, mirror = carry
    anim = anims.get((gset, gname))
    local2 = local + length * (rate if rate > 0 else 1.0)
    if anim is None or (not until_next and local2 >= anim.length - end_offset):
        return (base, base, None, trans)
    if not moves_body(gset, anim):
        return (base, base, (gset, gname, round(local2, 3), rate, end_offset, weight, blend_out, one_shot, until_next, mirror), trans)
    g = anim.pelvis_at(local2, loop=not one_shot and anim.length > 0 and local2 > anim.length)
    if g is not None and mirror:
        g = (g[0], -g[1], g[2])
    return (r1(lerp(base, g, weight)) if base and g else end, base, (gset, gname, round(local2, 3), rate, end_offset, weight, blend_out,
                                                                      one_shot, until_next, mirror), trans)


def drawing_at(track, t, anims):
    """Which animation draws the body at line time t, and how far into it: (set, sequence, its local time in s, its frame) of the
    latest gesture when it weighs half or more, else of the pose layer (a key's transition while it plays). STAGE1's "skip the
    walk-in" starts a line's animation at the frame its root reaches the pawn (research/103 section 9)."""
    keys = _keys(track)
    g = active_gesture(keys, t, anims)
    rate = 1.0
    if g is not None and g[3] >= 0.5 and moves_body(g[0].get('gestureSet'), g[1]):
        k, anim, local, _, _ = g
        name, local = (norm(k.get('gestureSet')), norm(k['gesture'])), local
        rate = (k.get('rate') or 1.0) if (k.get('rate') or 1.0) > 0 else 1.0
    else:
        layer = (norm(track.get('startSet')), norm(track.get('startPose')), -(track.get('startOffset') or 0.0), None)
        for k in keys:
            if k['t'] > t + 1e-9:
                break
            if k.get('pose'):
                pset = norm(k.get('poseSet'))
                tr = anims.get((norm(k.get('transSet')) or pset, norm(k.get('trans')))) if k.get('trans') else None
                layer = (pset, norm(k['pose']), k['t'], (k['t'], tr, k.get('rate') or 1.0, norm(k.get('transSet')) or pset, norm(k.get('trans')))
                         if tr is not None else None)
        pset, pname, since, trans = layer
        if trans is not None and t - trans[0] < trans[1].length / (trans[2] if trans[2] > 0 else 1.0):
            name, local = (trans[3], trans[4]), (t - trans[0]) * (trans[2] if trans[2] > 0 else 1.0)
        else:
            if trans is not None:
                since = trans[0] + trans[1].length / (trans[2] if trans[2] > 0 else 1.0)
            anim = anims.get((pset, pname))
            local = (t - since) % anim.length if anim is not None and anim.length > 0 else t - since
            name = (pset, pname)
    anim = anims.get(name)
    fps = anim.fps if anim is not None else 30.0
    return {'set': name[0], 'seq': name[1], 'animS': round(local, 3), 'frame': int(round(local * fps)), 'rate': rate}


# ---- After the layer: POSE1's continuity layer at its defaults over the census's bodies ------------------------------------------
# A faithful port, the pelvis standing for the body, of what the layer does each tick (research/103 section 9):
#   - ik::inertial::StepRootLock (src/core/ik/Inertial.cpp): a horizontal pelvis jump past worldPoseRootLockM in one pose locks the
#     body where it stood (the whole pose shifted back) until the animation's pelvis is back within releaseUnits (5 cm) of that
#     anchor; a gap over maxDtS (0.12 s) starts over. engine/ScenePose runs it before the blend, on the bone named "pelvis" only.
#   - ik::inertial::Advance (the same file): the pop test (a judged bone past max(minJumpUnits 3, speedUnitsPerS 400 x dt)), the gap
#     refusal (over maxGapUnits 300: the game's pose as it is, a visible teleport), the blend time (blendS 0.4 stretched to 1.74 x
#     gap / glideUnitsPerS 250, at most 2 s), the offset from the drawn pose with the drawn velocity (at most 150 units/s), decaying
#     critically damped (Decay, OmegaFor: 4.744 / blendS), the end (under 0.05 units at under 0.5 units/s, or three blend times).
#     The pelvis's offset is taken in component space (the C++ keeps one per bone in its parent's space: the same while the parents
#     do not turn during the blend).
#   - cw::JudgeMotion's bone limit (src/core/vr/SceneContinuity.cpp): what the player still sees jump, on the drawn pelvis.
#   - cw::StepSceneFacing (the same file) and cw::TurnStepDeg (src/core/vr/ConversationWorld.cpp): a facing set at once within the
#     game's own gradual turn (max(2, 360 deg/s x dt)) followed, within worldTurnKeepDeg (10) kept, else eased at up to 60 deg/s
#     (rate clamp(2 x left, 12, 60)); seen, it may first wait up to worldRestageWaitS (3 s) for the person to leave the player's
#     sight. The census can't know the player's view, the director's camera (the cheat test) nor who attends to the player (the
#     hold): it gives each facing's in-view turn (the worst case) and leaves cheats and holds to the game.
LOCK_RELEASE_CM = 5.0        # RootLockLimits::releaseUnits
LAYER_MAX_DT = 0.12          # RootLockLimits::maxDtS, Settings::maxDtS
POP_SPEED_CMS = 400.0        # Settings::speedUnitsPerS (worldPoseSpeedMS 4)
POP_MIN_CM = 3.0             # Settings::minJumpUnits
CARRY_CMS = 150.0            # Settings::maxVelocityUnitsPerS
SETTLE = 4.744               # Inertial.cpp kSettle
EASE_DEGS = 60.0             # FacingLimits::turnDegPerS (worldTurnDegPerS)
RESTAGE_WAIT_S = 3.0         # FacingLimits::outOfSightWaitS (worldRestageWaitS)
WALK_IN_MIN_CMS = 20.0       # a walk-in: the animation's root moving back toward the pawn at least this fast on average


def decay(x, v, omega, dt):
    """ik::inertial::Decay: the critically damped decay of one offset component over dt, exact for any dt."""
    if not dt > 0.0:
        return x, v
    e = math.exp(-omega * dt)
    j = v + omega * x
    return (x + j * dt) * e, (v - omega * j * dt) * e


class Layer:
    """The layer's state for one person's pelvis (ik::inertial::RootLock and State, the pelvis only)."""

    def __init__(self):
        self.lock_have = False
        self.locked = False
        self.anchor = (0.0, 0.0)
        self.last = (0.0, 0.0)
        self.primed = False
        self.animated = None       # the last animated (shifted) pelvis: the pop test
        self.drawn = None          # the last drawn pelvis
        self.drawn_before = None
        self.drawn_dt = 0.0
        self.offset = [0.0, 0.0, 0.0]
        self.rate = [0.0, 0.0, 0.0]
        self.blending = False
        self.blend_s = BLEND_S
        self.blending_s = 0.0

    def root_lock(self, p, dt):
        """StepRootLock: the shift (x, y) to add this call, and whether a lock began."""
        flat = (p[0], p[1])
        if not self.lock_have or dt > LAYER_MAX_DT:
            self.lock_have, self.locked, self.anchor, self.last = True, False, flat, flat
            return (0.0, 0.0), False
        began = False
        if not self.locked and dt > 0.0 and math.hypot(flat[0] - self.last[0], flat[1] - self.last[1]) > ROOT_LOCK_CM:
            self.locked, began = True, True
        if self.locked and math.hypot(flat[0] - self.anchor[0], flat[1] - self.anchor[1]) <= LOCK_RELEASE_CM:
            self.locked = False
        self.last = flat
        if not self.locked:
            self.anchor = flat
            return (0.0, 0.0), began
        return (self.anchor[0] - flat[0], self.anchor[1] - flat[1]), began

    def advance(self, p, dt):
        """Advance, the pelvis only: (the drawn pelvis, the event: None, ('blend', blend s, gap cm) or ('refused', gap cm))."""
        if not self.primed:
            self.primed, self.animated, self.drawn, self.drawn_before, self.drawn_dt = True, p, p, p, 0.0
            return p, None
        if dt > LAYER_MAX_DT:
            self.blending, self.offset, self.rate = False, [0.0] * 3, [0.0] * 3
            self.drawn_before, self.animated, self.drawn, self.drawn_dt = self.drawn, p, p, 0.0
            return p, None
        event = None
        if dt > 0.0 and dist(p, self.animated) > max(POP_MIN_CM, POP_SPEED_CMS * dt):
            gap = dist(self.drawn, p)
            if gap > MAX_GAP_CM:
                self.blending, self.offset, self.rate = False, [0.0] * 3, [0.0] * 3
                self.drawn_before, self.animated, self.drawn, self.drawn_dt = self.drawn, p, p, 0.0
                return p, ('refused', gap)
            self.blend_s = min(max(BLEND_S, MAX_BLEND_S), max(BLEND_S, 1.74 * gap / GLIDE_CMS))
            rates = self.drawn_dt > 0.0
            self.offset = [d - q for d, q in zip(self.drawn, p)]
            if rates:
                v = [(d - b) / self.drawn_dt for d, b in zip(self.drawn, self.drawn_before)]
                n = math.sqrt(sum(c * c for c in v))
                self.rate = [c * (CARRY_CMS / n) for c in v] if n > CARRY_CMS else v
            else:
                self.rate = [0.0] * 3
            self.blending, self.blending_s = True, 0.0
            event = ('blend', self.blend_s, gap)
        if not self.blending:
            self.drawn_before, self.animated, self.drawn, self.drawn_dt = self.drawn, p, p, dt
            return p, event
        omega = SETTLE / max(self.blend_s, 0.02)
        for i in range(3):
            self.offset[i], self.rate[i] = decay(self.offset[i], self.rate[i], omega, dt)
        self.blending_s += max(dt, 0.0)
        drawn = tuple(q + o for q, o in zip(p, self.offset))
        most = math.sqrt(sum(o * o for o in self.offset))
        most_rate = math.sqrt(sum(v * v for v in self.rate))
        if (most < 0.05 and most_rate < 0.5) or self.blending_s >= 3.0 * self.blend_s:
            self.blending, self.offset, self.rate = False, [0.0] * 3, [0.0] * 3
        self.drawn_before, self.animated, self.drawn, self.drawn_dt = self.drawn, p, drawn, dt
        return drawn, event


def after_layer(prev, sim, tick, lock=True):
    """The layer over one line's ticks from the body at the end of the line before (`prev`, None: the scene's first line), the layer
    at rest there: what the player still sees (research/103 section 9). Returns the events: ('lock', t, the raw horizontal jump it
    held back, the walk-in), ('blend', t, blend s, gap cm), ('as-is', t, gap cm), and the drawn pelvis's jumps past cw::JudgeMotion's
    limit (('jump', t, cm)), and whether a lock is still held at the line's end."""
    layer = Layer()
    if prev is not None:
        layer.root_lock(prev, 0.0)
        layer.advance(prev, 0.0)
    events, drawn_before, t_before = [], prev, 0.0
    held = None
    limit = jump_limit_cm(tick)
    for i, (t, p) in enumerate(sim):
        if p is None:
            continue
        dt = t - t_before if prev is not None or i > 0 else 0.0
        shift, began = layer.root_lock(p, dt) if lock else ((0.0, 0.0), False)
        if began:
            held = {'kind': 'lock', 't': round(t, 3), 'cm': round(math.hypot(shift[0], shift[1]), 1), 'i': i, 'anchor': layer.anchor}
            events.append(held)
        shifted = (p[0] + shift[0], p[1] + shift[1], p[2])
        drawn, ev = layer.advance(shifted, dt)
        if ev is not None and ev[0] == 'blend':
            events.append({'kind': 'blend', 't': round(t, 3), 'blendS': round(ev[1], 2), 'gap': round(ev[2], 1)})
        elif ev is not None:
            events.append({'kind': 'as-is', 't': round(t, 3), 'gap': round(ev[1], 1)})
        if (ev is None or ev[0] != 'refused') and drawn_before is not None and 0.0 < dt <= LAYER_MAX_DT \
                and dist(drawn, drawn_before) > max(limit, JUMP_SPEED_CMS * dt):
            events.append({'kind': 'jump', 't': round(t, 3), 'cm': round(dist(drawn, drawn_before), 1)})
        if held is not None and 'released' not in held and not layer.locked:
            held['released'] = round(t, 3)
        drawn_before, t_before = drawn, t
    return events, layer.locked


def walk_in(sim, lock, tick, track=None, anims=None):
    """Whether a root lock's body walks back to where it was held (the walk-in played on the spot, the owner's "walking backward"),
    for how long its steps show in place, and when the root reaches the pawn: the animation's root back within the lock's release
    (5 cm), else its nearest approach. `lock`: after_layer's lock event; the anchor is the body before the jump (the pawn)."""
    i0, anchor = lock['i'], lock['anchor']
    flat = lambda p: math.hypot(p[0] - anchor[0], p[1] - anchor[1])
    start = flat(sim[i0][1])
    best_i, best = i0, start
    for j in range(i0, len(sim)):
        if sim[j][1] is None:
            continue
        d = flat(sim[j][1])
        if d < best - 0.5:
            best_i, best = j, d
        if d <= LOCK_RELEASE_CM:
            best_i, best = j, d
            break
    t0, t1 = sim[i0][0], sim[best_i][0]
    approached = start - best
    moving = t1 > t0 and approached / (t1 - t0) >= WALK_IN_MIN_CMS and approached >= 0.5 * start
    out = {'walkIn': bool(moving), 'stepsS': round(t1 - t0, 2) if moving else 0.0, 'arriveS': round(t1, 3), 'arriveCm': round(best, 1),
           'reached': best <= LOCK_RELEASE_CM}
    if track is not None and anims is not None:
        # The animation that walks (the one drawing midway through the steps), at the frame its root reaches the pawn.
        mid = (t0 + t1) / 2.0 if moving else t1
        a = drawing_at(track, mid, anims)
        a['animS'] = round(a['animS'] + (t1 - mid) * a.pop('rate', 1.0), 3)
        anim = anims.get((a['set'], a['seq']))
        a['frame'] = int(round(a['animS'] * (anim.fps if anim is not None else 30.0)))
        out['anim'] = a
    return out


def facing_after(deg, tick=TICK_S):
    """cw::StepSceneFacing for a facing set at once `deg` from the one drawn, at the defaults: ('followed', 0) within the game's own
    gradual turn, ('kept', 0) within worldTurnKeepDeg, else ('eased', the in-view turn's seconds by cw::TurnStepDeg at 60 deg/s)."""
    if deg is None:
        return None, 0.0
    if deg <= max(2.0, 360.0 * tick):
        return 'followed', 0.0
    if deg <= KEEP_DEG:
        return 'kept', 0.0
    left, s = deg, 0.0
    while left > 0.05 and s < 60.0:
        rate = min(max(left * 2.0, EASE_DEGS * 0.2), EASE_DEGS)
        left -= min(left, rate * tick)
        s += tick
    return 'eased', round(s, 2)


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


def predict_conversation(conv, lines, anims, tick=TICK_S, max_states=6, stage=None, path=None, after=True, rigs=None, owner_tag=None):
    """Every predicted pop of one conversation: [{line, actor, kind, t, cm|deg, best, class, cut, paths}], its lines, its starts.
    `stage`: {node: (x, y, z, yaw)} of the conversation's stage (the plain scan's start record; without it a re-stage onto another
    node has no turn and no distance). `path`: the lines a play showed, in order (only those, each following the one before).
    `after`: also what the layer leaves visible (kind 'after': its root locks with their walk-ins, blends, gaps drawn as is, the
    drawn body's jumps; each facing's `after`), research/103 section 9."""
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
    # Each person's mesh (the rig census, research/103 section 10): their animations as that mesh draws them, and the verdict.
    rig_of, anims_of = {}, {}
    for actor in actors:
        rec, cls, verdict = actor_rig(actor, rigs, owner_tag, conv.get('package'))
        family = rig_family((rec or {}).get('mesh'))
        if verdict == 'known' and family in MACHINES and any(s in HUMAN_SETS for f in facts.values() if actor in f['tracks'] for s in track_sets(f['tracks'][actor])):
            verdict = 'rig unknown'  # a machine playing a human set: its own drivers (the sabotaged mech, research/103 section 10)
        sets = {norm(s) for f in facts.values() if actor in f['tracks'] for s, _ in track_needs(f['tracks'][actor])}
        if verdict == 'mesh unknown' and sets and all(non_humanoid(s) for s in sets):
            verdict = 'rig unknown'  # no mesh found and only a non-humanoid's sets (ME3's reapers, an elcor): not a human body
        if actor == 'speaker' and conv.get('game') in ('LE2', 'LE3'):
            # A sequel track with no m_nmFindActor (the scanner names it the line's speaker, ME1's default since 59a6c847): whom it
            # drives on ME2 and ME3 is not known (research/103 section 10; 2,489 of ME3's pops, 2 of ME2's). Listed, not counted.
            verdict = 'actor unknown'
        rig_of[actor] = {'verdict': verdict, 'family': family, 'class': cls}
        anims_of[actor] = RigAnims(anims, rec, rigs['rotationOnly']) if verdict == 'known' and rec else anims

    def run(n, actor, state):
        key = (n, actor, state)
        if key not in runs:
            runs[key] = run_line(facts[n]['tracks'][actor], facts[n]['length'], anims_of.get(actor, anims), tick, state)
        return runs[key]

    def out_body(n, actor):
        came = incoming[n].get(actor, set())
        if actor not in facts[n]['tracks']:
            return {pass_through(s, facts[n]['length'], anims_of.get(actor, anims)) for s in came}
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
            worst_way = None
            for s in (came or {None}):
                first, sim, _ = run(n, actor, s)
                if s is not None and s[0] is not None and first is not None:
                    starts_at.append(dist(first, s[0]))
                    if worst_way is None or starts_at[-1] > worst_way[0]:
                        worst_way = (starts_at[-1], s, sim)
                elif worst_way is None:
                    worst_way = (0.0, s, sim)
                for ev in jump_runs(sim, limit, tick):
                    k = round(ev['t'], 2)
                    if k not in inside or ev['tickCm'] > inside[k]['tickCm']:
                        inside[k] = ev
            start_pop = None
            if starts_at:
                worst, best = max(starts_at), min(starts_at)
                if worst > limit:
                    start_pop = {'line': n, 'actor': actor, 'kind': 'start', 't': 0.0, 'cm': round(worst, 1), 'best': round(best, 1),
                                 'tickCm': round(worst, 1), 'class': pose_class(worst, tick), 'cut': near_cut(line, 0.0, 0.1 + tick),
                                 'paths': len(starts_at)}
                    pops.append(start_pop)
            key_pops = []
            for _, ev in sorted(inside.items()):
                cls = pose_class(ev['tickCm'], tick)  # what the layer does is decided pose by pose
                key_pops.append({'line': n, 'actor': actor, 'kind': 'key', 't': ev['t'], 'tEnd': ev['tEnd'], 'ticks': ev['ticks'],
                                 'cm': ev['cm'], 'best': ev['cm'], 'tickCm': ev['tickCm'], 'class': cls,
                                 'cut': near_cut(line, ev['t'], 0.1 + tick), 'paths': 1})
            pops.extend(key_pops)
            if worst_way is not None:
                # The jumps past 3 m: what the body does around them (research/103 section 11: a scene change, a real move, a shuffle).
                _, s, sim = worst_way
                for p in ([start_pop] if start_pop is not None else []) + key_pops:
                    if max(p['cm'], p.get('tickCm', 0.0)) > MAX_GAP_CM:
                        p['far'] = far_features(p, s[0] if s else None, sim)
            if worst_way is not None and after:
                # After the layer (the worst way into the line): what the player still sees of this person's body.
                _, s, sim = worst_way
                events, held_end = after_layer(s[0] if s else None, sim, tick)
                track = line_track(facts[n]['tracks'][actor], s, tick)
                for ev in events:
                    pop = start_pop if ev['t'] <= 1.5 * tick and start_pop is not None else \
                        next((p for p in key_pops if p['t'] - 1.5 * tick <= ev['t'] <= p['tEnd'] + 1.5 * tick), None)
                    rec = {'line': n, 'actor': actor, 'kind': 'after', 'what': ev['kind'], 't': ev['t'],
                           'cut': near_cut(line, ev['t'], 0.1 + tick), 'of': pop['kind'] if pop else None}
                    for f in ('cm', 'blendS', 'gap', 'released'):
                        if f in ev:
                            rec[f] = ev[f]
                    if ev['kind'] == 'lock':
                        rec['walk'] = walk_in(sim, ev, tick, track, anims_of.get(actor, anims))
                        if pop is not None:
                            pop['walkIn'] = rec['walk']
                    if pop is not None:
                        pop.setdefault('after', []).append(ev['kind'])
                    pops.append(rec)
                if held_end:
                    pops.append({'line': n, 'actor': actor, 'kind': 'after', 'what': 'held', 't': round(sim[-1][0], 3) if sim else 0.0,
                                 'cut': False, 'of': None})
        for actor, keys in facts[n]['facings'].items():
            states = set(incoming_face[n].get(actor, set())) or {None}
            for k in keys:
                t = float(k.get('t') or 0.0)
                steps = [face_step(s, k, yaws) for s in states]
                degs = sorted(d for _, d, _, _ in steps if d is not None)
                moved = sorted({f for _, _, r, f in steps if r and f})
                if degs and degs[-1] >= 1.0 and not (n in starts and t <= 0.1 and all(s is None for s in states)):
                    what, turn_s = facing_after(degs[-1], tick)
                    pops.append({'line': n, 'actor': actor, 'kind': 'facing', 't': round(t, 3), 'deg': round(degs[-1], 1),
                                 'best': round(degs[0], 1), 'class': facing_class(degs[-1], tick), 'cut': near_cut(line, t),
                                 'paths': len(degs), 'assumed': any(s is None for s in states), 'after': what, 'turnS': turn_s})
                if moved:
                    pops.append({'line': n, 'actor': actor, 'kind': 'restage', 't': round(t, 3), 'node': norm(k.get('node')), 'from': moved,
                                 'cut': near_cut(line, t), 'paths': len(moved),
                                 'm': place_distance(nodes_at, moved, norm(k.get('node')))})
                states = {s for s, _, _, _ in steps}
    for p in pops:
        r = rig_of.get(p['actor'])
        if r is not None and r['verdict'] is not None:
            p['rig'], p['family'] = r['verdict'], r['family']
    classify_far(pops)
    return merge_squad(pops), nodes, starts


# ---- The jumps past 3 m: what they are (research/103 section 11) ---------------------------------------------------------------
FAR_WALK_CM = 100.0          # a real move: the body walks at least this far ...
FAR_WALK_CMS = 50.0          # ... at least this fast on average, within FAR_WINDOW_S of the jump
FAR_WINDOW_S = 4.0
FAR_AWAY_CM = 250.0          # an exit reset: the body before stood this far off the pawn, after it is back within FAR_HOME_CM
FAR_HOME_CM = 100.0
FAR_ELSEWHERE_CM = 1000.0    # a scene change: a jump this far is another place
FAR_TOGETHER_S = 0.15        # ... or, at a cut, another person jumps at least ROOT_LOCK_CM within this of it


def far_features(pop, before, sim):
    """The body around a jump past 3 m (component space, the pawn at the origin): how far off the pawn before and after, and whether
    it walks (toward where it stood: a walk-in from elsewhere; away from where it lands: an exit that the next pose resets)."""
    flat = lambda a, b: math.hypot(a[0] - b[0], a[1] - b[1])
    pts = [(t, p) for t, p in sim if p is not None]
    if not pts:
        return {}
    if pop['kind'] == 'start':
        b, a, t0, t1 = before, pts[0][1], 0.0, pts[0][0]
    else:
        i1 = min(range(len(pts)), key=lambda i: abs(pts[i][0] - pop.get('tEnd', pop['t'])))
        i0 = max(0, min(range(len(pts)), key=lambda i: abs(pts[i][0] - pop['t'])) - 1)
        b, a, t0, t1 = pts[i0][1], pts[i1][1], pts[i0][0], pts[i1][0]
    if b is None or a is None:
        return {}
    out = {'offBefore': round(math.hypot(b[0], b[1]), 1), 'offAfter': round(math.hypot(a[0], a[1]), 1), 'dz': round(a[2] - b[2], 1)}
    # After the jump: the body's net walk back toward where it stood (a walk-in from elsewhere).
    post = [(t, p) for t, p in pts if t1 <= t <= t1 + FAR_WINDOW_S]
    if len(post) > 1:
        gained = flat(a, b) - min(flat(p, b) for _, p in post)
        span = max(1e-3, post[min(range(len(post)), key=lambda i: flat(post[i][1], b))][0] - t1)
        out['walkBack'] = round(gained, 1) if gained >= FAR_WALK_CM and gained / span >= FAR_WALK_CMS else 0.0
    # Before it (in the line): the body's net walk away from where it lands (an exit, reset by the jump).
    pre = [(t, p) for t, p in pts if t0 - FAR_WINDOW_S <= t <= t0]
    if len(pre) > 1:
        left = max(flat(p, a) for _, p in pre) - flat(b, a)
        far_i = max(range(len(pre)), key=lambda i: flat(pre[i][1], a))
        span = max(1e-3, t0 - pre[far_i][0])
        out['walkAway'] = round(-left, 1) if -left >= FAR_WALK_CM and -left / span >= FAR_WALK_CMS else 0.0
    return out


def classify_far(pops):
    """Each jump past 3 m as one of three (research/103 section 11), from the data around it:
      scene change  a cut to another place: at a camera cut with another person jumping at least ROOT_LOCK_CM within FAR_TOGETHER_S,
                    or a jump past FAR_ELSEWHERE_CM (10 m: no conversation's space), or a re-stage onto a node that far
      move          a real move: the body walks back from the far place to where it stood (a walk-in from elsewhere), or walked away
                    before the jump (an exit the next pose resets), or stood FAR_AWAY_CM off its pawn and lands home (an exit's end)
      shuffle       the rest: one person put elsewhere within the conversation's space, standing
    Sets pop['farKind'] and pop['farWhy']."""
    far = [p for p in pops if 'far' in p]
    for p in far:
        f = p['far']
        size = max(p['cm'], p.get('tickCm', 0.0))
        t = p['t'] if p['kind'] == 'key' else 0.0
        together = [q for q in pops if q is not p and q['line'] == p['line'] and q['actor'] != p['actor'] and q['kind'] in ('start', 'key')
                    and max(q.get('cm', 0.0), q.get('tickCm', 0.0)) >= ROOT_LOCK_CM and abs((q['t'] if q['kind'] == 'key' else 0.0) - t) <= FAR_TOGETHER_S]
        restage = [q for q in pops if q['kind'] == 'restage' and q['line'] == p['line'] and q['actor'] == p['actor']
                   and abs(q['t'] - t) <= FAR_TOGETHER_S and (q.get('m') or 0.0) * 100.0 >= FAR_ELSEWHERE_CM]
        if size >= FAR_ELSEWHERE_CM or restage:
            p['farKind'], p['farWhy'] = 'scene change', 'past 10 m' if size >= FAR_ELSEWHERE_CM else 'a re-stage onto a node 10 m away'
        elif p.get('cut') and together:
            p['farKind'], p['farWhy'] = 'scene change', f'at a cut, {len({q["actor"] for q in together}) + 1} people jump together'
        elif f.get('walkBack'):
            p['farKind'], p['farWhy'] = 'move', f'walks {f["walkBack"]:.0f} cm back after it (a walk-in from elsewhere)'
        elif f.get('walkAway'):
            p['farKind'], p['farWhy'] = 'move', f'walked {f["walkAway"]:.0f} cm away before it (an exit, reset)'
        elif f.get('offBefore', 0.0) >= FAR_AWAY_CM and f.get('offAfter', 1e9) <= FAR_HOME_CM:
            p['farKind'], p['farWhy'] = 'move', 'stood far off its pawn, lands home (the end of a walk)'
        else:
            p['farKind'], p['farWhy'] = 'shuffle', 'one person put elsewhere, standing'


def merge_squad(pops):
    """A line that acts on every squadmate (hench_garrus, hench_tali, ... one track each: whoever the player brought) is one person's
    pop in any play: the squadmates' identical pops become one, actor 'hench_*' (research/103)."""
    out, seen = [], {}
    for p in pops:
        if not p['actor'].startswith('hench_'):
            out.append(p)
            continue
        key = (p['line'], p['kind'], p['t'], p.get('cm'), p.get('deg'), p.get('node'), p.get('what'), p.get('gap'))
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


def counted(pops):
    """The pops the totals count: a body pop of a person whose rig the census can't compose (research/103 section 10) is listed,
    never counted; facings (the pawn's) always are."""
    return [p for p in pops if not (p.get('rig') in UNCOUNTED and p['kind'] in ('start', 'key', 'after'))]


def summarise(game, convs, lines, anims, tick, world=None, stages=None, rigs=None, owners=None):
    rows = []
    for name, conv in sorted(convs.items()):
        key = scene_key(name)
        every, nodes, starts = predict_conversation(conv, lines, anims, tick, stage=(stages or {}).get(key), rigs=rigs,
                                                    owner_tag=(owners or {}).get(key))
        pops = counted(every)
        pose = [p for p in pops if p['kind'] in ('start', 'key')]
        facing = [p for p in pops if p['kind'] == 'facing']
        first = starts  # the opening's lines (never measured; kept apart in `afterLater`)
        rows.append({
            'id': f'{game}:{key}', 'key': key, 'conversation': name, 'package': conv.get('package'), 'lines': len(nodes),
            'world': None if world is None else world.get(key),
            'pops': every, 'score': scene_score(pops),
            'rigUnknown': sum(1 for p in every if p.get('rig') in UNCOUNTED and p['kind'] in ('start', 'key')),
            'rigs': {p['actor']: (p.get('rig'), p.get('family')) for p in every if p.get('rig')},
            'start': sum(1 for p in pose if p['kind'] == 'start'), 'inLine': sum(1 for p in pose if p['kind'] == 'key'),
            'classes': dict(collections.Counter(p['class'] for p in pose)),
            'facings': dict(collections.Counter(p['class'] for p in facing)),
            'restages': sum(1 for p in pops if p['kind'] == 'restage'),
            'maxCm': max((p['cm'] for p in pose), default=0.0), 'maxDeg': max((p['deg'] for p in facing), default=0.0),
            'atCut': sum(1 for p in pose + facing if p.get('cut')),
            'after': after_counts(pops), 'afterLater': after_counts([p for p in pops if p['line'] not in first]),
        })
    return rows


def after_counts(pops):
    """What the layer leaves visible in a scene (research/103 section 9): gaps drawn as is, the drawn body's jumps, blends over 1 s,
    root locks (with a walk-in played on the spot: how many, their steps' seconds), locks still held as a line ends, facings eased
    in view (and their seconds), followed or kept."""
    after = [p for p in pops if p['kind'] == 'after']
    locks = [p for p in after if p['what'] == 'lock']
    walks = [p['walk'] for p in locks if (p.get('walk') or {}).get('walkIn')]
    eased = [p for p in pops if p['kind'] == 'facing' and p.get('after') == 'eased']
    return {
        'asIs': sum(1 for p in after if p['what'] == 'as-is'),
        'jumps': sum(1 for p in after if p['what'] == 'jump'),
        'blends': sum(1 for p in after if p['what'] == 'blend'),
        'blendsOver1s': sum(1 for p in after if p['what'] == 'blend' and p.get('blendS', 0) > 1.0),
        'locks': len(locks), 'locksAtStart': sum(1 for p in locks if p.get('of') == 'start'),
        'walkIns': len(walks), 'walkInsAtStart': sum(1 for p in locks if p.get('of') == 'start' and (p.get('walk') or {}).get('walkIn')),
        'stepsS': round(sum(w['stepsS'] for w in walks), 2), 'maxStepsS': max((w['stepsS'] for w in walks), default=0.0),
        'held': sum(1 for p in after if p['what'] == 'held'),
        'eased': len(eased), 'easedPastMeasure': sum(1 for p in eased if p['class'] == 'jump'),
        'easedS': round(sum(p.get('turnS', 0.0) for p in eased), 2),
        'followed': sum(1 for p in pops if p['kind'] == 'facing' and p.get('after') == 'followed'),
        'kept': sum(1 for p in pops if p['kind'] == 'facing' and p.get('after') == 'kept'),
    }


def visible_after(counts):
    """The ledger's `pose-jump` after the layer (research/103 section 9): a line after the first where the player still sees the
    layer's limits: a gap drawn as is, a blend over 1 s, or a facing eased in view past the measure. (The drawn body's own fast
    moves, `jumps`, are counted apart: an authored move a little past 3 m/s, which the layer leaves as the game draws it.)"""
    return bool(counts['asIs'] or counts['blendsOver1s'] or counts['easedPastMeasure'])


def distribution(rows, tick):
    lines = []
    shown = [dict(r, pops=counted(r['pops'])) for r in rows if r['world'] is not False]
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
    lines += rig_report(rows)
    lines += after_report(shown)
    return lines


def rig_report(rows):
    """The people by rig (research/103 section 10): whose bodies the census composes on their own mesh, and what it leaves out."""
    shown = [r for r in rows if r['world'] is not False]
    people = collections.Counter()
    fams = collections.Counter()
    for r in shown:
        for actor, (verdict, family) in (r.get('rigs') or {}).items():
            people[verdict] += 1
            fams[(verdict, family)] += 1
    if not people:
        return ['rigs: no rig census (--rigs): every person taken as a human rig']
    out = [f'rigs (the people of the scenes counted, by their placed pawn\'s mesh; --rigs): ' + ', '.join(f'{k} {v}' for k, v in people.most_common())]
    out.append('  by family: ' + ', '.join(f'{f or "?"} {v}' + ('' if k == 'known' else f' ({k})') for (k, f), v in sorted(fams.items(), key=lambda kv: -kv[1])))
    unk = [r for r in shown if r.get('rigUnknown')]
    out.append(f'  pose pops of a rig the census can\'t compose (listed, not counted): {sum(r["rigUnknown"] for r in unk)} in {len(unk)} scenes')
    return out


def after_report(shown):
    """The distribution after the layer (research/103 section 9): totals over the scenes, and over the lines after each scene's first."""
    out = ['after the layer at its defaults (a port of ik::inertial and cw::StepSceneFacing over each line\'s pelvis, the worst way in; '
           'lines after the first / all):']
    for label, key, what in (
            ('drawn as is', 'asIs', 'a gap over 3 m after the root lock: a visible teleport'),
            ('blends over 1 s', 'blendsOver1s', 'a body gliding at 2.5 m/s for over a second'),
            ('root locks', 'locks', 'the body held where it stood'),
            ('  of them at a line start', 'locksAtStart', ''),
            ('  with a walk-in on the spot', 'walkIns', 'the root walking back to the pawn while the body stays: legs stepping in place'),
            ('  at a line start', 'walkInsAtStart', ''),
            ('locks held as a line ends', 'held', 'the walk-in ended short of the pawn (more than 5 cm): held into the next line'),
            ('facings eased in view', 'eased', 'turned at up to 60 deg/s where the player sees them (the worst case)'),
            ('  past the measure (15 deg)', 'easedPastMeasure', ''),
            ('facings followed at once', 'followed', 'within the game\'s own gradual turn (max(2, 360 deg/s x the tick))'),
            ('drawn fast moves', 'jumps', 'the drawn pelvis past 3 m/s a tick: authored moves the layer leaves'),
    ):
        later = sum(r['afterLater'][key] for r in shown)
        total = sum(r['after'][key] for r in shown)
        scenes = sum(1 for r in shown if r['afterLater'][key])
        out.append(f'  {label:<30} {later:6d} / {total:6d} in {scenes:4d} scenes' + (f': {what}' if what else ''))
    steps = sum(r['afterLater']['stepsS'] for r in shown)
    longest = max((r['afterLater']['maxStepsS'] for r in shown), default=0.0)
    eased_s = sum(r['afterLater']['easedS'] for r in shown)
    out.append(f'  steps on the spot: {steps:.0f} s over the walk-ins (the longest {longest:.1f} s); eased turns in view: {eased_s:.0f} s')
    out.append(f'  scenes with something still visible (the ledger\'s pose-jump after the layer: drawn as is, a blend over 1 s or a facing '
               f'eased past the measure, on a line after the first): {sum(1 for r in shown if visible_after(r["afterLater"]))} of {len(shown)}')
    return out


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


def load_owners(scans):
    """{scene key: the owner's tag} from the plain scan's start records (`ownerTag`): who 'owner' is in a conversation's tracks."""
    owners = {}
    paths = []
    for a in scans or []:
        paths.extend(sorted(glob.glob(os.path.join(a, '*.jsonl'))) if os.path.isdir(a) else [a])
    for path in paths:
        with open(path, encoding='utf-8') as f:
            for text in f:
                if not text.startswith('{"kind":"start"'):
                    continue
                r = json.loads(text)
                if r.get('conv') and r.get('ownerTag') and r['ownerTag'] != 'None':
                    owners.setdefault(scene_key(r['conv']), r['ownerTag'])
    return owners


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
    rigs = load_rigs(options(argv, '--rigs')) if options(argv, '--rigs') else None
    rows = summarise(game, convs, lines, anims, tick, world, stages, rigs, load_owners(options(argv, '--scans')))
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
        w.writerow(('id', 'line', 'actor', 'kind', 't', 'cm', 'best', 'deg', 'class', 'cut', 'paths', 'after'))
        for r in rows:
            for p in r['pops']:
                if p['kind'] == 'after':
                    continue  # (walkins.csv and census.jsonl hold them)
                after = p.get('after')
                w.writerow([r['id'], p['line'], p['actor'], p['kind'], p['t'], p.get('cm', ''), p.get('best', ''), p.get('deg', ''),
                            p.get('class', ''), p.get('cut', ''), p.get('paths', ''), '|'.join(after) if isinstance(after, list) else after or ''])
    with open(os.path.join(folder, 'walkins.csv'), 'w', encoding='utf-8', newline='') as f:
        # Every root lock with what its walk-in does (STAGE1's "skip the walk-in": start the line's animation at `frame` of
        # `set`.`seq`, where the root reaches the pawn): research/103 section 9.
        w = csv.writer(f)
        w.writerow(('id', 'line', 'actor', 'of', 't', 'heldCm', 'walkIn', 'stepsS', 'arriveS', 'arriveCm', 'reached', 'set', 'seq',
                    'animS', 'frame', 'released', 'cut', 'world', 'rig'))
        for r in rows:
            for p in r['pops']:
                if p['kind'] != 'after' or p['what'] != 'lock':
                    continue
                wk = p.get('walk') or {}
                a = wk.get('anim') or {}
                w.writerow([r['id'], p['line'], p['actor'], p.get('of') or '', p['t'], p.get('cm', ''), wk.get('walkIn', ''),
                            wk.get('stepsS', ''), wk.get('arriveS', ''), wk.get('arriveCm', ''), wk.get('reached', ''), a.get('set', ''),
                            a.get('seq', ''), a.get('animS', ''), a.get('frame', ''), p.get('released', ''), p.get('cut', ''), r['world'],
                            p.get('rig', '')])
    far_rows = write_far(rows, folder)
    report += far_report(far_rows)
    with open(os.path.join(folder, 'report.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(report) + '\n')
    print('\n'.join(report))
    print(f'-> {folder} (census.jsonl, census.csv, pops.csv, walkins.csv, far.csv, far-scenes.csv, report.txt: game data, keep it in scratch)')
    return 0


def write_far(rows, folder):
    """far.csv (every jump past 3 m with its kind and why) and far-scenes.csv (each scene shown in the world with one: its kinds),
    research/103 section 11. Returns the per-scene rows."""
    scenes = []
    with open(os.path.join(folder, 'far.csv'), 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f)
        w.writerow(('id', 'line', 'actor', 'kind', 't', 'cm', 'farKind', 'farWhy', 'cut', 'offBefore', 'offAfter', 'dz', 'walkBack',
                    'walkAway', 'world', 'rig'))
        for r in rows:
            for p in r['pops']:
                if not p.get('farKind'):
                    continue
                fe = p.get('far') or {}
                w.writerow([r['id'], p['line'], p['actor'], p['kind'], p['t'], max(p['cm'], p.get('tickCm', 0.0)), p['farKind'], p['farWhy'],
                            p.get('cut', ''), fe.get('offBefore', ''), fe.get('offAfter', ''), fe.get('dz', ''), fe.get('walkBack', ''),
                            fe.get('walkAway', ''), r['world'], p.get('rig', '')])
            far = [p for p in counted(r['pops']) if p.get('farKind')]
            if far and r['world'] is not False:
                kinds = collections.Counter(p['farKind'] for p in far)
                scenes.append({'id': r['id'], 'far': len(far), 'kinds': dict(kinds),
                               'kind': kinds.most_common(1)[0][0] if len(kinds) == 1 else 'mixed: ' + '+'.join(sorted(kinds))})
    with open(os.path.join(folder, 'far-scenes.csv'), 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f)
        w.writerow(('id', 'far', 'kind', 'scene change', 'move', 'shuffle'))
        for s in scenes:
            w.writerow([s['id'], s['far'], s['kind'], s['kinds'].get('scene change', 0), s['kinds'].get('move', 0), s['kinds'].get('shuffle', 0)])
    return scenes


def far_report(scenes):
    pops = collections.Counter()
    with_kind = collections.Counter()
    for s in scenes:
        pops.update(s['kinds'])
        for k in s['kinds']:
            with_kind[k] += 1
    single = collections.Counter(s['kind'] for s in scenes if not s['kind'].startswith('mixed'))
    return [f'the jumps past 3 m (before the layer; research/103 section 11): {sum(pops.values())} in {len(scenes)} scenes shown in the world',
            '  ' + ', '.join(f'{k}: {pops[k]} jumps in {with_kind[k]} scenes ({single[k]} scenes only that)' for k in ('scene change', 'move', 'shuffle')),
            f'  scenes with more than one kind: {sum(1 for s in scenes if s["kind"].startswith("mixed"))}']


def scene(argv):
    census = option(argv, '--census')
    scans = options(argv, '--scans')
    rig_files = options(argv, '--rigs')
    want = [a for a in argv if not a.startswith('--') and a not in (census, option(argv, '--tick')) and a not in scans and a not in rig_files]
    if not census or not want:
        sys.exit('scene --census <.jsonl> <scene key> [--scans <scan folder>] [--rigs <rig census .jsonl ...>]')
    tick = float(option(argv, '--tick', TICK_S))
    convs, lines, anims, _ = load(census)
    stages = load_stages(scans)
    rigs = load_rigs(rig_files) if rig_files else None
    owners = load_owners(scans)
    for name, conv in sorted(convs.items()):
        if scene_key(name) != want[0].lower():
            continue
        pops, nodes, starts = predict_conversation(conv, lines, anims, tick, stage=stages.get(scene_key(name)), rigs=rigs,
                                                   owner_tag=owners.get(scene_key(name)))
        print(f'{name}: {len(nodes)} lines with a matinee, starts {sorted(starts)}')
        rig_of = {}
        for p in pops:
            if p.get('rig'):
                rig_of[p['actor']] = f"{p['rig']} ({p.get('family') or '?'})"
        if rig_of:
            print('  rigs: ' + ', '.join(f'{a} {v}' for a, v in sorted(rig_of.items())))
        order = sorted(nodes, key=lambda n: (n[0], int(n[1:])))
        for n in order:
            mine = [p for p in pops if p['line'] == n]
            nxt = ', '.join(sorted(nodes[n]['next'], key=lambda m: (m[0], int(m[1:]))))
            print(f'  {n} ({nodes[n]["line"]["length"]:.2f} s; next {nxt or "-"})')
            for p in sorted(mine, key=lambda p: p['t']):
                if p['kind'] == 'after':
                    wk = p.get('walk') or {}
                    what = {'lock': f"held {p.get('cm', 0):.0f} cm" + (f", a walk-in on the spot for {wk['stepsS']:.2f} s, the root at the pawn "
                                                                     f"at {wk['arriveS']:.2f} s ({(wk.get('anim') or {}).get('seq')} frame "
                                                                     f"{(wk.get('anim') or {}).get('frame')})" if wk.get('walkIn') else ', no walk-in'),
                            'blend': f"blended over {p.get('blendS', 0):.2f} s (gap {p.get('gap', 0):.0f} cm)",
                            'as-is': f"drawn as is (gap {p.get('gap', 0):.0f} cm)", 'jump': f"the drawn body moves {p.get('cm', 0):.0f} cm a tick",
                            'held': 'still held as the line ends'}.get(p['what'], p['what'])
                    print(f"     {p['t']:6.2f} s {p['actor']:<20} after    {what}{'  at a cut' if p.get('cut') else ''}")
                    continue
                size = f"{p['cm']:.0f} cm (best path {p['best']:.0f})" if 'cm' in p else f"{p['deg']:.0f} deg (best {p['best']:.0f})" if 'deg' in p \
                    else f"onto {p['node']} from {'/'.join(p['from'])}" + (f" ({p['m']:.2f} m)" if p.get('m') is not None else '')
                extra = f"  after: {p['after']}" + (f" {p['turnS']:.1f} s" if p.get('turnS') else '') if p['kind'] == 'facing' else ''
                print(f"     {p['t']:6.2f} s {p['actor']:<20} {p['kind']:<8} {size}  {p.get('class') or ''}{'  at a cut' if p.get('cut') else ''}{extra}")
    return 0


# ---- Calibration: the census against what the game measured -------------------------------------------------------------------

LOG_LINE = re.compile(r'^\[(\d\d):(\d\d):(\d\d)\.(\d\d\d)\] \[\w+\] ?(.*)$')
BEGINS = re.compile(r'conversation world: conversation (\d+) \(BioConversation (\S+)\) begins: shown in the world')
ENDS = re.compile(r'conversation world: conversation (\d+) ends')
# (ME1 writes `convo:` where the sequels write `conversation world:`, the rest of these lines in their wording.)
JUMP = re.compile(r'(?:conversation world|convo): pose jump: (\S+) (.+?) in one tick of (\d+) ms \(at ([\d.]+) s, entry (-?\d+) \(([\d.]+) s into it\), shot (\d+)')
PART = re.compile(r'(yaw|place|pelvis|head) (\d+) (deg|cm)')
CONTINUITY = re.compile(r'(?:conversation world|convo): continuity: conversation (\d+): .*?the facing (on|off) \(worldTurn\).*?the pose blend (on|off)')
FACING = re.compile(r'conversation world: facing: (\S+) at ([\d.]+) s \(entry (-?\d+), shot (\d+)\): (facing kept|facing held|facing eased|facing cheat dropped|facing deferred): '
                    r"the scene's facing (-?[\d.]+) deg(?: at once)?, (-?[\d.]+) deg from the one drawn")

# ME1's own lines (game/ConversationWorld.cpp, ConversationContinuityLe1.inc; research/69 item 49): its begin line (with the owner's
# pawn), the pose stage's absorbed events (where the sequels have the trail ring), its facings with the drawn yaw, each person's tag
# and owner at a line's end, each line's start and speaker, a seated person, the status the runner polls, the bodies the blend took.
ME1_BEGINS = re.compile(r'convo: conversation (\d+) began: BioConversation (\S+) \(owner (\S+?), .*\); shown in the world')
ME1_ABSORBED = re.compile(r'convo: absorbed: (\S+) (root lock|pose blend|refused): pelvis (\d+) cm, (\S+) (\d+) cm / (\d+) deg, gap (\d+) cm, '
                          r'blend ([\d.]+) s \(at ([\d.]+) s, entry (-?\d+) \(([\d.]+) s into it\), shot (\d+)')
ME1_FACING = re.compile(r"convo: facing: (\S+) at ([\d.]+) s \(entry (-?\d+), shot (\d+)\): ([a-z -]+?): the scene's facing (-?[\d.]+) deg at once, "
                        r'(-?[\d.]+) deg from the one drawn \((-?[\d.]+)\)(.*)$')
ME1_TAG = re.compile(r'; tag (\S+)( \(the owner\))?\s*$')
ME1_LINE = re.compile(r'convo: at ([\d.]+) s the line: "([^:"]*):')
ME1_SPEAKS = re.compile(r'convo: at ([\d.]+) s (\S+) speaks to ')
ME1_SEATED = re.compile(r"convo: (\S+)'s body keeps the scene's facing for the player: seated")
ME1_STATUS = re.compile(r'convo: mode world; .*?conversation (\d+) \(BioConversation [^)]*\), ([\d.]+) s, .*?entry (-?\d+)')
ME1_BODIES = re.compile(r'convo: pose blend: conversation (\d+): (\d+) bodies through the inertial blend')
# The scene's own words among ME1's facing decisions (a re-face and the way home are ME1's rules, a timed-out ease repeats a word).
ME1_WORDS = ('facing kept', 'facing held', 'facing eased', 'facing cheat dropped', 'facing deferred', 'facing out of sight')
LINE_LAG_S = 0.15            # a line's text is logged up to a tick after its entry became current

# Who a log's display name is in a conversation's tracks (the sequels' names: DisplayName, else the pawn's object name). A trail
# from the ring names the tag itself (its people's `tag`).
NAME_TAGS = {
    'jacob': ('hench_leading', 'procer_leading', 'leading'),
    'wilson': ('hench_wilson', 'procer_wilson', 'wilson'),
    'miranda': ('hench_vixen', 'procer_vixen', 'vixen'),
    # The catwalk's sabotaged mech (procer_leading_intro_d's cin_SecurityMech3: lane POSE1's 12-22 cm at each of its lines).
    'sabotagedmech': ('cin_securitymech3', 'cin_securitymech2', 'cin_securitymech1'),
}


def actor_candidates(name, conv_key, tag=None, owner=False, speaker=False):
    """The census actors (a track's m_nmFindActor, lower case) a measured person may be: the trail's tag first, then the names'
    tags, then the conversation's owner when one of those tags begins its key (procer_vixen_intro_d's owner is procer_vixen) or the
    log says so (ME1's `(the owner)`), then `speaker` when the person speaks the line (ME1's census names a track without a
    m_nmFindActor so)."""
    n = norm(name)
    out = []
    if tag and tag != '-':
        out.append(norm(tag))
    for who, tags in NAME_TAGS.items():
        if who in n:
            out.extend(tags)
            if any(conv_key.startswith(t) for t in tags):
                out.append('owner')
    if (tag and tag != '-' and conv_key.startswith(norm(tag))) or owner:
        out.append('owner')
    if speaker:
        out.append('speaker')
    return out


def read_logs(paths):
    """Each conversation of the logs: {'conversation', 'key', 'facingOn', 'blendOn', 'jumps': [...], 'facings': [...]}; an ME1 log's
    (LE1MEVR.log: `convo:` lines) also its absorbed events and facings as the trail ring gives them (finish_le1)."""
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
                continue
            if b := ME1_BEGINS.search(msg):
                # (An ME1 session keeps LE1MEVR.log in its own folder; one launch plays a scene off and on: each by its number.)
                current[b.group(1)] = {'source': f"{os.path.basename(os.path.dirname(os.path.abspath(path)))} #{b.group(1)}", 'number': b.group(1),
                                       'conversation': b.group(2), 'key': scene_key(b.group(2)), 'facingOn': None, 'blendOn': None,
                                       'jumps': [], 'facings': [], 'entries': set(), 'game': 'LE1', 'owner': b.group(3), 'absorbed': [],
                                       'words': [], 'lineStarts': [], 'speaks': [], 'status': [], 'seated': set(), 'tags': {}, 'bodies': None,
                                       'nobodySampled': False}
                plays.append(current[b.group(1)])
                continue
            if c := CONTINUITY.search(msg):
                if c.group(1) in current:
                    current[c.group(1)]['facingOn'] = c.group(2) == 'on'
                    current[c.group(1)]['blendOn'] = c.group(3) == 'on'
                    if current[c.group(1)].get('game') == 'LE1' and msg.rstrip().endswith('; nobody sampled'):
                        current[c.group(1)]['nobodySampled'] = True  # the measure saw nobody (the conversation's pawns not drawn)
                continue
            if not current:
                continue
            if (s := ME1_STATUS.search(msg)) and s.group(1) in current:
                current[s.group(1)]['status'].append((int(s.group(3)), float(s.group(2))))
                continue
            if (s := ME1_BODIES.search(msg)) and s.group(1) in current:
                current[s.group(1)]['bodies'] = int(s.group(2))
                continue
            play = current[max(current, key=int)]
            le1 = play.get('game') == 'LE1'
            tag = ME1_TAG.search(msg) if le1 else None
            if j := JUMP.search(msg):
                parts = {p: float(v) for p, v, _ in PART.findall(j.group(2))}
                play['jumps'].append({'who': j.group(1), 'parts': parts, 'tickMs': float(j.group(3)), 'at': float(j.group(4)),
                                      'entry': int(j.group(5)), 'intoLine': float(j.group(6)), 'shot': int(j.group(7)),
                                      'tag': tag.group(1) if tag else None, 'owner': bool(tag and tag.group(2))})
                play['entries'].add(int(j.group(5)))
            elif f := FACING.search(msg):
                play['facings'].append({'who': f.group(1), 'at': float(f.group(2)), 'entry': int(f.group(3)), 'what': f.group(5),
                                        'deg': abs(float(f.group(7)))})
                play['entries'].add(int(f.group(3)))
            elif not le1:
                continue
            elif a := ME1_ABSORBED.search(msg):
                play['absorbed'].append({'kind': a.group(2), 'who': a.group(1), 'tag': tag.group(1) if tag else None, 'owner': bool(tag and tag.group(2)),
                                         'cm': float(a.group(3)), 'bone': a.group(4), 'boneCm': float(a.group(5)), 'boneDeg': float(a.group(6)),
                                         'gapCm': float(a.group(7)), 'blendS': float(a.group(8)), 'at': float(a.group(9)),
                                         'entry': int(a.group(10)), 'intoLine': float(a.group(11)), 'shot': int(a.group(12))})
            elif f := ME1_FACING.search(msg):
                rest = f.group(9)
                play['words'].append({'who': f.group(1), 'at': float(f.group(2)), 'entry': int(f.group(3)), 'what': f.group(5).strip(),
                                      'scene': float(f.group(6)), 'fromDrawn': abs(float(f.group(7))), 'drawn': float(f.group(8)),
                                      'unseenWait': 'after 0.0 s' not in rest, 'tag': tag.group(1) if tag else None,
                                      'owner': bool(tag and tag.group(2))})
            elif s := ME1_LINE.search(msg):
                play['lineStarts'].append((float(s.group(1)), s.group(2).strip()))
            elif s := ME1_SPEAKS.search(msg):
                play['speaks'].append((float(s.group(1)), s.group(2)))
            elif s := ME1_SEATED.search(msg):
                play['seated'].add(s.group(1))
    for play in plays:
        if play.get('game') == 'LE1':
            finish_le1(play)
            continue
        began = collections.defaultdict(lambda: float('inf'))
        for j in play['jumps']:
            began[j['entry']] = min(began[j['entry']], j['at'] - j['intoLine'])
        for f in play['facings']:
            began[f['entry']] = min(began[f['entry']], f['at'])
        play['order'] = [e for e, _ in sorted(began.items(), key=lambda kv: kv[1]) if e >= 0]
    return plays


def finish_le1(play):
    """An ME1 play read whole: the lines in the order shown (the entries its events and the runner's status name, each line's start
    from its first event's 'into' or the last line spoken before the entry was first seen), each event's roles (the owner, the
    line's speaker), the facings as the scene's words measured against each other (what the census predicts: the first against the
    yaw drawn), the absorbed events in the trail ring's form, and what the play can't measure."""
    inf = float('inf')
    exact = {}
    for e in play['jumps'] + play['absorbed']:
        exact[e['entry']] = min(exact.get(e['entry'], inf), e['at'] - e['intoLine'])
    seen = collections.defaultdict(lambda: inf)
    for entry, t in play['status']:
        seen[entry] = min(seen[entry], t)
    for w in play['words']:
        seen[w['entry']] = min(seen[w['entry']], w['at'])
    for entry, t in exact.items():
        seen[entry] = min(seen[entry], t)
    order = [e for e, _ in sorted(seen.items(), key=lambda kv: kv[1]) if e >= 0]
    spoken = sorted(t for t, who in play['lineStarts'] if norm(who) != 'shepard')  # (a reply is Shepard's: no entry)
    start, prev = {}, -inf
    for e in order:
        if e in exact:
            start[e] = exact[e]
        else:
            before = [t for t in spoken if prev + 0.05 < t <= seen[e] + LINE_LAG_S]
            start[e] = before[-1] if before else seen[e]
        prev = start[e]
    play['order'] = order
    play['starts'] = start

    def speaker_at(t):
        return next((who for ts, who in reversed(play['speaks']) if ts <= t + 0.05), None)

    def roles(e, t):
        if e.get('tag'):
            play['tags'][e['who']] = e['tag']
        e['owner'] = e.get('owner') or e['who'] == play['owner']
        e['speaker'] = speaker_at(t) == e['who']

    for j in play['jumps']:
        roles(j, j['at'])
    # A pelvis under the measure's 8 cm is a blend for another bone (a finger's), no pelvis jump: what the measure with the layer off
    # would not have logged either. (A root lock and the blend it began with are two events of one tick, as in the ring.)
    pose = []
    for a in play['absorbed']:
        roles(a, a['at'])
        if a['cm'] >= JUMP_CM or a['kind'] == 'refused':
            pose.append(a)
    play['poseRecorded'] = bool(play['blendOn']) and (play['bodies'] or 0) > 0  # the blend saw every body: nothing absorbed, nothing popped
    play['absorbed'] = pose
    # The facings: each a scene's word against the one before (the first against the yaw drawn then, which was the scene's).
    word = {}
    for w in sorted(play['words'], key=lambda w: w['at']):
        roles(w, w['at'])
        entry = w['entry']
        i = order.index(entry) if entry in order else -1
        if 0 <= i < len(order) - 1 and abs(w['at'] - start[order[i + 1]]) <= LINE_LAG_S:
            entry = order[i + 1]  # set at the next line's first tick (before ME1CONT's last build it named the line before)
        if w['what'] not in ME1_WORDS or (w['what'] == 'facing out of sight' and w['unseenWait']):
            continue
        deg = abs(wrap(w['scene'] - word.get(w['who'], w['drawn'])))
        word[w['who']] = w['scene']
        play['absorbed'].append({'kind': w['what'], 'who': w['who'], 'tag': w['tag'], 'owner': w['owner'], 'speaker': w['speaker'],
                                 'entry': entry, 'intoLine': round(max(0.0, w['at'] - start.get(entry, w['at'])), 3), 'deg': deg,
                                 'at': w['at'], 'approx': True})
        play['entries'].add(entry)
    for e in play['absorbed']:
        play['entries'].add(e['entry'])
    # What the play can't measure: nobody sampled (the conversation's pawns not drawn: Wrex at Fist's), no body through the blend, or
    # with the facing off ME1's own facing (the scene's words are logged with it on).
    if play['nobodySampled']:
        play['poseUnmeasured'] = play['facingUnmeasured'] = 'nobody sampled: its people not drawn'
    elif play['blendOn'] and play['bodies'] == 0:
        play['poseUnmeasured'] = 'no body went through the blend: its people not drawn'
    if play['facingOn'] is False and not play.get('facingUnmeasured'):
        play['facingUnmeasured'] = "the facing off: ME1's own (the scene's words are logged with it on)"
    # A seated person (ME1 logs who keeps the scene's facing seated): the census's pose pops for them are a chair's, listed not counted.
    play['seatedActors'] = set()
    for name in play['seated']:
        if name == play['owner']:
            play['seatedActors'].add('owner')
        if play['tags'].get(name) and play['tags'][name] != '-':
            play['seatedActors'].add(norm(play['tags'][name]))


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
            order, starts = [], []
            for line in t.get('lines') or []:
                if line.get('scene') == s.get('scene') and line.get('entry') is not None and int(line['entry']) >= 0:
                    play['entries'].add(int(line['entry']))
                    if not order or order[-1] != int(line['entry']):
                        order.append(int(line['entry']))
                        starts.append((float(line.get('t') or 0.0), int(line['entry'])))
            play['order'] = order or sorted(play['entries'])
            # The measure's jumps the trail kept (its last 30 s: in the player's sight, `pose-jump`, and out of it), as a log's lines
            # (lane CENSUS2: the ring of a play with the layer off; the log names only those in sight).
            for e in t.get('events') or []:
                if e.get('scene') != s.get('scene') or e.get('what') not in ('pose-jump', 'jump out of sight') or e.get('entry') is None:
                    continue
                at = float(e.get('t') or 0.0)
                began = max((ts for ts, en in starts if en == int(e['entry']) and ts <= at + 1e-3), default=None)
                if began is None:
                    continue
                detail = (e.get('detail') or '').split(' (')[0]
                play['jumps'].append({'who': e.get('who') or '', 'tag': tags.get(e.get('who')), 'parts': {p: float(v) for p, v, _ in PART.findall(detail)},
                                      'tickMs': None, 'at': at, 'entry': int(e['entry']), 'intoLine': round(at - began, 3), 'shot': e.get('shot'),
                                      'unseen': e.get('what') == 'jump out of sight'})
            # The events cover the trail's last 30 s only: with the layer off, the lines begun before it were not measured (no false
            # alarms there); its absorbed events (the layer on) cover the whole scene.
            window = min((float(r[0]) for p in t.get('people') or [] if p.get('scene') == s.get('scene') for r in p.get('rows') or []),
                         default=None)
            if window is not None and not t.get('poseBlend'):
                play['unmeasured'] = {en for ts, en in starts if ts < window - 0.2}
            # How long each entry played before the next began (the trail ends at 0): a pop later in it was never reached.
            play['played'] = {}
            for (ts, en), nxt in zip(starts, [s2 for s2, _ in starts[1:]] + [0.0]):
                play['played'][en] = max(play['played'].get(en, 0.0), nxt - ts)
            plays.append(play)
    return plays


def predicted_for(pops, entry, actor_names, kind):
    line = f'E{entry}'
    return [p for p in pops if p['line'] == line and p['actor'] in actor_names and p['kind'] in kind]


def resolve_actor(pops, entry, name, tag=None, conv_key='', owner=False, speaker=False):
    """The census actor a measured name stands for in this line: the first candidate with a pop there, else the first present."""
    cands = actor_candidates(name, conv_key, tag, owner, speaker)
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
    rigs = load_rigs(options(argv, '--rigs')) if options(argv, '--rigs') else None
    owners = load_owners(options(argv, '--scans'))
    rows, alarms = [], []
    for play in plays:
        conv = by_key.get(play['key'])
        if conv is None:
            continue
        rs, al = calibrate_play(play, conv, lines, anims, tick, stages.get(play['key']), rigs, owners.get(play['key']))
        rows += rs
        alarms += al
    tolerance = {'pose': float(option(argv, '--tol-cm', '10')), 'facing': float(option(argv, '--tol-deg', '5'))}
    big = {'pose': ROOT_LOCK_CM, 'facing': TURN_DEG}
    print(f'calibration: {len(plays)} plays read ({sum(1 for p in plays if p.get("blendOn") is False)} with the pose blend off, '
          f'{sum(1 for p in plays if p.get("absorbed") and p.get("game") != "LE1")} from the trail ring, '
          f'{sum(1 for p in plays if p.get("game") == "LE1")} from ME1 logs); tolerance {tolerance["pose"]:.0f} cm, {tolerance["facing"]:.0f} deg')
    summary = calibration_summary(rows, tolerance, big)
    for line in summary:
        print(line)
    for r in sorted(rows, key=lambda r: (r['kind'], r['scene'], r['entry'], r['at'], r['who'])):
        unit = 'cm' if r['kind'] == 'pose' else 'deg'
        pred = '-' if r['predicted'] is None else f"{r['predicted']:.0f}"
        print(f"    {r['kind']:<6} {r['scene']} E{r['entry']} +{r['at']:.2f} s {r['who']} ({r['actor'] or '?'}): measured {r['measured']:.0f} {unit}, "
              f"predicted {pred}" + (f"  [{r['absorbed']}]" if r.get('absorbed') else '') + ('  (the first line)' if r['first'] else '')
              + (f"  ({r['rig']}: not counted)" if r['kind'] == 'pose' and r.get('rig') in UNCOUNTED else '')
              + ('  (seated: not counted)' if r.get('seated') else '') + (f"  ({r['note']})" if r.get('note') else '')
              + f"  ({r['source']})")
    # The predicted pops of the lines each play showed that nothing measured (the census's false alarms); those the play could not
    # have measured (its people not drawn, ME1's own facing) or a seated person's (a chair holds the pelvis) listed apart, not counted.
    counted_alarms = [a for a in alarms if not a.get('why')]
    for a in counted_alarms:
        print(f"    not measured: {a['scene']} {a['line']} {a['actor']} at {a['t']:.2f} s: predicted {a['size']} ({a['source']})")
    for a in alarms:
        if a.get('why'):
            print(f"    {a['why']}: {a['scene']} {a['line']} {a['actor']} at {a['t']:.2f} s: predicted {a['size']} ({a['source']})")
    print(f'  predicted pops past the measure on the lines the plays showed, not measured: {len(counted_alarms)} '
          f'(pose {sum(1 for a in counted_alarms if a["kind"] == "pose")}, facing {sum(1 for a in counted_alarms if a["kind"] == "facing")})'
          + (f'; {len(alarms) - len(counted_alarms)} more not counted (seated, or not measurable in that play)' if len(alarms) > len(counted_alarms) else ''))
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


def play_verdict_after(play, conv, lines, anims, tick=TICK_S, stage=None):
    """One play with the layer on against the census's `pose-jump` after the layer (research/103 section 9), over the lines it showed:
    (predicted, observed), or None when the play can't say (the layer off, or no trail ring nor facing lines). Observed: a pop drawn
    as is (the ring's "refused"), a blend over 1 s (the ring's blend time), or a facing eased past the measure (a log's or the
    ring's "facing eased"), after the first line."""
    if not (play.get('blendOn') or play.get('facingOn')):
        return None
    path = played_path(conv, lines, play.get('order') or [])
    if not path:
        return None
    pops, _, _ = predict_conversation(conv, lines, anims, tick, stage=stage, path=path)
    said = visible_after(after_counts([p for p in counted(pops) if p['line'] != path[0]]))
    first = int(path[0][1:]) if path[0].startswith('E') else None
    absorbed = [e for e in play.get('absorbed') or [] if e.get('entry') != first]
    facings = [f for f in play.get('facings') or [] if f['entry'] != first]
    if not absorbed and not facings:
        return None
    seen = any(e.get('kind') == 'refused' or (e.get('kind') == 'pose blend' and (e.get('blendS') or 0) > 1.0)
               or (e.get('kind') == 'facing eased' and (e.get('deg') or 0) > TURN_DEG) for e in absorbed) \
        or any(f['what'] == 'facing eased' and f['deg'] > TURN_DEG for f in facings)
    return said, seen


def calibration_summary(rows, tolerance, big):
    """Per kind: how many measured jumps the census reproduced within the tolerance, over the lines after the first."""
    out = []
    for kind in ('pose', 'facing'):
        # A body of a rig the census can't compose (research/103 section 10) is listed and kept out: its pose is not the census's; so
        # is a seated person's (a chair holds the pelvis its gestures would move: ME1's Anoleis).
        rs = [r for r in rows if r['kind'] == kind and not r['first'] and not (kind == 'pose' and (r.get('rig') in UNCOUNTED or r.get('seated')))]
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


def lines_of(conv, lines):
    """{line id: its line record} of a conversation (the graph's nodes that have a matinee)."""
    nodes, _ = graph(conv, lines)
    return {n: v['line'] for n, v in nodes.items()}


def calibrate_play(play, conv, lines, anims, tick, stage, rigs=None, owner_tag=None):
    """One play's measured jumps against the census over the lines it showed: (rows, false alarms)."""
    path = played_path(conv, lines, play['order'])
    if not path:
        return [], []
    pops, _, _ = predict_conversation(conv, lines, anims, tick, stage=stage, path=path, rigs=rigs, owner_tag=owner_tag)
    play = dict(play, ownerTag=owner_tag)
    rows, used = [], set()
    measured = []

    def roles(e):
        # (ME1's log says who owns the conversation and who speaks: its census names a track without a find-actor `speaker`.)
        return {'owner': bool(e.get('owner')), 'speaker': bool(e.get('speaker')), 'approx': bool(e.get('approx'))}

    if play.get('blendOn') is False:
        for j in play['jumps']:
            if j['parts'].get('pelvis') is not None:
                measured.append(('pose', j['who'], j.get('tag'), j['entry'], j['intoLine'], j['parts']['pelvis'], (j['tickMs'] or tick * 1000) / 1000.0,
                                 'out of sight' if j.get('unseen') else None, roles(j)))
    if play.get('facingOn') is False:
        for j in play['jumps']:
            if j['parts'].get('yaw') is not None:
                measured.append(('facing', j['who'], j.get('tag'), j['entry'], j['intoLine'], j['parts']['yaw'], (j['tickMs'] or tick * 1000) / 1000.0,
                                 'out of sight' if j.get('unseen') else None, roles(j)))
    for e in play.get('absorbed', []):
        if e.get('entry') is None:
            continue
        if e.get('kind') in ('root lock', 'pose blend', 'refused') and e.get('cm') is not None:
            measured.append(('pose', e.get('who') or '', e.get('tag'), int(e['entry']), float(e.get('intoLine') or 0.0), float(e['cm']),
                             tick, e['kind'], roles(e)))
        elif str(e.get('kind', '')).startswith('facing') and e.get('deg') is not None and float(e['deg']) >= KEEP_DEG:
            measured.append(('facing', e.get('who') or '', e.get('tag'), int(e['entry']), float(e.get('intoLine') or 0.0), float(e['deg']),
                             tick, e['kind'], roles(e)))
    seated = play.get('seatedActors') or set()
    started = {}  # (who, the start pop) -> when the first measured jump matched to it was
    # The replies after each entry on the path: the measure names the entry still (a reply is no entry), so a jump late in an entry
    # may be the start of the reply the player picked (the runner picks as soon as the wheel shows, before the entry's end: lane
    # CENSUS2's Veetor door, Miranda's 3.8 m at R0 measured 11.67 s into the 12.14 s E0).
    replies_after = collections.defaultdict(set)
    for a, b in zip(path, path[1:]):
        if a.startswith('E') and b.startswith('R'):
            replies_after[a].add(b)
    lengths = {n: float(lines_of(conv, lines).get(n, {}).get('length') or 0.0) for n in path}
    for kind, who, tag, entry, into, size, mtick, absorbed, flags in measured:
        ln = f'E{entry}'
        late = into >= lengths.get(ln, 0.0) - 1.5
        reps = replies_after.get(ln, set()) if late else set()
        mine = [p for p in pops if (p['line'] == ln or (p['line'] in reps and p['t'] <= 0.15))
                and (p['kind'] in ('start', 'key') if kind == 'pose' else p['kind'] == 'facing')]
        actor = resolve_actor(mine, entry, who, tag, play['key'], flags['owner'], flags['speaker'])
        if actor is None:
            cands = actor_candidates(who, play['key'], tag, flags['owner'], flags['speaker'])
            actor = next((c for c in cands if any(p['actor'] == c for p in mine)), None)
        if actor is None and tag and play.get('ownerTag') and norm(tag) == norm(play['ownerTag']):
            actor = 'owner'  # the conversation's owner by the start's ownerTag (the trail names the pawn's tag)
        window = 1.5 * max(mtick, tick)
        if kind == 'pose':
            # A measured jump is one tick's: a line's start (one tick: the tick after it is not the start again), or one tick of a run
            # of them inside the line (its largest tick's size).
            cand = [p for p in mine if p['actor'] == actor and ((p['kind'] == 'start' and (into <= window or p['line'] in reps)) or
                                                                 (p['kind'] == 'key' and p['t'] - window <= into <= p.get('tEnd', p['t']) + window))]
        else:
            # (An ME1 facing's time into its line is the log's tenth of a second against the line's start: a little more room.)
            near_s = 0.25 if flags['approx'] else 0.15
            cand = [p for p in mine if p['actor'] == actor and (abs(p['t'] - into) <= near_s or p['line'] in reps)]
        best = min(cand, key=lambda p: abs((p.get('tickCm', p.get('cm')) if kind == 'pose' else p.get('deg')) - size), default=None)
        note = None
        if kind == 'pose' and best is not None and best['kind'] == 'start':
            # A start pop is one tick: a later tick matched to it again is the tick after (ME1's Benezia: 48 cm at E59's start, 12 cm
            # the tick after), not the start (the same tick's root lock and blend are both the start).
            first_at = started.setdefault((who, id(best)), into)
            if into - first_at > 0.005:
                best, note = None, "the tick after the line's start"
        if best is not None:
            used.add(id(best))
        rows.append({'source': play['source'], 'scene': play['key'], 'entry': entry, 'who': who, 'actor': actor, 'kind': kind, 'note': note,
                     'at': into, 'measured': size,
                     'predicted': None if best is None else (best.get('tickCm', best.get('cm')) if kind == 'pose' else best.get('deg')),
                     'absorbed': absorbed,
                     'first': best['line'] == path[0] if best is not None else (entry == int(path[0][1:]) if path[0].startswith('E') else False),
                     'line': best['line'] if best is not None else ln,
                     'rig': next((p.get('rig') for p in pops if p['actor'] == actor and p.get('rig')), None),
                     'seated': kind == 'pose' and (who in play.get('seated', ()) or actor in seated)})
    alarms = []
    pose_on = (play.get('blendOn') is False or bool(play.get('absorbed')) or bool(play.get('poseRecorded'))) and not play.get('poseUnmeasured')
    face_on = (play.get('facingOn') is False or bool(play.get('absorbed'))) and not play.get('facingUnmeasured')
    first = path[0]
    for p in pops:
        if id(p) in used or p['line'] == first:
            continue  # the first line's (the opening's: the measure begins once the scene is placed)
        if p['line'].startswith('E') and int(p['line'][1:]) in play.get('unmeasured', ()):
            continue  # a trail's line begun before its window (its events are the last 30 s)
        if p['line'].startswith('E') and play.get('played') and int(p['line'][1:]) in play['played'] \
                and p['t'] > play['played'][int(p['line'][1:])] + 0.1:
            continue  # past where the line was cut (the next line began, or the scene ended)
        if p['line'].startswith('R') and p['line'] == path[-1]:
            continue  # a reply the play ended on (never seen to play)
        if p.get('rig') in UNCOUNTED and p['kind'] in ('start', 'key'):
            continue
        body = p['kind'] in ('start', 'key') and p['class'] in ('root-lock', 'as-is')
        turn = p['kind'] == 'facing' and p['class'] == 'jump'
        why = None
        if body and play.get('poseUnmeasured'):
            why = 'not measurable: ' + play['poseUnmeasured']
        elif turn and play.get('facingUnmeasured'):
            why = 'not measurable: ' + play['facingUnmeasured']
        elif body and p['actor'] in seated:
            why = 'seated: a chair holds the pelvis the census moves'
        if body and (pose_on or why):
            alarms.append({'scene': play['key'], 'line': p['line'], 'actor': p['actor'], 't': p['t'], 'kind': 'pose',
                           'size': f"{p['cm']:.0f} cm", 'source': play['source'], 'why': why})
        elif turn and (face_on or why):
            alarms.append({'scene': play['key'], 'line': p['line'], 'actor': p['actor'], 't': p['t'], 'kind': 'facing',
                           'size': f"{p['deg']:.0f} deg", 'source': play['source'], 'why': why})
    return rows, alarms


def main(argv):
    global FULL_BODY_GESTURES
    if not argv or argv[0] not in ('run', 'scene', 'calibrate'):
        print(__doc__)
        return 2
    if '--full-body-gestures' in argv:
        FULL_BODY_GESTURES = True
        argv = [a for a in argv if a != '--full-body-gestures']
    return {'run': run, 'scene': scene, 'calibrate': calibrate}[argv[0]](argv[1:])


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

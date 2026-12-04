# SPDX-License-Identifier: MIT
"""tools/eye-pair-check.py on made-up eye snapshots (research/112): a stable pair passes; one eye alternating between two pictures is
one-eye-unstable; a frame of one eye replaced by the other eye's picture (or view) is eye-swap; a patch in one eye only is
one-eye-only; a dark eye is one-eye-dark; a frame with the head turned is dropped, not judged; a moving one-eye quad and a moving
submitted eye view are caught from the JSON; two snapshots are unusable (exit 2). Each eye is drawn in its own asymmetric field
of view (a Quest's: 54 degrees out, 40 in) with a far textured wall and a near textured panel 8% of a tangent apart between the
eyes, plus noise of its own and an animation both eyes share. Skipped without numpy and Pillow."""
import importlib.util
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
tool = os.path.join(here, '..', 'tools', 'eye-pair-check.py')
spec = importlib.util.spec_from_file_location('eye_pair_check', tool)
epc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(epc)

try:
    import numpy as np
    from PIL import Image
except ImportError:
    print('eye pair check tests: skipped (no numpy or Pillow)')
    sys.exit(0)

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)
    else:
        print('ok:', what)


W, H = 640, 360                                   # the game's eye images are 16:9 pixels over a near-square field
FOV = {'left': {'leftDeg': -54.0, 'rightDeg': 40.0, 'upDeg': 44.0, 'downDeg': -55.0},
       'right': {'leftDeg': -40.0, 'rightDeg': 54.0, 'upDeg': 44.0, 'downDeg': -55.0}}
EYE_X = {'left': -0.032, 'right': 0.032}
NEAR_SHIFT = {'left': 0.04, 'right': -0.04}       # the near panel's place per eye, in tangent units (0.08 apart)


def noise(seed, cells=48, extent=2.0):
    g = np.random.default_rng(seed).uniform(0, 255, (cells + 1, cells + 1))

    def f(tx, ty):
        u = np.clip((tx + extent) / (2 * extent) * cells, 0, cells - 1e-6)
        v = np.clip((ty + extent) / (2 * extent) * cells, 0, cells - 1e-6)
        i, j = np.floor(v).astype(int), np.floor(u).astype(int)
        a, b = v - i, u - j
        return (g[i, j] * (1 - a) * (1 - b) + g[i, j + 1] * (1 - a) * b + g[i + 1, j] * a * (1 - b) + g[i + 1, j + 1] * a * b)
    return f


WALL = noise(1)
PANEL = noise(2)
OTHER_PANEL = noise(3)


def render(eye, k, panel=PANEL, near_shift=None, turn=0.0, patch=False, dark=False):
    """One eye's picture: the wall far away, the panel near (its place by the eye), `turn` tangents of head yaw."""
    f = FOV[eye]
    l, r = math.tan(math.radians(f['leftDeg'])), math.tan(math.radians(f['rightDeg']))
    u, d = math.tan(math.radians(f['upDeg'])), math.tan(math.radians(f['downDeg']))
    tx = l + (np.arange(W) + 0.5) / W * (r - l) + turn
    ty = u - (np.arange(H) + 0.5) / H * (u - d)
    TX, TY = np.meshgrid(tx, ty)
    img = WALL(TX, TY)
    s = NEAR_SHIFT[eye] if near_shift is None else near_shift
    inside = (np.abs(TX - s) < 0.35) & (TY > -0.45) & (TY < 0.35)
    img = np.where(inside, panel(TX - s, TY) * 0.8 + 30 + 4 * math.sin(k), img)  # the shared animation: the panel's brightness
    if patch:
        on = (TX > 0.45) & (TX < 0.7) & (TY > -0.6) & (TY < -0.35)
        checker = ((np.floor(TX * 40) + np.floor(TY * 40)) % 2) * 255
        img = np.where(on, checker, img)
    img = img + np.random.default_rng(1000 + k * 2 + (eye == 'right')).normal(0, 1.5, img.shape)  # each eye's own noise
    if dark:
        img = np.zeros_like(img)
    return np.clip(img, 0, 255).astype(np.uint8)


def yaw_quat(deg):
    h = math.radians(deg) / 2
    return [0.0, math.sin(h), 0.0, math.cos(h)]


def burst(name, n=6, left=None, right=None, head_turn=None, quads=None, eye_pose=None):
    """n snapshots in a fresh folder; left/right(k) give an eye's picture (default the plain scene)."""
    folder = os.path.join(root, name)
    os.makedirs(folder)
    for k in range(n):
        stamp = '2026-12-03_18-00-{:02d}-000'.format(k)
        turn = head_turn(k) if head_turn else 0.0
        q = yaw_quat(math.degrees(math.atan(turn))) if turn else [0.0, 0.0, 0.0, 1.0]
        pics = {'left': left(k) if left else render('left', k, turn=turn), 'right': right(k) if right else render('right', k, turn=turn)}
        eyes, layers = [], []
        for eye in ('left', 'right'):
            file = '{}-{}.png'.format(stamp, eye)
            Image.fromarray(pics[eye]).convert('RGB').save(os.path.join(folder, file))
            pose = {'orientation': q, 'position': [EYE_X[eye], 1.6, 0.0]}
            submitted = {'orientation': q, 'position': list(pose['position'])}
            if eye_pose:
                submitted['position'] = [a + b for a, b in zip(submitted['position'], eye_pose(k, eye))]
            eyes.append({'eye': eye, 'file': file, 'worldFile': None, 'size': [W, H], 'hasWorld': True, 'pose': submitted,
                         'fov': FOV[eye], 'quadPixels': {}})
            layers.append({'type': 'projection', 'name': eye, 'file': None, 'pose': submitted, 'fov': FOV[eye]})
        for quad in (quads(k) if quads else []):
            layers.append(quad)
        meta = {'stamp': stamp, 'tag': 'eyes-test', 'frame': 100 + k, 'eyes': eyes, 'layers': layers, 'mod': {'gameMode': 5},
                'head': {'valid': True, 'orientation': q, 'center': [0.0, 1.6, 0.0],
                         'leftEye': {'orientation': q, 'position': [EYE_X['left'], 1.6, 0.0]},
                         'rightEye': {'orientation': q, 'position': [EYE_X['right'], 1.6, 0.0]}}}
        with open(os.path.join(folder, stamp + '.json'), 'w', encoding='utf-8') as f:
            json.dump(meta, f)
    return folder


def judge(folder):
    metas, missing = epc.collect([folder], folder, '', '')
    return epc.check(metas, missing=missing)


root = tempfile.mkdtemp(prefix='mevr-eye-pair-')
try:
    # 1. A stable pair: nothing, exit 0; the change alike in both eyes.
    r, code = judge(burst('stable'))
    check(code == 0 and r['verdict'] == 'clean', 'a stable pair is clean (got {} {}: {})'.format(code, r['verdict'], r.get('summary')))
    check(r['frames']['used'] == 6, 'every frame of a still head is used')
    check(1 / 1.5 < r['instability']['ratio'] < 1.5, 'a stable pair changes alike in both eyes (ratio {})'.format(r['instability']['ratio']))
    check(r['swap']['raw']['judged'] and r['swap']['view']['judged'], 'the eyes of the made-up scene are told apart (raw {}, view {})'.format(
        r['swap']['raw']['separation'], r['swap']['view']['separation']))
    check(r['poses']['eyes'] is not None and not r['poses']['eyes']['left']['unstable'], 'the submitted eye views are still')

    # 2. The left eye alternating between two pictures (another panel every other frame): one-eye-unstable, the left eye.
    r, code = judge(burst('alternating', n=8, left=lambda k: render('left', k, panel=OTHER_PANEL if k % 2 else PANEL)))
    unstable = [f for f in r['findings'] if f['kind'] == 'one-eye-unstable']
    check(code == 1 and unstable and unstable[0]['eye'] == 'left',
          'one eye alternating is one-eye-unstable in the left eye ({})'.format(r.get('summary')))
    check('eye-swap' not in r['verdicts'], 'another picture in one eye is not the other eye\'s (no eye-swap: {})'.format(r['verdicts']))
    check(unstable and unstable[0]['worstTiles'], 'the unstable eye names its worst tiles')

    # 3a. One left frame replaced by the right eye's picture as it is (one render in both eyes): eye-swap, raw.
    r, code = judge(burst('swap-raw', left=lambda k: render('right', k) if k == 3 else render('left', k)))
    swaps = [f for f in r['findings'] if f['kind'] == 'eye-swap']
    check(code == 1 and r['verdict'] == 'eye-swap' and swaps and swaps[0]['eye'] == 'left' and 'raw' in swaps[0]['how']
          and swaps[0]['stamps'] == ['2026-12-03_18-00-03-000'],
          'the right eye\'s picture in a left frame is eye-swap, raw, that frame ({})'.format(r.get('summary')))
    # 3b. One left frame drawn from the right eye's place in the left eye's field: eye-swap, view.
    r, code = judge(burst('swap-view', left=lambda k: render('left', k, near_shift=NEAR_SHIFT['right']) if k == 2 else render('left', k)))
    swaps = [f for f in r['findings'] if f['kind'] == 'eye-swap']
    check(code == 1 and swaps and swaps[0]['eye'] == 'left' and 'view' in swaps[0]['how']
          and '2026-12-03_18-00-02-000' in swaps[0]['stamps'],
          'the right eye\'s view in a left frame is eye-swap, view ({})'.format(r.get('summary')))

    # 4. A patch drawn in the left eye only (every frame): one-eye-only, the left eye.
    r, code = judge(burst('one-eye-only', left=lambda k: render('left', k, patch=True)))
    only = [f for f in r['findings'] if f['kind'] == 'one-eye-only']
    check(code == 1 and only and only[0]['eye'] == 'left', 'a patch in the left eye only is one-eye-only, left ({})'.format(r.get('summary')))
    if only:
        box = only[0]['worstTiles'][0]['box']
        # the patch is at tangents 0.45..0.70 across: in the left eye's 640 pixels over -1.376..0.839 that is x 528..600
        check(500 <= box[0] <= 600,'the one-eye-only tile is where the patch is in the left eye\'s picture (box {})'.format(box))
    check('eye-swap' not in r['verdicts'] and 'one-eye-unstable' not in r['verdicts'],
          'a steady patch is neither a swap nor unstable ({})'.format(r['verdicts']))

    # 5. The head turned 5 degrees in one frame: that frame is dropped, the rest judged clean.
    r, code = judge(burst('head-move', head_turn=lambda k: math.tan(math.radians(5)) if k == 4 else 0.0))
    dropped = [d['stamp'] for d in r['frames']['dropped']]
    check(code == 0 and r['verdict'] == 'clean' and dropped == ['2026-12-03_18-00-04-000'],
          'a frame with the head turned is dropped, not flagged ({} {}, dropped {})'.format(code, r['verdict'], dropped))

    # 6. Two snapshots: unusable.
    r, code = judge(burst('two', n=2))
    check(code == 2 and r['verdict'] == 'unusable', 'two snapshots are unusable (got {} {})'.format(code, r['verdict']))

    # 7. A left-eye-only quad that moves 10 mm every other frame while its right-eye partner holds: quad-pose-unstable, left. The
    # pair as the 3D cinema screen submits it (quad0 left, quad1 right, one pose), with the snapshot's source images listed as
    # quads that were never submitted (not located, size 0, a zero orientation: ignored).
    def quads(k, both=False):
        base = {'type': 'quad', 'blend': False, 'size': [2.9, 1.63], 'located': True}
        left = dict(base, name='quad0', eyeVisibility=1, pose={'orientation': [0, 0, 0, 1], 'position': [0.01 * (k % 2), 1.6, -3.5]})
        right = dict(base, name='quad1', eyeVisibility=2,
                     pose={'orientation': [0, 0, 0, 1], 'position': [0.01 * (k % 2) if both else 0.0, 1.6, -3.5]})
        source = {'type': 'quad', 'name': 'source-left', 'eyeVisibility': 0, 'located': False, 'size': [0, 0], 'rect': [0, 0, 0, 0],
                  'pose': {'orientation': [0, 0, 0, 0], 'position': [0, 0, 0]}}
        return [left, right, source] if k % 3 else [left, right]
    r, code = judge(burst('quad-pose', quads=quads))
    qp = [f for f in r['findings'] if f['kind'] == 'quad-pose-unstable']
    check(code == 1 and qp and qp[0]['eye'] == 'left' and len(qp) == 1,
          'a left-eye quad moving with its partner still is quad-pose-unstable, left ({})'.format(r.get('summary')))
    check(len(r['layerSets']) == 1 and all(q['name'] != 'source-left' for q in r['poses']['quads']),
          'a source image listed as a quad is neither a pose nor a layer that comes and goes ({})'.format(r['layerSets']))
    r, code = judge(burst('quad-pose-both', quads=lambda k: quads(k, both=True)))
    check(code == 0 and 'quad-pose-unstable' not in r['verdicts'], 'the pair moving alike is no one eye\'s ({})'.format(r.get('summary')))

    # 8. The left eye's submitted view 4 mm off in one frame (the picture unchanged): eye-pose-unstable, left.
    r, code = judge(burst('eye-pose', eye_pose=lambda k, eye: [0.004, 0, 0] if (k == 2 and eye == 'left') else [0, 0, 0]))
    ep = [f for f in r['findings'] if f['kind'] == 'eye-pose-unstable']
    check(code == 1 and ep and ep[0]['eye'] == 'left', 'a left eye view submitted 4 mm off is eye-pose-unstable, left ({})'.format(
        r.get('summary')))

    # 9. The right eye black in one frame: one-eye-dark, right.
    r, code = judge(burst('dark', right=lambda k: render('right', k, dark=(k == 1))))
    dark = [f for f in r['findings'] if f['kind'] == 'one-eye-dark']
    check(code == 1 and dark and dark[0]['eye'] == 'right', 'a black right eye in one frame is one-eye-dark, right ({})'.format(r.get('summary')))

    # 10. The command line: exit codes and the JSON written; stamps and --tag select.
    out = os.path.join(root, 'cli', 'eyes.json')
    p = subprocess.run([sys.executable, '-I', tool, os.path.join(root, 'stable'), '--out', out], capture_output=True, text=True)
    check(p.returncode == 0 and p.stdout.startswith('eyes: clean') and os.path.isfile(out),
          'the command line: clean exits 0, prints the verdict first and writes the JSON ({} {!r})'.format(p.returncode, p.stdout[:80]))
    if os.path.isfile(out):
        with open(out, encoding='utf-8') as f:
            written = json.load(f)
        check(written['verdict'] == 'clean' and len(written['inputs']) == 6, 'the written JSON has the verdict and its inputs')
    folder = os.path.join(root, 'swap-raw')
    stamps = ['2026-12-03_18-00-{:02d}-000'.format(k) for k in range(6)]
    p = subprocess.run([sys.executable, '-I', tool, '--dir', folder] + stamps, capture_output=True, text=True)
    check(p.returncode == 1 and p.stdout.startswith('eyes: eye-swap'), 'stamps looked up in --dir: eye-swap exits 1 ({} {!r})'.format(
        p.returncode, p.stdout[:80]))
    p = subprocess.run([sys.executable, '-I', tool, '--dir', folder, '--tag', 'another-tag'], capture_output=True, text=True)
    check(p.returncode == 2 and p.stdout.startswith('eyes: unusable'), 'a tag no snapshot has: unusable, exit 2 ({})'.format(p.returncode))
finally:
    shutil.rmtree(root, ignore_errors=True)

if failures:
    print('{} eye pair check test(s) failed'.format(len(failures)))
    sys.exit(1)
print('eye pair check tests: all passed')

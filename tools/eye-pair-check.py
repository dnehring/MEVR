# SPDX-License-Identifier: MIT
"""tools/eye-pair-check.py: judges a burst of eye snapshots for a picture problem that shows in ONE eye only (research/112).

The trigger: the owner's report of 2026-12-02 (ME2's dialogue wheel, BioP_Procer): "my left eye kind of shimmers between left and
right, when my right eye is very stable". A snapshot (tools/snapshot.ps1) holds what each eye shows on one headset frame
(<stamp>-left.png, <stamp>-right.png: the world with the mod's quads drawn in) and <stamp>.json (the head, each eye's pose and
field of view, every submitted layer). A burst of them with the head held still (the fake headset) is judged here:

  one-eye-unstable  one eye's picture changes from snapshot to snapshot many times more than the other's (and above a floor):
                    the scene's own motion (a talking face) changes both eyes alike, a fault in one eye's image does not.
  eye-swap          a snapshot of one eye matches the OTHER eye's typical picture better than its own: the eye showed the other
                    eye's image (`raw`: the other eye's image as it is, e.g. one render copied into both eyes) or the other eye's
                    view drawn into this eye's field (`view`: the stereo pair swapped or one eye rendered from the other's place).
  one-eye-only      content in one eye with no match in the other within a horizontal disparity window (a quad or the wheel
                    drawn in one eye only), in at least half the snapshots; one-eye-dark: one eye black while the other is lit.
  eye-pose-unstable a projection view's submitted pose or field of view (relative to the located eye) changes from snapshot to
                    snapshot while the head is still: the runtime would draw that eye's picture from a moving place, which no
                    snapshot pixel shows (snapshots compose the images as rendered, not as the runtime reprojects them).
  quad-pose-unstable a quad seen by one eye only (eyeVisibility left or right) moves while the head is still and its other-eye
                    partner does not.

Frames whose head pose differs from the burst's still set (the largest group within HEAD_STILL_DEG and HEAD_STILL_MM of one frame)
are dropped, not judged. Fewer than MIN_FRAMES usable frames: the input is unusable.

  python -I tools/eye-pair-check.py <stamp|snapshot .json|folder> ... [--dir <snapshots>] [--tag <tag>] [--since <time>]
         [--layer composed|world] [--out <eyes.json>] [--head-deg 0.25] [--head-mm 3]

Inputs: stamps (looked up in --dir, default %LOCALAPPDATA%\\MEVR\\snapshots), snapshot JSON files, or folders (every snapshot JSON
in them); --tag keeps the snapshots whose JSON `tag` is that word, --since those stamped at or after a time (2026-12-03T18:00:00
or a stamp). --layer world judges the world layer alone (<stamp>-left-world.png) where a quad covered it. Prints a verdict line
("eyes: <verdict> ...") and a few lines of numbers; --out writes the whole result as JSON. Exit 0 clean, 1 a finding, 2 unusable.
tools/eye-burst.ps1 takes the burst in the running game and runs this; tests/EyePairCheckTests.py checks it on made-up eyes.
"""
import argparse
import json
import math
import os
import sys

try:
    import numpy as np
    from numpy.lib.stride_tricks import sliding_window_view
    from PIL import Image
    IMPORT_ERROR = ''
except ImportError as error:  # numpy and Pillow are needed to judge pictures
    np = None
    IMPORT_ERROR = str(error)

# ---- Thresholds. Grey levels are 0-255 luma of the downscaled pictures; "mean" = the mean absolute difference per pixel. ----
# The head: the fake headset's replayed head is bit-for-bit still from frame to frame (0.000 deg, 0.0 mm in research/112's run); a
# real head at rest drifts about 0.1 deg and a millimetre in a second, so these keep a resting head and drop a turn or a step.
HEAD_STILL_DEG = 0.25
HEAD_STILL_MM = 3.0
MIN_FRAMES = 3             # fewer usable snapshots than this: unusable (two frames give one difference: no basis for a ratio)
WORK_W = 320               # each eye judged at this width, its height set by the eye's field of view (square tangent pixels)
GRID_W = 256               # the eyes' shared field of view resampled to this width (both eyes on one angular grid)
TILES = 8                  # an 8 x 8 grid of tiles says where a change sits (worstTiles)
# one-eye-unstable: one eye's mean frame-to-frame change over the other's, and the floor under it. The synthetic stable pair
# measures 1.33 in both eyes (ratio 1.00: the per-frame noise and the animation added alike); the eye alternating between two
# pictures 5.6 against 1.4 (x3.6). ME2 in research/112's run: the Procer wheel 0.72 against 0.71 (x1.01), the start screen 0.05
# against 0.05, the 3D cinema screen 1.06 against 1.04; an ME1 pair 1.69 against 1.69. 3x and 1.0 leave room on both sides.
UNSTABLE_RATIO = 3.0
UNSTABLE_FLOOR = 1.0
UNSTABLE_EPS = 0.25        # added to both before the ratio: two near-still eyes (0.05 against 0.01) are not a 5x finding
# eye-swap: the eyes' typical pictures must differ by SWAP_MIN_SEP (else a swap can't be told from the scene; a far, flat view);
# a swapped frame is at least SWAP_OWN_FRAC of that separation from its own eye's typical picture and nearer the other eye's than
# SWAP_RATIO of its distance to its own. A swapped synthetic frame measures 0.02 (raw) and 0.11 (view) of its distance to its own
# eye's picture from the other eye's; the unswapped frames 4.5 or more (5.4 or more at ME2's Procer wheel, where the eyes'
# pictures are 12.9 apart; on ME2's 3D cinema screen only 1.1-1.3: judged, with little room), another picture altogether 1.1.
SWAP_MIN_SEP = 1.0
SWAP_OWN_FRAC = 0.5
SWAP_RATIO = 0.5
# one-eye-only: each 16 x 16 tile of one eye with content (its grey levels' spread at least ONLY_CONTENT_STD) is looked for in the
# other eye along a horizontal disparity window (tangent units: near content as close as 0.26 m for a 64 mm eye distance, and a
# convergence shift the other way), +-2 px vertically. Its best match's mean difference over the tile's spread (the third-worst
# content quarter's): the synthetic stable pair's tiles measure 0.05 (median) and 0.09 (90th percentile), the half-occluded strips
# at its depth edges up to 1.7 (the corroboration rule in one_eye_only keeps those out), a checker patch in one eye 0.7-1.0; ME2's
# Procer wheel 0.11 (median), 0.30 (90th percentile), 0.67 at most, one steady tile per eye and neither corroborated. A tile is a
# finding when it has no match in at least ONLY_MIN_FRAC of the snapshots.
ONLY_TILE = 16
ONLY_CONTENT_STD = 8.0
ONLY_RATIO = 0.5
ONLY_MIN_MAD = 6.0
ONLY_DISP_TAN = (-0.15, 0.25)
ONLY_VSEARCH = 2
ONLY_MIN_FRAC = 0.5
ONLY_MIN_QUARTERS = 3      # of a tile's four 8 x 8 quarters, each matched at its own shift (a depth edge splits a tile in two)
ONLY_MIN_WINDOW = 0.6     # a tile whose disparity window is cut by the field's edge to under this share of it is not judged
MASK_BLACK = 3.0           # the other eye's whole search strip at or under this: a hidden-area mask or the field's black edge
DARK_EYE = 3.0             # one-eye-dark: one eye's mean at or under this while the other's is at least LIT_EYE
LIT_EYE = 15.0
# The poses (submitted relative to located): still while the head is still; quantisation of the JSON is far below these.
EYE_POSE_MM = 1.0
EYE_POSE_DEG = 0.1
EYE_FOV_DEG = 0.05
QUAD_MM = 2.0
QUAD_DEG = 0.2

KIND_ORDER = ['eye-swap', 'one-eye-dark', 'one-eye-unstable', 'one-eye-only', 'eye-pose-unstable', 'quad-pose-unstable']


# ---- Small vector and quaternion helpers (OpenXR's [x, y, z, w]) -------------------------------------------------------------
def qnorm(q):
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    return [c / n for c in q]


def qangle_deg(a, b):
    a, b = qnorm(a), qnorm(b)
    d = min(1.0, abs(sum(x * y for x, y in zip(a, b))))
    return math.degrees(2.0 * math.acos(d))


def qconj(q):
    return [-q[0], -q[1], -q[2], q[3]]


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz]


def qrot(q, v):
    q = qnorm(q)
    p = qmul(qmul(q, [v[0], v[1], v[2], 0.0]), qconj(q))
    return p[:3]


def dist_mm(a, b):
    return 1000.0 * math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


# ---- Inputs -------------------------------------------------------------------------------------------------------------------
def default_dir():
    return os.path.join(os.environ.get('LOCALAPPDATA', '.'), 'MEVR', 'snapshots')


def stamp_of_time(text):
    """'2026-12-03T18:00:00' or a stamp -> a string that sorts like the snapshots' stamps."""
    t = text.strip().replace('T', '_').replace(':', '-')
    return t


def load_meta(path):
    try:
        with open(path, encoding='utf-8-sig') as f:
            d = json.load(f)
    except (OSError, ValueError):
        return None
    if not isinstance(d, dict) or 'eyes' not in d or 'stamp' not in d:
        return None
    d['_path'] = os.path.abspath(path)
    d['_dir'] = os.path.dirname(os.path.abspath(path))
    return d


def collect(inputs, folder, tag, since):
    paths = []
    for item in inputs:
        if os.path.isdir(item):
            paths += [os.path.join(item, n) for n in sorted(os.listdir(item)) if n.lower().endswith('.json')]
        elif item.lower().endswith('.json'):
            paths.append(item)
        else:
            paths.append(os.path.join(folder, item + '.json'))
    if not inputs:
        if os.path.isdir(folder):
            # (a snapshot's JSON is named by its stamp: older ones are skipped before they are read, the folder holds hundreds)
            paths = [os.path.join(folder, n) for n in sorted(os.listdir(folder))
                     if n.lower().endswith('.json') and (not since or n[:-5] >= since)]
    metas, missing = [], []
    seen = set()
    for p in paths:
        m = load_meta(p)
        if m is None:
            if inputs and not os.path.isdir(p):
                missing.append(p)
            continue
        if tag and m.get('tag') != tag:
            continue
        if since and str(m.get('stamp', '')) < since:
            continue
        if m['_path'] in seen:
            continue
        seen.add(m['_path'])
        metas.append(m)
    metas.sort(key=lambda m: (str(m.get('stamp')), m.get('frame', 0)))
    # The same headset frame twice (two requests answered on one frame) is one frame.
    out, frames = [], set()
    for m in metas:
        key = m.get('frame')
        if key is not None and key in frames:
            continue
        frames.add(key)
        out.append(m)
    return out, missing


def eye_entry(meta, name):
    for e in meta.get('eyes') or []:
        if e.get('eye') == name:
            return e
    return None


def eye_file(meta, name, layer):
    e = eye_entry(meta, name)
    if e is None:
        return None
    f = e.get('worldFile') if layer == 'world' and e.get('worldFile') else e.get('file')
    return os.path.join(meta['_dir'], f) if f else None


def head_pose(meta):
    h = meta.get('head') or {}
    if h.get('valid') and h.get('orientation') and h.get('center'):
        return h['orientation'], h['center']
    left, right = eye_entry(meta, 'left'), eye_entry(meta, 'right')
    if left and right and left.get('pose') and right.get('pose'):
        p = [(a + b) / 2 for a, b in zip(left['pose']['position'], right['pose']['position'])]
        return left['pose']['orientation'], p
    return None, None


def still_set(metas, deg, mm):
    """The indices kept (the largest group within the thresholds of one frame) and the dropped ones with why."""
    poses = [head_pose(m) for m in metas]
    if all(q is None for q, _ in poses):
        return list(range(len(metas))), [], 'no head pose in the snapshots: not filtered'
    best = None
    for i, (qi, pi) in enumerate(poses):
        if qi is None:
            continue
        members = [j for j, (qj, pj) in enumerate(poses)
                   if qj is not None and qangle_deg(qi, qj) <= deg and dist_mm(pi, pj) <= mm]
        if best is None or len(members) > len(best[1]):
            best = (i, members)
    ref, keep = best
    dropped = []
    for j, (qj, pj) in enumerate(poses):
        if j in keep:
            continue
        if qj is None:
            dropped.append((j, 'no head pose'))
        else:
            dropped.append((j, 'head moved {:.2f} deg, {:.1f} mm from the still set'.format(
                qangle_deg(poses[ref][0], qj), dist_mm(poses[ref][1], pj))))
    return keep, dropped, ''


# ---- Pictures -------------------------------------------------------------------------------------------------------------------
def tans(fov):
    return (math.tan(math.radians(fov['leftDeg'])), math.tan(math.radians(fov['rightDeg'])),
            math.tan(math.radians(fov['upDeg'])), math.tan(math.radians(fov['downDeg'])))


def work_size(eye, image_size):
    w, h = image_size
    ww = min(WORK_W, w)
    fov = eye.get('fov')
    if fov:
        l, r, u, d = tans(fov)
        if r > l and u > d:
            return ww, max(8, int(round(ww * (u - d) / (r - l))))
    return ww, max(8, int(round(ww * h / w)))


def load_grey(path, eye):
    with Image.open(path) as im:
        im.load()
        size = im.size
        target = work_size(eye, size)
        if im.mode not in ('RGB', 'RGBA', 'L'):
            im = im.convert('RGBA')
        k = max(1, min(size[0] // max(1, target[0]), size[1] // max(1, target[1])))
        if k > 1:
            im = im.reduce(k)
        im = im.convert('L')
        im = im.resize(target, Image.BOX if im.size[0] >= target[0] else Image.BILINEAR)
        return np.asarray(im, dtype=np.float32), size


def sample(img, xs, ys):
    """Bilinear samples of img at columns xs and rows ys (separable: a grid)."""
    h, w = img.shape

    def weights(coords, n):
        c = np.clip(coords, 0.0, n - 1.0)
        i0 = np.floor(c).astype(np.int64)
        i1 = np.minimum(i0 + 1, n - 1)
        return i0, i1, (c - i0).astype(np.float32)

    x0, x1, wx = weights(np.asarray(xs, dtype=np.float64), w)
    y0, y1, wy = weights(np.asarray(ys, dtype=np.float64), h)
    cols = img[:, x0] * (1.0 - wx) + img[:, x1] * wx
    return cols[y0, :] * (1.0 - wy)[:, None] + cols[y1, :] * wy[:, None]


def resize_to(img, shape):
    h, w = shape
    if img.shape == (h, w):
        return img
    xs = (np.arange(w) + 0.5) * img.shape[1] / w - 0.5
    ys = (np.arange(h) + 0.5) * img.shape[0] / h - 0.5
    return sample(img, xs, ys)


class SharedGrid:
    """Both eyes resampled onto one angular grid over the field they share (the left eye's frame; the right eye's turned in)."""

    def __init__(self, left, right, left_shape, right_shape):
        self.ok = False
        fl, fr = left.get('fov'), right.get('fov')
        if not fl or not fr:
            return
        ql = left.get('pose', {}).get('orientation', [0, 0, 0, 1])
        qr = right.get('pose', {}).get('orientation', [0, 0, 0, 1])
        rel = qmul(qconj(ql), qr)  # the right eye's frame seen from the left eye's
        self.cant_deg = qangle_deg(ql, qr)

        def to_left(t, axis):
            v = [t, 0.0, -1.0] if axis == 0 else [0.0, t, -1.0]
            u = qrot(rel, v)
            return u[axis] / -u[2]

        def to_right(t, axis):
            v = [t, 0.0, -1.0] if axis == 0 else [0.0, t, -1.0]
            u = qrot(qconj(rel), v)
            return u[axis] / -u[2]

        L, R = tans(fl), tans(fr)
        tl, tr = max(L[0], to_left(R[0], 0)), min(L[1], to_left(R[1], 0))
        tu, td = min(L[2], to_left(R[2], 1)), max(L[3], to_left(R[3], 1))
        if tr - tl < 0.2 or tu - td < 0.2:
            return
        self.field = (tl, tr, tu, td)
        gw = GRID_W
        gh = max(16, int(round(gw * (tu - td) / (tr - tl))))
        ts = tl + (np.arange(gw) + 0.5) / gw * (tr - tl)
        ss = tu - (np.arange(gh) + 0.5) / gh * (tu - td)
        self.shape = (gh, gw)
        self.per_tan = gw / (tr - tl)
        hl, wl = left_shape
        hr, wr = right_shape
        self.left_xy = ((ts - L[0]) / (L[1] - L[0]) * wl - 0.5, (L[2] - ss) / (L[2] - L[3]) * hl - 0.5)
        tsr = np.array([to_right(t, 0) for t in ts])
        ssr = np.array([to_right(s, 1) for s in ss])
        self.right_xy = ((tsr - R[0]) / (R[1] - R[0]) * wr - 0.5, (R[2] - ssr) / (R[2] - R[3]) * hr - 0.5)
        self.work_shapes = {'left': left_shape, 'right': right_shape}
        self.ok = True

    def left(self, img):
        return sample(img, *self.left_xy)

    def right(self, img):
        return sample(img, *self.right_xy)

    def eye_box(self, eye, x0, y0, x1, y1, image_size):
        """A box of the grid (grid pixels) in that eye's own image pixels (its work image's coordinates scaled up)."""
        w, h = image_size
        xs, ys = self.left_xy if eye == 'left' else self.right_xy
        hh, hw = self.work_shapes[eye]
        sx, sy = w / hw, h / hh
        a = xs[max(0, min(len(xs) - 1, x0))] * sx
        b = xs[max(0, min(len(xs) - 1, x1 - 1))] * sx
        c = ys[max(0, min(len(ys) - 1, y0))] * sy
        d = ys[max(0, min(len(ys) - 1, y1 - 1))] * sy
        return [int(round(min(a, b))), int(round(min(c, d))), int(round(max(a, b))) + 1, int(round(max(c, d))) + 1]


def mad(a, b):
    return float(np.mean(np.abs(a - b)))


def tile_means(a, n=TILES):
    rows = np.array_split(np.arange(a.shape[0]), n)
    cols = np.array_split(np.arange(a.shape[1]), n)
    out = np.zeros((n, n), dtype=np.float64)
    for i, r in enumerate(rows):
        for j, c in enumerate(cols):
            out[i, j] = float(a[r[0]:r[-1] + 1, c[0]:c[-1] + 1].mean()) if len(r) and len(c) else 0.0
    return out


def tile_box(i, j, shape, image_size, n=TILES):
    h, w = shape
    W, H = image_size
    rows = np.array_split(np.arange(h), n)[i]
    cols = np.array_split(np.arange(w), n)[j]
    sx, sy = W / w, H / h
    return [int(cols[0] * sx), int(rows[0] * sy), int((cols[-1] + 1) * sx), int((rows[-1] + 1) * sy)]


# ---- The checks -------------------------------------------------------------------------------------------------------------
def instability(raw_l, raw_r, stamps, sizes):
    pairs = []
    tl = np.zeros((TILES, TILES))
    tr = np.zeros((TILES, TILES))
    for k in range(len(raw_l) - 1):
        dl = np.abs(raw_l[k + 1] - raw_l[k])
        dr = np.abs(raw_r[k + 1] - raw_r[k])
        pairs.append({'from': stamps[k], 'to': stamps[k + 1], 'left': round(float(dl.mean()), 3),
                      'right': round(float(dr.mean()), 3)})
        tl += tile_means(dl)
        tr += tile_means(dr)
    n = max(1, len(pairs))
    il = sum(p['left'] for p in pairs) / n
    ir = sum(p['right'] for p in pairs) / n
    ratio = (il + UNSTABLE_EPS) / (ir + UNSTABLE_EPS)
    result = {'left': round(il, 3), 'right': round(ir, 3), 'ratio': round(ratio, 3), 'pairs': pairs}
    finding = None
    if max(il, ir) >= UNSTABLE_FLOOR and (ratio >= UNSTABLE_RATIO or ratio <= 1.0 / UNSTABLE_RATIO):
        eye = 'left' if ratio > 1 else 'right'
        mine, other = (tl, tr) if eye == 'left' else (tr, tl)
        diff = (mine - other) / n
        order = np.dstack(np.unravel_index(np.argsort(-diff, axis=None), diff.shape))[0][:5]
        worst = []
        for i, j in order:
            worst.append({'tile': [int(i), int(j)], 'box': tile_box(int(i), int(j), raw_l[0].shape if eye == 'left'
                          else raw_r[0].shape, sizes[eye]), eye: round(float(mine[i, j] / n), 2),
                          'other': round(float(other[i, j] / n), 2)})
        big, small = (il, ir) if eye == 'left' else (ir, il)
        finding = {'kind': 'one-eye-unstable', 'eye': eye,
                   'detail': '{} eye {:.1f}x the {}\'s frame-to-frame change ({:.2f} against {:.2f} grey levels)'.format(
                       eye, max(ratio, 1.0 / ratio), 'right' if eye == 'left' else 'left', big, small),
                   'worstTiles': worst}
    return result, finding


def swap_space(ls, rs):
    """Per frame, each eye's distance to its own typical picture and to the other eye's; the frames that look swapped."""
    ml = np.median(np.stack(ls), axis=0)
    mr = np.median(np.stack(rs), axis=0)
    xl = [mad(f, mr) for f in ls]
    xr = [mad(f, ml) for f in rs]

    def own(frames, x):
        cut = float(np.median(x))
        pick = [f for f, v in zip(frames, x) if v >= cut] or frames
        return np.median(np.stack(pick), axis=0)

    rl, rr = own(ls, xl), own(rs, xr)
    sep = mad(rl, rr)
    per = []
    swapped = {'left': [], 'right': []}
    for k in range(len(ls)):
        row = {}
        for eye, f, me, other in (('left', ls[k], rl, rr), ('right', rs[k], rr, rl)):
            to_own, to_other = mad(f, me), mad(f, other)
            row[eye] = {'toOwn': round(to_own, 3), 'toOther': round(to_other, 3)}
            if sep >= SWAP_MIN_SEP and to_own >= SWAP_OWN_FRAC * sep and to_other <= SWAP_RATIO * to_own:
                swapped[eye].append(k)
        per.append(row)
    return {'separation': round(sep, 3), 'judged': sep >= SWAP_MIN_SEP}, per, swapped


def unmatched_tiles(a, b, direction, dmin, dmax):
    """Tiles of `a` with content and no match in `b` within the disparity window: [(row, col, ratio, best)], judged count."""
    h, w = a.shape
    t = ONLY_TILE
    found, judged = [], 0
    span = dmax - dmin + 1
    for ty in range(0, h - t + 1, t):
        y0, y1 = max(0, ty - ONLY_VSEARCH), min(h, ty + t + ONLY_VSEARCH)
        for tx in range(0, w - t + 1, t):
            p = a[ty:ty + t, tx:tx + t]
            sd = float(p.std())
            if sd < ONLY_CONTENT_STD:
                continue
            if direction < 0:   # the left eye's tile: the right eye's content sits d to the left (x - d)
                bx0, bx1 = tx - dmax, tx - dmin + t
            else:               # the right eye's tile: the left eye's sits d to the right (x + d)
                bx0, bx1 = tx + dmin, tx + dmax + t
            cx0, cx1 = max(0, bx0), min(w, bx1)
            if cx1 - cx0 - t + 1 < ONLY_MIN_WINDOW * span:
                continue
            strip = b[y0:y1, cx0:cx1]
            if float(strip.max()) <= MASK_BLACK:
                continue
            judged += 1
            # Each quarter of the tile finds its own best shift: a tile across a depth edge (a face before a wall) has its
            # halves at two disparities, so no one shift matches it whole; a quarter mostly on one side does. The tile has no
            # match when at least ONLY_MIN_QUARTERS of its quarters with content have none.
            h2 = t // 2
            win = sliding_window_view(strip, (t, t))
            diff = np.abs(win - p).reshape(win.shape[0], win.shape[1], 2, h2, 2, h2).mean(axis=(3, 5))
            best_q = diff.min(axis=(0, 1))
            sd_q = p.reshape(2, h2, 2, h2).std(axis=(1, 3))
            content = sd_q >= ONLY_CONTENT_STD / 2
            bad = content & (best_q >= ONLY_RATIO * (sd_q + 1e-6)) & (best_q >= ONLY_MIN_MAD)
            if int(content.sum()) >= ONLY_MIN_QUARTERS and int(bad.sum()) >= ONLY_MIN_QUARTERS:
                best = float(best_q[content].mean())
                flat = float(strip.std()) < ONLY_CONTENT_STD / 2  # the other eye has nothing there at all
                found.append((ty // t, tx // t, best / (sd + 1e-6), best, sd, flat))
    return found, judged


def one_eye_only(views_l, views_r, grid, stamps, sizes):
    dmin = int(math.floor(ONLY_DISP_TAN[0] * grid.per_tan))
    dmax = int(math.ceil(ONLY_DISP_TAN[1] * grid.per_tan))
    n = len(views_l)
    counts = {'left': {}, 'right': {}}
    judged = 0
    per = []
    for k in range(n):
        fl, jl = unmatched_tiles(views_l[k], views_r[k], -1, dmin, dmax)
        fr, jr = unmatched_tiles(views_r[k], views_l[k], +1, dmin, dmax)
        judged += jl + jr
        per.append({'stamp': stamps[k], 'left': len(fl), 'right': len(fr)})
        for eye, found in (('left', fl), ('right', fr)):
            for row, col, ratio, best, sd, flat in found:
                c = counts[eye].setdefault((row, col), [0, 0.0, 0.0, 0.0, 0])
                c[0] += 1
                c[1] = max(c[1], ratio)
                c[2] = max(c[2], best)
                c[3] = max(c[3], sd)
                c[4] += 1 if flat else 0
    need = max(1, int(math.ceil(ONLY_MIN_FRAC * n)))
    steady = {eye: {key: v for key, v in counts[eye].items() if v[0] >= need} for eye in ('left', 'right')}
    # A depth edge shows each eye a strip of the far wall the other eye can't see (half-occlusion: the left eye left of a near
    # face, the right eye right of it), so one eye's unmatched tiles alone are no finding. Content drawn in one eye only is
    # corroborated: the other eye has nothing there (flat), or the other eye's tiles at the same place are unmatched too (its
    # world there is covered in the first eye). Half-occlusion strips of the two eyes lie on opposite sides of the near thing.
    corroborated = {'left': {}, 'right': {}}
    for eye, other in (('left', 'right'), ('right', 'left')):
        for (row, col), v in steady[eye].items():
            near = any(abs(row - r) <= 1 and abs(col - c) <= 1 for (r, c) in steady[other])
            if near or v[4] >= need:
                corroborated[eye][(row, col)] = v
    persistent = {}
    for eye in ('left', 'right'):
        persistent[eye] = sorted(((v[0], v[1], v[2], v[3], key) for key, v in corroborated[eye].items()), reverse=True)
    findings = []
    if persistent['left'] or persistent['right']:
        # Content drawn over a textured world in one eye hides the world there, so the other eye's world has no match either:
        # both eyes flag the place. The eye with the sharper unmatched content (a UI, a quad's text) is named; both are listed.
        def sharpness(eye):
            tiles = persistent[eye]
            return sum(t[3] for t in tiles) / len(tiles) if tiles else -1.0
        eye = 'left' if sharpness('left') >= sharpness('right') else 'right'
        other = 'right' if eye == 'left' else 'left'

        def worst(e):
            out = []
            for frames, ratio, best, sd, (row, col) in persistent[e][:8]:
                x0, y0 = col * ONLY_TILE, row * ONLY_TILE
                out.append({'tile': [row, col], 'frames': frames, 'ratio': round(ratio, 2), 'meanDiff': round(best, 1),
                            'contrast': round(sd, 1), 'box': grid.eye_box(e, x0, y0, x0 + ONLY_TILE, y0 + ONLY_TILE, sizes[e])})
            return out
        detail = '{} tile{} of the {} eye with no match in the {} eye in at least {} of {} snapshots'.format(
            len(persistent[eye]), '' if len(persistent[eye]) == 1 else 's', eye, other, need, n)
        if persistent[other]:
            detail += ' ({} of the {} eye\'s too, its content less sharp: what the first covers)'.format(len(persistent[other]), other)
        findings.append({'kind': 'one-eye-only', 'eye': eye, 'detail': detail, 'worstTiles': worst(eye),
                         'otherEyeTiles': worst(other)})
    summary = {'disparityPx': [dmin, dmax], 'tilesJudged': judged, 'perFrame': per,
               'steadyUnmatched': {e: len(steady[e]) for e in steady},
               'uncorroborated': {e: len(steady[e]) - len(corroborated[e]) for e in steady}}
    return summary, findings


def projection_views(meta):
    out = {}
    for layer in meta.get('layers') or []:
        if layer.get('type') == 'projection' and layer.get('name') in ('left', 'right') and layer['name'] not in out:
            out[layer['name']] = layer
    return out


def submitted_quad(layer):
    """A quad the frame submitted: the snapshot also lists the eyes' source and copied images as quads (not located, size 0, a
    zero orientation) for their PNGs; those have no pose to judge."""
    if layer.get('located') is False:
        return False
    q = (layer.get('pose') or {}).get('orientation') or [0, 0, 0, 0]
    size = layer.get('size') or [1, 1]
    return any(abs(c) > 1e-9 for c in q) and any(abs(float(s)) > 1e-9 for s in size)


def pose_checks(metas):
    """The submitted eye views relative to the located eyes, and the quads, over the kept frames."""
    result = {'eyes': None, 'quads': []}
    findings = []
    views = [projection_views(m) for m in metas]
    if all('left' in v and 'right' in v for v in views) and len(views) >= 2:
        eyes = {}
        for eye, located_key in (('left', 'leftEye'), ('right', 'rightEye')):
            offs, turns, fovs = [], [], []
            for m, v in zip(metas, views):
                sub = v[eye]
                loc = (m.get('head') or {}).get(located_key)
                p, q = sub['pose']['position'], sub['pose']['orientation']
                if loc:
                    offs.append([a - b for a, b in zip(p, loc['position'])])
                    turns.append(qmul(qconj(qnorm(loc['orientation'])), qnorm(q)))
                else:
                    offs.append(list(p))
                    turns.append(qnorm(q))
                f = sub.get('fov') or {}
                fovs.append([f.get('leftDeg', 0), f.get('rightDeg', 0), f.get('upDeg', 0), f.get('downDeg', 0)])
            med = [float(np.median([o[i] for o in offs])) for i in range(3)]
            move = max(dist_mm(o, med) for o in offs)
            turn = max(qangle_deg(turns[0], t) for t in turns)
            fov_med = [float(np.median([f[i] for f in fovs])) for i in range(4)]
            fov = max(max(abs(f[i] - fov_med[i]) for i in range(4)) for f in fovs)
            eyes[eye] = {'moveMm': round(move, 2), 'turnDeg': round(turn, 3), 'fovDeg': round(fov, 3),
                         'unstable': move > EYE_POSE_MM or turn > EYE_POSE_DEG or fov > EYE_FOV_DEG}
        seps = [dist_mm(v['left']['pose']['position'], v['right']['pose']['position']) for v in views]
        eyes['separationMm'] = [round(min(seps), 2), round(max(seps), 2)]
        result['eyes'] = eyes
        bad = [e for e in ('left', 'right') if eyes[e]['unstable']]
        if bad:
            eye = bad[0] if len(bad) == 1 else 'both'
            findings.append({'kind': 'eye-pose-unstable', 'eye': eye,
                             'detail': '; '.join('{} eye submitted {:.2f} mm, {:.3f} deg, fov {:.3f} deg off its median'.format(
                                 e, eyes[e]['moveMm'], eyes[e]['turnDeg'], eyes[e]['fovDeg']) for e in bad)})
    groups = {}
    for k, m in enumerate(metas):
        seen = {}
        for layer in m.get('layers') or []:
            if layer.get('type') != 'quad' or not layer.get('pose') or not submitted_quad(layer):
                continue
            key = (layer.get('name') or '?', int(layer.get('eyeVisibility') or 0))
            idx = seen.get(key, 0)
            seen[key] = idx + 1
            groups.setdefault(key + (idx,), []).append((k, layer))
    stats = {}
    for (name, vis, idx), items in sorted(groups.items()):
        if len(items) < 2:
            continue
        pos = [l['pose']['position'] for _, l in items]
        rot = [l['pose']['orientation'] for _, l in items]
        med = [float(np.median([p[i] for p in pos])) for i in range(3)]
        move = max(dist_mm(p, med) for p in pos)
        turn = max(qangle_deg(rot[0], r) for r in rot)
        # The part of its image a quad shows (a crop rect per eye: the 3D cinema screen's, research/108) and its size in metres.
        rects = sorted({tuple(l.get('rect') or ()) for _, l in items})
        sizes = sorted({tuple(round(float(s), 4) for s in (l.get('size') or ())) for _, l in items})
        entry = {'name': name, 'eyeVisibility': vis, 'index': idx, 'frames': len(items), 'moveMm': round(move, 2),
                 'turnDeg': round(turn, 3), 'rects': [list(r) for r in rects], 'sizes': [list(s) for s in sizes],
                 'moving': move > QUAD_MM or turn > QUAD_DEG or len(rects) > 1 or len(sizes) > 1}
        stats[(name, vis, idx)] = (entry, med)
        result['quads'].append(entry)
    for (name, vis, idx), (entry, med) in stats.items():
        if vis not in (1, 2) or not entry['moving']:
            continue
        # Its other-eye partner: the other eye's quad nearest it (the cinema screen's pair, quad0 left and quad1 right, shares
        # one pose); a pair that moves alike is the scene's, not one eye's.
        others = [(dist_mm(med, m2), e2) for (n2, v2, i2), (e2, m2) in stats.items() if v2 == 3 - vis]
        partner = min(others, key=lambda o: o[0])[1] if others else None
        if partner is not None and partner['moving']:
            continue
        eye = 'left' if vis == 1 else 'right'
        findings.append({'kind': 'quad-pose-unstable', 'eye': eye,
                         'detail': 'quad {} (the {} eye only) moved {:.1f} mm, {:.2f} deg{}{} with the head still{}'.format(
                             name, eye, entry['moveMm'], entry['turnDeg'],
                             ', {} crop rects'.format(len(entry['rects'])) if len(entry['rects']) > 1 else '',
                             ', {} sizes'.format(len(entry['sizes'])) if len(entry['sizes']) > 1 else '',
                             '; its other-eye partner held' if partner else '; no other-eye partner')})
    return result, findings


# ---- The whole burst ----------------------------------------------------------------------------------------------------------
def check(metas, layer='composed', head_deg=HEAD_STILL_DEG, head_mm=HEAD_STILL_MM, missing=()):
    result = {'tool': 'eye-pair-check', 'version': 1, 'layer': layer, 'verdict': 'unusable', 'verdicts': [],
              'findings': [], 'frames': {'given': len(metas), 'used': 0, 'stamps': [], 'dropped': []},
              'thresholds': {k: v for k, v in globals().items() if k.isupper() and isinstance(v, (int, float, tuple))}}
    for m in missing:
        result['frames']['dropped'].append({'stamp': None, 'why': 'no snapshot JSON at ' + m})
    usable = []
    for m in metas:
        files = [eye_file(m, 'left', layer), eye_file(m, 'right', layer)]
        if None in files or not all(os.path.isfile(f) for f in files):
            result['frames']['dropped'].append({'stamp': m.get('stamp'), 'why': 'an eye picture is missing'})
            continue
        usable.append(m)
    keep, dropped, note = still_set(usable, head_deg, head_mm)
    if note:
        result['note'] = note
    for j, why in dropped:
        result['frames']['dropped'].append({'stamp': usable[j].get('stamp'), 'why': why})
    kept = [usable[j] for j in sorted(keep)]
    stamps = [m.get('stamp') for m in kept]
    result['frames']['used'] = len(kept)
    result['frames']['stamps'] = stamps
    result['frames']['info'] = [{'stamp': m.get('stamp'), 'frame': m.get('frame'), 'tag': m.get('tag'),
                                 'gameMode': (m.get('mod') or {}).get('gameMode'),
                                 'cineScreen': bool((m.get('cineScreen') or {}).get('active')),
                                 'layers': [l.get('name') for l in m.get('layers') or []]} for m in kept]
    if len(kept) < MIN_FRAMES:
        result['summary'] = 'eyes: unusable ({} usable snapshot{} with the head still, {} needed)'.format(
            len(kept), '' if len(kept) == 1 else 's', MIN_FRAMES)
        return result, 2
    raw_l, raw_r, view_l, view_r = [], [], [], []
    sizes = {}
    grid = None
    for m in kept:
        el, er = eye_entry(m, 'left'), eye_entry(m, 'right')
        gl, size_l = load_grey(eye_file(m, 'left', layer), el)
        gr, size_r = load_grey(eye_file(m, 'right', layer), er)
        sizes = {'left': size_l, 'right': size_r}
        if raw_l and gl.shape != raw_l[0].shape:
            gl = resize_to(gl, raw_l[0].shape)
        if raw_r and gr.shape != raw_r[0].shape:
            gr = resize_to(gr, raw_r[0].shape)
        raw_l.append(gl)
        raw_r.append(gr)
        if grid is None:
            grid = SharedGrid(el, er, gl.shape, gr.shape)
        if grid.ok:
            view_l.append(grid.left(gl))
            view_r.append(grid.right(gr))
    findings = []
    # one eye's frame-to-frame change
    inst, finding = instability(raw_l, raw_r, stamps, sizes)
    result['instability'] = inst
    if finding:
        findings.append(finding)
    # one eye showing the other's picture: as it is (raw) and as the other's view in this eye's field (view)
    raw_r_same = [resize_to(f, raw_l[0].shape) for f in raw_r]
    swap = {}
    swap['raw'], per_raw, swapped_raw = swap_space(raw_l, raw_r_same)
    per_view, swapped_view = None, {'left': [], 'right': []}
    if grid.ok:
        swap['view'], per_view, swapped_view = swap_space(view_l, view_r)
    per_frame = []
    for k, s in enumerate(stamps):
        row = {'stamp': s, 'raw': per_raw[k]}
        if per_view:
            row['view'] = per_view[k]
        row['mean'] = {'left': round(float(raw_l[k].mean()), 2), 'right': round(float(raw_r[k].mean()), 2)}
        per_frame.append(row)
    swap['perFrame'] = per_frame
    result['swap'] = swap
    for eye in ('left', 'right'):
        frames = sorted(set(swapped_raw[eye]) | set(swapped_view[eye]))
        if frames:
            how = []
            if swapped_raw[eye]:
                how.append('raw')
            if swapped_view[eye]:
                how.append('view')
            findings.append({'kind': 'eye-swap', 'eye': eye, 'how': how, 'stamps': [stamps[k] for k in frames],
                             'detail': '{} eye showed the {} eye\'s {} in {} of {} snapshots ({})'.format(
                                 eye, 'right' if eye == 'left' else 'left',
                                 'picture' if how == ['raw'] else 'view' if how == ['view'] else 'picture and view',
                                 len(frames), len(stamps), ', '.join(stamps[k] for k in frames))})
    # one eye dark while the other is lit
    for eye, mine, other in (('left', raw_l, raw_r), ('right', raw_r, raw_l)):
        dark = [k for k in range(len(stamps)) if float(mine[k].mean()) <= DARK_EYE and float(other[k].mean()) >= LIT_EYE]
        if dark:
            findings.append({'kind': 'one-eye-dark', 'eye': eye, 'stamps': [stamps[k] for k in dark],
                             'detail': '{} eye dark (mean at most {}) while the other was lit in {} of {} snapshots'.format(
                                 eye, DARK_EYE, len(dark), len(stamps))})
    # content in one eye only
    if grid.ok:
        only, only_findings = one_eye_only(view_l, view_r, grid, stamps, sizes)
        only['field'] = [round(v, 4) for v in grid.field]
        only['grid'] = list(grid.shape)
        only['eyesTurnedDeg'] = round(grid.cant_deg, 3)
        result['oneEyeOnly'] = only
        findings += only_findings
    else:
        result['oneEyeOnly'] = {'judged': False, 'why': 'no field of view shared by the eyes in the JSON'}
    # the poses the runtime composes with
    poses, pose_findings = pose_checks(kept)
    result['poses'] = poses
    findings += pose_findings
    oneeye = sorted({(l.get('name'), l.get('eyeVisibility')) for m in kept for l in m.get('layers') or []
                     if l.get('type') == 'quad' and l.get('eyeVisibility') in (1, 2)})
    result['oneEyeLayers'] = [{'name': n, 'eyeVisibility': v} for n, v in oneeye]
    # The layer set each snapshot submitted (a layer that comes and goes between frames: research/108's open candidate).
    sets = {}
    for m in kept:
        key = tuple((l.get('type'), l.get('name'), int(l.get('eyeVisibility') or 0)) for l in m.get('layers') or []
                    if l.get('type') != 'quad' or submitted_quad(l))
        sets[key] = sets.get(key, 0) + 1
    result['layerSets'] = [{'snapshots': c, 'layers': ['{}:{}{}'.format(t, nm, '' if not v else '/L' if v == 1 else '/R')
                                                        for t, nm, v in key]} for key, c in sets.items()]
    findings.sort(key=lambda f: KIND_ORDER.index(f['kind']) if f['kind'] in KIND_ORDER else 99)
    for f in findings:
        f['verdict'] = f['kind']  # (the sweep report reads a finding's `verdict`)
    result['findings'] = findings
    result['verdicts'] = []
    for f in findings:
        if f['kind'] not in result['verdicts']:
            result['verdicts'].append(f['kind'])
    result['verdict'] = result['verdicts'][0] if result['verdicts'] else 'clean'
    lead = findings[0]['detail'] if findings else 'no eye differs from the other'
    result['summary'] = 'eyes: {} ({}) | {} of {} snapshots | change L {:.2f} R {:.2f} (x{:.2f})'.format(
        result['verdict'], lead, len(kept), len(metas), inst['left'], inst['right'], inst['ratio'])
    return result, (1 if findings else 0)


def text_lines(result):
    lines = [result.get('summary', 'eyes: ' + result.get('verdict', '?'))]
    inst = result.get('instability')
    if inst:
        lines.append('  change frame to frame: left {:.2f}, right {:.2f} grey levels (ratio {:.2f}; a finding at x{} over {})'.format(
            inst['left'], inst['right'], inst['ratio'], UNSTABLE_RATIO, UNSTABLE_FLOOR))
    swap = result.get('swap')
    if swap:
        parts = []
        for space in ('raw', 'view'):
            if space in swap:
                parts.append('{} {:.2f}{}'.format(space, swap[space]['separation'], '' if swap[space]['judged'] else ' (too alike to judge)'))
        lines.append('  the eyes\' typical pictures apart: ' + ', '.join(parts))
    only = result.get('oneEyeOnly')
    if only and 'tilesJudged' in only:
        lines.append('  one eye only: {} tile looks over {} snapshots, disparity window {}..{} px'.format(
            only['tilesJudged'], len(only['perFrame']), only['disparityPx'][0], only['disparityPx'][1]))
    poses = result.get('poses') or {}
    if poses.get('eyes'):
        e = poses['eyes']
        lines.append('  submitted eye views (against the located eyes): left {} mm {} deg fov {} deg; right {} mm {} deg fov {} deg; '
                     'apart {}..{} mm'.format(e['left']['moveMm'], e['left']['turnDeg'], e['left']['fovDeg'], e['right']['moveMm'],
                                              e['right']['turnDeg'], e['right']['fovDeg'], *e['separationMm']))
    if poses.get('quads'):
        lines.append('  quads: ' + ', '.join('{}{} {} mm {} deg'.format(q['name'], '' if not q['eyeVisibility'] else
                     ('(L)' if q['eyeVisibility'] == 1 else '(R)'), q['moveMm'], q['turnDeg']) for q in poses['quads']))
    for f in result.get('findings', []):
        lines.append('  [{}] {}'.format(f['kind'], f['detail']))
    for d in result.get('frames', {}).get('dropped', []):
        lines.append('  dropped {}: {}'.format(d['stamp'], d['why']))
    return lines


def main(argv):
    ap = argparse.ArgumentParser(description='Judge a burst of eye snapshots for a problem in one eye only (research/112).')
    ap.add_argument('inputs', nargs='*', help='stamps, snapshot JSON files or folders')
    ap.add_argument('--dir', default=default_dir(), help='where stamps are looked up (default the snapshots folder)')
    ap.add_argument('--tag', default='', help="only snapshots whose JSON tag is this")
    ap.add_argument('--since', default='', help='only snapshots stamped at or after this time')
    ap.add_argument('--layer', choices=['composed', 'world'], default='composed')
    ap.add_argument('--out', default='', help='write the result JSON here')
    ap.add_argument('--head-deg', type=float, default=HEAD_STILL_DEG)
    ap.add_argument('--head-mm', type=float, default=HEAD_STILL_MM)
    args = ap.parse_args(argv)
    if np is None:
        print('eyes: unusable (numpy and Pillow are needed: {})'.format(IMPORT_ERROR))
        return 2
    metas, missing = collect(args.inputs, args.dir, args.tag, stamp_of_time(args.since) if args.since else '')
    result, code = check(metas, args.layer, args.head_deg, args.head_mm, missing)
    result['inputs'] = [m['_path'] for m in metas]
    if args.out:
        folder = os.path.dirname(os.path.abspath(args.out))
        os.makedirs(folder, exist_ok=True)
        with open(args.out, 'w', encoding='utf-8') as f:
            json.dump(result, f, indent=1)
    for line in text_lines(result):
        print(line)
    if args.out:
        print('  written: ' + os.path.abspath(args.out))
    return code


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

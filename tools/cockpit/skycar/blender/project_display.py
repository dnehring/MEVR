# SPDX-License-Identifier: MIT
"""The driver's flight display projected from the driver's eye (the owner, 2026-12-10: THRUST, ATTITUDE and ALTITUDE ran
into the hub's housing, and the display looked mis-aligned to the driver, "like it needs to change how it's projected").

The display (layer 1 of SkycarCockpit.sky, src/plugin/SkycarControls.cpp) took its UVs from the lab's recess surface, so its
artwork followed that surface's own layout: seen from the seat it leaned and stretched, and the rebuilt hub sleeve
(nearfield.py's step 'hub') now covers the recess's inboard part, where the right column sat. Here the artwork is a flat
panel facing the driver: each of the layer's vertices gets its UV from where the eye sees it on a plane square to the eye's
line to the display, and the 1600 x 720 picture is placed at the largest scale at which every drawn pixel of it (its ink:
the picture is drawn round the hub, its middle empty) lands where the eye sees the display's own surface (the sleeve, the
bezel and the dash in front of it ruled out by rays from the eye), a margin clear, nearest the display's middle.
The other layers and the geometry are kept byte for byte.

    blender -b <near-field scene .blend> --python project_display.py -- <in .sky> <out .sky> <artwork .png> [--preview <png>]

The scene is the near-field rebuild's (nearfield.py's output: the camera at the driver's eye, the sleeve in place); the
.sky's positions are from that eye in Unreal's axes (export_electronics.py: x, -y, z)."""
import math
import struct
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

LAYER = 1
ART = (1600, 720)             # the artwork's pixels (flight-display.ps1)
FRAME = (120, 75, 1490, 672)  # its arch frame's box (the outer arc), in those pixels: laid over what the eye sees
ELEMENTS = {                  # the parts that must be seen, in those pixels (flight-display.ps1's places), and their live
    'speed cluster': ((185, 440, 465, 625), [(291, 537, 361, 573)]),   # boxes (the readout's digits, SkycarControls.cpp)
    'bars': ((1220, 415, 1394, 585), []),
}
INSET = (.035, .05, .035, .09)  # the frame's box inside the seen box's (left, top, right, bottom): the bezel and the lip
MARGIN_CELLS = 12             # a part keeps this many cells clear of what hides it
CELL = 0.001                  # the visibility grid's cell, in the plane's units (tan of the angle from the eye's line)
SEE_SLACK = 0.004             # a ray that meets something this close before the point still sees it (m)
DISPLAY = 'Driver recess | flight systems'
NOT_OCCLUDERS = {DISPLAY, 'Original wheel - rotating transparent grips', 'Passenger recess | route preview',
                 'Upper center dial | projected halo', 'Left center dial | projected halo',
                 'Right center dial | projected halo'}


def log(*parts):
    print('PROJECT', *parts)


def read_sky(path):
    data = open(path, 'rb').read()
    magic, count, width, height = struct.unpack_from('<4sIII', data)
    if magic != b'SKY1':
        raise SystemExit(f'{path}: not a SkycarCockpit.sky')
    verts = np.frombuffer(data, dtype='<f4', count=count * 7, offset=64).reshape(count, 7).copy()
    return data, verts


def occluders(scene):
    dg = bpy.context.evaluated_depsgraph_get()
    bm = bmesh.new()
    for o in scene.objects:
        if o.type != 'MESH' or o.hide_render or o.name in NOT_OCCLUDERS or not o.visible_get():
            continue
        e = o.evaluated_get(dg)
        me = e.to_mesh()
        part = bmesh.new()
        part.from_mesh(me)
        part.transform(e.matrix_world)
        e.to_mesh_clear()
        temp = bpy.data.meshes.new('occluder')
        part.to_mesh(temp)
        part.free()
        bm.from_mesh(temp)
        bpy.data.meshes.remove(temp)
    tree = BVHTree.FromBMesh(bm)
    bm.free()
    return tree


def artwork_ink(path, threshold=0.05):
    """The artwork's drawn pixels (brightness times alpha over `threshold`: the picture is opaque black where nothing is
    drawn, and the shader lights by brightness), rows top-down: what must land on surface the eye sees. The picture is drawn
    round the hub (its middle is empty), so its rectangle may cross the hub; its ink may not."""
    img = bpy.data.images.load(path)
    w, h = img.size
    px = np.array(img.pixels[:], dtype=np.float32).reshape(h, w, 4)[::-1]
    bpy.data.images.remove(img)
    return px[..., :3].max(-1) * px[..., 3] > threshold


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    source, out, artwork = args[0], args[1], args[2]
    preview = args[args.index('--preview') + 1] if '--preview' in args else None
    scene = bpy.context.scene
    scene.frame_set(20)
    eye = scene.camera.matrix_world.translation.copy()
    data, verts = read_sky(source)
    mine = np.nonzero(verts[:, 5] == LAYER)[0]
    world = [Vector((eye.x + v[0], eye.y - v[1], eye.z + v[2])) for v in verts[mine]]
    centroid = sum(world, Vector()) / len(world)
    f = (centroid - eye).normalized()
    right = f.cross(Vector((0, 0, 1))).normalized()   # the driver's right (-y: Blender's +y is the car's left)
    up = right.cross(f).normalized()

    def plane(p):
        d = p - eye
        z = d.dot(f)
        return d.dot(right) / z, d.dot(up) / z

    tree = occluders(scene)

    def seen(p):
        d = p - eye
        dist = d.length
        hit = tree.ray_cast(eye, d / dist, dist - SEE_SLACK)
        return hit[0] is None

    xy = np.array([plane(p) for p in world])
    tris = len(mine) // 3
    x0, y0 = xy.min(0) - CELL
    x1, y1 = xy.max(0) + CELL
    cols, rows = int((x1 - x0) / CELL) + 1, int((y1 - y0) / CELL) + 1
    mask = np.zeros((rows, cols), dtype=bool)
    hidden_tris = 0
    for t in range(tris):
        a, b, c = world[3 * t], world[3 * t + 1], world[3 * t + 2]
        samples = [a, b, c, (a + b + c) / 3, (a + b) / 2, (b + c) / 2, (c + a) / 2]
        if not all(seen(p) for p in samples):
            hidden_tris += 1
            continue
        pa, pb, pc = xy[3 * t], xy[3 * t + 1], xy[3 * t + 2]
        lo = np.floor((np.minimum(np.minimum(pa, pb), pc) - (x0, y0)) / CELL).astype(int)
        hi = np.ceil((np.maximum(np.maximum(pa, pb), pc) - (x0, y0)) / CELL).astype(int)
        gx, gy = np.meshgrid(np.arange(lo[0], hi[0] + 1), np.arange(lo[1], hi[1] + 1))
        px = x0 + (gx + .5) * CELL
        py = y0 + (gy + .5) * CELL

        def side(p, q):
            return (q[0] - p[0]) * (py - p[1]) - (q[1] - p[1]) * (px - p[0])

        s1, s2, s3 = side(pa, pb), side(pb, pc), side(pc, pa)
        inside = ((s1 >= 0) & (s2 >= 0) & (s3 >= 0)) | ((s1 <= 0) & (s2 <= 0) & (s3 <= 0))
        gy, gx = gy[inside], gx[inside]
        keep = (gy >= 0) & (gy < rows) & (gx >= 0) & (gx < cols)
        mask[gy[keep], gx[keep]] = True
    # The artwork's arch frame (its outer arc's box, in its pixels) onto the box of what the eye sees of the display.
    seen_rows, seen_cols = np.nonzero(mask)
    mx0, mx1 = x0 + seen_cols.min() * CELL, x0 + (seen_cols.max() + 1) * CELL
    my0, my1 = y0 + seen_rows.min() * CELL, y0 + (seen_rows.max() + 1) * CELL
    sw, sh = mx1 - mx0, my1 - my0   # the frame inside the box, clear of the bezel round it
    mx0, mx1, my0, my1 = mx0 + INSET[0] * sw, mx1 - INSET[2] * sw, my0 + INSET[3] * sh, my1 - INSET[1] * sh
    fx0, fy0, fx1, fy1 = FRAME

    def to_pixels(X, Y):
        return fx0 + (X - mx0) / (mx1 - mx0) * (fx1 - fx0), fy0 + (my1 - Y) / (my1 - my0) * (fy1 - fy0)

    px, py = to_pixels(xy[:, 0], xy[:, 1])
    verts[mine, 3] = px / ART[0]
    verts[mine, 4] = 1 - py / ART[1]
    body = verts.astype('<f4').tobytes()
    with open(out, 'wb') as stream:
        stream.write(data[:64] + body + data[64 + len(body):])
    # What of the artwork's ink the eye would not see (behind the hub, the bezel, the dash), by element.
    ink = artwork_ink(artwork)
    gy, gx = np.mgrid[0:rows, 0:cols]
    cpx, cpy = to_pixels(x0 + (gx + .5) * CELL, y0 + (gy + .5) * CELL)
    ix, iy = np.clip(cpx.astype(int), 0, ART[0] - 1), np.clip(cpy.astype(int), 0, ART[1] - 1)
    inside = (cpx >= 0) & (cpx < ART[0]) & (cpy >= 0) & (cpy < ART[1])
    on_ink = inside & ink[iy, ix]
    deg = math.degrees
    log(f'{tris} triangles of layer {LAYER}, {hidden_tris} not wholly seen from the eye ({eye.x:.3f}, {eye.y:.3f}, {eye.z:.3f})')
    log(f'the frame over {deg(math.atan(mx1) - math.atan(mx0)):.1f} x {deg(math.atan(my1) - math.atan(my0)):.1f} degrees '
        f'from the eye; scale x {(mx1 - mx0) / (fx1 - fx0) * 1000:.3f}, y {(my1 - my0) / (fy1 - fy0) * 1000:.3f} (plane units '
        f'a thousand pixels)')
    # Each part's ink (and its live box) as pixels; the smallest shift (in pixels) that puts all of it on seen surface
    # with MARGIN_CELLS to spare, for flight-display.ps1 and SkycarControls.cpp to move it by.
    blocked = ~mask
    for _ in range(MARGIN_CELLS):
        grown = blocked.copy()
        grown[1:] |= blocked[:-1]
        grown[:-1] |= blocked[1:]
        grown[:, 1:] |= blocked[:, :-1]
        grown[:, :-1] |= blocked[:, 1:]
        blocked = grown

    def hidden_at(pxs, pys, dx, dy):
        X = mx0 + (pxs + dx - fx0) / (fx1 - fx0) * (mx1 - mx0)
        Y = my1 - (pys + dy - fy0) / (fy1 - fy0) * (my1 - my0)
        c = ((X - x0) / CELL).astype(int)
        r = ((Y - y0) / CELL).astype(int)
        out = (r < 0) | (r >= rows) | (c < 0) | (c >= cols)
        r, c = np.clip(r, 0, rows - 1), np.clip(c, 0, cols - 1)
        return int((out | blocked[r, c]).sum())

    for name, ((ex0, ey0, ex1, ey1), live) in ELEMENTS.items():
        sub = ink[ey0:ey1, ex0:ex1].copy()
        for lx0, ly0, lx1, ly1 in live:
            sub[ly0 - ey0:ly1 - ey0, lx0 - ex0:lx1 - ex0] = True
        ys, xs = np.nonzero(sub)
        pxs, pys = xs + ex0 + .5, ys + ey0 + .5
        now = hidden_at(pxs, pys, 0, 0)
        best = None
        if now:
            for reach in range(5, 200, 5):
                for dx in range(-reach, reach + 1, 5):
                    for dy in range(-reach, reach + 1, 5):
                        if max(abs(dx), abs(dy)) != reach:
                            continue
                        if hidden_at(pxs, pys, dx, dy) == 0 and (best is None or dx * dx + dy * dy < best[0]):
                            best = (dx * dx + dy * dy, dx, dy)
                if best:
                    break
        log(f'  {name}: {len(xs)} ink pixels, {now} within {MARGIN_CELLS} cells of hidden surface'
            + (f'; clear if moved {best[1]:+d}, {best[2]:+d} pixels' if best else ' (clear)' if not now else '; no shift clears it'))
    log('wrote', out)
    if preview:   # the seen surface grey, the ink orange where seen, red where hidden; bottom-up as Blender's
        rgb = np.zeros((rows, cols, 4), dtype=np.float32)
        rgb[..., 3] = 1
        rgb[mask, :3] = .30
        rgb[on_ink & mask, :3] = (1, .55, 0)
        rgb[on_ink & ~mask, :3] = (1, 0, 0)
        img = bpy.data.images.new('preview', cols, rows, alpha=True)
        img.pixels[:] = rgb.ravel()
        img.filepath_raw = preview
        img.file_format = 'PNG'
        img.save()
        log('preview', preview)

main()

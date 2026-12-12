# SPDX-License-Identifier: MIT
"""The steering hub's orange ring, layer 2 of SkycarCockpit.sky (the host's cockpit electronics, src/plugin/SkycarControls.cpp),
drawn with more detail (the owner, 2026-12-10: "the driver steering wheel hub orange looks a little too plain").

The lab's export took the ring's UVs from the hub mesh as Blender had them: an ellipse of about 200 x 100 texels in a corner
of the layer, too coarse for anything finer than its plain band. Here the ring's triangles get a planar mapping in the hub's
own plane (the eye's up kept up) onto a 512 x 512 square of the layer, nothing else of which is used, and the ring is drawn
there by rule: a band of twelve segments, a ring of 24 ticks (longer every 90 degrees), a thin ring, four inner arcs with
their gaps at the cardinal points and a marker at the top. Brightness is the shader's light (orange, layer 2 at half strength).
Geometry, the other layers and the other triangles are kept byte for byte.

    python tools/cockpit/skycar/hub-ring.py <in .sky> <out .sky> [--preview <png>]"""
import math
import struct
import sys

import numpy as np

LAYER = 2
SQUARE = 512        # texels of the square the ring is drawn on (u 0 to 0.5, v 0 to 1 of the 1024 x 512 layer)
SPAN = 1.3          # the square spans this many ring radii each side of the centre (the triangles reach about 1.25)
SUPER = 4           # samples per texel, each axis


def ring(r, a):
    """The ring's light at radius r (1 = the disc's edge) and angle a (degrees, 0 at the top, clockwise as the driver sees
    it): 0 to 1."""
    light = np.zeros_like(r)

    def band(r0, r1):
        return (r >= r0) & (r < r1)

    def every(step, width, offset=0.0):
        return ((a - offset) % step) < width

    # The outer band: twelve segments, 5-degree gaps, the segment at the top brighter.
    seg = band(.90, 1.0) & ~every(30, 5, -2.5)
    light = np.where(seg, np.where((a < 12.5) | (a > 347.5), 1.0, .78), light)
    # The edge's fine line inside the band.
    light = np.where(band(.865, .88), .42, light)
    # Ticks: 24, every 15 degrees, 3 wide; the cardinal ones longer and brighter.
    tick = every(15, 3, -1.5)
    cardinal = every(90, 4, -2)
    light = np.where(band(.76, .85) & tick, .62, light)
    light = np.where(band(.70, .85) & cardinal, .85, light)
    # A thin ring.
    light = np.where(band(.655, .675), .38, light)
    # Four inner arcs, gaps of 20 degrees at the cardinal points, each with a brighter end.
    arcs = band(.54, .585) & ~every(90, 20, -10)
    ends = arcs & (every(90, 4, 10) | every(90, 4, -14))
    light = np.where(arcs, .45, light)
    light = np.where(ends, .7, light)
    # The marker at the top: a triangle pointing in, over the band.
    tri = (r > .78) & (r < .99) & (np.abs(((a + 180) % 360) - 180) < (r - .78) * 30)
    light = np.where(tri, 1.0, light)
    return light


def main():
    args = sys.argv[1:]
    source, out = args[0], args[1]
    preview = args[args.index('--preview') + 1] if '--preview' in args else None
    data = open(source, 'rb').read()
    magic, count, width, height = struct.unpack_from('<4sIII', data)
    end = 64 + count * 28
    size = width * height * 4
    if magic != b'SKY1' or (width, height) != (1024, 512) or len(data) != end + 3 * size:
        raise SystemExit(f'hub-ring.py: {source} is not a SkycarCockpit.sky')
    verts = np.frombuffer(data, dtype='<f4', count=count * 7, offset=64).reshape(count, 7).copy()
    mine = np.nonzero(verts[:, 5] == LAYER)[0]
    p = verts[mine, :3].astype(np.float64)
    # The hub's plane: its normal the positions' least spread; up the eye's up (+z) in that plane, right from them.
    centre = p.mean(0)
    _, _, vt = np.linalg.svd(p - centre)
    normal = vt[2] if vt[2][0] < 0 else -vt[2]          # towards the eye (the positions are from the eye, +x ahead)
    up = np.array([0, 0, 1.0]) - normal * normal[2]
    up /= np.linalg.norm(up)
    right = np.cross(up, normal)                          # Unreal's +y is the driver's right
    if right[1] < 0:
        right = -right
    x, y = (p - centre) @ right, (p - centre) @ up
    # The disc's rim: a circle fitted to the outermost vertex of each 10-degree sector, sectors reaching past the median
    # rim left out (a few stray triangles beyond the disc), fitted twice.
    cx, cy = float(np.median(x)), float(np.median(y))
    for _ in range(2):
        ang = np.degrees(np.arctan2(x - cx, y - cy)) % 360
        rad = np.hypot(x - cx, y - cy)
        rim = []
        for s in range(36):
            sel = np.nonzero((ang >= s * 10) & (ang < s * 10 + 10))[0]
            if len(sel):
                rim.append(sel[np.argmax(rad[sel])])
        rim = np.array(rim)
        keep = rim[rad[rim] < np.median(rad[rim]) * 1.08]
        A = np.column_stack([2 * x[keep], 2 * y[keep], np.ones(len(keep))])
        sol = np.linalg.lstsq(A, x[keep] ** 2 + y[keep] ** 2, rcond=None)[0]
        cx, cy = float(sol[0]), float(sol[1])
        edge = float(math.sqrt(sol[2] + cx * cx + cy * cy))
    radius = np.hypot(x - cx, y - cy)
    u = ((x - cx) / (edge * SPAN) + 1) / 2 * (SQUARE / width)
    v = ((y - cy) / (edge * SPAN) + 1) / 2 * (SQUARE / height)
    verts[mine, 3] = u
    verts[mine, 4] = v
    # The square, supersampled: rows bottom-up (v up), as the layer is stored.
    n = SQUARE * SUPER
    t = (np.arange(n) + .5) / n * 2 - 1
    gx, gy = np.meshgrid(t * SPAN, t * SPAN)
    r = np.hypot(gx, gy)
    a = np.degrees(np.arctan2(gx, gy)) % 360               # 0 at the top, clockwise as the driver sees it
    light = ring(r, a).reshape(SQUARE, SUPER, SQUARE, SUPER).mean((1, 3))
    layer = np.zeros((height, width, 4), dtype=np.uint8)
    layer[..., 3] = 255
    grey = np.rint(np.clip(light, 0, 1) * 255).astype(np.uint8)
    layer[:SQUARE, :SQUARE, 0] = grey
    layer[:SQUARE, :SQUARE, 1] = grey
    layer[:SQUARE, :SQUARE, 2] = grey
    body = verts.astype('<f4').tobytes()
    at = end + LAYER * size
    with open(out, 'wb') as stream:
        stream.write(data[:64] + body + data[64 + len(body):at] + layer.tobytes() + data[at + size:])
    stray = int((radius > edge * 1.05).sum())
    print(f'{out}: layer {LAYER}, {len(mine) // 3} triangles mapped onto the hub plane (edge {edge * 1000:.1f} mm, normal '
          f'{normal.round(3).tolist()}, {stray} vertices past the edge); the ring drawn on {SQUARE} x {SQUARE} texels')
    if preview:
        from PIL import Image, ImageDraw
        img = Image.fromarray(grey[::-1]).convert('RGB')
        draw = ImageDraw.Draw(img)
        for k in range(len(mine) // 3):
            tri = [(u[3 * k + j] * width, (1 - v[3 * k + j] * height / SQUARE) * SQUARE) for j in range(3)]
            draw.polygon(tri, outline=(0, 70, 200))
        img.save(preview)


if __name__ == '__main__':
    main()

# SPDX-License-Identifier: GPL-3.0-only
"""Replace the lab display and hub with a curved flight panel and annulus at the v022 driver eye."""
import math
import struct
import sys
from pathlib import Path


def rebuild(source, target):
    data = source.read_bytes()
    magic, count, width, height = struct.unpack_from('<4s3I', data)
    end = 64 + count * 28
    if (magic, width, height) != (b'SKY1', 1024, 512) or count % 3 or len(data) != end + 12 * width * height:
        raise ValueError('Unexpected Skycar overlay layout')
    triangles = bytearray()
    removed = display = 0
    for i in range(64, end, 84):
        layers = {struct.unpack_from('<f', data, i + j + 20)[0] for j in (0, 28, 56)}
        if len(layers) != 1 or not layers <= {0, 1, 2, 3}:
            raise ValueError('Invalid overlay triangle')
        if layers == {1}:
            display += 1
        elif layers == {2}:
            removed += 1
        else:
            triangles.extend(data[i:i+84])
    if not removed:
        raise ValueError('Missing lab ring')
    # Independent curved flight panel. Perspective coordinates keep the 1600x720 artwork and
    # live gauge shader registered. No triangles or UVs from the old clipped dashboard surface.
    def panel(col, row):
        u, v = col/16, row/10
        horizontal = u - .5
        depth = .675 + .245*v + .05*v*v - .12*horizontal*horizontal
        return struct.pack('<7f', depth, depth*(.004 + .83*horizontal), depth*(-.601 + .421*v),
                           u, v, 1., .88)
    if not display:
        raise ValueError('Missing lab display')
    for j in range(10):
        for i in range(16):
            a, b = panel(i, j), panel(i+1, j)
            c, d = panel(i+1, j+1), panel(i, j+1)
            triangles.extend(a + d + c + a + c + b)

    # Driver coordinates, metres. Leave the centre clear of any emblem.
    def point(step, r):
        angle = math.tau * step / 80
        u, v = r * math.cos(angle), r * math.sin(angle)
        return struct.pack('<7f', .638 + .0098*v, .018 + .064*u, -.398 + .0632*v,
                           .25 + u/5.2, .5 + v/2.6, 2., .5)
    for i in range(80):
        a, b = point(i, .49), point(i, 1.03)
        c, d = point(i+1, 1.03), point(i+1, .49)
        triangles.extend(a + d + c + a + c + b)
    n = len(triangles)//28
    if n > 100000:
        raise ValueError('Host vertex limit exceeded')
    target.write_bytes(data[:4] + struct.pack('<I', n) + data[8:64] + triangles + data[end:])
    print(f'Layer 1: {display} -> 320 triangles. Layer 2: {removed} -> 160 triangles. Overlay: {n//3} triangles.')


if __name__ == '__main__':
    rebuild(Path(sys.argv[1]), Path(sys.argv[2]))

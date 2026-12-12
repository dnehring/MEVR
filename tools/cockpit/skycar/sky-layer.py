# SPDX-License-Identifier: MIT
"""Replaces one artwork layer of SkycarCockpit.sky (the host's cockpit electronics, src/plugin/SkycarControls.cpp) with a
PNG, resampled as the lab's export_electronics.py samples a Blender image: bilinear onto 1024 x 512, the rows bottom-up
(Blender's pixel order: the layer's v runs up the picture). Geometry and the other layers are kept byte for byte.

    python tools/cockpit/skycar/sky-layer.py <in .sky> <layer 0-2> <picture.png> <out .sky>

Layer 0 is the wheel's grips, 1 the driver's flight display (flight-display.ps1), 2 the hub's ring mask."""
import struct
import sys

import numpy as np
from PIL import Image


def main():
    source, layer, picture, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
    data = open(source, 'rb').read()
    magic, count, width, height = struct.unpack_from('<4sIII', data)
    end = 64 + count * 28
    size = width * height * 4
    if magic != b'SKY1' or (width, height) != (1024, 512) or len(data) != end + 3 * size or not 0 <= layer < 3:
        raise SystemExit(f'sky-layer.py: {source} is not a SkycarCockpit.sky (or no layer {layer})')
    image = Image.open(picture).convert('RGBA')
    pixels = np.asarray(image, dtype=np.float32)[::-1] / 255.0   # bottom-up, as Blender's image.pixels
    h, w = pixels.shape[:2]
    xs = (np.arange(width) + .5) * w / width - .5
    ys = (np.arange(height) + .5) * h / height - .5
    ix = np.maximum(xs.astype(int), 0)
    iy = np.maximum(ys.astype(int), 0)
    dx = np.clip(xs - ix, 0, 1)[None, :, None]
    dy = np.clip(ys - iy, 0, 1)[:, None, None]
    nx = np.minimum(ix + 1, w - 1)
    ny = np.minimum(iy + 1, h - 1)
    lo = pixels[iy[:, None], ix] * (1 - dx) + pixels[iy[:, None], nx] * dx
    hi = pixels[ny[:, None], ix] * (1 - dx) + pixels[ny[:, None], nx] * dx
    sampled = np.rint(np.clip(lo * (1 - dy) + hi * dy, 0, 1) * 255).astype(np.uint8).tobytes()
    at = end + layer * size
    with open(out, 'wb') as stream:
        stream.write(data[:at] + sampled + data[at + size:])
    print(f'{out}: layer {layer} from {picture} ({w} x {h} -> {width} x {height}); {count // 3} triangles kept')


if __name__ == '__main__':
    main()

# SPDX-License-Identifier: MIT
"""Fade broad donor color near the face's upper UV edge while retaining pore detail."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

from bake import blur, digest, linear, srgb


def read(path):
    with Image.open(path) as image:
        return np.array(image.convert('RGBA'))


def ramp(values, low, high):
    ratio = np.clip((values - low) / (high - low), 0, 1)
    return ratio**2 * (3 - 2 * ratio)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('stock', 'candidate', 'tone_receipt', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--u-range', type=float, nargs=2, required=True)
    parser.add_argument('--v-range', type=float, nargs=2, required=True)
    parser.add_argument('--feather', type=float, nargs=4, required=True, metavar=('LEFT', 'TOP', 'RIGHT', 'BOTTOM'))
    args = parser.parse_args()
    u1, u2 = args.u_range
    v1, v2 = args.v_range
    left, top, right, bottom = args.feather
    if not (0 <= u1 < u2 <= 1 and 0 <= v1 < v2 <= 1 and min(args.feather) > 0
            and left + right <= u2 - u1 and top + bottom <= v2 - v1):
        parser.error('give valid normalized UV bounds and four feather widths that fit the band')

    stock, candidate = read(args.stock), read(args.candidate)
    tone_receipt = json.loads(args.tone_receipt.read_text())
    if stock.shape != candidate.shape or digest(args.stock) != tone_receipt['base_sha256']:
        raise ValueError('Stock atlas does not match the appearance bake receipt')
    y, x = np.ogrid[:stock.shape[0], :stock.shape[1]]
    u, v = (x + 0.5) / stock.shape[1], (y + 0.5) / stock.shape[0]
    mask = ramp(u, u1, u1 + left) * (1 - ramp(u, u2 - right, u2))
    mask = mask * ramp(v, v1, v1 + top) * (1 - ramp(v, v2 - bottom, v2))
    rows, cols = np.nonzero(mask)
    radius = max(2, min(stock.shape[:2]) // 64)
    roi = np.s_[max(0, rows.min() - radius):rows.max() + radius + 1, max(0, cols.min() - radius):cols.max() + radius + 1]
    stock_rgb = linear(stock[roi][:, :, :3])
    current_rgb = linear(candidate[roi][:, :, :3])
    luma = stock_rgb @ np.array([0.2126, 0.7152, 0.0722])
    tone_weight = 0.25 + 0.75 * ramp(luma, 0.03, 0.22)
    color = np.array(tone_receipt['linear_rgb_tone_multiplier'])
    tonal_stock = stock_rgb * np.exp(tone_weight[:, :, None] * np.log(color))
    residual = np.log(np.maximum(current_rgb, 0.015)) - np.log(np.maximum(tonal_stock, 0.015))
    coarse = np.stack([blur(residual[:, :, c], radius) for c in range(3)], axis=2)
    corrected = srgb(current_rgb * np.exp(-mask[roi][:, :, None] * coarse))
    result = candidate.copy()
    result[roi][mask[roi] > 0, :3] = corrected[mask[roi] > 0]
    changed = np.any(result != candidate, axis=2)
    if not changed.any() or (changed & (mask == 0)).any() or not np.array_equal(result[:, :, 3], candidate[:, :, 3]):
        raise ValueError('Unexpected hairline edit coverage')

    args.output.mkdir(parents=True, exist_ok=False)
    Image.fromarray(result).save(args.output / 'diffuse.png')
    Image.fromarray(np.rint(mask * 255).astype(np.uint8)).save(args.output / 'mask.png')
    report = dict(source=digest(args.candidate), output=digest(args.output / 'diffuse.png'),
                  changed_texels=int(changed.sum()), low_pass_radius=radius, untouched_outside_band=True)
    (args.output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()

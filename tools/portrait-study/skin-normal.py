# SPDX-License-Identifier: MIT
"""Bake shared fine detail from matched neural portraits into a game normal map."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

from bake import LIGHT_GROUPS, blur, digest, face_mask, face_triangles, raster_delta


def shared_height(stage, neural, size, intensity):
    bands, coverage, views = [], [], []
    for names in LIGHT_GROUPS:
        group = [raster_delta(stage, neural, name, size, intensity, None) for name in names]
        values = sum(view[0] for view in group)
        weights = sum(view[1] for view in group)
        views.extend(view[2] for view in group)
        fine_weight = blur(weights, 1)
        fine = blur(values, 1) / np.maximum(fine_weight, 1e-6)
        broad = blur(values, 6) / np.maximum(blur(weights, 6), 1e-6)
        bands.append(fine - broad)
        coverage.append(fine_weight)
    if len({view['weights_sha256'] for view in views}) != 1:
        raise ValueError('The portrait passes must use the same appearance weights')

    left, right = bands
    supported = (coverage[0] >= 0.15) & (coverage[1] >= 0.15)
    agreeing = supported & (left * right > 0)
    shared = np.sign(left) * np.minimum(np.abs(left), np.abs(right)) * agreeing
    return blur(shared, 1), supported, agreeing, views


def decode_normal(packed, layout):
    if layout == 'rgb':
        vectors = packed[:, :, :3].astype(np.float32) / 127.5 - 1
        return vectors / np.maximum(np.linalg.norm(vectors, axis=2, keepdims=True), 1e-8)
    xy = packed[:, :, :2].astype(np.float32) / 127.5 - 1
    z = np.sqrt(np.maximum(0, 1 - np.sum(xy**2, axis=2)))
    return np.concatenate((xy, z[:, :, None]), axis=2)


def blender_preview(vectors, path):
    viewport = vectors * np.array([1, -1, 1], dtype=np.float32)
    Image.fromarray(np.rint((0.5 + viewport * 0.5) * 255).astype(np.uint8)).save(path)


def bake(args):
    regions = json.loads(args.regions.read_text())
    if not face_triangles(args.surface, args.face_slot):
        raise ValueError('The receiving surface must have UV triangles in the skin slot')
    with Image.open(args.normal) as image:
        normal = np.array(image.convert('RGBA'))
    if normal.shape[0] != normal.shape[1]:
        raise ValueError('Expected a square normal map for the receiving UV atlas')
    size = normal.shape[0]
    height, supported, agreeing, views = shared_height(args.stage, args.neural, args.grid, args.intensity)
    grid_mask = face_mask(args.grid, regions)
    region = grid_mask > 0
    if not (region & agreeing).any():
        raise ValueError('No fine detail agrees between lighting groups inside the skin regions')
    height *= np.clip(blur(supported.astype(np.float32), 2), 0, 1)
    full_height = np.asarray(Image.fromarray(height.astype(np.float32)).resize((size, size), Image.Resampling.BICUBIC))
    dy, dx = np.gradient(full_height)
    mask = face_mask(size, regions)
    slopes = -np.stack((dx, dy), axis=2) * mask[:, :, None]
    magnitude = np.linalg.norm(slopes, axis=2)
    scale = np.percentile(magnitude[mask > 0.7], 95)
    if scale <= 1e-8:
        raise ValueError('Common detail is too sparse inside the skin regions')
    # Calibrate against a robust gradient magnitude, then cap isolated steep gradients.
    slope_target = np.tan(np.radians(args.angle))
    strength = np.minimum(slope_target / scale, 1.6 * slope_target / np.maximum(magnitude, 1e-8))
    slopes *= strength[:, :, None]

    stock = decode_normal(normal, args.normal_layout)
    adjusted = stock.copy()
    adjusted[:, :, :2] += slopes
    adjusted /= np.maximum(np.linalg.norm(adjusted, axis=2, keepdims=True), 1e-8)
    output = normal.copy()
    active = magnitude > 1e-8
    channels = len(args.normal_layout)
    output[active, :channels] = np.rint((0.5 + adjusted[active, :channels] * 0.5) * 255).astype(np.uint8)
    candidate = decode_normal(output, args.normal_layout)
    changed = np.any(output[:, :, :channels] != normal[:, :, :channels], axis=2)
    if not changed.any():
        raise ValueError('Fine detail was lost in packed normal quantization')
    # atan2 between unit vectors stays accurate for sub-degree changes.
    old, new = stock[changed], candidate[changed]
    change = np.degrees(np.arctan2(np.linalg.norm(np.cross(old, new), axis=1), np.sum(old * new, axis=1)))

    args.output.mkdir(parents=True, exist_ok=False)
    baked = args.output / 'normal.png'
    Image.fromarray(output).save(baked)
    blender_preview(stock, args.output / 'stock-blender.png')
    blender_preview(candidate, args.output / 'detail-blender.png')
    receipt = dict(
        intensity_percent=args.intensity, surface_sha256=digest(args.surface), stock_sha256=digest(args.normal),
        normal_sha256=digest(baked), grid=args.grid, target_slope_angle_deg=args.angle, views=views,
        normal_layout=args.normal_layout, preserved_alpha=bool(np.array_equal(output[:, :, 3], normal[:, :, 3])),
        source_uv_sha256={view['view']: digest(args.stage / view['view'] / 'uv.npz') for view in views},
        skin_regions=regions, eligible_uv_cells=int(region.sum()),
        supported_uv_cells=int((region & supported).sum()), agreeing_uv_cells=int((region & agreeing).sum()),
        altered_texels=int(changed.sum()), preserved_packed_ba=bool(np.array_equal(output[:, :, 2:], normal[:, :, 2:])),
        preserved_outside_regions=bool(np.array_equal(output[mask == 0], normal[mask == 0])),
        median_change_deg=float(np.median(change)), p95_change_deg=float(np.percentile(change, 95)),
        peak_change_deg=float(change.max()),
    )
    (args.output / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('surface', 'normal', 'regions', 'stage', 'neural', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--face-slot', type=int, default=0)
    parser.add_argument('--intensity', type=int, default=75)
    parser.add_argument('--grid', type=int, default=768)
    parser.add_argument('--angle', type=float, default=8, help='target slope angle at the 95th gradient percentile')
    parser.add_argument('--normal-layout', choices=('xy', 'rgb'), default='xy')
    args = parser.parse_args()
    if not 0 < args.angle <= 15 or args.grid < 128:
        parser.error('choose a slope angle in (0,15] degrees and a UV grid of at least 128 pixels')
    bake(args)

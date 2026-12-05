# SPDX-License-Identifier: MIT
"""Bake repeatable high-frequency portrait changes into a compatible face texture."""

import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image


LIGHT_GROUPS = (('front-left', 'three-quarter-right'), ('front-right', 'three-quarter-left'))
LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def face_triangles(path, index=None):
    surface = json.loads(path.read_text())
    if index is None:
        index = next(i for i, name in enumerate(surface['materials']) if 'FACE_MAT' in name.upper())
    uv = [tuple(vertex['uv']) for vertex in surface['vertices']]
    return sorted(tuple(sorted(uv[i] for i in triangle))
                  for section in surface['sections'] if section['slot'] == index
                  for triangle in section['triangles'])


def linear(pixels):
    x = pixels.astype(np.float32) / 255
    return np.where(x <= 0.04045, x / 12.92, ((x + 0.055) / 1.055) ** 2.4)


def srgb(linear_pixels):
    x = np.clip(linear_pixels, 0, 1)
    values = np.where(x <= 0.0031308, 12.92 * x, 1.055 * x ** (1 / 2.4) - 0.055)
    return np.rint(values * 255).astype(np.uint8)


def sample_rgb(image, x, y):
    """Bilinear sample from a pixel grid, with coordinates given at pixel centres."""
    x = np.clip(x, 0, image.shape[1] - 1)
    y = np.clip(y, 0, image.shape[0] - 1)
    left, top = np.floor(x).astype(int), np.floor(y).astype(int)
    right, bottom = np.minimum(left + 1, image.shape[1] - 1), np.minimum(top + 1, image.shape[0] - 1)
    fx, fy = (x - left)[..., None], (y - top)[..., None]
    return (image[top, left] * (1-fx) * (1-fy) + image[top, right] * fx * (1-fy)
            + image[bottom, left] * (1-fx) * fy + image[bottom, right] * fx * fy)


def blur(values, radius):
    for axis in (0, 1):
        moved = np.moveaxis(values, axis, 0)
        padded = np.pad(moved, ((radius, radius), (0, 0)), mode='edge')
        totals = np.cumsum(np.pad(padded, ((1, 0), (0, 0))), axis=0, dtype=np.float64)
        window = 2 * radius + 1
        values = np.moveaxis((totals[window:] - totals[:-window]) / window, 0, axis)
    return values


def read_rgb(path):
    with Image.open(path) as source:
        return linear(np.asarray(source.convert('RGB')))


def raster_delta(stage, neural, name, size, intensity, tone_mask, wrap_u=False):
    raw_path = stage / name / 'native.png'
    neural_path = neural / name / f'neutral-{intensity}.png'
    receipt = json.loads((neural_path.parent / 'receipt.json').read_text())
    if receipt['source_sha256'] != digest(raw_path) or receipt['files'][neural_path.name] != digest(neural_path):
        raise ValueError(f'Offline inference receipt mismatch for {name}')
    with np.load(stage / name / 'uv.npz') as archive:
        uv = archive['uv']
    if wrap_u:
        uv[:, :, 0] %= 1
    raw = read_rgb(raw_path)
    modified = read_rgb(neural_path)
    luma = raw @ LUMA
    visible = (uv[:, :, 2] >= 0.99) & (luma > 0.08) & (luma < 0.92)
    visible &= ((uv[:, :, :2] >= 0) & (uv[:, :, :2] <= 1)).all(axis=-1)
    residual = ((modified - raw) @ LUMA) / np.maximum(luma, 0.08)
    # Remove changes in local light level and keep only detail within fully covered skin pixels.
    radius = max(3, raw.shape[0] // 150)
    coverage = blur(visible.astype(np.float32), radius)
    high = np.clip(residual - blur(residual * visible, radius) / np.maximum(coverage, 1e-6), -0.1, 0.1)
    keep = visible & (coverage >= 0.995)
    xy = uv[keep, :2] * size - 0.5
    left, top = np.floor(xy).astype(np.int32).T
    fx, fy = (xy - np.floor(xy)).T
    values = np.zeros((size, size))
    weights = np.zeros_like(values)
    detail = high[keep]
    for x, y, weight in ((left, top, (1-fx)*(1-fy)), (left+1, top, fx*(1-fy)),
                         (left, top+1, (1-fx)*fy), (left+1, top+1, fx*fy)):
        valid = (x >= 0) & (x < size) & (y >= 0) & (y < size)
        index = (y[valid], x[valid])
        np.add.at(values, index, weight[valid] * detail[valid])
        np.add.at(weights, index, weight[valid])
    tone = np.zeros(3)
    if tone_mask is not None:
        u, v = np.clip(np.rint(uv[keep, :2] * size - 0.5).astype(int), 0, size - 1).T
        selected = tone_mask[v, u] > 0.7
        if not selected.any():
            raise ValueError(f'No well-exposed skin in the bake mask for {name}')
        tone = np.median(np.log(np.maximum(modified[keep][selected], 0.025)) -
                         np.log(np.maximum(raw[keep][selected], 0.025)), axis=0)
    return values, weights, dict(view=name, retained_render_pixels=int(keep.sum()),
                                 max_render_luma_ratio=float(np.max(np.abs(residual[keep]), initial=0)),
                                 skin_log_rgb_shift=tone.tolist(), weights_sha256=receipt['weights_sha256'])


def face_mask(size, regions):
    y, x = np.mgrid[:size, :size].astype(np.float32) / size
    mask = np.zeros_like(x)
    for cx, cy, rx, ry in regions:
        phase = np.clip((1 - ((x-cx)/rx)**2 - ((y-cy)/ry)**2) / 0.55, 0, 1)
        mask = np.maximum(mask, phase * phase * (3 - 2 * phase))
    return mask


def skin_tone_weight(rgb):
    phase = np.clip((rgb @ LUMA - 0.030) / 0.19, 0, 1)
    return 0.25 + 0.75 * phase**2 * (3 - 2 * phase)


def bake(args):
    source = face_triangles(args.source_surface, args.source_face_slot)
    target = face_triangles(args.target_surface, args.target_face_slot)
    if not source or source != target:
        raise ValueError('The source and receiver have different face UV triangles. Register their surfaces before baking.')
    regions = json.loads(args.regions.read_text())
    maps = []
    receipts = []
    size = args.grid
    mask = face_mask(size, regions)
    tone_mask = mask if args.tone_gain else None
    for names in LIGHT_GROUPS:
        group = [raster_delta(args.stage, args.neural, name, size, args.intensity, tone_mask, args.wrap_u) for name in names]
        values = sum(view[0] for view in group)
        weights = sum(view[1] for view in group)
        maps.append((values / np.maximum(weights, 1e-6), weights))
        receipts.extend(view[2] for view in group)
    if len({receipt['weights_sha256'] for receipt in receipts}) != 1:
        raise ValueError('Captures used different appearance models')

    left, right = maps
    supported = (left[1] >= 0.15) & (right[1] >= 0.15)
    same_sign = (left[0] * right[0]) > 0
    shared = np.sign(left[0]) * np.minimum(np.abs(left[0]), np.abs(right[0]))
    shared *= supported & same_sign
    shared = (shared * 0.65 + blur(shared, 1) * 0.35) * mask * supported
    shared = (np.clip(shared, -0.035, 0.035) * args.detail_gain).astype(np.float32)

    with Image.open(args.base) as image:
        base = np.asarray(image.convert('RGBA'))
    if base.shape[0] != base.shape[1]:
        raise ValueError('This study expects a square receiving diffuse texture')
    with Image.fromarray(shared) as field:
        full = np.asarray(field.resize((base.shape[1], base.shape[0]), Image.Resampling.BILINEAR))
    # Leave texels outside the edited regions and the receiving texture's alpha byte-identical.
    mask_full = face_mask(base.shape[0], regions)
    measured_tones = np.array([receipt['skin_log_rgb_shift'] for receipt in receipts])
    consistent = np.all(measured_tones > 0, axis=0) | np.all(measured_tones < 0, axis=0)
    tone = np.clip(np.median(measured_tones, axis=0), -0.55, 0.35) * consistent * args.tone_gain
    adjustment = (1 + full[:, :, None]) * np.exp(mask_full[:, :, None] * tone)
    rgb = srgb(linear(base[:, :, :3]) * adjustment)
    output = base.copy()
    output[:, :, :3] = rgb
    output[mask_full == 0] = base[mask_full == 0]
    change = np.any(output[:, :, :3] != base[:, :, :3], axis=-1)
    if not change.any():
        raise ValueError('No diffuse bytes changed. Review visible UV coverage, clipping and the skin mask.')

    args.output.mkdir(parents=True, exist_ok=False)
    result = args.output / 'diffuse.png'
    Image.fromarray(output).save(result)
    Image.fromarray(np.rint(np.clip(128 + full * 2400, 0, 255)).astype(np.uint8)).save(args.output / 'detail-map.png')
    summary = dict(source_surface_sha256=digest(args.source_surface), target_surface_sha256=digest(args.target_surface),
                   target_diffuse_sha256=digest(args.base), baked_diffuse_sha256=digest(result),
                   intensity_percent=args.intensity, detail_gain=args.detail_gain,
                   tone_gain=args.tone_gain, linear_rgb_tone_multiplier=np.exp(tone).tolist(),
                   grid=size, matching_face_uv_triangles=len(target),
                   regions=regions, views=receipts, eligible_uv_cells=int((mask > 0).sum()),
                   supported_uv_cells=int(((mask > 0) & supported).sum()),
                   agreeing_uv_cells=int(((mask > 0) & supported & same_sign).sum()),
                   peak_relative_linear_luma_change=float(np.max(np.abs(full))),
                   changed_texels=int(change.sum()), max_8bit_rgb_delta=int(np.abs(output.astype(np.int16) - base).max()),
                   preserved_alpha=bool(np.array_equal(output[:, :, 3], base[:, :, 3])))
    (args.output / 'receipt.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('source_surface', 'target_surface', 'stage', 'neural', 'base', 'regions', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--grid', type=int, default=512)
    parser.add_argument('--intensity', type=int, choices=range(1, 101), default=25, metavar='PERCENT')
    parser.add_argument('--detail-gain', type=float, default=1.0, help='gain on the filtered, light-consistent detail')
    parser.add_argument('--tone-gain', type=float, default=0, help='fraction of the RGB shift consistent across light setups')
    parser.add_argument('--source-face-slot', type=int)
    parser.add_argument('--target-face-slot', type=int)
    parser.add_argument('--wrap-u', action='store_true', help='sample the texture’s repeating U tile')
    args = parser.parse_args()
    if not 0 < args.detail_gain <= 4 or not 0 <= args.tone_gain <= 0.5:
        parser.error('--detail-gain must be above zero through four and --tone-gain must be zero through 0.5')
    bake(args)

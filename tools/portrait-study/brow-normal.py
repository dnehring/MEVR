# SPDX-License-Identifier: MIT
"""Add subtle eyebrow relief to a face's existing tangent-space normal map."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

from bake import blur, digest, face_mask, linear


LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)


def read_rgba(path):
    with Image.open(path) as source:
        return np.array(source.convert('RGBA'))


def brow_relief(albedo, regions):
    luma = linear(albedo[:, :, :3]) @ LUMA
    tissue = np.log(np.maximum(luma, 0.012))
    strokes = np.clip(blur(tissue, 8) - blur(tissue, 2), -0.15, 0.3)
    dark_hair = np.clip((0.16 - blur(luma, 5)) / 0.12, 0, 1)
    band = face_mask(len(albedo), regions)
    # A broad lift along the brow and a smaller lift over its fine existing strokes.
    return (0.11 * blur(dark_hair, 8) + strokes * dark_hair) * band


def xy_and_z(xy):
    z = np.sqrt(np.maximum(0.0, 1 - np.sum(xy**2, axis=2)))
    return np.concatenate((xy, z[:, :, None]), axis=2)


def blender_preview(xy, path):
    viewport = xy_and_z(xy * np.array([1, -1]))
    encoded = np.rint(np.clip(0.5 + viewport * 0.5, 0, 1) * 255).astype(np.uint8)
    Image.fromarray(encoded).save(path)


def bake(args):
    albedo = read_rgba(args.albedo)
    normal = read_rgba(args.normal)
    if albedo.shape != normal.shape or len(albedo) != albedo.shape[1]:
        raise ValueError('The brow albedo and normal must use the same square UV atlas')
    lift = brow_relief(albedo, json.loads(args.regions.read_text()))
    dy, dx = np.gradient(lift)
    slopes = np.clip(-args.strength * np.stack((dx, dy), axis=2), -0.25, 0.25)
    base_xy = normal[:, :, :2].astype(np.float32) / 127.5 - 1
    base_vector = xy_and_z(base_xy)
    updated = base_vector.copy()
    updated[:, :, :2] += slopes
    updated /= np.maximum(np.linalg.norm(updated, axis=2, keepdims=True), 0.001)
    result = normal.copy()
    active = np.any(np.abs(slopes) > 1e-5, axis=2)
    result[active, :2] = np.rint((updated[active, :2] * 0.5 + 0.5) * 255).astype(np.uint8)
    args.output.mkdir(parents=True, exist_ok=False)
    baked = args.output / 'normal.png'
    Image.fromarray(result).save(baked)
    blender_preview(base_xy, args.output / 'original-blender.png')
    blender_preview(result[:, :, :2].astype(np.float32) / 127.5 - 1, args.output / 'brow-blender.png')
    notes = dict(source_albedo=digest(args.albedo), source_normal=digest(args.normal), result=digest(baked),
                 strength=args.strength, altered_texels=int(np.any(result != normal, axis=2).sum()),
                 maximum_slope=float(np.max(np.abs(slopes))))
    (args.output / 'receipt.json').write_text(json.dumps(notes, indent=2) + '\n')
    print(json.dumps(notes, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('albedo', 'normal', 'regions', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--strength', type=float, default=7.5)
    bake(parser.parse_args())

# SPDX-License-Identifier: MIT
"""Enhance existing lip microrelief within a feathered UV mask."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from bake import blur, digest, linear, srgb


LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)


def read_rgba(path):
    with Image.open(path) as image:
        return np.array(image.convert('RGBA'))


def lip_mask(size, islands, blur_radius, erode=False):
    mask = Image.new('L', size)
    draw = ImageDraw.Draw(mask)
    for band in islands:
        draw.polygon([(round(u * size[0]), round(v * size[1])) for u, v in band], fill=255)
    if erode:
        mask = mask.filter(ImageFilter.MinFilter(5))
    return np.asarray(mask.filter(ImageFilter.GaussianBlur(blur_radius)), dtype=np.float32) / 255


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ('albedo', 'normal', 'regions', 'output'):
        parser.add_argument(field, type=Path)
    parser.add_argument('--strength', type=float, default=0, help='0 keeps the base maps, 1 applies the full lip pass')
    parser.add_argument('--normal-layout', choices=('rg', 'rgb'), default='rg', help='tangent-space channels stored by the native normal map')
    args = parser.parse_args()
    if not 0 <= args.strength <= 1:
        parser.error('strength must lie between zero and one')
    albedo = read_rgba(args.albedo)
    normal = read_rgba(args.normal)

    settings = json.loads(args.regions.read_text())
    size = albedo.shape[1::-1]
    mask = lip_mask(size, settings['islands'], max(1, min(size) / 300), erode=True)
    rows, cols = np.nonzero(mask)
    patch = np.s_[rows.min():rows.max() + 1, cols.min():cols.max() + 1]
    weight = mask[patch] * args.strength
    source_rgb = linear(albedo[patch][:, :, :3])
    log_luma = np.log(np.maximum(source_rgb @ LUMA, 0.025))
    # Keep narrow surface creases and discard broad lip color and the dark mouth line.
    fine = blur(log_luma, max(1, len(mask) // 700))
    coarse = blur(log_luma, max(2, len(mask) // 150))
    relief = np.clip(fine - coarse, -0.105, 0.105)
    rgb = albedo.copy()
    color = srgb(source_rgb * np.exp(0.42 * relief[:, :, None] * weight[:, :, None]))
    rgb[patch][weight > 0, :3] = color[weight > 0]

    normal_mask, normal_patch = mask, patch
    if normal.shape != albedo.shape:
        normal_size = normal.shape[1::-1]
        # Sample the same UV field at the native resolution of the normal atlas.
        field = np.zeros_like(mask)
        field[patch] = relief
        normal_mask = lip_mask(normal_size, settings['islands'], max(1, min(normal_size) / 300), erode=True)
        normal_rows, normal_cols = np.nonzero(normal_mask)
        normal_patch = np.s_[normal_rows.min():normal_rows.max() + 1, normal_cols.min():normal_cols.max() + 1]
        relief = np.asarray(Image.fromarray(field).resize(normal_size, Image.Resampling.BILINEAR))[normal_patch]
        weight = normal_mask[normal_patch] * args.strength

    # Add a small slope to the authored normal. The same creases remain visible as the light moves.
    dy, dx = np.gradient(relief)
    slopes = np.clip(-2.6 * np.stack((dx, dy * 0.72), axis=2), -0.085, 0.085) * weight[:, :, None]
    xy = normal[normal_patch][:, :, :2].astype(np.float32) / 127.5 - 1
    z = np.sqrt(np.maximum(0, 1 - np.sum(xy**2, axis=2, keepdims=True)))
    vector = np.concatenate((xy + slopes, z), axis=2)
    vector /= np.maximum(1, np.linalg.norm(vector, axis=2, keepdims=True))
    edited_normal = normal.copy()
    active = np.any(np.abs(slopes) > 1e-5, axis=2)
    channels = len(args.normal_layout)
    packed = np.rint(np.clip(0.5 + vector[:, :, :channels] * 0.5, 0, 1) * 255).astype(np.uint8)
    edited_normal[normal_patch][active, :channels] = packed[active]
    if not np.array_equal(rgb[mask == 0], albedo[mask == 0]) or not np.array_equal(edited_normal[normal_mask == 0], normal[normal_mask == 0]):
        raise ValueError('Lip detail affected skin outside the lip mask')
    if args.strength == 0 and (not np.array_equal(rgb, albedo) or not np.array_equal(edited_normal, normal)):
        raise ValueError('An inactive lip pass changed the base maps')

    args.output.mkdir(parents=True, exist_ok=False)
    Image.fromarray(rgb).save(args.output / 'diffuse.png')
    Image.fromarray(edited_normal).save(args.output / 'normal.png')
    Image.fromarray(np.rint(mask * 255).astype(np.uint8)).save(args.output / 'mask.png')
    if 'sheen_islands' in settings:
        sheen_mask = lip_mask(size, settings['sheen_islands'], max(1, min(size) * 11 / 2048))
        Image.fromarray(np.rint(sheen_mask * 255).astype(np.uint8)).save(args.output / 'sheen-mask.png')
    report = dict(strength=args.strength, normal_layout=args.normal_layout, albedo=digest(args.albedo), normal=digest(args.normal),
                  diffuse_changes=int(np.any(rgb != albedo, axis=2).sum()),
                  normal_changes=int(np.any(edited_normal != normal, axis=2).sum()), exact_outside_mask=True)
    (args.output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()

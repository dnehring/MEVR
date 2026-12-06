# SPDX-License-Identifier: MIT
"""Extend an accepted face tone onto exposed skin in companion texture atlases."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from bake import digest, linear, srgb


LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)


def curve(values, low, high):
    t = np.clip((values - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def read_image(path):
    with Image.open(path) as image:
        return np.array(image.convert('RGBA'))


def uv_mask(shape, polygons):
    height, width = shape
    if not polygons:
        return np.ones(shape, dtype=np.float32)
    image = Image.new('L', (width, height))
    draw = ImageDraw.Draw(image)
    for polygon in polygons:
        draw.polygon([(round(x*(width-1)), round(y*(height-1))) for x, y in polygon], fill=255)
    return np.asarray(image.filter(ImageFilter.GaussianBlur(1.3)), dtype=np.float32) / 255


def edit_body(source, profile, tone, tint=None):
    rgb = linear(source[:, :, :3])
    mask = uv_mask(rgb.shape[:2], profile.get('polygons'))
    luma = rgb @ LUMA
    if 'tint_palette' in profile:
        if tint is None or tint.shape != source.shape:
            raise ValueError('The dress tint atlas is required at the same resolution as its diffuse')
        tint_rgb = tint[:, :, :3].astype(np.int16)
        palette = profile['tint_palette']
        distance = np.minimum.reduce([np.max(np.abs(tint_rgb - entry), axis=2) for entry in palette])
        mask *= 1 - curve(distance, 9, 40)
        mask *= curve(luma, 0.085, 0.17)
    else:
        warm = rgb[:, :, 0] - rgb[:, :, 2]
        mask *= curve(warm, 0.032, 0.105)
        mask *= curve(luma, 0.095, 0.22)

    result = source.copy()
    result[:, :, :3] = srgb(rgb * np.exp(mask[:, :, None] * tone * profile.get('strength', 1)))
    result[mask == 0] = source[mask == 0]
    return result, mask


def mesh_points(path, material):
    mesh = json.loads(path.read_text())
    indices = np.unique([i for s in mesh['sections'] if material in mesh['materials'][s['slot']].upper()
                         for t in s['triangles'] for i in t])
    vertices = [mesh['vertices'][i] for i in indices]
    return np.array([v['position'] for v in vertices]), np.array([v['uv'] for v in vertices])


def uv_sample(image, uv):
    size = np.array(image.shape[:2][::-1])
    nearest = np.rint(uv * size - 0.5).astype(int)
    offsets = np.array([[0, 0], [-2, 0], [2, 0], [0, -2], [0, 2]])
    nearby = np.clip(nearest[:, None, :] + offsets, 0, size - 1)
    return np.median(linear(image[nearby[:, :, 1], nearby[:, :, 0], :3]), axis=1)


def edit_hairline(surface, face, scalp):
    f, face_uv = mesh_points(surface, '_FACE_MAT')
    s, scalp_uv = mesh_points(surface, '_SCALP_MAT')
    distance = np.sum((s[:, None] - f)**2, axis=2)
    nearest = np.argmin(distance, axis=1)
    seam = (distance.min(axis=1) < 0.005) & (s[:, 2] > 164)
    face_values = uv_sample(face, face_uv[nearest[seam]])
    scalp_values = uv_sample(scalp, scalp_uv[seam])
    paired_skin = (face_values @ LUMA > 0.09) & (scalp_values @ LUMA > 0.075)
    xy = scalp_uv[seam][paired_skin]
    if len(xy) < 10:
        raise ValueError('Too few exposed face-to-scalp seam observations')
    correction = (np.log(face_values[paired_skin]) - np.log(scalp_values[paired_skin])).clip(-0.20, 0.20)

    grid = 256
    y, x = np.mgrid[:grid, :grid].astype(np.float32) / grid
    weight = np.zeros((grid, grid), dtype=np.float32)
    value = np.zeros((grid, grid, 3), dtype=np.float32)
    for uv, delta in zip(xy, correction):
        influence = np.exp(-((x - uv[0])**2 + (y - uv[1])**2) / (2 * 0.013**2))
        weight += influence
        value += influence[:, :, None] * delta
    residual = value / np.maximum(0.3, weight[:, :, None])
    size = scalp.shape[1::-1]
    full = np.stack([np.asarray(Image.fromarray(residual[:, :, i]).resize(size, Image.Resampling.BILINEAR))
                     for i in range(3)], axis=-1)
    rgb = linear(scalp[:, :, :3])
    warmth = curve(rgb[:, :, 0] - rgb[:, :, 2], 0.027, 0.12)
    exposed = warmth * curve(rgb @ LUMA, 0.05, 0.15)
    output = scalp.copy()
    output[:, :, :3] = srgb(rgb * np.exp(0.75 * full * exposed[:, :, None]))
    edited = uv_sample(output, xy)
    return output, dict(seam_pairs=len(xy),
                        mean_rgb_gap_before=float(np.abs(face_values[paired_skin]-scalp_values[paired_skin]).mean()),
                        mean_rgb_gap_after=float(np.abs(face_values[paired_skin]-edited).mean()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('recipe', 'source', 'face', 'scalp', 'surface', 'tone_receipt', 'output'):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    recipe = json.loads(args.recipe.read_text())
    tone = np.log(json.loads(args.tone_receipt.read_text())['linear_rgb_tone_multiplier'])
    args.output.mkdir(parents=True, exist_ok=False)
    scalp, seam = edit_hairline(args.surface, read_image(args.face), read_image(args.scalp))
    Image.fromarray(scalp).save(args.output / 'scalp.png')
    results = {}
    for variant, profile in recipe.items():
        body_source = args.source / variant / 'diffuse.png'
        stock = read_image(body_source)
        tint_path = profile.get('tint')
        tint = read_image(args.source / tint_path / 'diffuse.png') if tint_path else None
        edited, mask = edit_body(stock, profile, tone, tint)
        changed = np.any(edited != stock, axis=2)
        if not changed.any() or (changed & (mask == 0)).any() or not np.array_equal(edited[:, :, 3], stock[:, :, 3]):
            raise ValueError(f'Unexpected texture changes in {variant}')
        candidate = args.output / (variant + '.png')
        Image.fromarray(edited).save(candidate)
        Image.fromarray(np.rint(mask * 255).astype(np.uint8)).save(args.output / (variant + '-mask.png'))
        results[variant] = dict(source=digest(body_source), candidate=digest(candidate), changed_texels=int(changed.sum()),
                                unmasked_exact=True, alpha_exact=True)
    receipt = dict(log_tone=tone.tolist(), hairline=seam, body=results)
    (args.output / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print(json.dumps(receipt, indent=2))


if __name__ == '__main__':
    main()

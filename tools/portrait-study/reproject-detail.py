# SPDX-License-Identifier: MIT
"""Reproject a verified face bake through reviewed pairs of UV triangles."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

from bake import LUMA, digest, face_mask, linear, sample_rgb, srgb


def read(path):
    with Image.open(path) as image:
        return np.array(image.convert('RGBA'))


def mapping(size, source_uv, target_uv, triangles):
    xy = np.zeros((size, size, 2), dtype=np.float32)
    covered = np.zeros((size, size), dtype=bool)
    for indices in triangles:
        if len(indices) != 3 or len(set(indices)) != 3 or min(indices) < 0 or max(indices) >= len(source_uv):
            raise ValueError('Invalid UV triangle indices')
        src, dst = source_uv[indices], target_uv[indices]
        receiver = np.column_stack((dst, np.ones(3)))
        donor_area = np.linalg.det(np.column_stack((src, np.ones(3))))
        receiver_area = np.linalg.det(receiver)
        if min(abs(donor_area), abs(receiver_area)) < 1e-6 or donor_area * receiver_area < 0:
            raise ValueError('A UV triangle was degenerate or reversed')
        transform = np.linalg.solve(receiver, src)
        inverse = np.linalg.inv(receiver)
        x0, y0 = np.floor(dst.min(axis=0) * size).astype(int)
        x1, y1 = np.ceil(dst.max(axis=0) * size).astype(int)
        y, x = np.mgrid[y0:y1, x0:x1]
        centers = np.stack(((x + 0.5) / size, (y + 0.5) / size, np.ones_like(x)), axis=2)
        interior = np.all(centers @ inverse >= -1e-8, axis=2)
        submask = covered[y0:y1, x0:x1]
        coordinates = centers @ transform
        overlap = submask & interior
        existing = xy[y0:y1, x0:x1]
        if overlap.any() and np.max(abs(existing[overlap] - coordinates[overlap])) > 1e-5:
            raise ValueError('Receiving UV triangles conflict where they overlap')
        submask |= interior
        existing[interior] = coordinates[interior]
    return xy, covered


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('donor_stock', 'donor_bake', 'target_stock', 'correspondence', 'regions', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--strength', type=float, default=0.70, help='fraction of the verified donor’s detail to transfer')
    parser.add_argument('--color-match', type=float, default=0, help='blend toward the donor albedo chroma inside the mask')
    args = parser.parse_args()
    proof = json.loads((args.donor_bake / 'receipt.json').read_text(encoding='utf-8-sig'))
    candidate = args.donor_bake / 'diffuse.png'
    if proof.get('target_diffuse_sha256') != digest(args.donor_stock) or proof.get('baked_diffuse_sha256') != digest(candidate):
        raise ValueError('Donor atlas or bake changed after validation')
    landmarks = json.loads(args.correspondence.read_text(encoding='utf-8-sig'))
    source_uv, target_uv = [np.asarray(landmarks[key], dtype=float) for key in ('donor_uv', 'receiver_uv')]
    if not 0 < args.strength <= 1 or source_uv.shape != target_uv.shape or source_uv.ndim != 2 or source_uv.shape[1] != 2:
        raise ValueError('Supply a matching list of source and target UV pairs and a strength above zero through one')
    if not 0 <= args.color_match <= 0.5:
        raise ValueError('Color match must be between zero and 0.5')
    if len(source_uv) < 3 or not np.all((source_uv >= 0) & (source_uv <= 1) & (target_uv >= 0) & (target_uv <= 1)):
        raise ValueError('UV points must lie in the normalized atlas')

    stock, baked, receiver = read(args.donor_stock), read(candidate), read(args.target_stock)
    if stock.shape != baked.shape or receiver.shape[0] != receiver.shape[1]:
        raise ValueError('The two donor atlases must match; the receiver must be square')
    size = len(receiver)
    xy, coverage = mapping(size, source_uv, target_uv, landmarks['triangles'])
    if not coverage.any():
        raise ValueError('Correspondence did not cover any destination texels')
    ellipse = face_mask(size, json.loads(args.regions.read_text(encoding='utf-8-sig')))
    feather = Image.fromarray(np.uint8(coverage) * 255).filter(ImageFilter.GaussianBlur(max(1, size / 150)))
    weight = ellipse * coverage * (np.clip((np.asarray(feather, dtype=float) / 255 - 0.55) / 0.45, 0, 1) ** 2)
    active = weight > 0
    if not active.any():
        raise ValueError('Correspondence does not overlap the receiving skin mask')
    ds = np.array(stock.shape[1::-1])
    x, y = (xy[active] * ds - 0.5).T
    before = sample_rgb(linear(stock[:, :, :3]), x, y)
    after = sample_rgb(linear(baked[:, :, :3]), x, y)
    difference = np.clip(np.log(np.maximum(after, 0.025)) - np.log(np.maximum(before, 0.025)), -0.09, 0.09)
    existing = linear(receiver[active, :3])
    if args.color_match:
        donor_color = np.asarray(Image.fromarray(baked[:, :, :3]).filter(ImageFilter.GaussianBlur(8)))
        receiver_color = np.asarray(Image.fromarray(receiver[:, :, :3]).filter(ImageFilter.GaussianBlur(8)))
        donor_sample = sample_rgb(linear(donor_color), x, y)
        receiver_sample = linear(receiver_color[active])
        donor_chroma = donor_sample / np.maximum(donor_sample @ LUMA, 0.04)[:, None]
        receiver_chroma = receiver_sample / np.maximum(receiver_sample @ LUMA, 0.04)[:, None]
        ratio = np.clip(donor_chroma / np.maximum(receiver_chroma, 0.05), 0.55, 1.8)
        tinted = existing * np.exp(np.log(ratio) * weight[active, None] * args.color_match)
        existing = tinted * ((existing @ LUMA) / np.maximum(tinted @ LUMA, 1e-6))[:, None]
    result = receiver.copy()
    result[active, :3] = srgb(existing * np.exp(difference * weight[active, None] * args.strength))
    changed = int(np.any(result != receiver, axis=2).sum())
    if changed == 0:
        raise ValueError('The selected transfer produced no texture changes')
    args.output.mkdir(parents=True, exist_ok=False)
    image = args.output / 'diffuse.png'
    Image.fromarray(result).save(image)
    receipt = dict(target_diffuse_sha256=digest(args.target_stock), baked_diffuse_sha256=digest(image),
                   intensity_percent=proof['intensity_percent'], donor_sha256=digest(candidate),
                   correspondence_sha256=digest(args.correspondence), regions_sha256=digest(args.regions),
                   strength=args.strength, color_match=args.color_match, changed_texels=changed)
    (args.output / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()

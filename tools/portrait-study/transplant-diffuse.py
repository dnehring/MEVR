# SPDX-License-Identifier: MIT
"""Transfer a finished face diffuse between certified matching UV layouts."""

import argparse
import json
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

from bake import digest, face_triangles


def coverage(surface, slot, shape):
    height, width = shape
    mask = np.zeros(shape, dtype=np.uint8)
    triangles = np.asarray(face_triangles(surface, slot), dtype=np.float64)
    if triangles.shape[0] == 0:
        raise ValueError(f'No face triangles found in {surface} at slot {slot}')
    for triangle in np.rint((triangles * [width, height] - 0.5) * 16).astype(np.int32):
        cv2.fillConvexPoly(mask, triangle, 1, shift=4)
    return mask


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ('donor', 'donor_surface', 'receiver', 'receiver_surface', 'output'):
        parser.add_argument(field, type=Path)
    parser.add_argument('--donor-slot', type=int, default=0)
    parser.add_argument('--receiver-slot', type=int, default=0)
    parser.add_argument('--edge-feather', type=float, default=3)
    parser.add_argument('--min-receiver-coverage', type=float, default=0.99)
    args = parser.parse_args()
    if args.edge_feather <= 0 or not 0 < args.min_receiver_coverage <= 1:
        parser.error('Use positive edge feather and a coverage fraction between zero and one')
    with Image.open(args.donor) as image:
        donor = np.asarray(image.convert('RGBA'))
    with Image.open(args.receiver) as image:
        receiver = np.asarray(image.convert('RGBA'))
    if donor.shape != receiver.shape:
        parser.error('Matching atlas dimensions are required')
    donor_mask = coverage(args.donor_surface, args.donor_slot, receiver.shape[:2])
    receiver_mask = coverage(args.receiver_surface, args.receiver_slot, receiver.shape[:2]) > 0
    weight = np.clip(cv2.distanceTransform(donor_mask, cv2.DIST_L2, 5) / args.edge_feather, 0, 1)
    receiver_texels = int(receiver_mask.sum())
    overlap = int(((weight > 0) & receiver_mask).sum())
    direct = int(((weight == 1) & receiver_mask).sum())
    if not receiver_texels or overlap / receiver_texels < args.min_receiver_coverage:
        parser.error('Donor coverage misses too much of the receiving face UV')
    candidate = receiver.copy()
    amount = weight[:, :, None]
    candidate[:, :, :3] = np.rint(receiver[:, :, :3] * (1 - amount) + donor[:, :, :3] * amount).astype(np.uint8)
    args.output.mkdir(parents=True, exist_ok=False)
    result = args.output / 'diffuse.png'
    Image.fromarray(candidate).save(result)
    receipt = dict(donor_sha256=digest(args.donor), receiver_sha256=digest(args.receiver),
                   donor_surface_sha256=digest(args.donor_surface), receiver_surface_sha256=digest(args.receiver_surface),
                   result_sha256=digest(result), receiver_texels=receiver_texels, overlap_texels=overlap,
                   direct_donor_rgb_texels=direct, edge_feather=args.edge_feather, receiver_alpha_preserved=True)
    (args.output / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')


if __name__ == '__main__':
    main()

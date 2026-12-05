# SPDX-License-Identifier: MIT
"""Apply a measured skin luminance grade to a verified, multi-light face bake."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

from bake import digest, face_mask, linear, skin_tone_weight, srgb


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('stock', 'base', 'reference', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--strength', type=float, required=True)
    args = parser.parse_args()

    base_receipt = json.loads((args.base / 'receipt.json').read_text())
    reference = json.loads(args.reference.read_text())
    base_path = args.base / 'diffuse.png'
    stock_hash, base_hash = digest(args.stock), digest(base_path)
    if (base_receipt['target_diffuse_sha256'] != stock_hash
            or base_receipt['baked_diffuse_sha256'] != base_hash):
        raise ValueError('The receiving texture does not match the authored base')
    intensity = reference['setting_percent']
    if (reference.get('input_mode') != 'offline-same-frame'
            or not reference['appearance'].get('luminance_only')
            or base_receipt['intensity_percent'] != intensity):
        raise ValueError('The base and verified same-frame luminance reference must use the same strength')
    grade, = reference['linear_tone_multiplier']
    if not 0.5 <= grade <= 1.3 or not 0 <= args.strength <= 1:
        raise ValueError('Invalid skin luminance multiplier or grade strength')

    with Image.open(args.stock) as image:
        stock = np.array(image.convert('RGBA'))
    with Image.open(base_path) as image:
        base = np.array(image.convert('RGBA'))
    if (base.shape != stock.shape or base.shape[0] != base.shape[1]
            or not np.array_equal(base[:, :, 3], stock[:, :, 3])):
        raise ValueError('The authored base must preserve the square receiving atlas and its alpha')
    region = face_mask(len(base), reference['appearance']['tone_regions_uv'])
    weight = region * skin_tone_weight(linear(stock[:, :, :3]))
    baked = base.copy()
    baked[:, :, :3] = srgb(linear(base[:, :, :3]) * np.exp(weight[:, :, None] * np.log(grade) * args.strength))

    args.output.mkdir(parents=True, exist_ok=False)
    texture = args.output / 'diffuse.png'
    Image.fromarray(baked).save(texture)
    proof = dict(intensity_percent=intensity, grade_strength=args.strength,
                 target_diffuse_sha256=stock_hash, baked_diffuse_sha256=digest(texture),
                 continuity_base_sha256=base_hash, grade_reference_sha256=digest(args.reference),
                 reference_frame_sha256=reference['reference_sha256'], neural_frame_sha256=reference['donor_sha256'],
                 linear_luminance_multiplier=grade ** args.strength,
                 changed_texels=int(np.any(baked != stock, axis=2).sum()))
    (args.output / 'receipt.json').write_text(json.dumps(proof, indent=2) + '\n')


if __name__ == '__main__':
    main()

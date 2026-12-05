# SPDX-License-Identifier: MIT
"""Transfer a skin color correction measured from the same face under two neutral keys."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

from bake import digest, face_mask, linear, srgb


def pixels(path):
    with Image.open(path) as image:
        return np.array(image.convert('RGBA'))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('stage', 'neural', 'stock', 'base', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--strength', type=float, default=0.78)
    args = parser.parse_args()
    if not 0 < args.strength <= 1:
        parser.error('--strength must be above zero through one')

    views = []
    for name in ('front-left', 'front-right'):
        source = args.stage / name / 'native.png'
        tone = args.neural / name / 'neutral-75.png'
        proof = json.loads((tone.parent / 'receipt.json').read_text())
        source_hash, donor_hash = digest(source), digest(tone)
        if (proof['source_sha256'] != source_hash or proof['files'][tone.name] != donor_hash
                or 0.75 not in proof['intensities']):
            raise ValueError(f'{name} does not have a verified same-frame 75% pair')
        uv_path = source.parent / 'uv.npz'
        with np.load(uv_path) as data:
            u, v, covered = data['uv'].transpose(2, 0, 1)
        skin = (covered > 0.99) & (
            (((u - .344) / .14)**2 + ((v - .15) / .046)**2 <= 1)
            | (((u - .225) / .057)**2 + ((v - .376) / .046)**2 <= 1)
            | (((u - .462) / .057)**2 + ((v - .376) / .046)**2 <= 1))
        native, treated = [linear(pixels(path)[:, :, :3]) for path in (source, tone)]
        safe = skin & (native.min(axis=2) > .045) & (native.max(axis=2) < .88)
        if safe.sum() < 1000:
            raise ValueError(f'{name} needs more clean facial skin samples')
        shift = np.median(np.log(np.maximum(treated[safe], .02)) - np.log(native[safe]), axis=0)
        views.append(dict(view=name, source_sha256=source_hash, donor_sha256=donor_hash,
                          uv_sha256=digest(uv_path), weights_sha256=proof['weights_sha256'],
                          sample_count=int(safe.sum()), log_rgb_shift=shift.tolist()))

    changes = np.asarray([view['log_rgb_shift'] for view in views])
    if (len({view['weights_sha256'] for view in views}) != 1 or
            np.any(np.sign(changes[0]) != np.sign(changes[1])) or np.max(abs(changes[0]-changes[1])) > .12):
        raise ValueError('The measurements do not agree under both lights')
    grade = np.clip(np.median(changes, axis=0), -.70, .20) * args.strength
    stock_hash = digest(args.stock)
    base_path = args.base / 'diffuse.png'
    base_hash = digest(base_path)
    prior = json.loads((args.base / 'receipt.json').read_text())
    if (prior['target_diffuse_sha256'] != stock_hash or prior['baked_diffuse_sha256'] != base_hash
            or prior['intensity_percent'] != 75):
        raise ValueError('The base must be a verified 75% bake on the receiving atlas')
    receiver, base = pixels(args.stock), pixels(base_path)
    if (receiver.shape != base.shape or base.shape[0] != base.shape[1]
            or not np.array_equal(receiver[:, :, 3], base[:, :, 3])):
        raise ValueError('The base must preserve the receiving atlas and packed alpha')

    size = len(base)
    skin = face_mask(size, [[.345, .275, .29, .313]])
    feature = face_mask(size, [[.344, .471, .083, .036], [.224, .268, .081, .031], [.456, .268, .081, .031]])
    weight = skin * (1 - .57 * feature)
    base[:, :, :3] = srgb(linear(base[:, :, :3]) * np.exp(weight[:, :, None] * grade))
    args.output.mkdir(parents=True, exist_ok=False)
    target = args.output / 'diffuse.png'
    Image.fromarray(base).save(target)
    result = dict(intensity_percent=75, grade_strength=args.strength, target_diffuse_sha256=stock_hash,
                  baked_diffuse_sha256=digest(target), continuity_base_sha256=base_hash,
                  linear_rgb_multipliers=np.exp(grade).tolist(), views=views)
    (args.output / 'receipt.json').write_text(json.dumps(result, indent=2) + '\n')


if __name__ == '__main__':
    main()

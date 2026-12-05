# SPDX-License-Identifier: MIT
"""Reduce broad skin chroma mottling and apply a regional CIE Lab grade."""

import argparse
import json
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

from bake import digest, face_mask


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ('base', 'recipe', 'output'):
        parser.add_argument(field, type=Path)
    args = parser.parse_args()
    recipe = json.loads(args.recipe.read_text())
    with Image.open(args.base) as image:
        base = np.array(image.convert('RGBA'))
    size = base.shape[0]
    if size != base.shape[1]:
        parser.error('Expected a square face atlas')
    regions = [face_mask(size, [ellipse]) for ellipse in recipe['regions'].values()]
    weight = np.maximum.reduce(regions)
    if recipe.get('protect'):
        weight *= 1 - face_mask(size, recipe['protect'])
    lab = cv2.cvtColor(base[:, :, :3].astype(np.float32) / 255, cv2.COLOR_RGB2LAB)
    # Estimate the color within the skin masks without sampling eyebrows, hair or unused UV space.
    chroma = lab[:, :, 1:]
    def average(field, sigma):
        support = cv2.GaussianBlur(weight, (0, 0), sigma)
        return cv2.GaussianBlur(field * weight[:, :, None], (0, 0), sigma) / np.maximum(support[:, :, None], 1e-4)

    fine, broad = (f * size for f in recipe['patch_radii_uv'])
    band = average(chroma, fine) - average(chroma, broad)
    delta = np.asarray(recipe['lab_shift'], dtype=np.float32)
    shaped = lab.copy()
    shaped[:, :, 0] += weight * delta[0]
    shaped[:, :, 1:] += weight[:, :, None] * (delta[1:] - band * recipe['patch_reduction'])
    rgb = cv2.cvtColor(shaped, cv2.COLOR_LAB2RGB)
    graded = base.copy()
    touched = weight > 0
    graded[touched, :3] = np.rint(np.clip(rgb[touched], 0, 1) * 255).astype(np.uint8)
    actual = cv2.cvtColor(graded[:, :, :3].astype(np.float32) / 255, cv2.COLOR_RGB2LAB)
    actual_band = average(actual[:, :, 1:], fine) - average(actual[:, :, 1:], broad)
    metrics = {}
    for name, mask in zip(recipe['regions'], regions):
        core = (mask > .70) & (weight > .70)
        if not core.any():
            raise ValueError(f'No protected skin samples for {name}')
        metrics[name] = dict(
            texels=int(core.sum()), mean_lab_change=(actual - lab)[core].mean(axis=0).tolist(),
            chroma_patch_rms_before=float(np.sqrt(np.mean(np.sum(band[core]**2, axis=1)))),
            chroma_patch_rms_after=float(np.sqrt(np.mean(np.sum(actual_band[core]**2, axis=1)))))
    args.output.mkdir(parents=True, exist_ok=False)
    path = args.output / 'diffuse.png'
    Image.fromarray(graded).save(path)
    Image.fromarray(np.rint(weight * 255).astype(np.uint8)).save(args.output / 'mask.png')
    receipt = dict(base_sha256=digest(args.base), recipe_sha256=digest(args.recipe), output_sha256=digest(path),
                   changed_texels=int(np.any(graded != base, axis=2).sum()), regions=metrics)
    (args.output / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')


if __name__ == '__main__':
    main()

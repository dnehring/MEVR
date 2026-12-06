# SPDX-License-Identifier: MIT
"""Scale selected packed specular channels within a supplied skin mask."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

from bake import digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('specular', type=Path)
    parser.add_argument('skin_mask', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--rgb-scale', type=float, nargs=3, required=True)
    args = parser.parse_args()
    if any(value < 0 or value > 1 for value in args.rgb_scale):
        parser.error('channel scales must lie between zero and one')

    with Image.open(args.specular) as src, Image.open(args.skin_mask) as mask:
        if src.size != mask.size or args.output.exists():
            parser.error('use a matching mask and a new output path')
        original = np.array(src.convert('RGBA'))
        coverage = np.asarray(mask.convert('L'), dtype=np.float32) / 255
    adjusted = original.copy()
    scale = 1 + coverage[:, :, None] * (np.array(args.rgb_scale, dtype=np.float32) - 1)
    adjusted[:, :, :3] = np.rint(original[:, :, :3] * scale).astype(np.uint8)
    touched = np.any(original != adjusted, axis=2)
    if not touched.any() or (touched & (coverage == 0)).any():
        raise ValueError('Unexpected specular edits outside the skin mask')
    Image.fromarray(adjusted).save(args.output)
    report = dict(source=digest(args.specular), mask=digest(args.skin_mask), result=digest(args.output),
                  rgb_scale=args.rgb_scale, changed_texels=int(touched.sum()), alpha_preserved=True)
    args.output.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()

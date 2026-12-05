# SPDX-License-Identifier: MIT
"""Review a desktop capture pair for diagnosis without assigning neural output to a PNG."""

import argparse
import json
from pathlib import Path
import re
import shutil

import numpy as np
from PIL import Image

from bake import digest


def receipt(folder):
    return json.loads((folder / 'receipt.json').read_text(encoding='utf-8-sig'))


def camera(receipt_data):
    state = receipt_data['camera']
    if isinstance(state, str):
        match = re.search(r'\[DesktopPortrait\].*loc=\(([^)]+)\) yaw=([-\d.]+) pitch=([-\d.]+) fov=([-\d.]+) aspect=([-\d.]+)', state)
        if not match:
            raise ValueError('Camera receipt lacks a rendered desktop transform')
        return np.array([*map(float, match[1].split()), *map(float, match.groups()[1:])])
    if not state.get('renderer') and not state.get('proof'):
        raise ValueError('Camera receipt needs a renderer readback or fixed-camera proof')
    return np.array([*state['location'], state['yaw'], state['pitch'], state['horizontalFov'], state['aspect']])


def frames(folder, metadata):
    result = []
    for entry in metadata['frameHashes']:
        name = entry['name']
        if Path(name).name != name or not name.lower().endswith('.png'):
            raise ValueError(f'Invalid capture frame name {name}')
        path = folder / name
        if digest(path) != entry['sha256'].lower():
            raise ValueError(f'Capture hash mismatch for {path}')
        result.append(path)
    return result


def read_regions(path, regions, expected_size=None):
    with Image.open(path) as image:
        width, height = image.size
        if expected_size is not None and image.size != expected_size:
            raise ValueError(f'Capture frame changed size: {path}')
        output = []
        for left, top, right, bottom in regions:
            if not (0 <= left < right <= width and 0 <= top < bottom <= height):
                raise ValueError('A static audit rectangle is outside the frame')
            output.append(np.asarray(image.crop((left, top, right, bottom)).convert('RGB'), dtype=np.float32))
    return output, (width, height)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('control', 'donor', 'review', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--strength', type=int, default=75, metavar='PERCENT')
    args = parser.parse_args()
    control, donor = receipt(args.control), receipt(args.donor)
    review = json.loads(args.review.read_text(encoding='utf-8-sig'))
    if (control['strength'], donor['strength']) != (0, args.strength) or not donor.get('evaluations'):
        raise ValueError('Expected verified zero-strength control and evaluated donor captures')
    position_off, position_on = camera(control), camera(donor)
    if position_off.shape != (7,) or position_on.shape != (7,) or not np.all(
            np.abs(position_off - position_on) <= [0.025, 0.025, 0.025, 0.02, 0.02, 0.05, 0.001]):
        raise ValueError('The camera position, rotation, FOV or aspect changed between captures')
    if not review.get('actor') or not review.get('scene') or not review.get('pose') or not review.get('visually_approved'):
        raise ValueError('Specify and review the actual actor, scene and matching pose before choosing the frames')
    boxes = review['static_regions']
    if len(boxes) != 2:
        raise ValueError('Provide two static comparison rectangles outside the actor and UI')
    controls, donors = frames(args.control, control), frames(args.donor, donor)
    off, on = review['control_index'], review['donor_index']
    if not 0 <= off < len(controls) or not 0 <= on < len(donors) or len(controls) < 3:
        raise ValueError('Review indices must identify existing frames, with at least three control samples')
    control_path, donor_path = controls[off], donors[on]
    _, extent = read_regions(control_path, boxes)
    references = [read_regions(path, boxes, extent)[0] for path in controls]
    average = [np.median(group, axis=0) for group in zip(*references, strict=True)]

    def differences(reference):
        return [float(np.abs(sample - target).mean()) for sample, target in zip(reference, average, strict=True)]

    control_scores = [differences(ref) for ref in references]
    donor_scores = differences(read_regions(donor_path, boxes, extent)[0])
    if any(all(value > 1.5 for value in row) for row in control_scores) or not all(value > 1.5 for value in donor_scores):
        raise ValueError('The selected donor did not separate from the neural-off controls in both comparison regions')

    args.output.mkdir(parents=True, exist_ok=False)
    capture = args.output / 'capture'
    capture.mkdir()
    files = []
    for index, source in enumerate((control_path, donor_path)):
        target = capture / f'{index:04}.png'
        shutil.copyfile(source, target)
        files.append({'name': target.name, 'sha256': digest(target), 'source': str(source.resolve())})
    (capture / 'receipt.json').write_text(json.dumps({'frameHashes': files}, indent=2) + '\n', encoding='utf-8')
    audit = {'review': review, 'strength_percent': args.strength, 'camera': position_off.tolist(),
             'capture_provenance': 'desktop-sampling', 'per_frame_neural_proof': False,
             'receipt_hashes': [digest(folder / 'receipt.json') for folder in (args.control, args.donor)],
             'samples': {str(args.strength): [{'both_regions_above_1_5': False, 'mean_abs_rgb_delta': control_scores[off]},
                                             {'both_regions_above_1_5': True, 'mean_abs_rgb_delta': donor_scores}]}}
    (args.output / 'audit.json').write_text(json.dumps(audit, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()

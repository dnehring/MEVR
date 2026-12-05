# SPDX-License-Identifier: MIT
"""Build a receipt-checked visual sweep from a single in-game control image."""

import argparse
import json
from pathlib import Path
import shutil

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from bake import digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('frame', type=str)
    parser.add_argument('sweep', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--crop', nargs=4, type=int, metavar=('LEFT', 'TOP', 'RIGHT', 'BOTTOM'), required=True)
    parser.add_argument('--font', type=Path, default=Path('C:/Windows/Fonts/segoeui.ttf'))
    args = parser.parse_args()

    baseline = args.capture / args.frame
    control = json.loads((args.capture / 'receipt.json').read_text(encoding='utf-8-sig'))
    render = json.loads((args.sweep / 'receipt.json').read_text(encoding='utf-8-sig'))
    if baseline.name != args.frame or control['strength'] != 0:
        raise ValueError('Expected a captured zero-strength control')
    source_hash = digest(baseline)
    if not any(row['name'] == args.frame and row['sha256'].lower() == source_hash for row in control['frameHashes']):
        raise ValueError('The baseline does not match a frame in the control receipt')
    if render['source_sha256'] != source_hash or render['source'] != args.frame:
        raise ValueError('The model used a different input frame')
    strengths = [round(value * 100) for value in render['intensities']]
    if strengths != sorted(set(strengths)) or not strengths or strengths[0] <= 0 or strengths[-1] > 100:
        raise ValueError('Expected unique increasing positive strengths')

    with Image.open(baseline) as source:
        original = source.convert('RGB')
    left, top, right, bottom = args.crop
    if not (0 <= left < right <= original.width and 0 <= top < bottom <= original.height):
        raise ValueError('The portrait crop is outside the input frame')
    base_pixels = np.asarray(original.crop(args.crop), dtype=np.int16)
    frames = [original]
    paths = [baseline]
    audit = [{'strength_percent': 0, 'sha256': source_hash, 'mean_abs_rgb_delta': 0.0}]
    for strength in strengths:
        name = f'neutral-{strength}.png'
        path = args.sweep / name
        sha256 = digest(path)
        if render['files'][name] != sha256:
            raise ValueError(f'Model output at {strength}% differs from its receipt')
        with Image.open(path) as source:
            frame = source.convert('RGB')
        if frame.size != original.size:
            raise ValueError(f'Model output extent changed at {strength}%')
        rgb = np.asarray(frame.crop(args.crop), dtype=np.int16)
        delta = float(np.abs(rgb - base_pixels).mean())
        if delta <= audit[-1]['mean_abs_rgb_delta']:
            raise ValueError(f'Output at {strength}% does not separate from the previous strength')
        paths.append(path)
        frames.append(frame)
        audit.append({'strength_percent': strength, 'sha256': sha256, 'mean_abs_rgb_delta': delta})

    crop_width, crop_height = right - left, bottom - top
    header = 44
    board = Image.new('RGB', (len(frames) * crop_width, crop_height + header), '#181b22')
    draw = ImageDraw.Draw(board)
    font = ImageFont.truetype(str(args.font), 22)
    for index, (frame, data) in enumerate(zip(frames, audit, strict=True)):
        x = index * crop_width
        strength = data['strength_percent']
        label = '0% · in-game control' if strength == 0 else f'{strength}% · offline NR'
        draw.text((x + 14, 8), label, font=font, fill='#f2f5ff')
        board.paste(frame.crop(args.crop), (x, header))

    args.output.mkdir(parents=True, exist_ok=False)
    for path, entry in zip(paths, audit, strict=True):
        output = f"strength-{entry['strength_percent']:03}.png"
        shutil.copyfile(path, args.output / output)
        entry['image'] = output
    board.save(args.output / 'comparison.png')
    (args.output / 'verification.json').write_text(json.dumps({
        'capture_receipt_sha256': digest(args.capture / 'receipt.json'),
        'model_receipt_sha256': digest(args.sweep / 'receipt.json'),
        'source': source_hash,
        'mode': 'single in-game SDR control with offline neural rendering',
        'crop': args.crop,
        'frames': audit,
    }, indent=2) + '\n', encoding='utf-8')
    shutil.copyfile(args.sweep / 'receipt.json', args.output / 'model-receipt.json')


if __name__ == '__main__':
    main()

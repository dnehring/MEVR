# SPDX-License-Identifier: MIT
"""Match the exposed collar window and refine its existing tangent-space relief."""

import argparse
import json
from pathlib import Path
import runpy

import numpy as np
from PIL import Image

from bake import blur, digest, linear, srgb


LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)


def normal_preview(xy, path):
    unpack = xy.astype(np.float32) / 127.5 - 1
    z = np.sqrt(np.maximum(0, 1 - np.sum(unpack**2, axis=2)))
    rgb = np.dstack((unpack[:, :, 0], -unpack[:, :, 1], z))
    Image.fromarray(np.rint((rgb+1)*127.5).astype(np.uint8)).save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('head_surface', 'scalp', 'body', 'normal', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--defined-relief', action='store_true', help='concentrate stronger relief at the collarbones and lower center of the window')
    parser.add_argument('--raised-hem', action='store_true', help='add shallow lower-edge relief and skin-side contact shading')
    parser.add_argument('--rgb-fabric', action='store_true', help='identify pale fabric by color if the diffuse alpha does not identify the hem')
    args = parser.parse_args()
    common = runpy.run_path(str(Path(__file__).with_name('skin-continuity.py')))
    read, points, sample, curve = [common[key] for key in ('read_image', 'mesh_points', 'uv_sample', 'curve')]
    vertices, uv = points(args.head_surface, '_SCALP_MAT')
    neck = ((vertices[:, 2] >= 150) & (vertices[:, 2] <= 153) & (vertices[:, 0] >= 0)
            & (np.abs(vertices[:, 1]) < 4))
    if neck.sum() < 4:
        raise ValueError('Insufficient exposed neck samples')
    neck_color = np.median(sample(read(args.scalp), uv[neck]), axis=0)

    color, normal = read(args.body), read(args.normal)
    if color.shape != normal.shape:
        raise ValueError('The diffuse and normal do not share the body UV atlas')
    height, width = color.shape[:2]
    x0, x1, y0, y1 = round(0.625*width), round(0.704*width), round(0.493*height), round(0.614*height)
    area = np.s_[y0:y1, x0:x1]
    x = np.arange(x0, x1)[None, :] / width
    y = np.arange(y0, y1)[:, None] / height
    rgb = linear(color[area][:, :, :3])
    alpha = color[area][:, :, 3].astype(np.float32)
    skin = (1 - curve(alpha, 3, 22)) * curve(rgb[:, :, 0] - rgb[:, :, 2], 0.025, 0.070)
    skin *= curve(rgb @ LUMA, 0.057, 0.15)
    anchor = (x > 0.654) & (x < 0.677) & (y > 0.515) & (y < 0.549) & (skin > 0.95)
    if anchor.sum() < 200:
        raise ValueError('The expected Cerberus skin window is missing')
    reference = np.median(rgb[anchor], axis=0)
    correction = (np.log(neck_color) - np.log(reference)).clip(-0.24, 0.24)
    color_weight = skin * (0.85 - 0.27*curve(y, 0.543, 0.603))
    tone = color_weight[:, :, None] * correction

    xy = normal[area][:, :, :2].astype(np.float32)/127.5 - 1
    region = curve(1 - ((x-0.664)/0.030)**2 - ((y-0.573)/0.038)**2, 0, 0.70)
    coverage = blur(skin, 12)
    broad = np.stack([blur(xy[:, :, channel] * skin, 12) / np.maximum(coverage, 1e-5) for channel in range(2)], axis=2)
    stronger = 0.34*xy + 0.85*(xy - broad)
    delta = np.clip(stronger, -0.18, 0.18) * (region * skin)[:, :, None]
    if args.defined_relief:
        lateral = np.abs(x - 0.664)
        neckline = 0.527 - 0.33*lateral
        collar = (1 - curve(np.abs(y - neckline), 0.002, 0.012))
        collar = collar * curve(lateral, 0.003, 0.012) * (1 - curve(lateral, 0.022, 0.033))
        lower = curve(y, 0.576, 0.596) * (1 - curve(y, 0.606, 0.614)) * (1 - curve(lateral, 0.006, 0.025))
        contrast = 0.5*collar + 0.83*lower
        existing = 0.60*xy + 1.20*(xy - broad)
        delta = np.clip(delta + (contrast*skin)[:, :, None]*existing, -0.27, 0.27)
    hem_texels = 0
    if args.raised_hem:
        columns = x[0]
        inside = (columns > 0.637) & (columns < 0.690)
        lower_skin = (skin > 0.50) & (y > 0.57) & (y < 0.611)
        hem = np.max(np.where(lower_skin, y, -1), axis=0)
        reliable = inside & (hem > 0)
        if reliable.sum() < 50:
            raise ValueError('Could not trace the lower fabric hem from the material mask')
        edge = np.interp(columns, columns[reliable], hem[reliable])
        edge = blur(edge[None, :], 5)[0]
        distance = y - edge[None, :]
        lateral = curve(columns, 0.637, 0.645) * (1 - curve(columns, 0.681, 0.690))
        fabric = curve(alpha, 22, 88)
        if args.rgb_fabric:
            fabric = np.maximum(fabric, curve(rgb @ LUMA, 0.30, 0.70) * (1-skin))
        profile = (distance - 0.0028) / 0.0019
        slope = (0.39 * profile * np.exp(-0.5*profile**2) * lateral[None, :] * fabric
                 * curve(distance, 0, 0.0010) * (1 - curve(distance, 0.007, 0.009)))
        delta[:, :, 0] -= slope * np.gradient(edge, columns)[None, :]
        delta[:, :, 1] += slope
        delta = np.clip(delta, -0.30, 0.30)
        contact = 0.13 * skin * lateral[None, :] * np.exp(-0.5*((distance+0.00125)/0.0018)**2)
        tone -= (contact * (1 - curve(distance, -0.0005, 0.0005)))[:, :, None]
        hem_texels = int((np.abs(slope) > 0.003).sum())
    changed = color.copy()
    changed[area][:, :, :3] = srgb(rgb * np.exp(tone))
    adjusted = xy + delta
    adjusted /= np.maximum(np.linalg.norm(adjusted, axis=2, keepdims=True)/0.96, 1)
    edited_normal = normal.copy()
    active = (np.max(np.abs(delta), axis=2) > 1e-6)
    edited_normal[area][:, :, :2][active] = np.rint((adjusted[active] + 1) * 127.5).astype(np.uint8)

    args.output.mkdir(parents=True, exist_ok=False)
    Image.fromarray(changed).save(args.output / 'diffuse.png')
    Image.fromarray(edited_normal).save(args.output / 'normal.png')
    normal_preview(normal[:, :, :2], args.output / 'original-blender-normal.png')
    normal_preview(edited_normal[:, :, :2], args.output / 'blender-normal.png')
    after = np.median(linear(changed[area][:, :, :3])[anchor], axis=0)
    result = dict(neck_srgb=srgb(neck_color).tolist(), upper_window_before=srgb(reference).tolist(),
                  upper_window_after=srgb(after).tolist(), diffuse_source=digest(args.body),
                  normal_source=digest(args.normal), maximum_normal_delta=float(np.abs(delta).max()),
                  diffuse_texels=int(np.any(changed != color, axis=2).sum()),
                  normal_texels=int(np.any(edited_normal != normal, axis=2).sum()),
                  alpha_exact=bool(np.array_equal(changed[:, :, 3], color[:, :, 3])), defined_relief=args.defined_relief,
                  raised_hem=args.raised_hem, hem_normal_texels=hem_texels, rgb_fabric=args.rgb_fabric)
    (args.output / 'receipt.json').write_text(json.dumps(result,indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()

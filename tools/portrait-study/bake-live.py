# SPDX-License-Identifier: MIT
"""Transfer detail from one paired live portrait onto a registered face diffuse."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

from bake import blur, digest, face_mask, face_triangles, linear, sample_rgb, skin_tone_weight, srgb


LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)


def read_frame(folder, index):
    path = folder / f'{index:04}.png'
    receipt = json.loads((folder / 'receipt.json').read_text(encoding='utf-8-sig'))
    frame = next(item for item in receipt['frameHashes'] if item['name'] == path.name)
    checksum = digest(path)
    if checksum.lower() != frame['sha256'].lower():
        raise ValueError(f'Capture hash mismatch for {path.name}')
    with Image.open(path) as image:
        return linear(np.asarray(image.convert('RGB'))), checksum


def read_offline_pair(folder, verification, strength):
    proof = json.loads(verification.read_text())
    model_path = folder / 'model-receipt.json'
    model = json.loads(model_path.read_text())
    if digest(model_path) != proof['model_receipt_sha256'] or strength / 100 not in model['intensities']:
        raise ValueError('The requested strength does not match the offline model receipt')
    frames = {frame['strength_percent']: frame for frame in proof['frames']}
    reference, donor = frames[0], frames[strength]
    donor_hash = model['files'][f'neutral-{strength}.png']
    reference_hash = model['source_sha256']
    if (reference_hash != proof['source'] or reference_hash == donor_hash
            or donor['mean_abs_rgb_delta'] <= 0):
        raise ValueError('Expected a changed neural result from the exact control frame')
    pixels = []
    for frame, expected in ((donor, donor_hash), (reference, reference_hash)):
        path = folder / f"strength-{frame['strength_percent']:03}.png"
        if digest(path) != expected or frame['sha256'] != expected:
            raise ValueError(f'Offline sweep hash mismatch for {path.name}')
        with Image.open(path) as image:
            pixels.append(linear(np.asarray(image.convert('RGB'))))
    return pixels[0], pixels[1], donor_hash, reference_hash


def register_pair(neural, reference, bounds, limit=4):
    """Estimate small between-frame movement from the central face's normalized edges."""
    x0, y0, x1, y1 = bounds
    if x0 < limit or y0 < limit or x1 + limit >= neural.shape[1] or y1 + limit >= neural.shape[0]:
        raise ValueError('The registration rectangle has insufficient search padding')

    def details(image):
        luma = np.log(np.maximum(image @ LUMA, 0.012))
        return blur(luma, 1) - blur(luma, 5)

    moving = details(reference[y0-limit:y1+limit, x0-limit:x1+limit])
    fixed = details(neural[y0:y1, x0:x1])
    fixed -= fixed.mean()
    scores = np.empty((2*limit + 1, 2*limit + 1))
    for y in range(scores.shape[0]):
        for x in range(scores.shape[1]):
            cut = moving[y:y+y1-y0, x:x+x1-x0]
            centered = cut - cut.mean()
            scores[y, x] = np.sum(centered * fixed) / max(np.linalg.norm(centered) * np.linalg.norm(fixed), 1e-8)
    row, column = np.unravel_index(scores.argmax(), scores.shape)
    if row in (0, 2*limit) or column in (0, 2*limit) or scores[row, column] < 0.75:
        raise ValueError(f'The adjacent face frames do not register cleanly, score {scores[row, column]:.3f}')

    def subpixel(previous, center, following):
        curvature = previous - 2 * center + following
        return np.clip(0.5 * (previous - following) / curvature, -0.5, 0.5) if curvature < 0 else 0

    dx = column - limit + subpixel(scores[row, column-1], scores[row, column], scores[row, column+1])
    dy = row - limit + subpixel(scores[row-1, column], scores[row, column], scores[row+1, column])
    return dx, dy, scores[row, column]


def project_detail(delta, uv, strength, size):
    """Average all supported camera samples at each UV, fading at patch boundaries."""
    xy = uv * size - 0.5
    left, top = np.floor(xy).astype(int).T
    fx, fy = (xy - np.floor(xy)).T
    values = np.zeros((size, size))
    density = np.zeros_like(values)
    for x, y, weight in ((left, top, (1-fx)*(1-fy)), (left+1, top, fx*(1-fy)),
                         (left, top+1, (1-fx)*fy), (left+1, top+1, fx*fy)):
        inside = (x >= 0) & (x < size) & (y >= 0) & (y < size)
        element = (y[inside], x[inside])
        np.add.at(values, element, delta[inside] * strength[inside] * weight[inside])
        np.add.at(density, element, weight[inside])
    numerator = 0.8 * values + 0.2 * blur(values, 1)
    denominator = 0.8 * density + 0.2 * blur(density, 1)
    return (numerator / np.maximum(denominator, 0.14)).astype(np.float32)


def stage_mask(shape, regions):
    height, width = shape
    return face_mask(height, [[cx / width, cy / height, rx / width, ry / height] for cx, cy, rx, ry in regions])


def resize_field(grid, size):
    with Image.fromarray(grid) as image:
        return np.asarray(image.resize((size, size), Image.Resampling.BILINEAR))


def tint_scalp(path, tone, output):
    """Continue the face color onto the warm skin islands of the companion scalp texture."""
    with Image.open(path) as image:
        pixels = np.array(image.convert('RGBA'))
    rgb = linear(pixels[:, :, :3])
    warm = np.clip((rgb[:, :, 0] - rgb[:, :, 2] - 0.023) / 0.085, 0, 1)
    skin = np.clip((rgb @ LUMA - 0.061) / 0.11, 0, 1)
    mask = warm * skin * skin_tone_weight(rgb)
    pixels[:, :, :3] = srgb(rgb * np.exp(mask[:, :, None] * tone))
    Image.fromarray(pixels).save(output)


def appearance_field(treated, control, uv, visible, skin_samples, recipe, size, base):
    """Transfer a robust RGB tone from skin, plus local color and brow texture."""
    luma = control @ LUMA
    luma_ratio = None
    if recipe.get('luminance_only') or recipe.get('detail_luminance_only'):
        luma_ratio = (np.log(np.maximum(treated @ LUMA, 0.018)) - np.log(np.maximum(luma, 0.018)))[:, :, None]
    if recipe.get('luminance_only'):
        ratio = luma_ratio
    else:
        ratio = np.log(np.maximum(treated, 0.018)) - np.log(np.maximum(control, 0.018))
    if skin_samples.sum() < 1000:
        raise ValueError('Insufficient skin for a reliable color transfer')
    color = np.median(ratio[skin_samples], axis=0)
    tone = np.clip(color, -0.85, 0.18) * recipe['tone_gain']
    local_ratio = ratio
    local_center = color
    if recipe.get('detail_luminance_only'):
        local_ratio = luma_ratio
        local_center = np.median(local_ratio[skin_samples], axis=0)
    skin = stage_mask(luma.shape, recipe['skin_detail'])
    brows = stage_mask(luma.shape, recipe['brow_detail'])
    # Weight dark brow pixels, then fade into the surrounding skin. This avoids transferring eyelid shadows.
    brows = brows * np.clip((0.25 - luma) / 0.17, 0, 1)
    usable = visible & (luma > 0.022) & (luma < 0.92)
    support = usable & (blur(usable.astype(float), 3) > 0.98)

    fine = blur(usable.astype(float), 1)
    near = blur(usable.astype(float), 2)
    broad = blur(usable.astype(float), 12)
    result = []
    for channel in range(local_ratio.shape[2]):
        raw = np.clip(local_ratio[:, :, channel], -1.25, 0.35) * usable
        inner = blur(raw, 2) / np.maximum(near, 1e-6)
        average = blur(raw, 12) / np.maximum(broad, 1e-6)
        sharpened = blur(raw, 1) / np.maximum(fine, 1e-6)
        broad_tone = average if recipe.get('discard_local_light') else local_center[channel]
        detail = skin * np.clip(inner - broad_tone, -0.22, 0.22) * recipe['skin_gain']
        detail += skin * np.clip(sharpened - inner, -0.12, 0.12) * recipe.get('pore_gain', 0)
        detail += brows * np.clip(inner - average, -0.28, 0.28) * recipe['brow_gain']
        grid = project_detail(detail[support], uv[support, :2], np.ones(support.sum()), size)
        result.append(resize_field(grid, len(base)))
    return np.stack(result, axis=-1), support, tone


def bake(args):
    recipe = json.loads(args.recipe.read_text())
    on, off = recipe['donor'], recipe['reference']
    if args.offline_pair:
        processed, original, processed_hash, original_hash = read_offline_pair(args.capture, args.audit, recipe['setting_percent'])
        on, off = recipe['setting_percent'], 0
        dx, dy, score = 0, 0, 1
    else:
        checks = json.loads(args.audit.read_text())
        reviewed = checks['samples'][str(recipe['setting_percent'])]
        if not reviewed[on]['both_regions_above_1_5'] or reviewed[off]['both_regions_above_1_5']:
            raise ValueError('The paired frames disagree with the visual capture audit')
        processed, processed_hash = read_frame(args.capture, on)
        original, original_hash = read_frame(args.capture, off)
        dx, dy, score = register_pair(processed, original, recipe['pair_registration_xyxy'])
    if original.shape != processed.shape:
        raise ValueError('The portrait frames differ in extent')
    uv_hash = digest(args.uv_map)
    if (recipe.get('control_sha256', original_hash) != original_hash
            or recipe.get('uv_sha256', uv_hash) != uv_hash):
        raise ValueError('The selected control or UV pass does not match the landmark recipe')

    with np.load(args.uv_map) as archive:
        uv = archive['uv']
    if args.wrap_u:
        uv[:, :, 0] %= 1
    landmarks = np.asarray(recipe['landmarks'], dtype=float)
    design = np.column_stack((landmarks[:, :2], np.ones(len(landmarks))))
    affine, _, rank, _ = np.linalg.lstsq(design, landmarks[:, 2:], rcond=None)
    errors = np.linalg.norm(design @ affine - landmarks[:, 2:], axis=1)
    if rank != 3 or errors.max() > recipe['max_landmark_error_px']:
        raise ValueError(f'Could not register the rendered head, max error {errors.max():.2f} px')

    height, width = uv.shape[:2]
    y, x = np.mgrid[:height, :width].astype(float)
    live_x = affine[0, 0]*x + affine[1, 0]*y + affine[2, 0]
    live_y = affine[0, 1]*x + affine[1, 1]*y + affine[2, 1]
    treated_rgb = sample_rgb(processed, live_x, live_y)
    control_rgb = sample_rgb(original, live_x + dx, live_y + dy)
    treated, control = treated_rgb @ LUMA, control_rgb @ LUMA
    patches = stage_mask(uv.shape[:2], recipe['stage_patches'])
    visible = uv[:, :, 2] >= 0.99
    visible &= np.all((uv[:, :, :2] > 0) & (uv[:, :, :2] < 1), axis=2)
    minimum_luma = recipe.get('skin_min_luma', 0.14)
    if not 0.025 <= minimum_luma <= 0.25:
        raise ValueError('Skin sample luma floor must be between 0.025 and 0.25')
    skin_samples = visible & (control > minimum_luma) & (control < 0.88) & (patches > 0.001)
    if not skin_samples.any():
        raise ValueError('No safely mapped skin pixels')

    target = face_triangles(args.target_surface, args.target_face_slot)
    if not target or target != face_triangles(args.source_surface, args.source_face_slot):
        raise ValueError('The staged and receiving face UV triangles differ')
    with Image.open(args.base) as image:
        base = np.array(image.convert('RGBA'))
    if base.shape[0] != base.shape[1]:
        raise ValueError('Expected a square face diffuse')
    if args.appearance:
        appearance = recipe['appearance']
        field, support, tone = appearance_field(treated_rgb, control_rgb, uv, visible, skin_samples,
                                                appearance, args.grid, base)
        if args.limit_appearance_to_mask:
            mask = face_mask(len(base), json.loads(args.regions.read_text()))
            field *= mask[:, :, None]
        tone_weight = skin_tone_weight(linear(base[:, :, :3]))
        if regions := appearance.get('tone_regions_uv'):
            tone_weight *= face_mask(len(base), regions)
        elif args.limit_appearance_to_mask:
            tone_weight *= mask
        field = field + tone_weight[:, :, None] * tone
    else:
        # Remove the broad exposure shift and attenuate grain from the desktop capture.
        ratio = np.log(np.maximum(treated, 0.025)) - np.log(np.maximum(control, 0.025))

        def local_mean(radius):
            return blur(ratio * skin_samples, radius) / np.maximum(blur(skin_samples.astype(float), radius), 1e-6)

        support = skin_samples & (blur(skin_samples.astype(float), 3) > 0.95)
        detail = np.clip((local_mean(1) - local_mean(13)) * args.gain, -0.12, 0.12)
        grid = project_detail(detail[support], uv[support, :2], patches[support], args.grid)
        protection = face_mask(len(base), json.loads(args.regions.read_text()))
        field = np.clip(resize_field(grid, len(base)) * protection, -0.12, 0.12)[:, :, None]
    output = base.copy()
    output[:, :, :3] = srgb(linear(base[:, :, :3]) * np.exp(field))
    delta = np.abs(output[:, :, :3].astype(np.int16) - base[:, :, :3])
    if not np.any(delta):
        raise ValueError('The bake did not change any texture pixels')

    args.output.mkdir(parents=True, exist_ok=False)
    result = args.output / 'diffuse.png'
    Image.fromarray(output).save(result)
    luma_field = field[:, :, 0] if field.shape[2] == 1 else field @ LUMA
    scale = 180 if args.appearance else 1000
    Image.fromarray(np.rint(np.clip(128 + luma_field * scale, 0, 255)).astype(np.uint8)).save(args.output / 'detail-map.png')
    summary = dict(setting_percent=recipe['setting_percent'], donor=on, reference=off,
                   donor_sha256=processed_hash, reference_sha256=original_hash, uv_sha256=uv_hash,
                   bake_sha256=digest(result), base_sha256=digest(args.base), target_uv_triangles=len(target),
                   intensity_percent=recipe['setting_percent'], baked_diffuse_sha256=digest(result),
                   target_diffuse_sha256=digest(args.base), input_mode='offline-same-frame' if args.offline_pair else 'live',
                   landmark_max_px=float(errors.max()), landmark_rms_px=float(np.sqrt(np.mean(errors**2))),
                   reference_shift_px=[float(dx), float(dy)], reference_edge_correlation=float(score),
                   accepted_skin_pixels=int(support.sum()), changed_texels=int(np.any(delta > 0, axis=2).sum()),
                   texels_at_least_two_steps=int(np.any(delta >= 2, axis=2).sum()), maximum_rgb_delta=int(delta.max()),
                   peak_log_luma_delta=float(np.max(np.abs(luma_field))), mean_log_luma_delta=float(luma_field.mean()),
                   alpha_preserved=bool(np.array_equal(output[:, :, 3], base[:, :, 3])), gain=args.gain)
    if args.appearance:
        summary.update(appearance=recipe['appearance'], linear_tone_multiplier=np.exp(tone).tolist())
        if tone.size == 3:
            summary['linear_rgb_tone_multiplier'] = np.exp(tone).tolist()
        if args.scalp:
            scalp = args.output / 'scalp.png'
            tint_scalp(args.scalp, tone, scalp)
            summary.update(scalp_base_sha256=digest(args.scalp), scalp_bake_sha256=digest(scalp))
    (args.output / 'receipt.json').write_text(json.dumps(summary, indent=2) + '\n')
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('recipe', 'capture', 'audit', 'uv_map', 'source_surface', 'target_surface', 'base', 'regions', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--gain', type=float, default=0.8)
    parser.add_argument('--grid', type=int, default=512)
    parser.add_argument('--appearance', action='store_true', help='retain donor color and broad skin tone')
    parser.add_argument('--limit-appearance-to-mask', action='store_true', help='apply appearance only inside the supplied skin regions')
    parser.add_argument('--source-face-slot', type=int)
    parser.add_argument('--target-face-slot', type=int)
    parser.add_argument('--wrap-u', action='store_true', help='sample the texture’s repeating U tile')
    parser.add_argument('--offline-pair', action='store_true', help='read the hashed output of compare-offline-sweep.py')
    parser.add_argument('--scalp', type=Path, help='companion scalp diffuse to match to the face tone')
    bake(parser.parse_args())

# SPDX-License-Identifier: MIT
"""Prepare a local, optional 75% portrait texture study for a Legendary Edition squadmate."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import subprocess
import sys

import numpy as np
from PIL import Image

from bake import LIGHT_GROUPS, digest


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
CATALOG = json.loads((HERE / 'squadmates.jsonc').read_text().split('\n', 1)[1])
PROFILES = CATALOG['profiles']
STRENGTH = CATALOG['strength_percent']
VIEWS = tuple(sorted({name for group in LIGHT_GROUPS for name in group}))


def read_json(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2) + '\n', encoding='utf-8')


def run(*args, capture=False):
    result = subprocess.run([str(value) for value in args], text=True, check=True,
                            stdout=subprocess.PIPE if capture else None)
    return result.stdout or ''


def game_root(install, profile):
    return install.resolve() / 'Game' / f"ME{profile['game'][-1]}" / 'BioGame'


def outside_install(work, install):
    if work.resolve().is_relative_to(install.resolve()):
        raise ValueError('The study folder must be outside the game installation')


def extract(work, profile, install, rig):
    outside_install(work, install)
    root = game_root(install, profile)
    source = root / profile['source']
    raw = work / 'stock'
    raw.mkdir(parents=True, exist_ok=False)
    maps = {}
    for role, texture in profile['maps'].items():
        out = raw / role
        args = ['--texture', texture, '--out', out, '--game', profile['game']]
        if role == 'face':
            args += ['--links', texture.rsplit('.', 1)[0]]
            if morph := profile.get('morph'):
                args += ['--morph', morph['path'], '--morph-package', root / morph['package']]
        run(rig, 'portrait-assets', source, profile['mesh'], *args)
        png = out / 'diffuse.png'
        with Image.open(png) as image:
            size = list(image.size)
        maps[role] = {'path': texture, 'size': size, 'sha256': digest(png)}

    surface_file = raw / 'face' / 'surface.json'
    surface = read_json(surface_file)
    slot = profile['face_slot']
    if surface['materials'][slot].rsplit('.', 1)[-1].casefold() != profile['face_material'].casefold():
        raise ValueError(f"Slot {slot} does not contain the expected face material in {source}")
    skin = sum(len(s['triangles']) for s in surface['sections'] if s['slot'] == slot)
    if not skin:
        raise ValueError(f'No triangles in configured face slot {slot}')

    targets = []
    for relative in (profile['source'], *profile.get('additional_packages', [])):
        package = root / relative
        entries = run(rig, 'contents', package, '--game', profile['game'], capture=True)
        textures = re.findall(r'^  Texture2D\s+(\S+) \(', entries, re.MULTILINE)
        suffix = profile['maps']['face'].split('.')[-1]
        face = [name for name in textures if name.rsplit('.', 1)[-1].casefold() == suffix.casefold()]
        if len(face) != 1:
            raise ValueError(f'Expected one {suffix} export in {relative}; found {face}')
        targets.append({'package': relative, 'face': face[0], 'sha256': digest(package)})

    inventory = {'game': profile['game'], 'mesh': surface['mesh'], 'morph': surface.get('morph'),
                 'face_slot': slot, 'skin_triangles': skin, 'materials': surface['materials'],
                 'face_surface_sha256': digest(surface_file), 'maps': maps, 'package_targets': targets}
    if morph := profile.get('morph'):
        inventory['morph_package_sha256'] = digest(root / morph['package'])
    write_json(raw / 'inventory.json', inventory)
    print(f"{work.name}: {skin} triangles, {len(maps)} maps, {len(targets)} package copies")


def stock(work):
    raw = work / 'stock'
    inventory = read_json(raw / 'inventory.json')
    surface, face = raw / 'face' / 'surface.json', raw / 'face' / 'diffuse.png'
    if digest(surface) != inventory['face_surface_sha256'] or digest(face) != inventory['maps']['face']['sha256']:
        raise ValueError('Face map or head geometry changed after extraction')
    return inventory, surface, face


def render(work, profile, blender, size, samples):
    inventory, surface, face = stock(work)
    args = ['--face-slot', inventory['face_slot'], '--size', size, '--samples', samples,
            '--exposure', profile.get('exposure_ev', 0), '--framing-scale', profile.get('framing_scale', 1)]
    for role in ('scalp', 'eyes'):
        if role in inventory['maps']:
            companion = work / 'stock' / role / 'diffuse.png'
            if digest(companion) != inventory['maps'][role]['sha256']:
                raise ValueError(f'{role} map changed after extraction')
            args += [f'--{role}', companion]
    normal = work / 'stock' / 'face_normal' / 'diffuse.png'
    if normal.is_file():
        if digest(normal) != inventory['maps']['face_normal']['sha256']:
            raise ValueError('Face normal changed after extraction')
        with Image.open(normal) as image:
            xy = np.array(image.convert('RGB'), dtype=np.float32)[:, :, :2] / 127.5 - 1
        xy[:, :, 1] *= -1
        z = np.sqrt(np.maximum(0, 1 - np.sum(xy**2, axis=2, keepdims=True)))
        rgb = np.rint(np.clip(np.concatenate((xy, z), axis=2) / 2 + 0.5, 0, 1) * 255).astype(np.uint8)
        preview_normal = work / 'blender-face-normal.png'
        Image.fromarray(rgb).save(preview_normal)
        args += ['--face-normal', preview_normal]
    run(blender, '-b', '-t', 6, '-P', HERE / 'render.py', '--', surface, face, work / 'stage', *args)


def infer(work, nr_python, weights):
    for view in VIEWS:
        source = work / 'stage' / view / 'native.png'
        out = work / 'neural' / view
        run(nr_python, ROOT / 'tools' / 'nr-probe' / 'render-still.py', weights, source, out,
            '--neutral-sweep', '--intensities', STRENGTH)


def regions_path(work, profile, override):
    if override is not None:
        return override
    path = work / 'regions.json'
    write_json(path, profile['skin_regions'])
    return path


def bake(work, profile, regions_file):
    inventory, surface, face = stock(work)
    regions = regions_path(work, profile, regions_file)
    flags = ['--wrap-u'] if profile.get('wrap_face_u') else []
    run(sys.executable, HERE / 'bake.py', surface, surface, work / 'stage', work / 'neural', face, regions,
        work / 'bake', '--intensity', STRENGTH, '--source-face-slot', inventory['face_slot'],
        '--target-face-slot', inventory['face_slot'], '--detail-gain', profile.get('detail_gain', 1),
        '--tone-gain', profile.get('tone_gain', 0), *flags)


def bake_live(work, profile, args):
    inventory, surface, face = stock(work)
    regions = regions_path(work, profile, args.regions)
    audit = read_json(args.pair / 'audit.json')
    if audit['strength_percent'] != STRENGTH or audit['review'].get('profile') != args.profile:
        raise ValueError('The reviewed capture does not match the requested profile and strength')
    if audit.get('per_frame_neural_proof') is not True:
        raise ValueError('The selected image has no per-frame renderer evidence. Use the offline model path for a traceable donor.')
    parameters = read_json(args.recipe)
    parameters.update(donor=1, reference=0, setting_percent=STRENGTH)
    recipe = work / 'live-recipe.json'
    write_json(recipe, parameters)
    uv = work / 'stage' / 'front-left' / 'uv.npz'
    flags = ['--source-face-slot', inventory['face_slot'], '--target-face-slot', inventory['face_slot']]
    if profile.get('wrap_face_u'):
        flags += ['--wrap-u']
    if args.appearance:
        flags += ['--appearance', '--limit-appearance-to-mask']
    out = work / 'live-bake'
    run(sys.executable, HERE / 'bake-live.py', recipe, args.pair / 'capture', args.pair / 'audit.json',
        uv, surface, surface, face, regions, out, *flags)
    result = read_json(out / 'receipt.json')
    result.update(target_diffuse_sha256=result['base_sha256'], baked_diffuse_sha256=result['bake_sha256'],
                  intensity_percent=result['setting_percent'], capture_audit_sha256=digest(args.pair / 'audit.json'))
    write_json(out / 'receipt.json', result)


def corner_positions(path, slot):
    surface = read_json(path)
    result = defaultdict(list)
    for group in surface['sections']:
        if group['slot'] != slot:
            continue
        for triangle in group['triangles']:
            corners = sorted((tuple(round(value, 6) for value in surface['vertices'][i]['uv']),
                              surface['vertices'][i]['position']) for i in triangle)
            key = tuple(uv for uv, _ in corners)
            if len(set(key)) == 3 and abs(np.linalg.det(np.column_stack((key, np.ones(3))))) >= 1e-6:
                result[key].append(np.array([position for _, position in corners]))
    return result


def common_correspondence(donor_surface, donor_slot, target_surface, target_slot):
    donor = corner_positions(donor_surface, donor_slot)
    receiver = corner_positions(target_surface, target_slot)
    points, triangles = {}, []
    for key in sorted(donor.keys() & receiver.keys()):
        if not all(any(np.linalg.norm(source - target, axis=1).max() <= 0.12 for source in donor[key])
                   for target in receiver[key]):
            continue
        triangles.append([points.setdefault(point, len(points)) for point in key])
    if not triangles:
        raise ValueError('No shared UV triangles match in head space; supply reviewed correspondence')
    return {'donor_uv': list(points), 'receiver_uv': list(points), 'triangles': triangles,
            'donor_surface_sha256': digest(donor_surface), 'receiver_surface_sha256': digest(target_surface),
            'method': 'matching UV triangles with corresponding positions within 0.12 Unreal units'}


def transfer(work, profile, args):
    donor = profile.get('appearance_reference')
    if not donor:
        raise ValueError('The selected profile has no cross-game appearance reference')
    donor_work = work.parent / donor
    donor_inventory, donor_surface, donor_face = stock(donor_work)
    target_inventory, target_surface, target_face = stock(work)
    path = args.correspondence
    if path is None:
        correspondence = common_correspondence(donor_surface, donor_inventory['face_slot'], target_surface,
                                               target_inventory['face_slot'])
        path = work / 'common-correspondence.json'
        write_json(path, correspondence)
        print(f"{work.name}: {len(correspondence['triangles'])} geometry-verified common UV triangles", flush=True)
    else:
        correspondence = read_json(path)
    if (correspondence['donor_surface_sha256'] != digest(donor_surface)
            or correspondence['receiver_surface_sha256'] != digest(target_surface)):
        raise ValueError('Correspondence must be reviewed against these exact extracted surfaces')
    regions = regions_path(work, profile, args.regions)
    run(sys.executable, HERE / 'reproject-detail.py', donor_face, args.donor_bake or donor_work / 'bake',
        target_face, path, regions, work / 'transfer', '--color-match', profile.get('color_match', 0))


def package(work, profile, install, rig, candidate_dir, variant):
    outside_install(work, install)
    inventory, _, face = stock(work)
    candidate = candidate_dir / 'diffuse.png'
    receipt = read_json(candidate_dir / 'receipt.json')
    if receipt.get('baked_diffuse_sha256') != digest(candidate) or receipt.get('target_diffuse_sha256') != digest(face):
        raise ValueError('Texture candidate or receiving stock atlas differs from the bake receipt')
    if receipt.get('intensity_percent') != STRENGTH:
        raise ValueError('Texture candidate does not use the squadmate study strength')
    with Image.open(face) as stock_rgba, Image.open(candidate) as source:
        pixels = np.asarray(source.convert('RGBA'))
        original = np.asarray(stock_rgba.convert('RGBA'))
        if pixels.shape != original.shape or not np.array_equal(pixels[:, :, 3], original[:, :, 3]):
            raise ValueError('Texture candidate changed dimensions or the packed alpha channel')
        if np.array_equal(pixels, original):
            raise ValueError('The bake produced no visible byte changes. Review clipping and the skin regions before packaging')
    root = game_root(install, profile)
    if not re.fullmatch(r'[a-z0-9][a-z0-9-]{0,39}', variant):
        raise ValueError('Package variant must be a short lowercase folder name')
    out = work / variant
    out.mkdir(exist_ok=False)
    result = []
    toc_groups = defaultdict(list)
    for index, entry in enumerate(inventory['package_targets']):
        source = root / entry['package']
        if digest(source) != entry['sha256']:
            raise ValueError(f'Installed package changed since extraction: {entry["package"]}')
        stage = out / f'{index:02}'
        run(rig, 'portrait-texture-preview', source, entry['face'], candidate, '--out', stage,
            '--game', profile['game'], '--stock-readback')
        package_path = stage / source.name
        with Image.open(stage / 'stock.png') as decoded:
            if not np.array_equal(np.asarray(decoded.convert('RGBA')), original):
                raise ValueError(f'The original atlas differs in {entry["package"]}; reproject for this variant')
        with Image.open(stage / 'readback.png') as decoded:
            if not np.array_equal(np.asarray(decoded.convert('RGBA')), pixels):
                raise ValueError(f'Cooked top mip changed the candidate pixels in {entry["package"]}')
        record = {**entry, 'staged_package': package_path.relative_to(out).as_posix(),
                  'staged_sha256': digest(package_path), 'readback_sha256': digest(stage / 'readback.png')}
        toc_groups[source.parent.parent / 'PCConsoleTOC.bin'].append((record, package_path))
        result.append(record)
    for index, (original_toc, group) in enumerate(toc_groups.items()):
        preview_toc = out / f'toc-{index:02}' / 'PCConsoleTOC.bin'
        preview_toc.parent.mkdir()
        packages = [path for _, path in group]
        run(rig, 'portrait-toc-preview', original_toc, packages[0], preview_toc, *packages[1:])
        toc = dict(toc=original_toc.relative_to(root).as_posix(), toc_sha256=digest(original_toc),
                   staged_toc=preview_toc.relative_to(out).as_posix(), staged_toc_sha256=digest(preview_toc))
        for record, _ in group:
            record.update(toc)
    write_json(out / 'manifest.json', {'game': profile['game'], 'preview_only': True, 'packages': result})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work-root', type=Path, default=ROOT / 'scratch' / 'squadmate-studies' / 'work')
    commands = parser.add_subparsers(dest='command', required=True)
    plan = commands.add_parser('plan')
    plan.add_argument('profile', choices=PROFILES, nargs='?')
    for verb in ('extract', 'render', 'infer', 'bake', 'bake-live', 'transfer', 'package'):
        sub = commands.add_parser(verb)
        sub.add_argument('profile', choices=[*PROFILES, 'all'] if verb == 'extract' else PROFILES)
        if verb in ('extract', 'package'):
            sub.add_argument('--install', type=Path, required=True)
            sub.add_argument('--rig', type=Path, required=True)
        if verb == 'render':
            sub.add_argument('--blender', type=Path, required=True)
            sub.add_argument('--size', type=int, default=960)
            sub.add_argument('--samples', type=int, default=24)
        if verb == 'infer':
            sub.add_argument('--nr-python', type=Path, required=True)
            sub.add_argument('--weights', type=Path, required=True)
        if verb in ('bake', 'bake-live', 'transfer'):
            sub.add_argument('--regions', type=Path)
        if verb == 'bake-live':
            sub.add_argument('--pair', type=Path, required=True)
            sub.add_argument('--recipe', type=Path, required=True)
            sub.add_argument('--appearance', action='store_true')
        if verb == 'transfer':
            anchors = sub.add_mutually_exclusive_group(required=True)
            anchors.add_argument('--correspondence', type=Path)
            anchors.add_argument('--common-uv', action='store_true', help='transfer only geometry-verified common skin triangles')
            sub.add_argument('--donor-bake', type=Path)
        if verb == 'package':
            sub.add_argument('--candidate', type=Path)
            sub.add_argument('--variant', default='package-preview')
    args = parser.parse_args()
    if args.command == 'plan':
        selected = PROFILES if args.profile is None else {args.profile: PROFILES[args.profile]}
        print(json.dumps({'neural_control_percent': 0, 'neural_donor_percent': STRENGTH,
                          'profiles': selected}, indent=2))
        return
    if args.command == 'extract':
        for name in PROFILES if args.profile == 'all' else (args.profile,):
            extract(args.work_root / name, PROFILES[name], args.install, args.rig)
        return
    work = args.work_root / args.profile
    profile = PROFILES[args.profile]
    if args.command == 'render':
        render(work, profile, args.blender, args.size, args.samples)
    elif args.command == 'infer':
        infer(work, args.nr_python, args.weights)
    elif args.command == 'bake':
        bake(work, profile, args.regions)
    elif args.command == 'bake-live':
        bake_live(work, profile, args)
    elif args.command == 'transfer':
        transfer(work, profile, args)
    elif args.command == 'package':
        package(work, profile, args.install, args.rig, args.candidate or work / 'bake', args.variant)


if __name__ == '__main__':
    main()

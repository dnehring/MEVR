# SPDX-License-Identifier: MIT
"""Build an Enhanced squadmates ZIP containing Windows deltas against verified game packages."""

import argparse
import ctypes as ct
from ctypes import wintypes
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import struct
from zipfile import ZIP_DEFLATED, ZipFile


class DeltaInput(ct.Structure):
    _fields_ = [('data', ct.c_void_p), ('size', ct.c_size_t), ('editable', wintypes.BOOL)]

    @classmethod
    def from_bytes(cls, data):
        return cls(ct.cast(ct.c_char_p(data), ct.c_void_p), len(data), False)


class DeltaOutput(ct.Structure):
    _fields_ = [('data', ct.c_void_p), ('size', ct.c_size_t)]


def windows_delta():
    library = ct.WinDLL('msdelta.dll', use_last_error=True)
    create = library.CreateDeltaB
    create.argtypes = [ct.c_int64] * 3 + [DeltaInput] * 5 + [
        ct.POINTER(wintypes.FILETIME), wintypes.UINT, ct.POINTER(DeltaOutput)]
    create.restype = wintypes.BOOL
    library.DeltaFree.argtypes = [ct.c_void_p]
    library.DeltaFree.restype = wintypes.BOOL

    def make(stock, candidate):
        empty = DeltaInput()
        result = DeltaOutput()
        if not create(1, 0, 0, DeltaInput.from_bytes(stock), DeltaInput.from_bytes(candidate),
                      empty, empty, empty, None, 0, ct.byref(result)):
            raise ct.WinError(ct.get_last_error())
        try:
            return ct.string_at(result.data, result.size)
        finally:
            library.DeltaFree(result.data)

    return make


def read_verified(root, key, expected):
    relative = PurePosixPath(key)
    if relative.is_absolute() or '..' in relative.parts or ':' in key or '\\' in key:
        raise ValueError(f'Invalid package path {key}')
    path = (root / relative).resolve(strict=True)
    if not path.is_relative_to(root) or path.suffix.lower() != '.pcc':
        raise ValueError(f'Invalid package path {key}')
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != expected.lower() or not data.startswith(b'\xc1\x83\x2a\x9e'):
        raise ValueError(f'Unexpected game package {path}')
    return data


def segmented_delta(stock, candidate, build_delta):
    block = 1 << 20
    result = bytearray(b'MEVRDL1\n')
    for offset in range(0, len(candidate), block):
        before = stock[offset:offset + block]
        after = candidate[offset:offset + block]
        patch = b'' if before == after else build_delta(before, after)
        result.extend(struct.pack('<I', len(patch)))
        result.extend(patch)
    return result


CHUNK_BOUNDARY = re.compile(rb'\xd6[\xa0-\xaf]')


def chunks(data):
    """Find byte boundaries that survive texture data moving within a cooked package."""
    start = 0
    while start < len(data):
        limit = min(len(data), start + 64 * 1024)
        mark = CHUNK_BOUNDARY.search(data, start + 2048, limit)
        end = mark.start() if mark else limit
        if len(data) - end < 2048:
            end = len(data)
        yield start, memoryview(data)[start:end]
        start = end


class SharedPackages:
    def __init__(self):
        self.data = bytearray()
        self.offset_by_hash = {}

    def recipe(self, stock, candidate):
        old = {hashlib.sha256(chunk).digest(): offset for offset, chunk in chunks(stock)}
        spans = []
        for _, chunk in chunks(candidate):
            key = hashlib.sha256(chunk).digest()
            offset = old.get(key)
            source = 0 if offset is not None else 1
            if source == 1:
                offset = self.offset_by_hash.get(key)
                if offset is None:
                    offset = len(self.data)
                    self.offset_by_hash[key] = offset
                    self.data.extend(chunk)
            if spans and spans[-1][0] == source and spans[-1][1] + spans[-1][2] == offset:
                spans[-1][2] += len(chunk)
            else:
                spans.append([source, offset, len(chunk)])
        return b'MEVRSH2\n' + b''.join(struct.pack('<BII', *span) for span in spans)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('game_root', type=Path, help='Mass Effect Legendary Edition installation directory')
    parser.add_argument('output', type=Path, help='Directory for MEVR-Squadmates-LE*.zip')
    parser.add_argument('--add-manifest', action='append', type=Path, default=[],
                        help='Include another native gameplay preview for the same game')
    parser.add_argument('--shared', action='store_true', help='Build a squadmates-v2 archive with shared package data')
    args = parser.parse_args()
    profile = json.loads(args.manifest.read_text(encoding='utf-8-sig'))
    game = profile['game']
    if game not in ('LE1', 'LE2', 'LE3'):
        parser.error('Provide a native gameplay preview for LE1, LE2 or LE3')
    manifests = [(args.manifest, profile)]
    manifests.extend((manifest, json.loads(manifest.read_text(encoding='utf-8-sig')))
                     for manifest in args.add_manifest)
    packages = {}
    for manifest, preview in manifests:
        if (preview['game'] != game or preview.get('preview_only') is not True
                or preview.get('staging_only') or not preview.get('packages')):
            parser.error(f'{manifest}: expected a native gameplay preview with packages for {game}')
        for item in preview['packages']:
            key = item['package'].casefold()
            if key in packages:
                parser.error(f'{manifest}: duplicate target {item["package"]}; combine edits in one package')
            packages[key] = (manifest.resolve(strict=True).parent, item)
    if len(packages) > 128:
        parser.error('Setup supports up to 128 packages per game')
    path = args.output / f'MEVR-Squadmates-{game}.zip'
    if path.exists():
        parser.error(f'An archive already exists at {path}')
    stock_root = (args.game_root / 'Game' / f'ME{game[-1]}' / 'BioGame').resolve(strict=True)
    shared = SharedPackages() if args.shared else None
    build_delta = None if args.shared else windows_delta()
    records, patches = [], []
    for i, (source, item) in enumerate(packages.values()):
        print(f"{game} {item['package']}", flush=True)
        stock = read_verified(stock_root, item['package'], item['sha256'])
        candidate = read_verified(source, item['staged_package'], item['staged_sha256'])
        patch = shared.recipe(stock, candidate) if shared is not None else segmented_delta(stock, candidate, build_delta)
        filename = f'{i:02d}.delta'
        patches.append((filename, patch))
        records.append(dict(package=item['package'], sha256=item['sha256'], staged_sha256=item['staged_sha256'],
                            staged_package=filename, delta_sha256=hashlib.sha256(patch).hexdigest(), result_size=len(candidate)))
    args.output.mkdir(parents=True, exist_ok=True)
    name = ' + '.join(preview['name'] for _, preview in manifests)
    release = dict(game=game, preview_only=True, name=name, packages=records)
    if shared is not None:
        if len(shared.data) > 512 << 20:
            parser.error('The shared data exceeds the Setup limit')
        release['shared_sha256'] = hashlib.sha256(shared.data).hexdigest()
    with ZipFile(path, 'x', compression=ZIP_DEFLATED) as archive:
        archive.writestr('manifest.json', json.dumps(release))
        if shared is not None:
            archive.writestr('shared.bin', shared.data)
        for name, patch in patches:
            archive.writestr(name, patch)
    print(f'{path} ({path.stat().st_size} bytes)')


if __name__ == '__main__':
    main()

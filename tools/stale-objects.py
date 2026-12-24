# SPDX-License-Identifier: MIT
"""Object files older than a header (or the source) they were compiled from: a tree MSBuild calls up to date and isn't.

  python tools/stale-objects.py <build tree> [--target MEVR-LE3-mod ...] [--fix] [--all]
  python tools/stale-objects.py --self-test

MSBuild decides what to recompile from its tracker's record of the files each compile read. A record can miss headers
(2026-12-24: HandContact.cpp's in build-trilogy listed no BonePose.hpp), and then a struct changed in that header has two
layouts in one DLL: ME3 crashed in hand_contact::Fill freeing a vector that was never there. This reads the #include lines of
our own sources instead (src/ and tests/, quoted includes, by the project's include folders), and compares times.

--fix deletes the stale objects, so the next build compiles them. Exit 0 nothing stale, 1 stale objects (named), 2 misuse.
Not covered: third-party headers. Every build rewrites a few generated files in the tree, so a handful of objects show right
after one; compiling them again is harmless.
"""
import argparse
import glob
import os
import re
import sys
import tempfile
import xml.etree.ElementTree as ET

INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.M)
NS = '{http://schemas.microsoft.com/developer/msbuild/2003}'


class Tree:
    def __init__(self, root):
        self.root = os.path.normcase(os.path.abspath(root))
        self.lines = {}
        self.closures = {}

    def includes(self, path):
        if path not in self.lines:
            with open(path, encoding='utf-8', errors='replace') as f:
                self.lines[path] = INCLUDE.findall(f.read())
        return self.lines[path]

    def closure(self, source, folders):
        key = (source, folders)
        if key in self.closures:
            return self.closures[key]
        seen = {source}
        todo = [source]
        while todo:
            at = todo.pop()
            for name in self.includes(at):
                for folder in (os.path.dirname(at),) + folders:
                    p = os.path.normcase(os.path.normpath(os.path.join(folder, name)))
                    if os.path.isfile(p):
                        if p not in seen and p.startswith(self.root) and '\\external\\' not in p:
                            seen.add(p)
                            todo.append(p)
                        break
        self.closures[key] = seen
        return seen


def project(path):
    """The project's folder, its sources with their object names, and its include folders (Release)."""
    root = ET.parse(path).getroot()
    here = os.path.dirname(path)
    folders = []
    out = None
    for group in root.iter(NS + 'ItemDefinitionGroup'):
        if 'Release|' in group.get('Condition', ''):
            for e in group.iter(NS + 'AdditionalIncludeDirectories'):
                folders += [f for f in (e.text or '').split(';') if f and '%(' not in f]
    for e in root.iter(NS + 'IntDir'):
        if "'Release|" in e.get('Condition', ''):
            out = os.path.join(here, e.text)
    sources = []
    for e in root.iter(NS + 'ClCompile'):
        name = e.get('Include')
        if name:
            obj = [o.text for o in e.iter(NS + 'ObjectFileName')]
            sources.append((name, obj[0] if obj and obj[0] else None))
    return out, sources, tuple(os.path.normcase(os.path.normpath(f)) for f in dict.fromkeys(folders))


def self_test():
    """A tree of one project: b.cpp reads deep.h through mid.h, a.cpp doesn't; then deep.h changes."""
    with tempfile.TemporaryDirectory(prefix='mevr-stale-objects-') as t:
        t = os.path.realpath(t)
        src, tree = os.path.join(t, 'src'), os.path.join(t, 'build')
        objs = os.path.join(tree, 'lib.dir', 'Release')
        os.makedirs(os.path.join(src, 'in'))
        os.makedirs(objs)

        def put(path, text, when):
            with open(path, 'w', encoding='utf-8') as f:
                f.write(text)
            os.utime(path, (when, when))
        put(os.path.join(src, 'in', 'deep.h'), 'int x;', 1000)
        put(os.path.join(src, 'in', 'mid.h'), '#include "deep.h"', 1000)
        put(os.path.join(src, 'a.cpp'), '#include <vector>', 1000)
        put(os.path.join(src, 'b.cpp'), '#include "in/mid.h"', 1000)
        put(os.path.join(tree, 'CMakeCache.txt'), 'CMAKE_HOME_DIRECTORY:INTERNAL=' + t.replace(os.sep, '/'), 1000)
        put(os.path.join(tree, 'lib.vcxproj'), '<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003"><PropertyGroup>'
            '<IntDir Condition="\'$(Configuration)|$(Platform)\'==\'Release|x64\'">lib.dir\\Release\\</IntDir></PropertyGroup>'
            f'<ItemDefinitionGroup Condition="Release|x64"><ClCompile><AdditionalIncludeDirectories>{src};%(X)</AdditionalIncludeDirectories>'
            f'</ClCompile></ItemDefinitionGroup><ItemGroup><ClCompile Include="{src}\\a.cpp"/><ClCompile Include="{src}\\b.cpp"/></ItemGroup>'
            '</Project>', 1000)
        for name in ('a.obj', 'b.obj'):
            put(os.path.join(objs, name), '', 2000)
        assert run(tree, [], False, False) == 0, 'a fresh tree is not stale'
        os.utime(os.path.join(src, 'in', 'deep.h'), (3000, 3000))
        assert run(tree, [], False, False) == 1, 'a header two includes down makes it stale'
        assert run(tree, ['other'], False, False) == 0, 'another target is not looked at'
        assert run(tree, [], True, False) == 0
        assert sorted(os.listdir(objs)) == ['a.obj'], 'only the stale object is deleted'
    print('stale-objects: self-test passed')
    return 0


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('tree', nargs='?')
    a.add_argument('--self-test', action='store_true')
    a.add_argument('--target', action='append', default=[], help='only these projects (default: every one)')
    a.add_argument('--fix', action='store_true', help='delete the stale objects')
    a.add_argument('--all', action='store_true', help='name every stale object, not the first ten of a project')
    o = a.parse_args()
    if o.self_test:
        return self_test()
    if not o.tree or not os.path.isfile(os.path.join(o.tree, 'CMakeCache.txt')):
        print(f'stale-objects: {o.tree} is no configured build tree')
        return 2
    return run(o.tree, o.target, o.fix, o.all)


def run(where, targets, fix, every):
    with open(os.path.join(where, 'CMakeCache.txt'), encoding='utf-8', errors='replace') as f:
        home = re.search(r'^CMAKE_HOME_DIRECTORY:\w+=(.+)$', f.read(), re.M).group(1).strip()
    tree = Tree(home)
    checked = stale = 0
    for path in sorted(glob.glob(os.path.join(where, '**', '*.vcxproj'), recursive=True)):
        name = os.path.splitext(os.path.basename(path))[0]
        if (targets and name not in targets) or '\\_deps\\' in path or '/_deps/' in path:
            continue
        out, sources, folders = project(path)
        if not out or not os.path.isdir(out):
            continue
        bad = []
        for source, objname in sources:
            source = os.path.normcase(os.path.normpath(source))
            if not source.startswith(tree.root) or not os.path.isfile(source) or '\\external\\' in source:
                continue
            obj = objname.replace('$(IntDir)', out + os.sep) if objname else os.path.join(out, '')
            if not obj.lower().endswith('.obj'):
                obj = os.path.join(obj, os.path.splitext(os.path.basename(source))[0] + '.obj')
            if not os.path.isfile(obj):
                continue
            checked += 1
            made = os.path.getmtime(obj)
            newer = [p for p in tree.closure(source, folders) if os.path.getmtime(p) > made + 1]
            if newer:
                bad.append((obj, source, newer))
        if bad:
            stale += len(bad)
            print(f'{name}: {len(bad)} stale')
            for obj, source, newer in bad if every else bad[:10]:
                print(f'  {os.path.relpath(source, tree.root)} is older than {os.path.relpath(newer[0], tree.root)}'
                      + (f' and {len(newer) - 1} more' if len(newer) > 1 else ''))
            if fix:
                for obj, _, _ in bad:
                    os.remove(obj)
    print(f'stale-objects: {checked} objects checked, {stale} stale' + (' and deleted: build again' if fix and stale else ''))
    return 1 if stale and not fix else 0


if __name__ == '__main__':
    sys.exit(main())

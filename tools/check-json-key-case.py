# SPDX-License-Identifier: MIT
"""Fails when a source file writes two JSON keys that differ only in case (ctest mevr-json-key-case).

Windows PowerShell 5.1's ConvertFrom-Json treats keys case-insensitively and refuses a dictionary holding both spellings, so a
log line such as `convo: summary {...}` with "walkInGuards" (a count) and "walkInGuardS" (seconds) could not be read by any
PowerShell runner: tools/conversation-from-save.ps1 dropped every scene's summary and the ME1 audit reported "NOT MEASURED: no
conversation was shown in the world" for 22 of 22 scenes (2026-12-03, research/114 section 8). The JSON keys are read from the
C++ format strings (`\\"key\\":`) of every file under src/; two distinct spellings that are equal lowercased are reported.

  python -I tools/check-json-key-case.py            # exit 1 and one line per collision
  python -I tools/check-json-key-case.py --self-test
"""
import collections
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
KEY = re.compile(r'\\"([A-Za-z_][A-Za-z0-9_]*)\\":')


def collisions(text):
    """[(spelling, spelling, ...)] for each set of keys in one file equal lowercased but spelled differently."""
    by = collections.defaultdict(set)
    for key in KEY.findall(text):
        by[key.lower()].add(key)
    return sorted(tuple(sorted(s)) for s in by.values() if len(s) > 1)


def scan(root):
    found = []
    for base, _dirs, files in os.walk(os.path.join(root, 'src')):
        for name in sorted(files):
            if not name.endswith(('.cpp', '.inc', '.hpp', '.h')):
                continue
            path = os.path.join(base, name)
            with open(path, encoding='utf-8', errors='replace') as fh:
                for spellings in collisions(fh.read()):
                    found.append((os.path.relpath(path, root), spellings))
    return found


def self_test():
    bad = r'std::format(", \"walkInGuards\": {}, \"walkInGuardS\": {:.2f}", n, s)'
    good = r'std::format(", \"walkInGuardCount\": {}, \"walkInGuardS\": {:.2f}, \"name\": 1, \"name\": 2", n, s)'
    assert collisions(bad) == [('walkInGuardS', 'walkInGuards')], collisions(bad)
    assert collisions(good) == [], collisions(good)
    print('check-json-key-case: self-test passed')


def main():
    if '--self-test' in sys.argv:
        self_test()
        return 0
    found = scan(ROOT)
    for path, spellings in found:
        print(f"{path}: JSON keys differ only in case: {', '.join(spellings)} (PowerShell 5.1 can't read the line)")
    if not found:
        print('check-json-key-case: no JSON keys that differ only in case')
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())

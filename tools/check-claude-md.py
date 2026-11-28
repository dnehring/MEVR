# SPDX-License-Identifier: MIT
"""Keeps CLAUDE.md slim and its map of docs/systems true (ctest mevr-claude-md; 2026-11-27).

CLAUDE.md is read by every session, so every byte in it costs every session. Until 2026-11-27 each landing added its
system's entry there and it grew to 286 KB (about 70,000 tokens); the system entries moved to docs/systems/ and CLAUDE.md
kept the rules every session needs and a map. This check fails when:

  - CLAUDE.md is over its budget (BUDGET_BYTES): move the system detail into its docs/systems file instead (raise the
    budget only with the owner's yes);
  - a docs/systems/*.md file isn't linked from CLAUDE.md's "Systems" table, or the table links a file that isn't there;
  - a docs/systems file lacks its SPDX line.

Usage: python tools/check-claude-md.py [repo]
"""
import os
import re
import sys

BUDGET_BYTES = 36_000


def check(repo):
    problems = []
    path = os.path.join(repo, 'CLAUDE.md')
    with open(path, 'rb') as f:
        raw = f.read()
    if len(raw) > BUDGET_BYTES:
        problems.append(f'CLAUDE.md is {len(raw):,} bytes, over its budget of {BUDGET_BYTES:,}: move the detail into the '
                        'system\'s docs/systems file (the map is its "Systems" table), keep only rules every session needs')
    text = raw.decode('utf-8', errors='replace')
    m = re.search(r'^## Systems\b.*?(?=^## |\Z)', text, re.M | re.S)
    if not m:
        problems.append('CLAUDE.md has no "## Systems" section (the map of docs/systems)')
        linked = set()
    else:
        linked = set(re.findall(r'\]\(docs/systems/([A-Za-z0-9_.-]+\.md)\)', m.group(0)))
    folder = os.path.join(repo, 'docs', 'systems')
    present = {n for n in os.listdir(folder) if n.endswith('.md') and n != 'README.md'} if os.path.isdir(folder) else set()
    for name in sorted(present - linked):
        problems.append(f'docs/systems/{name} is not in CLAUDE.md\'s Systems table: add a row (the file and what it holds)')
    for name in sorted(linked - present):
        problems.append(f'CLAUDE.md\'s Systems table links docs/systems/{name}, which is not there')
    for name in sorted(present | ({'README.md'} if os.path.isfile(os.path.join(folder, 'README.md')) else set())):
        with open(os.path.join(folder, name), encoding='utf-8', errors='replace') as f:
            first = f.readline()
        if 'SPDX-License-Identifier:' not in first:
            problems.append(f'docs/systems/{name}: no SPDX line first')
    return problems, len(raw), len(present)


def main(argv):
    repo = argv[1] if len(argv) > 1 else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    problems, size, files = check(repo)
    for p in problems:
        print('FAIL ' + p)
    if not problems:
        print(f'ok: CLAUDE.md {size:,} of {BUDGET_BYTES:,} bytes; {files} docs/systems files, all in its map')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))

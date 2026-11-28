# SPDX-License-Identifier: MIT
"""Measures the agents' own work from Claude Code's transcripts of this repository (research/93): where the tool time goes,
what fails and keeps failing, which commands loop. Run it again after a workflow change to see whether it helped.

  python -I tools/agent-transcripts.py mine <out dir> [--since 2026-11-28] [--projects <dir> ...]
  python -I tools/agent-transcripts.py report <out dir>
  python -I tools/agent-transcripts.py guard <out dir>      # what tools/hooks/rules.json's deny rows would refuse

mine writes <out>/calls.jsonl (one record per tool call: session, subagent or not, start, seconds to its result, tool, the
command or input's first 1200 characters, error or not, the result's first and last 500 characters), humans.jsonl (the
owner's messages) and sessions.jsonl. The projects default to every ~/.claude/projects folder of this repository and its
worktrees. **The records hold private paths, the owner's words and game output: write them to a scratch folder, never into
the repository.** report prints time and errors by kind of call, error signatures, retry loops and the longest calls.
"""
import argparse
import collections
import glob
import json
import os
import re
import sys
from datetime import datetime

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def default_projects():
    slug = re.sub(r'[^A-Za-z0-9]', '-', os.path.abspath(REPO).replace(os.sep, '-'))
    base = os.path.join(os.path.expanduser('~'), '.claude', 'projects')
    return [d for d in glob.glob(os.path.join(base, slug + '*')) if os.path.isdir(d)]


def ts(s):
    try:
        return datetime.fromisoformat(s.replace('Z', '+00:00')).timestamp()
    except Exception:
        return None


def text_of(content):
    if isinstance(content, str):
        return content
    if isinstance(content, list):
        parts = []
        for c in content:
            if isinstance(c, dict) and c.get('type') == 'text':
                parts.append(c.get('text', ''))
            elif isinstance(c, str):
                parts.append(c)
        return '\n'.join(parts)
    return ''


def summarize_input(name, inp):
    if not isinstance(inp, dict):
        return str(inp)[:300]
    for k in ('command', 'pattern', 'file_path', 'query', 'prompt', 'url', 'action', 'skill'):
        if k in inp:
            v = inp[k]
            s = v if isinstance(v, str) else json.dumps(v)
            if k == 'prompt':
                s = s[:300]
            extra = ''
            if name in ('Bash', 'PowerShell'):
                if inp.get('run_in_background'):
                    extra += ' [bg]'
                if inp.get('timeout'):
                    extra += f" [timeout {inp['timeout']}]"
            return s[:1200] + extra
    return json.dumps(inp)[:300]


def mine(out, projects, since):
    os.makedirs(out, exist_ok=True)
    files = []
    for d in projects:
        files += glob.glob(os.path.join(d, '*.jsonl')) + glob.glob(os.path.join(d, '*', 'subagents', '*.jsonl'))
    seen = set()
    with open(os.path.join(out, 'calls.jsonl'), 'w', encoding='utf-8') as calls, \
            open(os.path.join(out, 'humans.jsonl'), 'w', encoding='utf-8') as humans, \
            open(os.path.join(out, 'sessions.jsonl'), 'w', encoding='utf-8') as sessions:
        for f in files:
            sub = os.sep + 'subagents' + os.sep in f
            sid = os.path.splitext(os.path.basename(f))[0]
            pending, title, first, last, n = {}, None, None, None, 0
            with open(f, encoding='utf-8', errors='replace') as fh:
                for line in fh:
                    if line.startswith('{"type":"api-request') or line.startswith('{"type":"file-history'):
                        continue
                    try:
                        d = json.loads(line)
                    except Exception:
                        continue
                    t = d.get('type')
                    if t == 'custom-title':
                        title = d.get('customTitle')
                        continue
                    if t not in ('assistant', 'user'):
                        continue
                    stamp = ts(d.get('timestamp', '')) if d.get('timestamp') else None
                    if since and stamp and stamp < since:
                        continue
                    if stamp:
                        first = first or stamp
                        last = stamp
                    content = (d.get('message') or {}).get('content')
                    if t == 'assistant' and isinstance(content, list):
                        for c in content:
                            if isinstance(c, dict) and c.get('type') == 'tool_use':
                                pending[c.get('id')] = (stamp, c.get('name'), summarize_input(c.get('name'), c.get('input')))
                    elif t == 'user' and isinstance(content, list) and any(
                            isinstance(c, dict) and c.get('type') == 'tool_result' for c in content):
                        for c in content:
                            if not (isinstance(c, dict) and c.get('type') == 'tool_result'):
                                continue
                            use = pending.pop(c.get('tool_use_id'), None)
                            if not use:
                                continue
                            key = (sid, use[0], use[2])
                            if key in seen:
                                continue
                            seen.add(key)
                            body = text_of(c.get('content'))
                            rec = {'s': sid, 'sub': sub, 't': use[0],
                                   'dur': (stamp - use[0]) if (stamp and use[0]) else None,
                                   'tool': use[1], 'in': use[2], 'err': bool(c.get('is_error')), 'len': len(body),
                                   'head': body[:500], 'tail': body[-500:] if len(body) > 500 else '', 'title': None}
                            calls.write(json.dumps(rec) + '\n')
                            n += 1
                    elif t == 'user' and not sub and (d.get('origin') or {}).get('kind') == 'human':
                        humans.write(json.dumps({'s': sid, 't': stamp, 'text': text_of(content)[:2000]}) + '\n')
            sessions.write(json.dumps({'s': sid, 'sub': sub, 'title': title, 'first': first, 'last': last, 'calls': n}) + '\n')
    print(f'{len(files)} transcripts mined into {out}')


KINDS = [
    ('cmake-build', r'cmake\s+--build|tools[\\/]build\.ps1'), ('cmake-configure', r'cmake\s+-s\s'), ('ctest', r'\bctest\b'),
    ('fake-headset-session', r'fake-headset-session'), ('le2-run', r'le2-halcyon-run'), ('console.ps1', r'console\.ps1'),
    ('snapshot.ps1', r'snapshot\.ps1'), ('replay.ps1', r'replay\.ps1'), ('deploy-asi', r'deploy-asi'),
    ('game-watch', r'game-watch'), ('launch-game', r'launch-game'), ('status', r'mevr-status|mevr-log'),
    ('play-latest', r'play-latest'), ('package-release', r'package-release'), ('land-on-main', r'land-on-main'),
    ('ghidra', r'ghidra|decompile\.ps1'), ('perf', r'perf-probe|perf-ab|measure-levers'),
    ('git', r'^\s*(cd [^&;]+(&&|;)\s*)?git\b'), ('sleep/wait', r'start-sleep|\bsleep\b|wait-process|until '),
    ('log-read', r'\.log|log\.txt|select-string|get-content .*-tail|tail -'), ('python-tool', r'python'),
]


def kind(c):
    if c['tool'] not in ('Bash', 'PowerShell'):
        return c['tool']
    low = (c['in'] or '').lower()
    for name, pat in KINDS:
        if re.search(pat, low):
            return c['tool'] + ':' + name
    return c['tool'] + ':other'


SIGS = [
    ('worktree guard refusal', r'is isolated in the worktree'), ('harness blocked a sleep', r'Blocked: sleep'),
    ('MSB1008 (/m in Git Bash)', r'MSB1008'), ('file locked', r'LNK1104|C1041|being used by another process'),
    ('compile error', r'error C\d{4}'), ('submodule / worktree setup', r'\.git/modules|transport .file. not allowed'),
    ('NativeCommandError', r'NativeCommandError'), ('python traceback', r'Traceback'),
    ('console no answer', r'No result within'), ('run lock held', r'is held by|another runner holds'),
    ('timed out', r'timed out|timeout'), ('edit tool', r'String to replace not found|has not been read|modified since'),
    ('exit code', r'Exit code (\d+)'),
]


def sig(c):
    txt = c['head'] + ' ' + c['tail']
    for name, p in SIGS:
        if re.search(p, txt, re.I):
            return name
    return 'other: ' + re.sub(r'\s+', ' ', c['head'][:70])


def load(out):
    calls = [json.loads(line) for line in open(os.path.join(out, 'calls.jsonl'), encoding='utf-8')]
    sessions = {s['s']: s for s in map(json.loads, open(os.path.join(out, 'sessions.jsonl'), encoding='utf-8'))}
    return calls, sessions


def report(out):
    calls, sessions = load(out)
    ok = [c for c in calls if c['dur'] and 0 < c['dur'] < 6 * 3600]
    span = (max(c['t'] for c in calls if c['t']) - min(c['t'] for c in calls if c['t'])) / 86400 if calls else 0
    print(f'{len(calls)} calls over {span:.1f} days, {sum(c["err"] for c in calls)} errors, '
          f'{sum(c["dur"] for c in ok) / 3600:.1f} tool-hours')
    by = collections.defaultdict(lambda: [0, 0, 0.0, []])
    for c in calls:
        b = by[kind(c)]
        b[0] += 1
        b[1] += c['err']
        if c in ok or (c['dur'] and 0 < c['dur'] < 6 * 3600):
            b[2] += c['dur']
            b[3].append(c['dur'])
    print('\n== time and errors by kind: calls, errors, hours, median s, p90 s ==')
    for k, b in sorted(by.items(), key=lambda kv: -kv[1][2])[:30]:
        ds = sorted(b[3])
        med = ds[len(ds) // 2] if ds else 0
        p90 = ds[int(len(ds) * .9)] if ds else 0
        print(f'{k:32s} {b[0]:7d} {b[1]:6d} {b[2] / 3600:7.1f} {med:7.1f} {p90:8.1f}')
    print('\n== error signatures ==')
    es = collections.Counter(sig(c) for c in calls if c['err'])
    for s, n in es.most_common(20):
        print(f'{n:6d} {s[:100]}')
    print('\n== commands failing 3+ times in one session ==')
    loops = collections.Counter()
    for c in calls:
        if c['err'] and c['tool'] in ('Bash', 'PowerShell'):
            loops[(c['s'], re.sub(r'\d+', 'N', (c['in'] or '')[:110]))] += 1
    for (s, norm), n in loops.most_common(15):
        if n < 3:
            break
        print(f'{n:4d} {(sessions.get(s, {}).get("title") or s)[:28]:28s} {norm}')
    print('\n== the 15 longest calls ==')
    for c in sorted(ok, key=lambda c: -c['dur'])[:15]:
        print(f"{c['dur'] / 60:6.1f} min {kind(c):26s} {(c['in'] or '')[:100]!r}")


def guard(out):
    sys.path.insert(0, os.path.join(REPO, 'tools', 'hooks'))
    import guard as g
    rules = g.load_rules()
    calls, _ = load(out)
    hits = collections.Counter()
    n = 0
    for c in calls:
        if c['tool'] not in ('Bash', 'PowerShell'):
            continue
        n += 1
        cmd = c['in'] or ''
        bg = ' [bg]' in cmd
        cmd = re.sub(r'( \[bg\])?( \[timeout \d+\])?$', '', cmd)
        row = g.decide_pre({'tool_name': c['tool'], 'tool_input': {'command': cmd, 'run_in_background': bg}}, rules)
        if row:
            hits[row['id']] += 1
    print(f'{n} shell calls; the deny rows would refuse:')
    for k, v in hits.most_common():
        print(f'  {v:6d} {k}')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('mode', choices=['mine', 'report', 'guard'])
    ap.add_argument('out')
    ap.add_argument('--projects', nargs='*', default=None)
    ap.add_argument('--since', default='')
    a = ap.parse_args()
    if a.mode == 'mine':
        since = datetime.fromisoformat(a.since).timestamp() if a.since else None
        mine(a.out, a.projects or default_projects(), since)
    elif a.mode == 'report':
        report(a.out)
    else:
        guard(a.out)


if __name__ == '__main__':
    main()

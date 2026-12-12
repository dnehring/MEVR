# SPDX-License-Identifier: MIT
"""Tests of tools/hooks/guard.py, the agents' hooks (ctest mevr-hook-guard): every deny row stops what it is for and lets
the near misses through, every hint row finds the failures it names, and the guard never blocks on bad input.

  python -I tests/HookGuardTests.py
"""
import io
import json
import os
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, 'tools', 'hooks'))
import guard  # noqa: E402

RULES = guard.load_rules()
BS = chr(92)
failures = []


def pre(cmd, tool='Bash', background=False):
    row = guard.decide_pre({'tool_name': tool, 'tool_input': {'command': cmd, 'run_in_background': background}}, RULES)
    return row['id'] if row else None


def expect(name, got, want):
    if got != want:
        failures.append(f'{name}: got {got!r}, want {want!r}')


# ---- deny rows: what they stop ----
expect('heredoc with doubled backslash', pre("python - <<'EOF'\ns = 'a" + BS * 2 + "n'\nEOF"), 'heredoc-backslashes')
expect('cat heredoc with a windows path', pre('cat > x.py <<EOF\np = "C:' + BS * 2 + 'Users"\nEOF'), 'heredoc-backslashes')
expect('poll of a task output', pre('until grep -q done "C:/Users/u/AppData/Local/Temp/claude/x/y/tasks/b4zt.output"; do sleep 5; done'),
       'poll-task-output')
expect('powershell poll of a task output',
       pre('while (-not (Select-String -Path C:' + BS + 'tmp' + BS + 'tasks' + BS + 'abc123.output -Pattern exit)) { Start-Sleep 5 }',
           tool='PowerShell'), 'poll-task-output')
expect('sleep then read', pre('sleep 240; tail -5 runner.log'), 'long-foreground-sleep')
expect('Start-Sleep 60', pre('Start-Sleep -Seconds 60; Get-Content x.log -Tail 5', tool='PowerShell'), 'long-foreground-sleep')
expect('Start-Sleep 45 bare', pre('Start-Sleep 45', tool='PowerShell'), 'long-foreground-sleep')
expect('msbuild /m in bash', pre('cmake --build build --config Release -- /m /v:minimal'), 'msys-msbuild-switch')
expect('msbuild /p in bash', pre('cmake --build build-mono --config Release --target MEVR-LE1 -- /p:EnforceProcessCountAcrossBuilds=false'),
       'msys-msbuild-switch')
expect('python alone', pre('cd tools && python'), 'python-stdin-repl')
expect('python -I alone', pre('python -I 2>&1'), 'python-stdin-repl')
expect('Remove-Item of the scene data', pre('Remove-Item -Recurse -Force "$env:LOCALAPPDATA' + BS + 'MEVR' + BS + 'scene-data"',
                                            tool='PowerShell'), 'scene-data-delete')
expect('rm -rf of the scene data', pre('rm -rf "$LOCALAPPDATA/MEVR/scene-data/le2/reach"'), 'scene-data-delete')
expect('shutil.rmtree of the scene data', pre('python -c "import shutil; shutil.rmtree(r\'C:/x/MEVR/scene-data\')"'),
       'scene-data-delete')

# ---- deny rows: near misses that must pass ----
expect('heredoc without backslashes', pre("python - <<'EOF'\nprint('hello')\nEOF"), None)
expect('backslash in a plain command', pre('ls "C:' + BS * 2 + 'Users"'), None)
expect('reading a task output once', pre('cat "C:/tmp/tasks/abc.output" | tail -5'), None)
expect('short sleep', pre('sleep 2; cat x'), None)
expect('Start-Sleep milliseconds', pre('Start-Sleep -Milliseconds 200', tool='PowerShell'), None)
expect('long sleep in the background', pre('sleep 120; echo done', background=True), None)
expect('msbuild dash switches in bash', pre('cmake --build build --config Release -- -m -v:minimal'), None)
expect('msbuild slash switches in PowerShell', pre('cmake --build build --config Release -- /m /v:minimal', tool='PowerShell'), None)
expect('python with a script', pre('python -I tools/parity-ledger.py --check'), None)
expect('python -c', pre('python -c "print(1)"'), None)
expect('python from a pipe', pre('cat x.json | python -m json.tool'), None)
expect('python with input', pre('python < script.py'), None)
expect('python heredoc without backslash', pre("python - <<'EOF'\nprint(1)\nEOF"), None)
expect('reading the scene data', pre('ls "$LOCALAPPDATA/MEVR/scene-data/le2/reach"'), None)
expect('the scene data rebuild', pre('python -I tools/scene_data.py rebuild --games LE2 --force'), None)
expect('removing something else, then listing the scene data', pre('rm -f x.txt; ls "$LOCALAPPDATA/MEVR/scene-data"'), None)
expect('no command', guard.decide_pre({'tool_name': 'Bash', 'tool_input': {}}, RULES), None)
expect('other tools', guard.decide_pre({'tool_name': 'Read', 'tool_input': {'command': 'sleep 99'}}, RULES), None)


# ---- hint rows ----
def hints(text):
    return [r['id'] for r in guard.decide_fail({'tool_name': 'Bash', 'tool_response': text}, RULES)]


expect('MSB1008', hints('MSBUILD : error MSB1008: Only one project can be specified.'), ['msb1008'])
expect('LNK1104', hints("LINK : fatal error LNK1104: cannot open file 'LE1MEVR_mod.dll'"), ['file-locked-by-build-or-game'])
expect('submodule', hints('fatal: not a git repository: H:/r/.claude/worktrees/x/external/LExSDKv2/../../.git/modules/external/LExSDKv2'),
       ['worktree-submodules'])
expect('native stderr', hints('git : Cloning into ... + CategoryInfo : NotSpecified: (:String) [], RemoteException + FullyQualifiedErrorId : NativeCommandError'),
       ['native-stderr'])
expect('console', hints('WARNING: No result within 10 s (is the game running, with a player, and the mod loaded?)'), ['console-no-answer'])
expect('run lock', hints("the game is held by 'BETA6' since 2026-11-27T10:00:00 (ME2 smoke): wait for its release"), ['run-lock-held'])
expect('windows macro', hints("error C2059: syntax error: 'far'"), ['windows-h-macros'])
expect('nothing known', hints('error: something new happened'), [])
expect('tool_input is not searched', [r['id'] for r in guard.decide_fail(
    {'tool_name': 'Bash', 'tool_input': {'command': 'echo LNK1104'}, 'error': 'exit 1'}, RULES)], [])


# ---- the hook as the harness runs it: stdin in, JSON out, never a crash ----
def run(mode, payload):
    r = subprocess.run([sys.executable, '-I', os.path.join(REPO, 'tools', 'hooks', 'guard.py'), mode],
                       input=payload, capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout.strip()


code, out = run('pre', json.dumps({'tool_name': 'Bash', 'tool_input': {'command': 'sleep 300; cat x'}}))
expect('pre exit', code, 0)
expect('pre denies', json.loads(out)['hookSpecificOutput']['permissionDecision'] if out else None, 'deny')
code, out = run('pre', json.dumps({'tool_name': 'Bash', 'tool_input': {'command': 'git status'}}))
expect('pre passes', (code, out), (0, ''))
code, out = run('pre', 'not json {')
expect('pre on garbage', (code, out), (0, ''))
code, out = run('fail', json.dumps({'tool_name': 'Bash', 'error': 'error MSB1008: Only one project'}))
expect('fail hint', 'msb1008' in out, True)
code, out = run('subagent', '{}')
expect('subagent note', 'update_plan' in out, True)

# The same knowledge for agents without hooks (AGENTS.md): plain text, no JSON, and 'notes' never waits on stdin.
r = subprocess.run([sys.executable, '-I', os.path.join(REPO, 'tools', 'hooks', 'guard.py'), 'notes'],
                   stdin=subprocess.PIPE, capture_output=True, text=True, timeout=60)  # stdin left open: must not block
expect('notes exit', r.returncode, 0)
expect('notes are plain text', r.stdout.lstrip().startswith('{'), False)
expect('notes name the workflow tools', 'tools/mevr-status.ps1' in r.stdout, True)
code, out = run('hint', 'LINK : fatal error LNK1104: cannot open file')
expect('hint plain', out.startswith('[mevr hint: file-locked-by-build-or-game]'), True)
code, out = run('hint', 'something nobody has seen')
expect('hint none', 'gotchas/index.md' in out, True)

# The owner's local bug reports (research/101 "Local mode"): unread ones are counted and the newest quoted; read ones aren't.
import tempfile  # noqa: E402
with tempfile.TemporaryDirectory() as inbox:
    expect('no reports', guard.new_reports(inbox), [])
    for name, said, seen in (('2026-11-29-140000-LE1', 'old one', True), ('2026-11-29-150000-LE2', 'the gun clips the wall', False),
                             ('2026-11-29-160000-LE1', '', False)):
        os.makedirs(os.path.join(inbox, name))
        with open(os.path.join(inbox, name, 'report.json'), 'w', encoding='utf-8') as f:
            json.dump({'description': said}, f)
        if seen:
            open(os.path.join(inbox, name, '.seen'), 'w').close()
    os.makedirs(os.path.join(inbox, 'not-a-report'))
    got = guard.new_reports(inbox)
    expect('unread reports, newest first', [n for n, _ in got], ['2026-11-29-160000-LE1', '2026-11-29-150000-LE2'])
    note = guard.reports_note(got)
    expect('note counts them', '2 new bug reports' in note, True)
    expect('note names the tool', 'tools/mevr-reports.ps1' in note, True)
    expect('no note without reports', guard.reports_note([]), '')

# The session ledger's check at session start (research/119): nothing without a ledger, its check and rules with one.
import shutil  # noqa: E402
import tempfile  # noqa: E402
fake_main = tempfile.mkdtemp(prefix='mevr-hook-ledger-')
kept_env = os.environ.get('MEVR_SESSION_LEDGER')
os.environ['MEVR_SESSION_LEDGER'] = os.path.join(fake_main, 'session-ledger')   # (the ledger's durable home, not scratch/)
try:
    expect('no ledger note without current.txt', guard.ledger_note(fake_main), '')
    os.makedirs(os.path.join(fake_main, 'session-ledger'))
    os.makedirs(os.path.join(fake_main, 'tools'))
    shutil.copy(os.path.join(REPO, 'tools', 'session-ledger.py'), os.path.join(fake_main, 'tools'))
    with open(os.path.join(fake_main, 'session-ledger', 'current.txt'), 'w') as f:
        f.write('night-test\n')
    note = guard.ledger_note(fake_main)
    expect('ledger note says a ledger is open', 'A session ledger is open' in note, True)
    expect('ledger note carries the rules', 'The rules' in note, True)
finally:
    if kept_env is None:
        os.environ.pop('MEVR_SESSION_LEDGER', None)
    else:
        os.environ['MEVR_SESSION_LEDGER'] = kept_env
    shutil.rmtree(fake_main, ignore_errors=True)

# Every row compiles and has the fields it needs.
import re  # noqa: E402
for row in RULES['deny'] + RULES['hints']:
    for k in ('id', 'pattern', 'message'):
        if not row.get(k):
            failures.append(f'row {row.get("id")} lacks {k}')
    try:
        re.compile(row['pattern'])
        if row.get('unless'):
            re.compile(row['unless'])
    except re.error as e:
        failures.append(f'row {row["id"]}: {e}')
    g = row.get('gotcha')
    if g and not os.path.isfile(os.path.join(REPO, g)):
        failures.append(f'row {row["id"]}: no file {g}')

if failures:
    print('\n'.join(failures))
    print(f'{len(failures)} hook guard tests failed')
    sys.exit(1)
print('hook guard tests passed')

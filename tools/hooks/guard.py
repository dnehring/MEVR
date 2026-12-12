# SPDX-License-Identifier: MIT
"""The agents' Claude Code hooks for this repository (wired in .claude/settings.json; research/93).

  guard.py pre        PreToolUse on Bash/PowerShell: refuses a call that matches a 'deny' row of rules.json, with what to
                      do instead (a heredoc with doubled backslashes, a poll of a background task's output, a long
                      foreground sleep, MSBuild's /switches in Git Bash, python waiting on stdin).
  guard.py fail       PostToolUseFailure on Bash/PowerShell: adds the known fix of every 'hints' row the failure matches.
  guard.py start      SessionStart: in a worktree whose submodules aren't checked out, runs tools/worktree-init.ps1 (no
                      network) and says so; in every session, a short note of the workflow tools.
  guard.py subagent   SubagentStart: the rules a subagent in this repository needs (no update_plan, background waits,
                      Edit not scripts, plain git in worktrees, the status and build tools).

For agents without Claude Code's hooks (Codex and others: AGENTS.md), the same knowledge as plain text, run by hand:
  guard.py notes      what the session start says (no stdin read): run it first, or tools/agent-start.ps1, which does.
  guard.py hint       a failed command's output on stdin, the known fix of every 'hints' row it matches on stdout.

It reads the hook's JSON on stdin and never blocks anything by accident: any error inside the guard lets the call through
(exit 0, nothing printed). Tests: tests/HookGuardTests.py (ctest mevr-hook-guard). Rows are data: tools/hooks/rules.json.
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))


def load_rules(path=None):
    with open(path or os.path.join(HERE, 'rules.json'), encoding='utf-8') as f:
        return json.load(f)


def command_of(payload):
    inp = payload.get('tool_input') or {}
    return inp.get('command') if isinstance(inp, dict) else None


def decide_pre(payload, rules):
    """The deny row a PreToolUse payload matches, or None."""
    tool = payload.get('tool_name', '')
    cmd = command_of(payload)
    if not isinstance(cmd, str) or not cmd:
        return None
    background = bool((payload.get('tool_input') or {}).get('run_in_background'))
    for row in rules.get('deny', []):
        if tool not in row.get('tools', ['Bash', 'PowerShell']):
            continue
        if row.get('foreground') and background:
            continue
        if not re.search(row['pattern'], cmd, re.I | re.M):
            continue
        if row.get('unless') and re.search(row['unless'], cmd, re.I | re.M):
            continue
        return row
    return None


def strings_in(value, out):
    if isinstance(value, str):
        out.append(value)
    elif isinstance(value, dict):
        for k, v in value.items():
            if k != 'tool_input':
                strings_in(v, out)
    elif isinstance(value, list):
        for v in value:
            strings_in(v, out)
    return out


def decide_fail(payload, rules):
    """Every hints row a failed call's result matches (in rules order, at most 3)."""
    text = '\n'.join(strings_in(payload, []))
    hits = []
    for row in rules.get('hints', []):
        if re.search(row['pattern'], text, re.I | re.M):
            hits.append(row)
        if len(hits) == 3:
            break
    return hits


def with_gotcha(row):
    g = row.get('gotcha')
    return row['message'] + (f' (more: {g})' if g else '')


def main_checkout(cwd):
    """(this checkout's top, the main checkout's top), or (None, None)."""
    import subprocess  # only the session start needs it (every shell call runs the guard: it starts lean)
    try:
        top = subprocess.run(['git', '-C', cwd, 'rev-parse', '--show-toplevel'], capture_output=True, text=True,
                             timeout=10).stdout.strip()
        common = subprocess.run(['git', '-C', cwd, 'rev-parse', '--path-format=absolute', '--git-common-dir'],
                                capture_output=True, text=True, timeout=10).stdout.strip()
        if not top or not common:
            return None, None
        return os.path.normcase(os.path.abspath(top)), os.path.normcase(os.path.dirname(os.path.abspath(common)))
    except Exception:
        return None, None


def submodules_missing(top):
    for path in ('external/LExSDKv2', 'external/OpenXR-SDK', 'external/RmlUi', 'external/freetype'):
        full = os.path.join(top, path)
        if not os.path.isdir(full) or not os.listdir(full):
            return True
    return False


WORKFLOW_NOTE = (
    'MEVR workflow tools (research/93; the skill agent-workflow has the rest): tools/mevr-status.ps1 (game, build '
    'installed and whether a commit is in it, locks, world drawn, crash files: one call, always exit 0); '
    'tools/mevr-log.ps1 -Game LEn [-Tag x] (what the logs said since your last call); tools/build.ps1 -Tree <tree> '
    '[-Target ...] [-Test] (one build per tree at a time, errors-only summary, a RESULT line, the real exit code); '
    'tools/worktree-init.ps1 (a fresh worktree\'s submodules and libraries); run-lock.ps1 -Take -Wait in the background '
    'instead of polling a held lock; tools/deploy-claim.ps1 -Status (who owns deploys while several agents work, Codex '
    'included: AGENTS.md). Wait for background work by its notification, never by sleep-and-read. A system\'s '
    'documentation lives in its docs/systems/<area>.md (CLAUDE.md\'s "Systems" table maps them), never in CLAUDE.md; the '
    'test loop (snapshots, replay, console) is the skill test-loop.')

SUBAGENT_NOTE = (
    'Rules for subagents in this repository (research/93): never call mcp__ccd_turn__update_plan (subagents cannot); '
    'start builds, tests and game runs with run_in_background and wait for the notification, never sleep-and-poll (you '
    'are cut at 3 minutes in the foreground); change source files with the Edit tool, not python or sed scripts (it keeps '
    'CRLF and backslashes); in a worktree use relative paths and one plain git command per call (no -C, -c, $(...), loops '
    'or chains of git), and commit with git commit -F <a file written with Write>; a fresh worktree is set up with '
    'powershell -NoProfile -File tools/worktree-init.ps1, never by copying submodules; tools/mevr-status.ps1 answers '
    'whether a game runs, what is installed and who holds the game; tools/build.ps1 builds a tree with a one-line verdict. '
    'You may not be able to write report files: return findings as your final message.')


def new_reports(inbox=None):
    """The owner's unread bug reports from the game's menu in development mode (research/101 "Local mode"): folders in
    %LOCALAPPDATA%\\MEVR\\reports\\inbox with a report.json and no .seen, newest first, as (name, what they said)."""
    try:
        if inbox is None:
            base = os.environ.get('LOCALAPPDATA')
            if not base:
                return []
            inbox = os.path.join(base, 'MEVR', 'reports', 'inbox')
        out = []
        for name in sorted(os.listdir(inbox), reverse=True):
            folder = os.path.join(inbox, name)
            meta = os.path.join(folder, 'report.json')
            if not os.path.isfile(meta) or os.path.exists(os.path.join(folder, '.seen')):
                continue
            try:
                with open(meta, encoding='utf-8') as f:
                    said = (json.load(f).get('description') or '').strip()
            except Exception:
                said = ''
            out.append((name, said))
        return out
    except Exception:
        return []


def reports_note(reports):
    if not reports:
        return ''
    name, said = reports[0]
    quote = (said[:140] + '...') if len(said) > 140 else said
    return (f'The owner has {len(reports)} new bug report{"s" if len(reports) != 1 else ""} from the game\'s menu '
            f'(%LOCALAPPDATA%\\MEVR\\reports\\inbox; newest {name}' + (f': "{quote}"' if quote else '') +
            '). tools/mevr-reports.ps1 lists them, -Show latest prints REPORT.md, -Seen marks one read; look there when the '
            'owner mentions a report.')


def ledger_note(main):
    """The open session ledger's `check` (tools/session-ledger.py, research/119), so the open problem, its minutes and the
    rules come back into the context at every session start and compaction; '' when no ledger is open."""
    home = os.environ.get('MEVR_SESSION_LEDGER') or os.path.join(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'session-ledger')
    if not main or not os.path.isfile(os.path.join(home, 'current.txt')):   # (session-ledger.py home(); scratch/ until 2026-12-12)
        return ''
    import subprocess
    try:
        r = subprocess.run([sys.executable, '-I', os.path.join(main, 'tools', 'session-ledger.py'), 'check'],
                           capture_output=True, text=True, timeout=20)
        text = r.stdout.strip()
    except Exception as e:
        text = f'(the check could not run: {e})'
    return ('A session ledger is open (tools/session-ledger.py; keep using it: start/note/park/done per problem, tick at '
            'each stretch and phase change):\n' + text) if text else ''


def run_start(payload):
    cwd = payload.get('cwd') or os.getcwd()
    top, main = main_checkout(cwd)
    notes = [WORKFLOW_NOTE]
    reports = reports_note(new_reports())
    if reports:
        notes.append(reports)
    ledger = ledger_note(main)
    if ledger:
        notes.append(ledger)
    if top and main and top != main and submodules_missing(top):
        script = os.path.join(top, 'tools', 'worktree-init.ps1')
        if os.path.isfile(script):
            import subprocess
            try:
                r = subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', script],
                                   cwd=top, capture_output=True, text=True, timeout=110)
                last = (r.stdout.strip().splitlines() or ['(no output)'])[-1]
                notes.insert(0, f'This worktree had no submodules; tools/worktree-init.ps1 ran at session start: {last}')
            except Exception as e:
                notes.insert(0, f'This worktree has no submodules and tools/worktree-init.ps1 could not run at session '
                                f'start ({e}): run it yourself before building.')
    return {'hookSpecificOutput': {'hookEventName': 'SessionStart', 'additionalContext': '\n'.join(notes)}}


def remember_interpreter():
    """The hook command in .claude/settings.json runs the interpreter named in %LOCALAPPDATA%\\MEVR\\hook-python.txt: a
    plain `python` on this machine is the Python install manager's shim, which adds about 300 ms to every shell call. The
    first run (through the shim) writes the real one there; later runs start in about 40 ms."""
    try:
        base = os.environ.get('LOCALAPPDATA')
        if not base:
            return
        path = os.path.join(base, 'MEVR', 'hook-python.txt')
        exe = sys.executable.replace('\\', '/')
        try:
            with open(path, encoding='utf-8') as f:
                if f.read().strip() == exe:
                    return
        except OSError:
            pass
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path + '.tmp', 'w', encoding='utf-8') as f:
            f.write(exe)
        os.replace(path + '.tmp', path)
    except Exception:
        pass


def plain_notes(cwd=None):
    """The session start's notes as plain text, for an agent that has no SessionStart hook (AGENTS.md): the same text the
    hook gives, minus nothing; a worktree missing its submodules gets tools/worktree-init.ps1 run as the hook does."""
    return run_start({'cwd': cwd or os.getcwd()})['hookSpecificOutput']['additionalContext']


def plain_hints(text, rules):
    """The hints rows a failed command's output matches, one line each ('' when none)."""
    return '\n'.join(f"[mevr hint: {r['id']}] {with_gotcha(r)}" for r in decide_fail({'output': text}, rules))


def main(argv):
    mode = argv[1] if len(argv) > 1 else ''
    if mode == 'notes':  # never reads stdin: an agent runs it from a terminal
        try:
            sys.stdout.reconfigure(errors='replace')  # an owner's quote in a report must not fail a cp1252 console
        except Exception:
            pass
        try:
            print(plain_notes())
        except Exception as e:
            print(f'(the notes could not be gathered: {e})')
        return 0
    remember_interpreter()
    if mode == 'hint':
        try:
            out = plain_hints(sys.stdin.read(), load_rules())
            print(out or '(no known fix matches this output: read docs/knowledge/gotchas/index.md)')
        except Exception:
            pass
        return 0
    try:
        raw = sys.stdin.read()
        payload = json.loads(raw) if raw.strip() else {}
    except Exception:
        return 0
    try:
        if mode == 'pre':
            row = decide_pre(payload, load_rules())
            if row:
                out = {'hookSpecificOutput': {'hookEventName': 'PreToolUse', 'permissionDecision': 'deny',
                                              'permissionDecisionReason': f"[mevr guard: {row['id']}] {with_gotcha(row)}"}}
                print(json.dumps(out))
        elif mode == 'fail':
            hits = decide_fail(payload, load_rules())
            if hits:
                text = '\n'.join(f"[mevr hint: {r['id']}] {with_gotcha(r)}" for r in hits)
                print(json.dumps({'hookSpecificOutput': {'hookEventName': 'PostToolUseFailure', 'additionalContext': text}}))
        elif mode == 'start':
            print(json.dumps(run_start(payload)))
        elif mode == 'subagent':
            print(json.dumps({'hookSpecificOutput': {'hookEventName': 'SubagentStart', 'additionalContext': SUBAGENT_NOTE}}))
    except Exception:
        return 0
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))

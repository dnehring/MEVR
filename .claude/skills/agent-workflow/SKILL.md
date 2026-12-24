---
name: agent-workflow
description: How any agent, lane or subagent works in this repository without the failures that cost the most time in seven weeks of transcripts (research/93) - setting up a fresh worktree (tools/worktree-init.ps1), building with one-line verdicts (tools/build.ps1, -Check for only what changed), asking the machine instead of reconstructing it (tools/mevr-status.ps1 for the game, the installed builds and whether a commit is in them, locks, world drawn, crash files; tools/mevr-log.ps1 for what the logs said since your last look), waiting by notification instead of polling (run_in_background, Monitor, run-lock.ps1 -Take -Wait), the worktree guard's command rules, editing with Edit, the hooks that enforce these (tools/hooks), a lane brief template and the handoff the owner needs (landed hash, installed hash, flags). Use at the start of any build, test, game-run or lane work, when briefing a subagent or lane, when a command fails in a way that looks familiar, and before telling the owner something is ready to play.
---

# Working in this repository (agents, lanes, subagents)

Seven weeks of transcripts (2026-10-07..11-27: 388 sessions and subagents, 122,528 tool calls, the owner's 1,872 messages)
were measured in [research/93](../../../research/93-agent-workflow.md). The biggest losses: 85 tool-hours of sleep-and-poll,
47 h of builds (55% of them whole trees when one mod target was needed), 1,069 worktree-guard refusals, fresh worktrees that
couldn't build, 9% of script edits failing, 10,000 calls rebuilding "what is the state now" by hand, and the owner asking
"is it in my build?" 44 times. Each section below is the rule and the tool that removes one of them.

## 1. Ask the machine, don't reconstruct it

| Question | One call |
|---|---|
| Is a game running, which, its world drawn? Who holds the game? Fake headset on? Fresh crash files? Disk? | `powershell -NoProfile -File tools\mevr-status.ps1` |
| Is commit X in the build each game has installed? How far behind main is it? Hot reload or players' build? | `tools\mevr-status.ps1 -Has <commit>` |
| What did the mod log since my last look? Only one feature's lines? Only warnings, faults, stand-downs? | `tools\mevr-log.ps1 -Game LE2 [-Tag 'convo:'] [-Errors] [-Halcyon]` |
| Is the world drawn after a load I started? | `tools\game-watch.ps1 -UntilWorld` (in the background) |
| What is the game doing inside the level? | `tools\console.ps1 "mevr state"` |
| What did the owner report from the game's menu ("I reported it", "see my report")? | `tools\mevr-reports.ps1` (the inbox, new ones marked), `-Show latest [-Seen]` |

The owner's bug reports: in development mode (`[Report] mode = local`, set on the owner's machine; research/101 "Local
mode") the menu's Report a bug > Send keeps each one in `%LOCALAPPDATA%\MEVR\reports\inbox\<stamp>-<game>\` (REPORT.md
with the owner's words and "The moment", logs, settings, the world-only snapshot, `recording\recent.mevrrec` of the 30 s
before the menu, which `tools\replay.ps1` plays back) instead of GitHub. The SessionStart note counts the unread ones;
mark one read with `-Seen` once you have taken it on. Never commit their contents.

`mevr-status` always exits 0 and reads only. `mevr-log` keeps a cursor per log (`-Cursor <name>` for your own); a log that
started again (a new launch) is read from its start. Use them before asking the owner anything about the machine.

## 2. Never poll; wait for a notification

- Builds, tests, game runs, anything over a minute: `run_in_background`, then do other work or end your turn; the
  notification comes by itself. **Never** `until grep ... tasks/<id>.output; do sleep ...` (1,469 such polls cost 49 h) and
  never `sleep N; tail ...`. The hook refuses both.
- A condition inside a task that is still running (a ready line, a log line): the Monitor tool, once.
- The game is held by someone else: `tools\le2-halcyon-run\run-lock.ps1 -Take -Wait -Holder <you> -Note <why>` in the
  background (one notification when you have it; it says every 5 min what it waits for). Or stop: one game run at a time,
  and a refusal means stop (memory: stop-when-lock-refused).
- A game run is capped (2026-11-29): a take of the run lock gives 30 minutes, `run-lock.ps1 -Extend -Holder <you>` adds 15
  while the run makes progress (never past an hour), and a watchdog ends the run at the deadline or after 10 minutes with no
  world drawn, restoring the machine (tools/le2-halcyon-run/README.md). A take by hand around another runner names its
  restore with `-Restore '<command>'`.
- Subagents are cut at 3 minutes in the foreground: everything slow goes to the background.

## 3. Fresh worktrees and builds

- Never build with a bare `cmake --build` in a worktree under `%LOCALAPPDATA%`: MSBuild tracks no header there, so a changed one
  compiles nothing and the DLL mixes two layouts (gotchas/stale-objects-under-appdata). `tools\build.ps1` checks first.
- A new worktree: `powershell -NoProfile -File tools\worktree-init.ps1` (4 s, no network, safe to rerun; the SessionStart
  hook runs it for you). **Never** copy, robocopy or junction `external\*` submodules by hand: their `.git` file then points
  at `.git/modules`, which a worktree hasn't, and every git command fails ("not a git repository: ...modules"). It repairs
  that state too.
- Build: `powershell -NoProfile -File tools\build.ps1 -Tree <build|build-trilogy|build-mono> [-Target ...] [-Test]`.
  It configures a tree that isn't, takes one build per tree at a time (a second waits), drops to Idle priority while a game
  runs, keeps the whole log in `<tree>\mevr-build.log`, prints the errors only and ends with
  `RESULT ok|fail tree=... targets=... exit=N seconds=S log=...`. Never pipe a build through `grep | head`: the exit code
  and the errors vanish (112 rebuilds were run only to see errors a filter had hidden).
- While iterating: `tools\build.ps1 -Check` builds only what the changes since main need (mods for src/game|engine|core|ue3,
  hosts for src/plugin|halcyon|loader, mevr-tests for tests/, nothing for docs or scripts). The mod hot-reloads in a running
  game (12-18 s against 133 s for a whole tree). Before landing, once per tree: `tools\build.ps1 -Tree build-trilogy -Test`
  and `-Tree build-mono -Test` with no `-Target` (every target, then ctest; with `-Target` or `-Check`, `-Test` adds only
  the test programs, so the games' ASIs are built only if named).
- In Git Bash, MSBuild switches take a dash (`-m`, `-p:X=Y`, `-v:minimal`): `/m` becomes `M:/` (MSB1008). The hook refuses it.

## 4. Commands the worktree guard accepts (subagents with isolation: worktree)

65% of subagents were refused at least once ("This agent is isolated in the worktree ..."). The guard refuses what it can't
prove stays inside the worktree. So, in a worktree:
- relative paths, literal arguments; no `cd <main checkout>`, no `git -C <path>`, no `git -c ...`;
- one plain git command per call: no git inside `$(...)`, loops or `&&` chains, no values computed at run time (`W=...`);
- commit with `git commit -F <file written with Write>`, not a heredoc;
- read logs with Read or Grep (or `tools\mevr-log.ps1`), not `sed -n "$(grep -n ...)"`;
- `git log main`, `git diff main...HEAD` work inside the worktree; landing goes through `python tools/land-on-main.py <old-main> <commit>`.
- Subagents can't call `update_plan` and can't write report files: return findings as the final message.

## 5. Edit with Edit

Source changes go through the Edit tool (several calls in one message), not `python - <<EOF` or `sed -i`: 9% of script edits
failed against 1% of Edit calls, and the Bash tool collapses every `\\` in a command (gotcha bash-heredoc-backslashes, bitten
13 times). Edit keeps this repository's CRLF endings and backslashes exactly. A script that must run: write it with Write into
the scratchpad and run it by path (`python -I <file>`). The hook refuses heredocs with doubled backslashes.

## 6. The hooks (tools/hooks, .claude/settings.json)

Every session, subagent and worktree of this repository runs them:
- **PreToolUse** (Bash, PowerShell): refuses, with what to do instead, the rows of `tools/hooks/rules.json` "deny":
  heredoc-backslashes, poll-task-output, long-foreground-sleep (30 s or more), msys-msbuild-switch, python-stdin-repl.
- **PostToolUseFailure**: adds the known fix when a failure matches a "hints" row (file locks, submodules, NativeCommandError,
  the console not answering, a held run lock, the parity ledger, Windows.h macros, the EA launcher, Ghidra's lock, edit-script
  asserts).
- **SessionStart**: sets up a worktree whose submodules are missing, and names these tools. **SubagentStart**: the rules of
  sections 2, 4 and 5 for every subagent.

The guard never blocks by accident (any error inside it lets the call through). **When a gotcha bites again, add a row** to
`rules.json` (a hint with the fix; a deny only for a command that is never right) and a case to `tests/HookGuardTests.py`
(ctest `mevr-hook-guard`); check a new deny row against past commands before landing it (research/93 "Replaying the guard").

## 6a. Where documentation goes

A system's design, settings, logs and console commands go into its file in `docs/systems/` (CLAUDE.md's "Systems" table maps
them), never into CLAUDE.md: every session reads CLAUDE.md, it had grown to 286 KB by 2026-11-27, and ctest `mevr-claude-md`
now fails it past its budget. CLAUDE.md takes only a rule every session needs. Findings with sources go into `research/`, a
problem that bit twice into `docs/knowledge/gotchas`, a procedure into a skill. A branch from before 2026-11-27 that edits a
system's entry in CLAUDE.md moves that edit into the matching `docs/systems` file when it lands (the text moved verbatim, so
the same sentence is there).

## 7. Briefing a lane or subagent

Write the brief so the agent needs nothing else (memory: research-logs-as-implementation-guides). Include:

```text
Goal: <one sentence, what done looks like, how it is checked>.
Where: <worktree / files / area>. Read first: <the parity ledger row, research note, skill>.
Already ruled out: <...>. Owner rules that apply: <ME2 continues ME1, ask before interaction designs, ...>.
Build: tools/build.ps1 -Check while iterating; build-trilogy and build-mono with -Test before landing.
Game: <none | ME1 via skill fake-headset-run | ME2/ME3 via skill sequel-run>; one game run at a time (run-lock -Take -Wait
in the background); hot reload inside one launch; stop when the lock is refused.
Waiting: run_in_background and the notification; no sleep-and-poll.
Return: what changed (commits), what was verified and how, what was NOT verified, the flags/defaults it touched.
```

## 8. Handing something to the owner

The owner's most frequent questions were "is it in my build?" (44), "what are you waiting on / is it stuck?" (38) and "is it
on main?" (20). Every handoff says:
- the landed commit (`main` hash) and, if he will play it, the **installed** build (`tools\mevr-status.ps1 -Has <commit>`:
  YES per game), or the command that installs it (`tools\play-latest.ps1`);
- which new features are off by default and the switch that turns them on;
- what was verified (fake headset, tests) and what still needs the headset (`notes/headset-checklist.md`);
- for a long wait, what it waits for and when it will be done.

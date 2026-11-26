---
type: Gotcha
title: The first session's Ghidra MCP server held the project for days, and every later session's failed for good
description: GhidraMCP's headless mode opens the Ghidra project when its MCP client starts and keeps it until the client exits, and a server that finds it locked at its start never tries again; with one server per Claude session, an idle session from three days before locked every other session out of Ghidra; tools/ghidra/mcp_server.py opens the project at the first call, closes it after 10 idle minutes and tries again on each call.
tags: [tooling, ghidra, mcp, sessions]
status: stable
timestamp: 2026-11-26T10:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-26T10:30:00Z }
bitten: [2026-11-26]
---

# Symptom

| date | wording |
|---|---|
| before 2026-11-26 | the owner: "a consistent problem where it's unnecessarily blocked even though the other session is inactive" |
| 2026-11-26 | every `mcp__ghidra__*` call: `[HEADLESS_FAILED] HeadlessError: Project 'LE1' in C:\Users\<user>\AppData\Local\MEVR\ghidra is locked; close it in the Ghidra GUI (or any other headless session) first`, and the same on every later call |
| 2026-11-26 | `decompile.ps1`: "The Ghidra project LE1 is open in another process" |

# Cause

Each Claude session starts its own Ghidra MCP server (`claude mcp add ghidra ... tools\ghidra\mcp.ps1`), which ran
GhidraMCP 2.0's `ghidra-mcp --headless`. That mode (`ghidra_mcp/headless.py`, `HeadlessSession.run`) opens the project
and the program as soon as the server starts and keeps them until its stdio closes, that is, until the session ends. A
Ghidra project opens in one process only. A server that starts while the project is locked records the failure
(`DeferredBackend.set_failed`) and never loads again: every tool call returns the same error for the rest of that session.

On 2026-11-26 seven sessions' servers ran; the lock (`LE1.lock`, written 2026-11-23 13:37:24) was the first one's, a
session nobody had used since, and the other six had failed at their starts.

# Check

```powershell
Get-Content "$env:LOCALAPPDATA\MEVR\ghidra\LE1.lock"     # when it was taken
Get-CimInstance Win32_Process | Where-Object { $_.CommandLine -like '*ghidra-mcp*--project*' -or $_.CommandLine -like '*tools\ghidra\mcp_server.py*' } |
    Select-Object ProcessId, ParentProcessId, CreationDate
```

The holder is the oldest server whose start is just before the lock's time; its parent chain ends in that session's
`claude.exe`. A missing `LE1.lock` means the project is free (a clean close deletes it).

# Fix in place

`tools/ghidra/mcp.ps1` runs `tools/ghidra/mcp_server.py` (GhidraMCP's own server and tools, imported) instead of
`ghidra-mcp --headless`: Ghidra's JVM starts with the session, the project opens at the first tool call, is saved and
closed after `-IdleMinutes` (10) without a call, and a call that finds it locked says so ("another Claude session's
Ghidra server or decompile.ps1 has it") and the next call tries again. Checked 2026-11-26 with two servers at once: the
first opened it, the second was refused, the first closed it 15 s after its last call (`-IdleMinutes 0.25`), the second
then opened it; one server reopened after its own close.

A server started before the fix (from an older `mcp.ps1`) still behaves the old way until its session ends. To free the
project from one now: stop only that server's process tree (its `powershell ... mcp.ps1` and the `uvx`/`uv`/`ghidra-mcp`/
`python` below it), not its session's `claude.exe`; never send it Ctrl+C (its console is the session's own). The server
saves renames only when it closes the project, so a kill loses those made since it opened it.

# Sources

- research/19 section 14 (the investigation it held up), `tools/ghidra/README.md` "One process at a time", the GhidraMCP
  2.0 wheel's `ghidra_mcp/cli.py` (`run_headless`) and `ghidra_mcp/headless.py`.

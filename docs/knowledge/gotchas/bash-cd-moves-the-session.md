---
type: Gotcha
title: A `cd` in a Bash tool call moves the whole session
description: The Bash tool's working directory persists between calls, so a `cd` inside one command leaves every later relative path, and the app's file pane, pointing somewhere else; use absolute paths, and if it happened, `cd` back to the project root once.
tags: [tooling, claude-code]
status: stable
timestamp: 2026-10-30T19:53:43Z
generated: { by: claude-code/fable-5.1, at: 2026-10-30T19:53:43Z }
bitten: [2026-10-30, 2026-10-31, 2026-11-04, 2026-11-06, 2026-12-06, 2026-12-21]
---

# Symptom

An environment note "Primary working directory: ... (was H:\ME VR Attempt)"; later commands and file tools resolve
relative paths in the wrong folder; files land in a subdirectory. 2026-11-04: a `cd` into `external/LExSDKv2/...` to grep
the SDK headers (use the Grep tool with an absolute path instead). 2026-11-06: `cd src/plugin && for f in ...; do sed ...` to
show several files' code; the next command ran from there. 2026-12-06: `cd .claude/worktrees/block-run; ./build-trilogy/Release/
mevr-tests.exe` made the run worktree the session's primary directory (the desktop app's change_directory put it back).

The reverse hurts more: **a `cd` that fails leaves the commands after it in the session's folder**. On 2026-12-21 a command was
`set -e; git clone <src> "$D"; cd "$D"; git remote set-url origin <url>; git checkout <commit>; ...`. The clone failed, so `$D`
was never made and the `cd` failed. `set -e` did not stop the command (the tool runs it where errexit is ignored), so `git
remote set-url` rewrote **this repository's `origin`** to the other project's URL. The fix was `git remote set-url origin
git@github.com:dnehring/MEVR.git`, the URL older transcripts showed in `git remote -v`.

# Cause

The tool keeps one shell working directory for the session. `cd "<dir>" && ...` moves it for good, not for the one
command. A `cd` to the project root is harmless; a `cd` into a subfolder (to write several files there) is not.

# Fix in place

Use absolute paths in every Bash call (the rule is the first bullet of CLAUDE.md's Gotchas). If it happened, one
`cd "H:/ME VR Attempt"` puts it back. For several files in one folder, write them with absolute paths or the file
tool rather than `cd`-ing into the folder. For git in another repository use `git -C "<dir>"`, never `cd`. Chain with `&&`
every step that a later one needs (a clone before anything inside it); never rely on `set -e` in a Bash tool call.

# Citations

[1] [CLAUDE.md, Gotchas](../../../CLAUDE.md): "Don't `cd` in Bash tool calls; it moves the session's working directory."

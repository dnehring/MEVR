---
type: Gotcha
title: A shell's PATH past 8191 characters makes cmd.exe find nothing, so tools/build.ps1 fails in a second with exit 9009
description: cmd.exe stops searching a PATH longer than 8191 characters, and a session's shell PATH grew to about 9,000 with folders that no longer exist; tools/build.ps1 runs cmake through a .cmd file, so every build failed at once with "'cmake' is not recognized" and exit 9009 though PowerShell itself found cmake; build.ps1 now keeps only the folders that exist when PATH is past 8000.
tags: [build, tooling, windows, sessions]
status: stable
timestamp: 2026-12-09T21:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-09T21:30:00Z }
bitten: [2026-12-09]
---

# Symptom

| date | where | what was seen |
|---|---|---|
| 2026-12-09 evening | a performance session's build of build-trilogy and build-mono (research/128) | `RESULT fail tree=build-trilogy targets=ALL+tests exit=9009 seconds=1 ... stage=build built=0`, the log one line: `'cmake' is not recognized as an internal or external command, operable program or batch file.` Twice: once from the PowerShell tool with only WindowsApps entries dropped from PATH (an earlier fix in that session), once through Git Bash's `powershell -File`. |

PowerShell's own `Get-Command cmake` finds `C:\Program Files\CMake\bin\cmake.exe` at the same moment, and so does Git Bash's
`which cmake`; only cmd.exe fails, and it fails for every command it would look up (`cmd /c "where cmake"`: `'where' is not
recognized`).

# Cause

cmd.exe does not search a PATH longer than 8191 characters (its command-line and variable limit). The shell's PATH was
8,984 characters in 110 entries, most of them folders that no longer exist; removing duplicates alone left it at 8,984. With the
folders that exist, once each, it was 45 entries and 1,777 characters, and cmd found cmake at once. Where the dead entries come
from (each nested shell prepending its own, a tool's install folders gone since) was not traced [verify].

`tools/build.ps1` runs each cmake and ctest command through a generated `.cmd` file (PowerShell 5.1 mangles quotes inside a
native argument), so it inherits cmd.exe's limit while the PowerShell around it does not.

# Check

```powershell
$env:PATH.Length                 # past 8191: cmd.exe will find nothing
cmd /d /c "where cmake"          # 'where' is not recognized: this gotcha
```

# Fix in place

`tools/build.ps1` (2026-12-09): when `$env:PATH` is past 8000 characters it keeps the folders that exist, once each, for its own
run, before any `.cmd` step. By hand, in any other script that goes through cmd.exe:

```powershell
$env:PATH = ($env:PATH -split ';' | Where-Object { $_ -and [IO.Directory]::Exists([Environment]::ExpandEnvironmentVariables($_)) } | Select-Object -Unique) -join ';'
```

Not `Test-Path`: it throws "Access is denied" on a folder it may not read (`C:\Program Files\WindowsApps`) even with
`-ErrorAction SilentlyContinue` when `$ErrorActionPreference` is `Stop`, as in build.ps1.

# Citations

- tools/build.ps1 (the trim, after `function Seconds`), research/128 section 9 (the build it stopped).

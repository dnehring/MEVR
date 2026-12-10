---
type: Gotcha
title: A shell's PATH past 8191 characters makes cmd.exe find nothing, so tools/build.ps1 fails in a second with exit 9009
description: cmd.exe stops searching a PATH longer than 8191 characters, and the saved user PATH grew to 7,392 characters with about 58 dotnet-home/.dotnet/tools entries that the .NET SDK adds on its first run in each fresh DOTNET_CLI_HOME (another project gives every run its own); tools/build.ps1 runs cmake through a .cmd file, so every build failed at once with "'cmake' is not recognized" and exit 9009 though PowerShell itself found cmake; build.ps1 now keeps only the folders that exist when PATH is past 8000.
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
8,984 characters in 110 entries; with the folders that exist, once each, it was 45 entries and 1,777 characters, and cmd found
cmake at once.

The length is in Windows' saved user PATH (`HKCU\Environment\Path`), which every new process inherits: 69 entries, 7,392
characters, beside the machine's 1,605. About 58 of them are `<somewhere>\dotnet-home\.dotnet\tools`, one per run of another
project on this machine that runs `dotnet` with a fresh `DOTNET_CLI_HOME` each time (its validation tests, its tool builds and
its asset exporter). The .NET SDK's first run in a new CLI home adds that home's global-tools folder to the user's PATH for
good and leaves a `<sdk version>.toolpath.sentinel` beside it (found in those homes; the SDK 10.0.300 `dotnet.dll` carries the
names). `DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1`, which that project sets, does not stop it; `DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=false`
does. The `tools` folders were never made (no global tool was installed), so the entries point nowhere. Nothing in this
repository sets `DOTNET_CLI_HOME`; `tools/conversation-scan` builds with the user's own CLI home.

`tools/build.ps1` runs each cmake and ctest command through a generated `.cmd` file (PowerShell 5.1 mangles quotes inside a
native argument), so it inherits cmd.exe's limit while the PowerShell around it does not.

# Check

```powershell
$env:PATH.Length                 # past 8191: cmd.exe will find nothing
cmd /d /c "where cmake"          # 'where' is not recognized: this gotcha
([Environment]::GetEnvironmentVariable('Path','User') -split ';' | Where-Object { $_ -match 'dotnet-home' }).Count   # the saved entries that grow it
```

Any process that runs `dotnet` with its own `DOTNET_CLI_HOME` should also set `DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=false`.

# Fix in place

`tools/build.ps1` (2026-12-09): when `$env:PATH` is past 8000 characters it keeps the folders that exist, once each, for its own
run, before any `.cmd` step. By hand, in any other script that goes through cmd.exe:

```powershell
$env:PATH = ($env:PATH -split ';' | Where-Object { $_ -and [IO.Directory]::Exists([Environment]::ExpandEnvironmentVariables($_)) } | Select-Object -Unique) -join ';'
```

Not `Test-Path`: it throws "Access is denied" on a folder it may not read (`C:\Program Files\WindowsApps`) even with
`-ErrorAction SilentlyContinue` when `$ErrorActionPreference` is `Stop`, as in build.ps1.

The saved user PATH (the owner's yes, 2026-12-09): its 54 `.dotnet\tools` entries whose folder did not exist were removed, the
user's own `%USERPROFILE%\.dotnet\tools` kept, every other entry kept in order and the value's kind (REG_EXPAND_SZ) kept: 69
entries and 7,392 characters to 15 and 566; a new program's PATH 8,998 to 2,172 characters, and cmd finds cmake, git, python
and node on it. The backup (a `.reg` export of `HKCU\Environment`, the raw value, the removed list) is in
`%LOCALAPPDATA%\MEVR\path-backup`; `reg import <file>.reg` puts it back. Programs already running keep the PATH they started
with (the Claude app and its shells until restarted; build.ps1's trim covers them). The other project is being changed to set
`DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=false` (the owner, the same day); if the count of `dotnet-home` entries grows again, it was not.

# Citations

- tools/build.ps1 (the trim, after `function Seconds`), research/128 section 9 (the build it stopped).

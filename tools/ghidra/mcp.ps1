# SPDX-License-Identifier: MIT

<#
.SYNOPSIS
    Serves the local Ghidra project to an MCP client (GhidraMCP 2.0, headless, stdio).

.DESCRIPTION
    Opens the program that tools/ghidra/setup.ps1 imported and seed.ps1 named
    (%LOCALAPPDATA%\MEVR\ghidra, project LE1, program /MassEffect1.exe) with --no-analyze, through
    GhidraMCP's PyGhidra headless mode, run by tools/ghidra/mcp_server.py: Ghidra starts and the
    project opens at the first tool call, not when the session starts, and the project is saved and
    closed after -IdleMinutes without a call (10), so sessions share it (2026-11-26: the first
    session's server held it for days and every later one failed for good). Changes made through MCP
    tools (renames, comments) are saved when the project closes.

    A Ghidra project can be open in one process only: while a session's server has it open (from its
    first call until its idle minutes pass), decompile.ps1, seed.ps1, setup.ps1 and other sessions'
    servers find it locked; a server's call that finds it locked says so and its next call tries again.

    Stdout is the MCP stream, so this script writes nothing there itself. Register it with:
      claude mcp add ghidra -s local -- powershell -NoProfile -ExecutionPolicy Bypass -File "<repo>\tools\ghidra\mcp.ps1"

    Needs uv (uvx) with the GhidraMCP wheel's dependencies (PyGhidra, JPype, mcp) in its cache, and
    the GhidraMCP extension installed in Ghidra. LOCAL research tooling only, not shipped.
#>
param(
    [ValidateSet('LE1', 'LE2', 'LE3')][string]$Game = 'LE1',
    # The GhidraMCP Python server wheel (LaurieWired's 2.0 release).
    [string]$Wheel = $(if ($env:MEVR_GHIDRA_MCP_WHEEL) { $env:MEVR_GHIDRA_MCP_WHEEL } else { 'F:\downloads\ghidramcp-2.0\x\GhidraMCP-release-2-0\ghidra_mcp-2.0.0-py3-none-any.whl' }),
    [string]$Transport = 'stdio',
    [double]$IdleMinutes = 10,   # close the project after this long without a call (0: never)
    [switch]$Offline   # resolve the wheel's dependencies from uv's cache only
)
$ErrorActionPreference = 'Stop'
function Fail([string]$Message) { [Console]::Error.WriteLine("mcp.ps1: $Message"); exit 1 }

try {
    . "$PSScriptRoot\common.ps1"
    Assert-Ghidra
    $g = Get-GhidraGame $Game
    if (-not (Test-Path $g.Marker)) { Fail "No imported project for $Game; run tools\ghidra\setup.ps1 first." }
    $ts = Get-PeTimestamp $g.GameExe
    $binary = Join-Path $GhidraRoot "bin\$Game-$ts\$($g.ProgramName)"
    if (-not (Test-Path $binary)) { Fail "Spliced exe not found: $binary (run tools\ghidra\setup.ps1)" }
    if (-not (Test-Path $Wheel)) { Fail "GhidraMCP wheel not found: $Wheel (set MEVR_GHIDRA_MCP_WHEEL)" }
    $uv = (Get-Command uv -ErrorAction SilentlyContinue).Source
    if (-not $uv) { Fail 'uv not found on PATH' }
} catch {
    Fail $_.Exception.Message
}

$wheelUrl = 'file:///' + ((Resolve-Path $Wheel).Path -replace '\\', '/')
$arguments = @('run', '--no-project')
if ($Offline) { $arguments += '--offline' }
$arguments += @('--python', '3.12', '--with', "ghidra-mcp[headless] @ $wheelUrl", 'python', (Join-Path $PSScriptRoot 'mcp_server.py'),
    '--idle-minutes', $IdleMinutes.ToString([Globalization.CultureInfo]::InvariantCulture), '--headless', '--binary', $binary, '--project', $GhidraRoot, '--project-name', $g.Project,
    '--no-analyze', '--ghidra-install-dir', $GhidraInstall, '--transport', $Transport, '--ready-timeout', '300')
$argLine = ($arguments | ForEach-Object { if ($_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ } }) -join ' '
[Console]::Error.WriteLine("mcp.ps1: serving $binary from project $($g.Project) in $GhidraRoot (opened at the first call, closed after $IdleMinutes idle minutes)")
# Start-Process without redirection hands this process's stdin/stdout to uv unchanged.
$p = Start-Process -FilePath $uv -ArgumentList $argLine -NoNewWindow -Wait -PassThru
exit $p.ExitCode

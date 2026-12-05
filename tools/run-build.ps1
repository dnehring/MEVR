# SPDX-License-Identifier: MIT
# Keeps a run worktree's build on main's tip, so a sweep's games play every fix landed during the night instead of the commit
# the worktree was pinned to (research/119 section 3.1: the spawn's fixes landed while a stretch played the old build).
#
#   powershell -NoProfile -File tools\run-build.ps1 -BuildDir <worktree>\build-trilogy -Game LE2 -When stretch
#   powershell -NoProfile -File tools\run-build.ps1 -BuildDir <worktree>\build-trilogy -Game LE2 -When between
#
# -When stretch  before a stretch's prep (the game closed): the worktree moves to -Ref and the game's host and mod are built;
#                prep.ps1 then deploys that host.
# -When between  between two scenes (the game running from this tree): the worktree moves only when no host file changed
#                (src/plugin, src/halcyon, src/loader, CMake: build.ps1 -Check's host rule) and only the mod is built, which the
#                running game hot-reloads; a host change waits for the next stretch.
# The worktree must be a run worktree: refused with uncommitted changes. A failed build puts the worktree back on the commit
# that was built, so the run goes on with the last good build. <BuildDir>\mevr-run-build-<Game>.json says what is built, one
# a game (a tree builds each game's targets apart; no file is unknown: built before a stretch, never between scenes):
# {commit, host, when}; scene-reach.ps1 writes its commit into every result as `build`.
# One line: BUILD current|built|deferred|failed|refused commit=<built> [host=<host>] [why]. Exit 0 always but refused (2).
param(
    [Parameter(Mandatory = $true)][string]$BuildDir,
    [Parameter(Mandatory = $true)][ValidateSet('LE2', 'LE3')][string]$Game,
    [ValidateSet('stretch', 'between')][string]$When = 'stretch',
    [string]$Ref = 'main'
)

# Continue: git's progress on stderr is an error record under Stop in PowerShell 5.1 (CLAUDE.md); exit codes are checked.
$ErrorActionPreference = 'Continue'
$worktree = (& git -C (Split-Path $BuildDir -Parent) rev-parse --show-toplevel 2>$null)
if ($LASTEXITCODE -ne 0 -or -not $worktree) { Write-Output "BUILD refused commit=? (no git worktree above $BuildDir)"; exit 2 }
$worktree = $worktree -replace '/', '\'
$main = (& git -C $PSScriptRoot rev-parse --show-toplevel) -replace '/', '\'
if ($worktree -ieq $main) { Write-Output "BUILD refused commit=? (the main checkout: other sessions edit it; use a run worktree)"; exit 2 }
$stampFile = Join-Path $BuildDir "mevr-run-build-$Game.json"
$stamp = if (Test-Path $stampFile) { Get-Content -Raw $stampFile | ConvertFrom-Json } else { $null }
$head = (& git -C $worktree rev-parse HEAD).Trim()
$known = [bool]$stamp
if (-not $known) {
    # Unknown (no stamp for this game yet): its targets may be from any commit, so a stretch builds them and a scene waits
    # (ME3 was called current on 2026-12-05 because ME2 had just been built in the same tree).
    if ($When -eq 'between') { Write-Output "BUILD deferred commit=? host=? (no stamp for $Game in ${BuildDir}: the next stretch builds it)"; exit 0 }
    $stamp = [pscustomobject]@{ commit = $head; host = $head; when = $null }
}
$target = (& git -C $worktree rev-parse $Ref).Trim()
function Short([string]$h) { $h.Substring(0, 8) }
function Say([string]$state, [string]$why = '') {
    Write-Output ("BUILD $state commit=$(Short $stamp.commit) host=$(Short $stamp.host)" + $(if ($why) { " ($why)" } else { '' }))
}
function Save-Stamp([string]$commit, [string]$hostCommit) {
    $script:stamp = [pscustomobject]@{ commit = $commit; host = $hostCommit; when = (Get-Date -Format 's') }
    [IO.File]::WriteAllText($stampFile, ($stamp | ConvertTo-Json -Compress), [Text.UTF8Encoding]::new($false))
}

if ($known -and $target -eq $stamp.commit -and $head -eq $target) { Say 'current'; exit 0 }
$dirty = & git -C $worktree status --porcelain --untracked-files=no
if ($dirty) { Say 'refused' "uncommitted changes in $worktree"; exit 2 }

# The files the move brings, against what the host was built from.
$changed = @(& git -C $worktree diff --name-only $stamp.host $target)
$hostFiles = @($changed | Where-Object { $_ -match '^(src/(plugin|halcyon|loader)/|CMakeLists\.txt$|cmake/)' })
if ($When -eq 'between' -and $hostFiles.Count -gt 0) {
    Say 'deferred' "$($hostFiles.Count) host file(s) changed since $(Short $stamp.host), e.g. $($hostFiles[0]): the next stretch builds them"
    exit 0
}

$was = $head
& git -C $worktree checkout -q --detach $target 2>&1 | Out-Null
if ($LASTEXITCODE -ne 0) { Say 'failed' "checkout of $(Short $target) failed"; exit 0 }
$targets = if ($When -eq 'stretch') { @("MEVR-$Game", "MEVR-$Game-mod") } else { @("MEVR-$Game-mod") }
# In-process (an array through powershell -File arrives as one string); its exit ends only that script.
$result = & (Join-Path $worktree 'tools\build.ps1') -Tree $BuildDir -Target $targets 2>&1 | Select-Object -Last 1
if ("$result" -notmatch '^RESULT ok') {
    & git -C $worktree checkout -q --detach $was 2>&1 | Out-Null
    Say 'failed' "$(Short $target) did not build ($result); kept the last good build"
    exit 0
}
if ($When -eq 'stretch') { Save-Stamp $target $target } else { Save-Stamp $target $stamp.host }
if ($When -eq 'between') { Start-Sleep -Seconds 3 }   # the host reloads the mod within about a second of the new DLL
Say 'built' "$($changed.Count) file(s) since the host's build"
exit 0

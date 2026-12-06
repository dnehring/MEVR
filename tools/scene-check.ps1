# SPDX-License-Identifier: MIT
# The routine first-person scene check after a change (research/114 section 9, 2026-12-03: the owner, "far too slow"): runs only
# what the change calls for, game by game (tools/scene-select.py: the judge changed, its baseline's run judged again with no game; a
# runner changed, the set's first scene; the set or the scene code changed, the whole set; other mod code, a smoke on every game),
# each game in a stretch of its own under the run lock, unattended. The sets' runs use the fast defaults: lines move on after 5 s
# and a scene is played a second time only when its first play calls for it.
#
#   tools\scene-check.ps1                       what changed since each game's baseline was last committed
#   tools\scene-check.ps1 -Since <commit>       since that commit, for every game
#   tools\scene-check.ps1 -Games LE2 -Full      ME2's whole set whatever changed
#   tools\scene-check.ps1 -Plan                 what it would run, no game
#   tools\scene-check.ps1 -WriteBaseline [-Games LE2]   each game's whole set played (every play) and its baseline written: after
#                                               a change judged good, or a new pace; commit the baselines after (scene-select
#                                               counts changes from each baseline's last commit)
#
# The rules it keeps: one game run at a time across sessions (run-lock.ps1 -Take -Wait before each game: it waits for another
# session's run to end), the cap (the sets' runners check the room before each scene and push the deadline after it), the stretch
# restored whatever happened (ME1's fake-headset session, ME2's and ME3's finish.ps1). -NoDeploy: ME1 plays the installed build.
# Exit code: the highest of the runs' (1 a regression or an unmeasured scene), 2 when a game's lock was not taken.
# An unknown switch is refused (CmdletBinding): without it `-Help` fell silently into $args and the default ran every game's check
# (2026-12-06, gotchas/unknown-switch-runs-the-default).
[CmdletBinding()]
param(
    [string[]]$Games = @('LE1', 'LE2', 'LE3'),
    [string]$Since = '',
    [switch]$Full,
    [switch]$Plan,
    [string]$Holder = 'scene-check',
    [switch]$NoDeploy,
    [string]$BuildDir = '',
    [switch]$WriteBaseline
)
$ErrorActionPreference = 'Continue'   # a native command's stderr under Stop ends the run (sequel-conversation-audit.ps1's note)
$tools = $PSScriptRoot
$runner = Join-Path $tools 'le2-halcyon-run'
$Games = @($Games | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim().ToUpperInvariant() } | Where-Object { $_ })

function Say([string]$text) { Write-Host ("[{0}] {1}" -f (Get-Date -Format 'HH:mm:ss'), $text) }
if ($WriteBaseline) { $Full = [switch]$true }

$a = @('--games', ($Games -join ','), '--json')
if ($Since) { $a += @('--since', $Since) }
if ($Full) { $a += '--full' }
$text = (& python -I (Join-Path $tools 'scene-select.py') @a) -join "`n"
if ($LASTEXITCODE -ne 0) { Say 'scene-select.py failed'; exit 2 }
$picks = $text | ConvertFrom-Json
& python -I (Join-Path $tools 'scene-select.py') @($a | Where-Object { $_ -ne '--json' }) | ForEach-Object { Write-Host $_ }
if ($Plan) { exit 0 }

$code = 0
foreach ($g in @('LE1', 'LE2', 'LE3' | Where-Object { $Games -contains $_ })) {
    $pick = $picks.$g
    if (-not $pick -or $pick.what -eq 'none') { Say "${g}: nothing to check"; continue }
    $audit = if ($g -eq 'LE1') { Join-Path $tools 'conversation-audit.ps1' } else { Join-Path $tools 'sequel-conversation-audit.ps1' }
    $gameArgs = if ($g -eq 'LE1') { @{} } else { @{ Game = $g } }
    if ($pick.judge) {
        Say "${g}: the judge changed: the baseline's run ($($pick.judge.since) to $($pick.judge.until)) judged again"
        & $audit @gameArgs -Judge $pick.judge.since -JudgeUntil $pick.judge.until 2>&1 | ForEach-Object { Write-Host $_ }
        $code = [math]::Max($code, $LASTEXITCODE)
    }
    if ($pick.what -notmatch 'smoke|full') { continue }
    $run = @{ Holder = $Holder } + $gameArgs
    if ($pick.only) { $run.Only = @([string]$pick.only) }
    if ($WriteBaseline) { $run.WriteBaseline = $true }
    if ($g -eq 'LE1') {
        $run.IgnoreSlot = $true
        if ($NoDeploy) { $run.NoDeploy = $true }
    } elseif ($BuildDir) {
        $run.BuildDir = $BuildDir
    }
    Say ("{0}: {1}{2}" -f $g, $(if ($pick.what -match 'full') { 'the whole set' } else { 'a smoke' }), $(if ($pick.only) { " ($($pick.only))" } else { '' }))
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'run-lock.ps1') -Take -Wait -Holder $Holder -Note "scene check ($g)" 2>&1 |
        ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { Say "${g}: the run lock was not taken: not checked"; $code = [math]::Max($code, 2); continue }
    $began = Get-Date
    try {
        & $audit @run 2>&1 | ForEach-Object { Write-Host $_ }
        $code = [math]::Max($code, $LASTEXITCODE)
        Say ("{0}: ran {1:0.0} min (exit {2})" -f $g, ((Get-Date) - $began).TotalMinutes, $LASTEXITCODE)
    } finally {
        # ME2's and ME3's finish.ps1 released it already ("already free"); ME1's fake-headset session never does. A lock someone
        # else took since is refused, not released.
        $said = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'run-lock.ps1') -Release -Holder $Holder 2>&1
        Write-Host ("lock: " + (($said | Out-String).Trim() -split "`r?`n" | Select-Object -First 1))
    }
}
Say "done (exit $code)"
exit $code

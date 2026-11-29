# SPDX-License-Identifier: MIT
# Every rule of tools/scene_audit.py against its canary, per game (docs/scene-confidence-plan.md step 2, lane RULES1; research/98
# section 10): plays the game's broken runs that tools/scene-audit-canaries.json names (each a scene of the game's regression set with
# a test switch), then prints the table rule -> canary -> fired, and fails if any rule with a canary stayed quiet.
#
#   tools\scene-audit-canaries.ps1 -Check                                   the table against the rules, sets and baselines (no game)
#   tools\scene-audit-canaries.ps1 -Game LE2|LE3 -Holder <you> [-NoPrep] [-Rule walk-off-ledge,...] [-Plan]
#   tools\scene-audit-canaries.ps1 -Game LE1 [-Rule ...] [-Plan]            ME1's through tools/conversation-audit.ps1 -Canaries
#   tools\scene-audit-canaries.ps1 -Game LE2 -Report <results.jsonl>        the table from a run already played
#
# The sequels play through tools/sequel-conversation-audit.ps1 -Canaries (take the run lock first: tools\le2-halcyon-run\run-lock.ps1
# -Take -Wait -Holder <you>; -NoPrep plays in a stretch already open, else it opens and closes one). ME1 plays through
# tools/conversation-audit.ps1 -Canaries (fake-headset-session: each broken run in a game of its own, about 4 minutes each).
# Results: %LOCALAPPDATA%\MEVR\canaries\<game>-<stamp>.jsonl (one line per broken run). Exit 1 when a rule stayed quiet.
param(
    [ValidateSet('LE1', 'LE2', 'LE3')][string]$Game = 'LE2',
    [string]$Holder = '',
    [switch]$NoPrep,
    [string[]]$Rule = @(),
    [switch]$Plan,
    [switch]$Check,
    [string]$Report = ''
)
$ErrorActionPreference = 'Continue'
$tools = $PSScriptRoot
$py = Join-Path $tools 'scene_canaries.py'
$Rule = @($Rule | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })

if ($Check) {
    & python -I $py check
    exit $LASTEXITCODE
}
if ($Report) {
    & python -I $py report --game $Game --results $Report
    exit $LASTEXITCODE
}

# The canaries the table names for this game (only those proving -Rule's rules, when given).
$names = @()
foreach ($line in @(& python -I $py plan --game $Game)) {
    if ($line -notmatch '^([^:]+): (.*)$') { continue }
    $proves = @($Matches[2] -split ', ')
    if ($Rule.Count -gt 0 -and -not ($proves | Where-Object { $Rule -contains $_ })) { continue }
    $names += $Matches[1]
    Write-Host ("canary {0}: proves {1}" -f $Matches[1], ($proves -join ', '))
}
if ($names.Count -eq 0) { Write-Host "no canary for $Game$(if ($Rule.Count) { ' and ' + ($Rule -join ', ') })"; exit 1 }
# With -Rule only the canaries asked for are judged (the others were not run: not quiet).
$only = if ($Rule.Count -gt 0) { @('--only', ($names -join ',')) } else { @() }

$folder = Join-Path $env:LOCALAPPDATA 'MEVR\canaries'
New-Item -ItemType Directory -Force -Path $folder | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$results = Join-Path $folder ("{0}-{1}.jsonl" -f $Game, $stamp)
if ($Game -eq 'LE1') {
    $log = Join-Path $folder ("{0}-{1}.log" -f $Game, $stamp)
    $run = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $tools 'conversation-audit.ps1'), '-Canaries', '-IgnoreSlot',
        '-Canary', ($names -join ','))
    if ($Plan) { $run += '-Plan' }
    & powershell @run 2>&1 | Tee-Object -FilePath $log | ForEach-Object { Write-Host $_ }
    if ($Plan) { exit 0 }
    & python -I $py report --game $Game --log $log @only
    exit $LASTEXITCODE
}
$run = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $tools 'sequel-conversation-audit.ps1'), '-Game', $Game,
    '-Canaries', '-Canary', ($names -join ','), '-Results', $results)
if ($Holder) { $run += @('-Holder', $Holder) }
if ($NoPrep) { $run += '-NoPrep' }
if ($Plan) { $run += '-Plan' }
& powershell @run 2>&1 | ForEach-Object { Write-Host $_ }
if ($Plan) { exit 0 }
Write-Host "results: $results"
& python -I $py report --game $Game --results $results @only
exit $LASTEXITCODE

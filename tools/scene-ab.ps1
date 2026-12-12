# SPDX-License-Identifier: MIT
# An A/B of a first-person scene setting on ME2 or ME3 in one lock stretch: each play of a plan is one scene started by
# tools/scene-reach.ps1 with its arm's console lines sent first (-Setup), its results tagged `run: ab-<plan>-<scene>-<arm>` so
# tools/scene-sweep.py report and the judge (tools/scene_audit.py, conversation-stance.py --since) read the arms apart. The plan is
# a JSON file: {"about": "...", "plays": [{"scene": "<conversation key>", "arm": "A", "setup": ["mevr convo ...", ...]}, ...]}.
# The plans kept in tools/scene-ab-plans/ (talkwalk.json: the owner's squadmates walking while talking, 2026-12-06, still to run).
#
#   tools\scene-ab.ps1 -Plan tools\scene-ab-plans\talkwalk.json [-Game LE2] [-BuildDir build-trilogy] [-Seconds 60]
#
# Takes the run lock through prep (a game running with no lock is someone else's: it stops), extends it 10 min after each play
# that answered, and always finishes (restore) in the finally. Open a session-ledger problem first (the sweep's rule).
param(
    [Parameter(Mandatory = $true)][string]$Plan,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [string]$BuildDir = '',
    [string]$Holder = 'scene-ab',
    [int]$Seconds = 60
)
$ErrorActionPreference = 'Continue'
$top = Split-Path -Parent $PSScriptRoot
Set-Location $top
$run = Join-Path $top 'tools\le2-halcyon-run'
if (-not $BuildDir) { $BuildDir = Join-Path $top 'build-trilogy' }
function Say([string]$t) { Write-Host ("[{0}] {1}" -f (Get-Date -Format 'HH:mm:ss'), $t) }
$spec = Get-Content -Raw -LiteralPath $Plan | ConvertFrom-Json
$name = [IO.Path]::GetFileNameWithoutExtension($Plan)
$gameArgs = @{}
if ($Game -eq 'LE3') { $gameArgs = @{ Game = 'LE3'; RendererPreview = $true } }
$process = if ($Game -eq 'LE3') { 'MassEffect3' } else { 'MassEffect2' }
try {
    Say "prep ($($spec.plays.Count) plays of $name on $Game)"
    & "$run\prep.ps1" -Holder $Holder -Tag "ab-$name" -BuildDir $BuildDir @gameArgs 2>&1 | Select-Object -Last 3
    if ($LASTEXITCODE -ne 0) { throw 'prep failed (the lock refused, or a game runs): nothing played' }
    Say 'launch'
    & "$run\launch.ps1" -Holder $Holder @gameArgs 2>&1 | Select-Object -Last 3
    if (-not (Get-Process $process -ErrorAction SilentlyContinue)) { throw "$process did not start" }
    foreach ($p in $spec.plays) {
        $setup = @($p.setup)
        Say "play $($p.scene) $($p.arm): $($setup -join '; ')"
        & "$top\tools\scene-reach.ps1" -Holder $Holder -Game $Game -Scene $p.scene -NoPrep -Seconds $Seconds `
            -RunId "ab-$name-$($p.scene)-$($p.arm)" -Setup $setup 2>&1 | Select-Object -Last 6
        & "$run\run-lock.ps1" -Extend -Holder $Holder -Minutes 10 2>&1 | Select-Object -Last 1
        if (-not (Get-Process $process -ErrorAction SilentlyContinue)) { Say 'the game is gone: stop'; break }
    }
} catch {
    Say "stopped: $($_.Exception.Message)"
} finally {
    Say 'finish'
    & "$run\finish.ps1" -Holder $Holder @gameArgs 2>&1 | Select-Object -Last 4
    Say 'done:'
}

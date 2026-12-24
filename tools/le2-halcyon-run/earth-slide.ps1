# SPDX-License-Identifier: MIT
# ME3's fall on Earth in first person, by script (the owner's reports of 2026-12-20 and -22: the slide left the view 31 m over
# Shepard and the scene waited for a player with no way down). In an open stretch: loads the start of our own past the vault before
# the collapsing balcony (BioP_ProEar 1310, tools/mission-saves.py), walks into its trigger, and plays the fall and what follows as a
# player does, the stick toward the floor marker. Passes when the view goes with Shepard, nothing keeps waiting, and the player is
# on foot with him at the bottom, able to walk.
#
#   tools\le2-halcyon-run\earth-slide.ps1 -Holder <you> [-Rule on|off] [-Tag a] [-Seconds 120] [-NoPictures] [-Way "x,y x,y"]
#
# The save is written once on a machine (game data, never committed):
#   python tools/mission-saves.py write BioP_ProEar --base <save.pcsav> --package BioD_ProEar_310BigFall --place=-27390,18130,12540,-60
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('on', 'off')][string]$Rule = 'on',   # worldReachJoins, for this run
    [string]$Tag = 'a',
    [int]$Seconds = 120,      # from the trigger to on foot at the bottom
    [int]$Number = 1310,
    [switch]$NoPictures,
    [string]$Way = '-27000,17450'   # 'x,y x,y ...' from the save's place into the collapse's trigger (BioTriggerVolume_0)
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
. (Join-Path $W 'tools\common.ps1')
. (Join-Path $W 'tools\steer-common.ps1')
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
$out = Join-Path $open.session ("earth-slide-$Tag-" + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$log = Join-Path (Split-Path (Get-Process MassEffect3 | Select-Object -First 1).Path) 'Logs\LE3MEVR.log'
if (-not (Test-Path -LiteralPath $log)) { $log = Join-Path $env:LOCALAPPDATA 'MEVR\LE3MEVR.log' }
function LogLines {
    $s = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite'); $r = New-Object IO.StreamReader($s)
    try { @($r.ReadToEnd() -split "`r?`n") } finally { $r.Dispose() }
}
function Picture([string]$name) {
    if ($NoPictures) { return }
    try { Steer-Snapshot "slide-$Tag-$name" | Out-Null } catch { Steer-Note "no picture ($name)" }
}

& (Join-Path $PSScriptRoot 'mission-saves.ps1') -Holder $Holder -Map BioP_ProEar -Only $Number -NoSnapshot | ForEach-Object { Write-Host $_ }
Steer-Init -Out $out -Hands chest
Steer-Note ('world: ' + (Steer-Ask 'mevr convo world on').Trim())
Steer-Note ('rule: ' + (Steer-Ask "mevr convo reachjoins $Rule").Trim())
$from = (LogLines).Count
Steer-Hold
Start-Sleep -Seconds 4      # a held scene must begin from a view that was on foot (3 s)
Picture 'edge'
try {
    foreach ($p in ($Way -split '\s+')) {
        $xy = $p -split ','
        # A step at a time: the fall can start on any of them, and is watched from its start.
        for ($i = 0; $i -lt 30; $i++) {
            $r = Walk-To -X ([double]$xy[0]) -Y ([double]$xy[1]) -Within 120 -MaxSteps 1 -Label 'the way to the balcony that collapses'
            if ($r.arrived -or $r.at.z -lt 10500) { break }
        }
        if ($r.at.z -lt 10500) { break }
    }
} catch { Steer-Note "the walk ended: $($_.Exception.Message)" }
$t0 = Get-Date
$shown = $from
$held = $false; $bottom = $null; $shots = @{}
while (((Get-Date) - $t0).TotalSeconds -lt $Seconds) {
    Start-Sleep -Milliseconds 700
    $all = LogLines
    foreach ($line in @($all | Select-Object -Skip $shown | Where-Object { $_ -match 'conversation world: moment \d+: (?!eyes)|a cutscene begins|3D cinema screen appeared|convo: marker: moment' })) { Steer-Note ($line -replace '^\[([^\]]+)\] \[\w+\] ', '$1 ') }
    $shown = $all.Count
    $new = @($all | Select-Object -Skip $from)
    if (-not $held -and ($new -match 'held in first person')) { $held = $true }
    if (($new -match 'goes with him under a dip') -and -not $shots.join) { $shots.join = Get-Date; Start-Sleep -Milliseconds 600; Picture 'joined' }
    if ($shots.join -and -not $shots.later -and ((Get-Date) - $shots.join).TotalSeconds -gt 6) { $shots.later = $true; Picture 'later' }
    $state = Steer-Ask 'mevr state'
    $mode = if ($state -match 'game mode (-?\d+)') { [int]$Matches[1] } else { -1 }
    $at = Steer-Where
    if ($held -and $mode -eq 8) { Steer-Ask 'mevr convo walk mark 3' | Out-Null }
    if ($at -and $at.z -lt 10500 -and $mode -eq 0) { $bottom = $at; break }
}
$seconds = [Math]::Round(((Get-Date) - $t0).TotalSeconds, 1)
Steer-Ask 'mevr convo walk off' | Out-Null
$walk = $null
if ($bottom) {
    Start-Sleep -Seconds 1
    Picture 'bottom'
    $before = Steer-Where
    Steer-Push 0 1.0 | Out-Null
    $after = Steer-Where
    $walk = [Math]::Round([Math]::Sqrt([Math]::Pow($after.x - $before.x, 2) + [Math]::Pow($after.y - $before.y, 2)) / 100, 2)
}
$new = @(LogLines | Select-Object -Skip $from)
$new | Set-Content -LiteralPath (Join-Path $out 'log.txt') -Encoding utf8
$waited = 0.0
foreach ($line in $new) { if ($line -match 'walk along: \d+ pauses? of ([\d.]+) s') { $waited += [double]::Parse($Matches[1], [Globalization.CultureInfo]::InvariantCulture) } }
$result = [ordered]@{ rule = $Rule; heldInFirstPerson = $held; joins = @($new -match 'goes with him under a dip').Count
    waitedS = $waited; onFootBelowAfterS = $(if ($bottom) { $seconds } else { $null }); walkedM = $walk; folder = $out }
$result | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $out 'result.json') -Encoding utf8
$ok = $held -and $null -ne $bottom -and $walk -gt 0.5
Write-Output ("earth-slide {0}: rule {1}, held {2}, joined {3} times, waited {4} s, on foot below after {5} s, then walked {6} m; {7}" -f
    $(if ($ok) { 'ok' } else { 'FAILED' }), $Rule, $held, $result.joins, $waited, $result.onFootBelowAfterS, $walk, $out)
if (-not $ok) { exit 1 }

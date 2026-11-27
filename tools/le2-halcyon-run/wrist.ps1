# SPDX-License-Identifier: MIT
# Lane WRIST1's check of the forearm's twist (research/14 "The forearm's twist", the owner's candy-wrapper wrist, 2026-11-26):
# replayed hands held up in view and rolled palm down -> palm up -> back (tools/make-walk-recording.py's roll@ and rollsweep@
# parts), traced per tick with `mevr armik trace` (the hand's angle on its forearm, the roll arm IK added, what each twist bone
# took and what the wrist kept), with snapshots at each held roll (`gun`: the same with the pistol drawn by the holsters,
# `mevr weapon pistol`, and the right grip held), once with the twist off (`mevr armik twist off`: the whole
# roll at the wrist, as before) and once on. Then a walk without a roll, for the animation's own twist bones (the authored
# shares: tools/wrist-audit.py --shares). Every game.
#
#   tools\le2-halcyon-run\wrist.ps1 -Holder <you> [-Game LE2|LE3] [-Modes off,on] [-Phases roll,gun,walk] [-Holster]
#   ME1: from a tools\fake-headset-session.ps1 run script, `& tools\le2-halcyon-run\wrist.ps1 -Game LE1 -Session $Session`
param(
    [string]$Holder = '',
    [ValidateSet('LE1', 'LE2', 'LE3')][string]$Game = 'LE2',
    [string]$Session = '',
    [string[]]$Modes = @('off', 'on'),
    [string[]]$Phases = @('roll', 'gun', 'walk'),
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'wrist',
    [switch]$Holster,
    [switch]$NoSnapshots
)
$ErrorActionPreference = 'Stop'
$Modes = @($Modes | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Phases = @($Phases | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
. "$PSScriptRoot\..\common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
if ($Game -eq 'LE1') {
    if (-not $Session -or -not (Test-Path -LiteralPath $Session)) { throw 'ME1: -Session <the fake-headset-session.ps1 session folder>' }
    $root = $Session
} else {
    $current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
    if (-not (Test-Path -LiteralPath $current)) { throw "no $Game stretch is open: prep.ps1, launch.ps1, load.ps1 first" }
    $open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
    if ($open.holder -ne $Holder) { throw "the open $Game stretch is held by '$($open.holder)', not '$Holder'" }
    $root = $open.session
}
$exe = @{ LE1 = 'MassEffect1'; LE2 = 'MassEffect2'; LE3 = 'MassEffect3' }[$Game]
if (-not (Get-Process $exe -ErrorAction SilentlyContinue)) { throw "$exe is not running" }
$out = Join-Path $root ($Tag + '-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$journal = Join-Path $out 'wrist.txt'
$bin = Get-MELEBinDir (Find-MELEInstall).Root $Game
$log = Join-Path $bin "Logs\${Game}MEVR.log"

function Note([string]$text) {
    $line = '{0} {1}' -f (Get-Date -Format 'HH:mm:ss.fff'), $text
    Add-Content -LiteralPath $journal -Value $line -Encoding utf8
    Write-Output $line
}
function Ask([string]$command, [int]$timeout = 10) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds $timeout 2>$null
    return (($text | Where-Object { $_ }) -join "`n")
}
function ReadLog {
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return @($reader.ReadToEnd() -split "`r?`n" | Where-Object { $_ -ne '' }) } finally { $reader.Close() }
}
function Recording([string]$plan, [string]$file, [string[]]$extra = @()) {
    $path = Join-Path $out $file
    $made = & python (Join-Path $W 'tools\make-walk-recording.py') $path 3 90 --plan $plan @extra
    Add-Content -LiteralPath (Join-Path $out 'recordings.txt') -Value $made -Encoding utf8
    return $path
}
function Seconds([string]$plan) {
    $seconds = 0.0
    foreach ($part in $plan -split ',') { $seconds += [double]($part.Substring($part.LastIndexOf(':') + 1)) }
    return $seconds
}
function HoldView {
    if (-not $script:holdPath) { $script:holdPath = Recording 'stand:10' 'hold-view.mevrrec' @('--hands', 'chest', '--hand-pitch', '45', '--pitch', '-30') }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $script:holdPath -Loop -Inputs | Out-Null
}
function CloseMenu {
    $events = @(ReadLog | Where-Object { $_ -match 'main menu: (opened|closed)' })
    if ($events.Count -eq 0 -or $events[-1] -notmatch 'main menu: opened') { return }
    Note "the main menu is open ($($events[-1].Trim())): closing it with B"
    $path = Recording 'stand:1,b:0.15,stand:1.5' 'close-menu-b.mevrrec' @('--hands', 'view')
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $path -Inputs | Out-Null
    Start-Sleep -Seconds 3
    HoldView
}
# One snapshot process per phase (the request file has one slot): at each held roll, 5 s apart.
function Snap([double]$delay, [int]$count, [string]$tag) {
    if ($NoSnapshots -or $count -le 0) { return }
    $snapArgs = '-NoProfile -ExecutionPolicy Bypass -File "{0}" -Delay {1} -Count {2} -Interval 5 -Tag {3}' -f (Join-Path $W 'tools\snapshot.ps1'),
        $delay.ToString([Globalization.CultureInfo]::InvariantCulture), $count, $tag
    Start-Process powershell -WindowStyle Hidden -ArgumentList $snapArgs | Out-Null
}
function Phase([string]$mode, [string]$name, [string]$plan, [string[]]$extra, [int]$snaps) {
    $path = Recording $plan "$mode-$name.mevrrec" $extra
    $seconds = Seconds $plan
    $label = "$Tag$mode$name"
    Note ("{0} {1}: {2} {3} ({4})" -f $mode, $name, $plan, ($extra -join ' '), (Ask "mevr armik trace $([int][math]::Ceiling($seconds + 1)) $label"))
    # The plan holds roll 0 at 2-5 s, +90 at 7-10 s, -80 at 13-16 s; the replay starts about 0.5 s after the request, so the
    # snapshots land at about 4.3, 9.3 and 14.3 s of it.
    Snap 3.8 $snaps $label
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $path -Inputs | Out-Null
    Start-Sleep -Milliseconds ([int](($seconds + 1.5) * 1000))
    Note ("{0} {1}: {2}" -f $mode, $name, (Ask 'mevr armik twist'))
    HoldView
    Start-Sleep -Seconds 2
}

$script:holdPath = $null
HoldView
Start-Sleep -Seconds 2
CloseMenu
Start-Sleep -Seconds 3
$from = (ReadLog).Count
Note ("wrist {0} on {1}: modes {2}, phases {3}; {4}" -f $Tag, $Game, ($Modes -join ','), ($Phases -join ','), (Ask 'mevr state'))
if ($Holster) {
    Note (Ask 'mevr omni holster')
    Start-Sleep -Seconds 3
}
# The roll (the hands at the chest, the controllers' fronts tilted up 45 degrees as a hand holds them, the head 30 degrees down
# to see the forearms): palms as the grip has them, up 90, down 80, then swept -100..+100 about the forearm's (ahead) axis.
$rollPlan = 'stand:2,roll@0:3,rollto@90:2,roll@90:3,rollto@-80:3,roll@-80:3,rollto@0:2,rollsweep@100@0.25:12'
# Each phase with every mode back to back (off then on), the same weapon state for both.
function Mode([string]$mode) {
    Note (Ask "mevr armik twist $mode")
    Start-Sleep -Seconds 2
}
if ($Phases -contains 'roll') {
    Note ("roll: {0}" -f (Ask 'mevr weapon away'))
    Start-Sleep -Seconds 3
    foreach ($mode in $Modes) {
        Mode $mode
        Phase $mode 'roll' $rollPlan @('--hands', 'chest', '--hand-pitch', '45', '--pitch', '-30') 3
    }
}
if ($Phases -contains 'gun') {
    Note ("gun: {0}" -f (Ask 'mevr weapon pistol'))
    Start-Sleep -Seconds 3
    foreach ($mode in $Modes) {
        Mode $mode
        Phase $mode 'gun' $rollPlan @('--hands', 'chest', '--hand-pitch', '45', '--pitch', '-30', '--grip') 3
    }
    Note ("gun: {0}" -f (Ask 'mevr weapon away'))
    Start-Sleep -Seconds 2
}
if ($Phases -contains 'walk') {
    foreach ($mode in $Modes) {
        Mode $mode
        Phase $mode 'walk' 'stand:2,forward:4,stand:2,back:4,stand:2' @('--hands', 'chest', '--hand-pitch', '45', '--pitch', '-20', '--stick', '0.5') 0
    }
}
Note (Ask 'mevr armik twist auto')
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Stop | Out-Null
$mine = @(ReadLog | Select-Object -Skip $from)
Set-Content -LiteralPath (Join-Path $out 'log.txt') -Value $mine -Encoding utf8
$began = (Get-Item -LiteralPath $journal).CreationTime
Get-ChildItem (Join-Path $env:LOCALAPPDATA 'MEVR') -Filter "hands-trace-*-$Tag*.csv" | Where-Object { $_.LastWriteTime -gt $began } |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $out }
$snapDir = Join-Path $out 'snapshots'
New-Item -ItemType Directory -Force $snapDir | Out-Null
Get-ChildItem (Join-Path $env:LOCALAPPDATA 'MEVR\snapshots') -File -ErrorAction SilentlyContinue | Where-Object {
    $_.LastWriteTime -gt $began -and ($_.Name -match '-(left|right)\.png$' -or $_.Name -match '\.json$') } |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $snapDir }
$traces = @(Get-ChildItem -LiteralPath $out -Filter 'hands-trace-*.csv' | Sort-Object Name)
if ($traces.Count -gt 0) {
    $audit = @(& python (Join-Path $W 'tools\hands-audit.py') @($traces | ForEach-Object { $_.FullName }))
    $audit += @(& python (Join-Path $W 'tools\wrist-audit.py') --holds @($traces | ForEach-Object { $_.FullName }))
    Set-Content -LiteralPath (Join-Path $out 'audit.txt') -Value $audit -Encoding utf8
    $audit | ForEach-Object { Write-Output $_ }
}
Note ("{0} log lines, {1} hands traces: {2}" -f $mine.Count, $traces.Count, $out)

# SPDX-License-Identifier: MIT
# Lane HAND1's check of the drawn hands while walking (research/84): replayed walks with both hands held in front and swept left
# and right (tools/make-walk-recording.py --sweep), each traced per tick with `mevr armik trace` (each drawn wrist in the view's
# tracking space against its goal and the controllers) and `mevr camera trace`, read with tools/hands-audit.py. Every game.
#
#   tools\le2-halcyon-run\hands.ps1 -Holder <you> [-Game LE2|LE3] [-Modes base,nobase] [-Phases stand,walk,run,strafe,still] [-Perf]
#   ME1: from a tools\fake-headset-session.ps1 run script, `& tools\le2-halcyon-run\hands.ps1 -Game LE1 -Session $Session`
#
# Phases (the head level, 20 degrees down; the hands at the chest, 0.30 m end to end at -SweepHz):
#   stand   standing still, 6 s
#   walk    half a stick push forward 4 s, standing, back 4 s (out and back on the same ground)
#   run     the same with the stick all the way
#   strafe  right 3 s, left 3 s (stick 0.6)
#   still   the walk with the hands held still (is it the walk or the hands?)
#   turn    the right stick's turn 3 s standing, then walking forward while turning 4 s
#   spin    standing, the right stick held 12 s one way, then 12 s the other (past half a circle from the pawn's facing: research/29
#           "The turn past half a circle"; the trace's bodyTurn and twist columns show the body's turn tick by tick)
# Modes: base (`mevr body base on`) and nobase (`off`): the base pose under the arms or the animation's (research/76 section 9);
# nonext: the base on and the goals left in the goals' frame (`mevr armik next off`, the broken run of research/84's fix); the
# other modes set `next on`. nohalf: the body's turn past half a circle on the short side (`mevr armik halfturn off`, the broken run of
# research/29's fix); the other modes set `halfturn on`.
# -Perf: a frame-timing capture (tools/perf-probe.ps1) through one walk of the first mode.
param(
    [string]$Holder = '',
    [ValidateSet('LE1', 'LE2', 'LE3')][string]$Game = 'LE2',
    [string]$Session = '',
    [string[]]$Modes = @('base', 'nobase'),
    [string[]]$Phases = @('stand', 'walk', 'run', 'strafe', 'still', 'turn'),
    [double]$SweepHz = 1.5,
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'hands',
    [switch]$Perf,
    [switch]$NoSnapshots,
    # The weapon away first (`mevr omni holster`): with a gun drawn the sequels' combat pawn faces the view and never turns to its
    # motion, so a save that loads with one drawn (ME2's Save 4) shows nothing of the turn (research/84 section 5).
    [switch]$Holster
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
$journal = Join-Path $out 'hands.txt'
$bin = Get-MELEBinDir (Find-MELEInstall).Root $Game
$log = Join-Path $bin "Logs\${Game}MEVR.log"
$sweep = '{0}:0.30' -f $SweepHz.ToString([Globalization.CultureInfo]::InvariantCulture)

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
    $made = & python (Join-Path $W 'tools\make-walk-recording.py') $path --plan $plan --pitch -20 --hands chest @extra
    Add-Content -LiteralPath (Join-Path $out 'recordings.txt') -Value $made -Encoding utf8
    return $path
}
function Seconds([string]$plan) {
    $seconds = 0.0
    foreach ($part in $plan -split ',') { $seconds += [double]($part.Substring($part.LastIndexOf(':') + 1)) }
    return $seconds
}
function HoldStanding {
    if (-not $script:standPath) { $script:standPath = Recording 'stand:10' 'hold-standing.mevrrec' }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $script:standPath -Loop -Inputs | Out-Null
}
function CloseMenu {
    $events = @(ReadLog | Where-Object { $_ -match 'main menu: (opened|closed)' })
    if ($events.Count -eq 0 -or $events[-1] -notmatch 'main menu: opened') { return }
    Note "the main menu is open ($($events[-1].Trim())): closing it with B"
    $path = Recording 'stand:1,b:0.15,stand:1.5' 'close-menu-b.mevrrec'
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $path -Inputs | Out-Null
    Start-Sleep -Seconds 3
    HoldStanding
}
function Phase([string]$mode, [string]$name, [string]$plan, [string[]]$extra = @(), [switch]$WithPerf) {
    $path = Recording $plan "$mode-$name.mevrrec" $extra
    $seconds = Seconds $plan
    $label = "$Tag$mode$name"
    $traceSeconds = [int][math]::Ceiling($seconds + 1)
    Note ("{0} {1}: {2} {3} ({4}; {5})" -f $mode, $name, $plan, ($extra -join ' '), (Ask "mevr armik trace $traceSeconds $label"),
        (Ask "mevr camera trace $traceSeconds $label"))
    if (-not $NoSnapshots) {
        $snapArgs = '-NoProfile -ExecutionPolicy Bypass -File "{0}" -Delay 2.5 -Count 2 -Interval 0.3 -Tag {1}' -f (Join-Path $W 'tools\snapshot.ps1'), $label
        Start-Process powershell -WindowStyle Hidden -ArgumentList $snapArgs | Out-Null
    }
    if ($WithPerf) {
        $perfArgs = '-NoProfile -ExecutionPolicy Bypass -File "{0}" -Seconds {1} -Delay 0.5 -Tag {2}' -f (Join-Path $W 'tools\perf-probe.ps1'),
            [int][math]::Floor($seconds - 1), $label
        Start-Process powershell -WindowStyle Hidden -ArgumentList $perfArgs | Out-Null
    }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $path -Inputs | Out-Null
    Start-Sleep -Milliseconds ([int](($seconds + 1.5) * 1000))
    HoldStanding
    Start-Sleep -Seconds 2
}

$script:standPath = $null
HoldStanding
Start-Sleep -Seconds 2
CloseMenu
Start-Sleep -Seconds 3
$from = (ReadLog).Count
Note ("hands {0} on {1}: modes {2}, phases {3}, sweep {4}; {5}" -f $Tag, $Game, ($Modes -join ','), ($Phases -join ','), $sweep, (Ask 'mevr state'))
Note (Ask 'mevr body base status')
Note (Ask 'mevr armik step')
if ($Holster) {
    Note (Ask 'mevr omni holster')
    Start-Sleep -Seconds 3
}
$first = $true
foreach ($mode in $Modes) {
    Note (Ask $(if ($mode -eq 'nobase') { 'mevr body base off' } else { 'mevr body base on' }))
    Note (Ask $(if ($mode -eq 'nonext') { 'mevr armik next off' } else { 'mevr armik next on' }))
    Note (Ask $(if ($mode -eq 'nohalf') { 'mevr armik halfturn off' } else { 'mevr armik halfturn on' }))
    Start-Sleep -Seconds 3
    if ($Phases -contains 'stand') { Phase $mode 'stand' 'stand:6' @('--sweep', $sweep) }
    if ($Phases -contains 'walk') { Phase $mode 'walk' 'stand:1,forward:4,stand:1,back:4,stand:1' @('--sweep', $sweep, '--stick', '0.5') -WithPerf:($Perf -and $first) }
    if ($Phases -contains 'run') { Phase $mode 'run' 'stand:1,forward:3,stand:1,back:3,stand:1' @('--sweep', $sweep, '--stick', '1.0') }
    if ($Phases -contains 'strafe') { Phase $mode 'strafe' 'stand:1,strafe right:3,stand:1,strafe left:3,stand:1' @('--sweep', $sweep, '--stick', '0.6') }
    if ($Phases -contains 'still') { Phase $mode 'still' 'stand:1,forward:4,stand:1,back:4,stand:1' @('--stick', '0.5') }
    if ($Phases -contains 'turn') { Phase $mode 'turn' 'stand:1,turn@0.6:3,stand:1,forward+turn@0.5:4,stand:1' @('--sweep', $sweep, '--stick', '0.5') }
    if ($Phases -contains 'spin') { Phase $mode 'spin' 'stand:1,turn@0.8:12,stand:1,turn@-0.8:12,stand:1' @('--stick', '0.5') }
    $first = $false
}
Note (Ask 'mevr body base auto')
Note (Ask 'mevr armik next on')
Note (Ask 'mevr armik halfturn on')
Note (Ask 'mevr armik step')
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Stop | Out-Null
$mine = @(ReadLog | Select-Object -Skip $from)
Set-Content -LiteralPath (Join-Path $out 'log.txt') -Value $mine -Encoding utf8
$began = (Get-Item -LiteralPath $journal).CreationTime
foreach ($pattern in @("hands-trace-*-$Tag*.csv", "camera-trace-*-$Tag*.csv")) {
    Get-ChildItem (Join-Path $env:LOCALAPPDATA 'MEVR') -Filter $pattern | Where-Object { $_.LastWriteTime -gt $began } |
        ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $out }
}
$traces = @(Get-ChildItem -LiteralPath $out -Filter 'hands-trace-*.csv' | Sort-Object Name)
if ($traces.Count -gt 0) {
    $audit = & python (Join-Path $W 'tools\hands-audit.py') @($traces | ForEach-Object { $_.FullName })
    Set-Content -LiteralPath (Join-Path $out 'audit.txt') -Value $audit -Encoding utf8
    $audit | ForEach-Object { Write-Output $_ }
}
Note ("{0} log lines, {1} hands traces: {2}" -f $mine.Count, $traces.Count, $out)

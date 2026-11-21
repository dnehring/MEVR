# SPDX-License-Identifier: MIT
# Lane STEP1's check of the stepping legs (research/79, `[Body] baseMovingLegs = steps`) on ME2 or ME3, in an open stretch
# (prep.ps1, launch.ps1, load.ps1). The same replayed walks with the legs as the game's cycle (`animation`) and stepped
# (`steps`), side by side: a camera trace per walk (`mevr camera trace`, read with `tools/skeleton-audit.py --feet`) and
# snapshots looking down at the feet while walking. Replayed controllers with their inputs (tools/make-walk-recording.py).
#
#   tools\le2-halcyon-run\steps.ps1 -Holder <you> [-Game LE2|LE3] [-Modes animation,steps] [-Phases walk,run,step,turn,back]
#
# Phases (each traced, the head looking 60 degrees down):
#   walk   half a stick push forward (a walk), 5 s, then standing
#   run    the stick all the way (the run), 5 s, then standing
#   step   a real step: the head and hands 0.3 m to the right over 0.5 s, the stick still
#   turn   the right stick's turn, 3 s
#   back   backing up and strafing, 3 s each
#   look   the walk again looking 85 degrees down with the hands at the sides: the snapshots that show the legs and feet
#          (at 60 degrees down the chest and the hands fill the picture; research/79 section 6.4)
# With the legs stepped each phase also writes the stepper's per-tick trace (`mevr body base steps trace`, steps-trace-*.csv).
# The mod's log lines since the start go to the folder with a summary; the console's `mevr body base legs` is the session's.
#   ME1: from a tools\fake-headset-session.ps1 run script, `& tools\le2-halcyon-run\steps.ps1 -Game LE1 -Session $Session`
#   (the session that fake-headset-session.ps1 opened; no -Holder).
param(
    [string]$Holder = '',
    [ValidateSet('LE1', 'LE2', 'LE3')][string]$Game = 'LE2',
    [string]$Session = '',
    [string[]]$Modes = @('animation', 'steps'),
    [string[]]$Phases = @('walk', 'run', 'step', 'turn', 'back', 'look'),
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'steps',
    [switch]$NoSnapshots
)
$ErrorActionPreference = 'Stop'
# `-Phases run,walk` through `powershell -File` arrives as one string: split it.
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
$journal = Join-Path $out 'steps.txt'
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
function Recording([string]$plan, [string]$file, [string[]]$extra = @(), [int]$pitch = -60, [string]$hands = 'chest') {
    $path = Join-Path $out $file
    $made = & python (Join-Path $W 'tools\make-walk-recording.py') $path --plan $plan --pitch $pitch --hands $hands @extra
    Add-Content -LiteralPath (Join-Path $out 'recordings.txt') -Value $made -Encoding utf8
    return $path
}
function Seconds([string]$plan) {
    $seconds = 0.0
    foreach ($part in $plan -split ',') { $seconds += [double]($part.Substring($part.LastIndexOf(':') + 1)) }
    return $seconds
}
# Between plays: standing looked down, looped (the next play replaces it), so the controllers never drop.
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
# One traced walk: the trace and the snapshots started, the recording played, standing again.
function Phase([string]$mode, [string]$name, [string]$plan, [double]$snapAt, [string[]]$extra = @(), [int]$pitch = -60, [string]$hands = 'chest') {
    $path = Recording $plan "$mode-$name.mevrrec" $extra $pitch $hands
    $seconds = Seconds $plan
    $label = "$Tag$mode$name"
    Note ("{0} {1}: {2} ({3})" -f $mode, $name, $plan, (Ask "mevr camera trace $([int][math]::Ceiling($seconds + 1)) $label"))
    if ($mode -eq 'steps') { Note ("  {0}" -f (Ask "mevr body base steps trace $([int][math]::Ceiling($seconds + 1))")) }
    if (-not $NoSnapshots -and $snapAt -ge 0) {
        # One string, the script's path quoted (an argument array is joined with spaces: the path's spaces split it).
        $snapArgs = '-NoProfile -ExecutionPolicy Bypass -File "{0}" -Delay {1} -Count 2 -Interval 0.35 -Tag {2}' -f (Join-Path $W 'tools\snapshot.ps1'),
            $snapAt.ToString([Globalization.CultureInfo]::InvariantCulture), $label
        Start-Process powershell -WindowStyle Hidden -ArgumentList $snapArgs | Out-Null
    }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $path -Inputs | Out-Null
    Start-Sleep -Milliseconds ([int](($seconds + 1.5) * 1000))
    Note ("  {0}" -f (Ask 'mevr body base steps'))
    HoldStanding
    Start-Sleep -Seconds 2
}

$script:standPath = $null
HoldStanding
Start-Sleep -Seconds 2
CloseMenu
Start-Sleep -Seconds 3
$from = (ReadLog).Count
Note ("steps {0} on {1}: modes {2}, phases {3}; {4}" -f $Tag, $Game, ($Modes -join ','), ($Phases -join ','), (Ask 'mevr state'))
Note (Ask 'mevr body base status')
# The base pose learns his standing frame only standing still with the weapon away (research/76 section 9.3), and the steps
# apply only on the base: a save that loads with a gun drawn is holstered first.
$status = Ask 'mevr body base status'
if ($status -notmatch '"applied": true') {
    if ($status -match 'holstered|grip') { Note (Ask 'mevr omni holster') }
    for ($i = 0; $i -lt 15 -and $status -notmatch '"applied": true'; $i++) {
        Start-Sleep -Seconds 1
        $status = Ask 'mevr body base status'
    }
    Note ("the base pose: {0}" -f $(if ($status -match '"applied": true') { 'applied' } else { 'NOT applied: ' + $status }))
}
foreach ($mode in $Modes) {
    Note (Ask "mevr body base legs $mode")
    Start-Sleep -Seconds 2
    # Out and back (the same ground both ways: a walk forward alone ran Shepard into a wall by the second mode).
    if ($Phases -contains 'walk') { Phase $mode 'walk' 'stand:1.5,forward:4,stand:1.5,back:4,stand:2' 2.8 @('--stick', '0.5') }
    if ($Phases -contains 'run') { Phase $mode 'run' 'stand:1.5,forward:3,stand:1.5,back:3,stand:2' 2.8 @('--stick', '1.0') }
    if ($Phases -contains 'step') { Phase $mode 'step' 'stand:2,step:4' 2.3 @('--ease', '0.5') }
    if ($Phases -contains 'turn') { Phase $mode 'turn' 'stand:1,turn@1:3,stand:2' 2.0 }
    if ($Phases -contains 'back') { Phase $mode 'back' 'stand:1,strafe right:3,stand:1,strafe left:3,stand:2' 2.5 @('--stick', '0.6') }
    if ($Phases -contains 'look') { Phase $mode 'look' 'stand:1.5,forward:4,stand:1.5,back:4,stand:2' 2.6 @('--stick', '0.5') -85 'sides' }
}
Note (Ask 'mevr body base legs animation')
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Stop | Out-Null
$lines = @(ReadLog)
$mine = @($lines | Select-Object -Skip $from)
Set-Content -LiteralPath (Join-Path $out 'log.txt') -Value $mine -Encoding utf8
$summary = @($mine | Where-Object { $_ -match 'body base|camera trace|arm IK: (stopped|body anchor)|Reject|stepped leg' })
Set-Content -LiteralPath (Join-Path $out 'summary.txt') -Value $summary -Encoding utf8
# The feet in the world, per trace.
$traces = @(Get-ChildItem (Join-Path $env:LOCALAPPDATA 'MEVR') -Filter "camera-trace-*-$Tag*.csv" |
    Where-Object { $_.LastWriteTime -gt (Get-Item -LiteralPath $journal).CreationTime } | Sort-Object Name)
if ($traces.Count -gt 0) {
    $feet = & python (Join-Path $W 'tools\skeleton-audit.py') --feet @($traces | ForEach-Object { $_.FullName })
    Set-Content -LiteralPath (Join-Path $out 'feet.txt') -Value $feet -Encoding utf8
    $feet | ForEach-Object { Write-Output $_ }
}
Note ("{0} log lines, {1} in the summary, {2} traces: {3}" -f $mine.Count, $summary.Count, $traces.Count, $out)

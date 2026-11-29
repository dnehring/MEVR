# SPDX-License-Identifier: MIT
# Walking in a first-person scene on ME2 and ME3, by script on the fake headset (research/97, lane AUD3; the rule the owner approved
# on 2026-11-28, research/97 section 5.6): with a stretch open (prep.ps1, launch.ps1, load.ps1) the world mode on for this session,
# the walk's guard set (`mevr convo walkguard on|off`), a scene started, and the stick pushed by the mod's test stick (`mevr convo walk
# x y s`, ME1's console word: no game pad, so the game's own wheel is not steered) at each wheel while it is up (the rule holds it:
# the `walk:` end line's metres with the wheel up read 0) and again during the line after the pick, then the walk's own account
# (`mevr convo walking`, the scene's `walk:` end line) and the records from above.
#
#   tools\le2-halcyon-run\conversation-walk.ps1 -Holder <you> [-Game LE2|LE3] -Start fire:<Class>:<text>|wait [-StartInput 0]
#       [-Guard on|off] [-Triggers auto|all|script|off] [-Wheels 2] [-PushS 3] [-Seconds 60] [-Tag walk] [-Stances] [-Before 'line', ...]
#       [-Moment] [-Pitch <deg>] [-FaceYaw <deg>]   (through powershell -File: -Before 'line one | line two | sleep:3')
#
# -FaceYaw <deg> the view turned to that world yaw before the start (Steer-Face, as conversation-world.ps1's): a set entry's facing
#               where the route leaves another (ME3's Avina after the ride, lane CIRC1).
# -Wheels <n>   the wheels walked at (each: forward while it is up, then the reply at its first card, then back during the line
#               that follows); later wheels are answered at once. -Moment: no wheel is waited for (a level cutscene): forward, then
#               sideways, every -PushS seconds.
# Results: the stretch's session folder, conversation-walk-<tag>-<time>\ (console.txt, steer.txt, walk.txt: the mod's walk lines,
# the end lines and `mevr convo walking`; findings.txt with -Stances).
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE3',
    [Parameter(Mandatory)][string]$Start,
    [int]$StartInput = 0,
    [ValidateSet('on', 'off')][string]$Guard = 'on',
    [ValidateSet('auto', 'all', 'script', 'off')][string]$Triggers = 'auto',
    [int]$Wheels = 2,
    [double]$PushS = 3.0,
    [double]$Seconds = 60,
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'walk',
    [switch]$Stances,
    [switch]$Moment,
    [string[]]$Before = @(),
    [double]$Pitch = 0.0,
    [double]$FaceYaw = [double]::NaN
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\common.ps1"
. "$PSScriptRoot\..\steer-common.ps1"
$name = if ($Game -eq 'LE3') { 'ME3' } else { 'ME2' }
$current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
if (-not (Test-Path -LiteralPath $current)) { throw "no $name stretch is open: prep.ps1, launch.ps1, load.ps1 first" }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open $name stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process ('MassEffect' + $Game.Substring(2)) -ErrorAction SilentlyContinue)) { throw "$name is not running" }
$out = Join-Path $open.session ('conversation-walk-' + $Tag + '-' + (Get-Date -Format 'HHmmss'))
Steer-Init -Out $out -Hands chest -Pitch $Pitch
$bin = Get-MELEBinDir (Find-MELEInstall).Root $Game
$log = Join-Path $bin ('Logs\{0}MEVR.log' -f $Game)
function ReadLines([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return @() }
    $s = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite,Delete')
    try { return @((New-Object IO.StreamReader($s)).ReadToEnd() -split "`r?`n") } finally { $s.Dispose() }
}
function WheelCard {
    $cards = (Steer-Ask 'mevr thespian cards').Trim()
    if ($cards -match 'wheel up' -and $cards -match '\[(\d+)\] reply \d+ category \d+ style \d+( unskippable)?:') { return [int]$Matches[1] }
    return -1
}
$from = (ReadLines $log).Count
$started = Get-Date
Steer-Note ("conversation walk on {0}: guard {1}, start {2}" -f $name, $Guard, $Start)
Steer-Note ('world: ' + (Steer-Ask 'mevr convo world on').Trim())
Steer-Note ('guard: ' + (Steer-Ask "mevr convo walkguard $Guard").Trim())
Steer-Note ('triggers: ' + (Steer-Ask "mevr convo walktriggers $Triggers").Trim())
if ($Stances) { Steer-Note ('stances: ' + (Steer-Ask 'mevr convo stances on').Trim()) }
Steer-Hold
Start-Sleep -Seconds 1
try {
    # Through `powershell -File` a list arrives as one string: lines may also be given as one string split by ' | '.
    if ($Before.Count -eq 1 -and $Before[0] -like '* | *') { $Before = @($Before[0] -split ' \| ') }
    foreach ($line in $Before) {
        if ($line -match '^sleep:(\d+)$') { Start-Sleep -Seconds ([int]$Matches[1]); continue }
        Steer-Note ("before: {0}: {1}" -f $line, (Steer-Ask $line).Trim())
        Start-Sleep -Milliseconds 1500
    }
    if (-not [double]::IsNaN($FaceYaw)) { Steer-Face -Yaw $FaceYaw -NoCheck; Start-Sleep -Milliseconds 800 }
    if ($Start -eq 'wait') {
        Steer-Note 'start: none fired (the level plays its own scene: the prologue)'
    } elseif ($Start -match '^fire:([A-Za-z0-9_.]+):(.*)$') {
        Steer-Note ('instances: ' + (Steer-Ask ("mevr instances {0} {1}" -f $Matches[1], $Matches[2])).Trim())
        Steer-Note ('activate: ' + (Steer-Ask "mevr activate 0 $StartInput").Trim())
    } else {
        throw '-Start: fire:<Class>:<text> or wait'
    }
    $deadline = (Get-Date).AddSeconds($Seconds)
    # A push during the first lines (whatever the wheel: a scene may have none), once the opening has settled.
    Start-Sleep -Seconds 4
    Steer-Note ("the first lines: push forward: {0}" -f (Steer-Ask ("mevr convo walk 0 1 {0}" -f $PushS)).Trim())
    Start-Sleep -Milliseconds ([int]($PushS * 1000 + 300))
    Steer-Note ('walking: ' + (Steer-Ask 'mevr convo walking').Trim())
    $walked = 0
    $pushes = @(@(0, 1), @(1, 0), @(0, -1), @(-1, 0))
    $k = 0
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 800
        if ($Moment) {
            $p = $pushes[$k % 4]; ++$k
            Steer-Note ("push ({0}, {1}): {2}" -f $p[0], $p[1], (Steer-Ask ("mevr convo walk {0} {1} {2}" -f $p[0], $p[1], $PushS)).Trim())
            Start-Sleep -Milliseconds ([int]($PushS * 1000 + 300))
            Steer-Note ('walking: ' + (Steer-Ask 'mevr convo walking').Trim())
            continue
        }
        $card = WheelCard
        if ($card -lt 0) { continue }
        if ($walked -lt $Wheels) {
            ++$walked
            Steer-Note ("wheel {0} up: push forward with the wheel up: {1}" -f $walked, (Steer-Ask ("mevr convo walk 0 1 {0}" -f $PushS)).Trim())
            Start-Sleep -Milliseconds ([int]($PushS * 1000 + 300))
            Steer-Note ('walking: ' + (Steer-Ask 'mevr convo walking').Trim())
            $card = WheelCard
            if ($card -ge 0) { Steer-Note ('reply: ' + (Steer-Ask "mevr convo pick $card").Trim()) }
            Start-Sleep -Milliseconds 1200
            Steer-Note ("after the pick: push back during the line: {0}" -f (Steer-Ask ("mevr convo walk 0 -1 {0}" -f $PushS)).Trim())
            Start-Sleep -Milliseconds ([int]($PushS * 1000 + 300))
            Steer-Note ('walking: ' + (Steer-Ask 'mevr convo walking').Trim())
            if ($walked -eq 1) { Steer-Snapshot "$Tag-wheel" }
        } else {
            Steer-Note ('reply: ' + (Steer-Ask "mevr convo pick $card").Trim())
        }
    }
} finally {
    Steer-Note ('walking at the end: ' + (Steer-Ask 'mevr convo walking').Trim())
    Steer-Ask 'mevr convo walk off' | Out-Null
    Steer-Stop
    if ($Stances) { Steer-Note ('stances back: ' + (Steer-Ask 'mevr convo stances auto').Trim()) }
    Steer-Note ('guard back: ' + (Steer-Ask 'mevr convo walkguard on').Trim())
    Steer-Note ('triggers back: ' + (Steer-Ask 'mevr convo walktriggers auto').Trim())
    Steer-Note ('world back: ' + (Steer-Ask 'mevr convo world auto').Trim())
    $lines = @(ReadLines $log | Select-Object -Skip $from | Select-String 'conversation world: (walk:|conversation \d+ \(|conversation \d+: (opening|the stick|the walk)|moment \d+: (the stick|the walk|a matinee)|scene \d+: the walk|the test stick|conversation \d+: .*after|moment \d+: .* after)') |
        ForEach-Object { $_.Line }
    Set-Content -LiteralPath (Join-Path $out 'walk.txt') -Value $lines -Encoding utf8
    Steer-Snapshots -Since $started | Out-Null
    Steer-Note ("walk lines: {0} -> {1}" -f $lines.Count, (Join-Path $out 'walk.txt'))
    if ($Stances) {
        $since = $started.ToString('yyyy-MM-ddTHH:mm:ss')
        $stance = Join-Path $script:SteerRoot 'tools\conversation-stance.py'
        $judged = @(& python -I $stance --findings --since $since 2>&1) + '--- audit' + @(& python -I $stance --audit --since $since 2>&1)
        Set-Content -LiteralPath (Join-Path $out 'findings.txt') -Value $judged -Encoding utf8
        Steer-Note ("findings: {0}" -f (($judged | Select-String 'findings$' | Select-Object -Last 1) -join ''))
    }
}

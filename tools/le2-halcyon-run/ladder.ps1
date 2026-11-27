# SPDX-License-Identifier: MIT
# ME3's ladders through the one climb driver (T57, research/81 section 8 "In the game"): with an ME3 renderer-preview stretch
# open and a map with ladders loaded (prep.ps1, launch.ps1, load.ps1 Save 31, then me3-combat.ps1: Firebase Dagger's
# single-player copy, BioP_SPDish, 3 m ladders), this stands Shepard at a ladder's foot facing it, sets `[Traversal] climb` for
# the session (`mevr traversal climb <mode>`), grips it and follows the climb:
#   -Grip console  `mevr traversal climb grab`: the next tick counts as a grip on the ladder (the driver's start, not the hands);
#   -Grip hand     a replayed right controller put on the nearest rung at chest height (`mevr traversal climb reach` gives its
#                  tracking-space point; tools/make-walk-recording.py's `rat@X@Y@Z`), its grip closing there: the whole path.
# Each climb: `mevr traversal status` every 0.25 s (the driver's state, the black, the pace, the game's action and stage), a
# camera trace (the pawn's and camera's height each tick, %LOCALAPPDATA%\MEVR\camera-trace-*-<mode>.csv), a snapshot while
# black and one after, and the driver's own summary (`traversal climb: ... m climbed in ... s`). Modes alternate up and down:
# the first climbs up from the foot, the next from the top climbs down, and so on. -WalkIn also pushes the stick into the
# ladder for 3 s with the ladder rule on (the game's own walk-in must stand down: `walkInsRefused` grows, nothing climbs).
# No save is written; results in the stretch's session folder, ladder-<time>\ (lines.txt, status-*.jsonl, console.txt).
#
#   tools\le2-halcyon-run\ladder.ps1 -Holder <you> [-Ladder <n>] [-Modes ride,dip] [-Grip console|hand] [-WalkIn]
param(
    [Parameter(Mandatory)][string]$Holder,
    [int]$Ladder = -1,
    [string[]]$Modes = @('ride', 'dip'),
    [ValidateSet('console', 'hand')][string]$Grip = 'console',
    [switch]$WalkIn,
    [double]$BackM = 0.45
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open: prep.ps1, launch.ps1, load.ps1 first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw 'ME3 is not running' }
$out = Join-Path $open.session ('ladder-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
. (Join-Path $W 'tools\steer-common.ps1')
Steer-Init -Out $out -Hands chest

function Ask([string]$command, [int]$timeout = 10) {
    $text = Steer-Ask $command $timeout
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value "> $command`n$text`n"
    return $text
}
function Line([string]$text) {
    Add-Content -LiteralPath (Join-Path $out 'lines.txt') -Value $text
    Write-Output $text
}
function Status {
    $t = Ask 'mevr traversal status' 5
    $at = $t.IndexOf('{')  # the result file echoes the command first
    if ($at -lt 0) { return $null }
    try { return ($t.Substring($at) | ConvertFrom-Json) } catch { return $null }
}

# ---- The ladder: the list, then the foot of one ----
$list = Ask 'mevr traversal climb ladders'
Line $list
$ladders = @()
foreach ($l in ($list -split "`n")) {
    if ($l -match '^\s+(\d+) (\S+).*: \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) -> \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\), ([+-][\d.]+) m') {
        $ladders += [pscustomobject]@{ i = [int]$Matches[1]; name = $Matches[2]; x = [double]$Matches[3]; y = [double]$Matches[4];
            z = [double]$Matches[5]; ex = [double]$Matches[6]; ey = [double]$Matches[7]; ez = [double]$Matches[8]; up = [double]$Matches[9];
            disabled = $l -match '\(disabled\)' }
    }
}
if ($ladders.Count -eq 0) { throw "no ladder in the loaded levels (see $out\console.txt)" }
$pick = if ($Ladder -ge 0) { $ladders | Where-Object { $_.i -eq $Ladder } | Select-Object -First 1 }
        else { $ladders | Where-Object { $_.up -gt 1.5 -and -not $_.disabled } | Sort-Object up | Select-Object -First 1 }
if (-not $pick) { throw 'no ladder to climb: pass -Ladder <n> from the list' }
$yaw = [Math]::Atan2($pick.ey - $pick.y, $pick.ex - $pick.x) * 180.0 / [Math]::PI
$flat = [Math]::Sqrt(($pick.ex - $pick.x) * ($pick.ex - $pick.x) + ($pick.ey - $pick.y) * ($pick.ey - $pick.y))
$back = $BackM * 100.0
$sx = $pick.x - ($pick.ex - $pick.x) / $flat * $back
$sy = $pick.y - ($pick.ey - $pick.y) / $flat * $back
Line ("ladder {0} {1}: {2:+0.00;-0.00} m, facing {3:0} deg; Shepard put {4:0.00} m before its foot" -f $pick.i, $pick.name, $pick.up, $yaw, $BackM)
$state = Ask 'mevr state'
if ($state -notmatch 'pawn (\S+)') { throw "no pawn: $state" }
$pawnClass = ($Matches[1] -split '_\d+$')[0] -replace '^.*\.', ''
Ask ("mevr instances {0}" -f $pawnClass) | Out-Null
Line (Ask ("mevr setloc 0 {0:0} {1:0} {2:0}" -f $sx, $sy, ($pick.z + 60)))
Start-Sleep -Seconds 1
Steer-Hold
Steer-Face -Yaw $yaw -NoCheck
Start-Sleep -Seconds 1.5
Line (Ask 'mevr traversal climb route 5')

if ($WalkIn) {
    Ask 'mevr traversal climb dip' | Out-Null
    $before = Status
    Steer-Play 'forward:3,stand:600'
    Start-Sleep -Seconds 4
    $after = Status
    Line ("walk-in: the stick pushed into the ladder 3 s with the rule on: walkInsRefused {0} -> {1}, phase {2}, climbs {3}" -f
        $before.walkInsRefused, $after.walkInsRefused, $after.phase, $after.climb.counts.climbs)
    Steer-Hold
    Line (Ask ("mevr setloc 0 {0:0} {1:0} {2:0}" -f $sx, $sy, ($pick.z + 60)))
    Start-Sleep -Seconds 1
    Steer-Face -Yaw $yaw -NoCheck
    Start-Sleep -Seconds 1
}

$n = 0
foreach ($mode in $Modes) {
    $n++
    Line (Ask "mevr traversal climb $mode")
    # Up from the foot facing the ladder; down from the top facing back over it (the game's OnUse refuses a pawn facing away).
    if ($n -gt 1) { Steer-Face -Yaw ($(if ($n % 2 -eq 0) { $yaw + 180.0 } else { $yaw })) -NoCheck; Start-Sleep -Seconds 1 }
    Start-Sleep -Milliseconds 600
    $s0 = Status
    Line ("[{0}] {1}: near {2}, route {3}" -f $n, $mode, $s0.climb.near, $s0.climb.route)
    Ask ("mevr camera trace 14 ladder-{0}-{1}" -f $n, $mode) | Out-Null
    if ($Grip -eq 'hand') {
        $reach = Ask 'mevr traversal climb reach'
        Line $reach
        # The rung nearest 1.3 m over the floor (from below) or 0.1 m (from the top).
        $best = $null
        foreach ($m in [regex]::Matches($reach, 'rung (\d+) \((-?[\d.]+) m over the floor\): (-?[\d.]+)@(-?[\d.]+)@(-?[\d.]+)')) {
            $over = [double]$m.Groups[2].Value
            $score = [Math]::Abs($over - 1.2)
            if ($over -lt 0.2) { $score = [Math]::Abs($over + 0.2) }  # from the top, the head's first rungs below the landing
            if (-not $best -or $score -lt $best.score) {
                $best = @{ score = $score; at = ('{0}@{1}@{2}' -f $m.Groups[3].Value, $m.Groups[4].Value, $m.Groups[5].Value) }
            }
        }
        # From the top: a rail above the landing, at waist height (the owner's "Both", 2026-11-27), over the head's rungs.
        if ($reach -match 'rail 1 above the landing \((-?[\d.]+) m over it\): (-?[\d.]+)@(-?[\d.]+)@(-?[\d.]+)') {
            $best = @{ score = 0; at = ('{0}@{1}@{2}' -f $Matches[2], $Matches[3], $Matches[4]) }
        }
        if (-not $best) { Line '  no rung in reach for the hand'; continue }
        Steer-Play ("rat@{0}:1.0,rat@{0}+grip:3,stand:600" -f $best.at)
    } else {
        Line (Ask 'mevr traversal climb grab')
    }
    $start = Get-Date
    $snapBlack = $false
    $statusFile = Join-Path $out ("status-{0}-{1}.jsonl" -f $n, $mode)
    $saw = @{}
    while (((Get-Date) - $start).TotalSeconds -lt 16) {
        $s = Status
        if ($s) {
            Add-Content -LiteralPath $statusFile -Value (($s | ConvertTo-Json -Depth 6 -Compress))
            $saw[$s.climb.state] = $true
            if ($mode -eq 'dip' -and -not $snapBlack -and [double]$s.climb.black -ge 0.99) {
                Steer-Snapshot ("ladder-{0}-black" -f $n)
                $snapBlack = $true
            }
            if ($saw.ContainsKey('running') -and $s.climb.state -eq 'idle' -and [double]$s.climb.black -le 0.0) { break }
        }
        Start-Sleep -Milliseconds 250
    }
    Start-Sleep -Seconds 1
    Steer-Snapshot ("ladder-{0}-after" -f $n) -Wait
    $s = Status
    Line ("[{0}] {1}: states seen {2}; the game's action {3} ({4}); last: {5}; counts {6}" -f $n, $mode, (($saw.Keys | Sort-Object) -join ','),
        $s.action, $s.kind, $s.climb.last, ($s.climb.counts | ConvertTo-Json -Compress))
    Line ("    at ({0}); walk-ins refused {1}, sprint-ins {2}" -f ((Steer-Where).Values -join ', '), $s.walkInsRefused, $s.sprintInsRefused)
    Steer-Hold
    Start-Sleep -Seconds 1.5
}
Line (Ask 'mevr traversal climb ini')
Line "results in $out"

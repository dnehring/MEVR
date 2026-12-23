# SPDX-License-Identifier: MIT
# ME3's Reaper on Rannoch and its targeting laser, by script (game/TargetLaser, research/136): loads the mission save at the fight
# (BioP_Gth002 12, tools/mission-saves.py) in an open stretch and plays it with replayed controllers. Steps (-Steps):
#   aim    the mark against the hands and the head, each turned alone: it must follow the hand and not the head
#   letgo  the grip opened while painting, then painting without it, then a squeeze at the hip: the laser must stay in the hand
#   fight  the rounds as a player plays them: at each of the Reaper's beams a sidestep, the other way each time, then stand, hold
#          the trigger and keep the mark on the core; until Shepard dies, the fight is won or -Seconds pass
# The laser's own answers judge it (`mevr laser status`); the eye snapshots show the beam. Results: reaper-laser-<tag>-<time>\ in
# the stretch's session folder. The controllers are never taken away between recordings: the game takes up to a second to
# notice a gamepad that comes back, and a dodge started then is too late.
#
#   tools\le2-halcyon-run\reaper-laser.ps1 -Holder <you> [-Tag a] [-Steps aim,letgo,fight] [-Easier off] [-Aim off] [-NoLoad]
param(
    [Parameter(Mandatory)][string]$Holder,
    [string]$Tag = 'a',
    [string[]]$Steps = @('aim', 'letgo', 'fight'),
    [ValidateSet('auto', 'on', 'off')][string]$Aim = 'auto',
    [ValidateSet('auto', 'on', 'off')][string]$Easier = 'auto',
    [int]$Seconds = 240,       # the fight
    [double]$AsideS = 1.8,     # a sidestep's length
    [switch]$NoLoad
)
$ErrorActionPreference = 'Stop'
$Steps = @($Steps | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
. (Join-Path $W 'tools\common.ps1')
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
$out = Join-Path $open.session ("reaper-laser-$Tag-" + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$t0 = Get-Date
$fails = New-Object Collections.Generic.List[string]
function Say([string]$text) {
    $line = '{0,6:0.0} {1}' -f ((Get-Date) - $t0).TotalSeconds, $text
    Add-Content -LiteralPath (Join-Path $out 'run.txt') -Value $line
    Write-Host $line
}
function Ask([string[]]$commands) {
    $text = & (Join-Path $W 'tools\console.ps1') @commands -TimeoutSeconds 10 2>$null 6>$null
    ($text | Where-Object { $_ }) -join "`n"
}
function Shot([string]$name) {
    $from = Get-Date
    try { & (Join-Path $W 'tools\snapshot.ps1') -TimeoutSeconds 8 *>$null } catch { Say "no picture ($name)"; return }
    Get-ChildItem (Join-Path $env:LOCALAPPDATA 'MEVR\snapshots') -Filter '*-left.png' | Where-Object { $_.LastWriteTime -ge $from -and $_.Name -notmatch 'source|copied' } |
        Sort-Object LastWriteTime | Select-Object -Last 1 | ForEach-Object { Copy-Item -LiteralPath $_.FullName (Join-Path $out "$name.png") -Force }
}
# Tracking space (metres; -Z ahead). The game's view keeps the pawn's yaw: a hand's aim is given from it.
$lh = 'lat@-0.18@-0.25@-0.35'
$rh = 'rat@0.15@-0.18@-0.42'
$ready = "$lh+$rh+grip"
$script:made = 0
function Record([string]$plan) {
    $script:made++
    $file = Join-Path $out ('{0:000}.mevrrec' -f $script:made)
    & python (Join-Path $W 'tools\make-walk-recording.py') $file 3 45 --hands view --plan $plan | Out-Null
    $file
}
# Without waiting for the answer (tools/replay.ps1 does): the game takes it up within a second.
function Play([string]$file) { Write-MevrRequest 'replay.request' "$file inputs=1" | Out-Null }
function F([double]$x) { $x.ToString('0.00', [Globalization.CultureInfo]::InvariantCulture) }

function See {
    $text = Ask @('mevr laser status', 'mevr state', 'mevr instances Engine.Emitter 310OnFoot.TheWorld.PersistentLevel.Emitter_38')
    $m = [regex]::Match($text, '\{"held".*\}')
    $p = [regex]::Match($text, 'at \((-?\d+), (-?\d+), (-?\d+)\); game mode (\d+)')
    $c = [regex]::Match($text, 'Emitter_38 at (-?\d+) (-?\d+) (-?\d+)')
    if (-not $m.Success -or -not $p.Success) { return [pscustomobject]@{ ok = $false; text = $text } }
    [pscustomobject]@{
        ok = $true; s = ($m.Value | ConvertFrom-Json); mode = [int]$p.Groups[4].Value
        pos = @(1..3 | ForEach-Object { [double]$p.Groups[$_].Value })
        core = if ($c.Success) { @(1..3 | ForEach-Object { [double]$c.Groups[$_].Value }) } else { $null }
    }
}
# Yaw and pitch (degrees) and distance from Shepard's eyes to a place.
function Bearing($pos, $to) {
    $dx = $to[0] - $pos[0]; $dy = $to[1] - $pos[1]; $dz = $to[2] - ($pos[2] + 55)
    $flat = [Math]::Sqrt($dx * $dx + $dy * $dy)
    @(([Math]::Atan2($dy, $dx) * 180 / [Math]::PI), ([Math]::Atan2($dz, $flat) * 180 / [Math]::PI), [Math]::Sqrt($flat * $flat + $dz * $dz))
}
function Turn([double]$from, [double]$to) { (($to - $from + 540) % 360) - 180 }
function Off($v) {  # the mark's distance from the core, metres
    if (-not $v.core) { return -1 }
    [Math]::Sqrt([Math]::Pow($v.s.mark[0] - $v.core[0], 2) + [Math]::Pow($v.s.mark[1] - $v.core[1], 2) + [Math]::Pow($v.s.mark[2] - $v.core[2], 2)) / 100
}
function Line($v) {
    if (-not $v.ok) { return 'no answer' }
    'mode {0} held {1} firing {2} dark {3} speed {4:0} beam {5} ({6} ticks, {7} eased); the mark {8:0.0} m from the core (radius {9:0.0}); at {10:0},{11:0}' -f $v.mode, $v.s.held, $v.s.firing,
        $v.s.offline, $v.s.speed, $v.s.deathBeam, $v.s.beamTicks, $v.s.turns, (Off $v), ($v.s.coreRadius / 100), $v.pos[0], $v.pos[1]
}

# The fight from its start, the controllers in the hands.
function Start-Fight([bool]$load) {
    if ($load) {
        & (Join-Path $PSScriptRoot 'mission-saves.ps1') -Holder $Holder -Map BioP_Gth002 -Only 12 -NoGod -NoSnapshot -SettleS 1 2>&1 |
            Select-Object -Last 2 | Select-Object -First 1 | ForEach-Object { Say "$_" }
    }
    Ask @("mevr laser aim $Aim", "mevr laser easier $Easier") | Out-Null
    Play (Record "$ready+aim@0@0:120")
    Start-Sleep -Milliseconds 1500
    $script:v = See
    if (-not $v.ok -or -not $v.s.held) { throw "the laser is not in the hand: $(Line $v)" }
}
Start-Fight (-not $NoLoad)

if ($Steps -contains 'aim') {
    $marks = @{}
    foreach ($c in @(@('level', 0, 0, ''), @('hand', 10, 8, ''), @('head', 0, 0, '+look@10@8'))) {
        $a = "$ready+aim@$($c[1])@$($c[2])$($c[3])"
        Play (Record "$a`:0.4,$a+rt:20")
        Start-Sleep -Milliseconds 2600
        $v = See
        $b = Bearing $v.pos $v.s.mark
        $marks[$c[0]] = $b
        Say ("aim, {0}: the mark at yaw {1:0.0} pitch {2:0.0}, {3:0} m, on {4}" -f $c[0], $b[0], $b[1], ($b[2] / 100), $v.s.on)
        if ($c[0] -eq 'hand') { Shot 'aim' }
    }
    $hand = @((Turn $marks.level[0] $marks.hand[0]), ($marks.hand[1] - $marks.level[1]))
    $head = @((Turn $marks.level[0] $marks.head[0]), ($marks.head[1] - $marks.level[1]))
    $ok = [Math]::Abs($hand[0] - 10) -lt 1.5 -and [Math]::Abs($hand[1] - 8) -lt 1.5 -and [Math]::Abs($head[0]) -lt 1 -and [Math]::Abs($head[1]) -lt 1
    Say ("aim: the hand 10 right 8 up moved the mark {0:0.0} and {1:0.0} degrees, the head the same {2:0.0} and {3:0.0}: {4}" -f $hand[0], $hand[1], $head[0], $head[1], $(if ($ok) { 'the hand aims' } else { 'NOT the hand' }))
    if (-not $ok) { $fails.Add('aim') }
}

if ($Steps -contains 'letgo') {
    $open1 = "$lh+$rh+aim@10@8"
    Play (Record "$open1+grip:0.4,$open1+grip+rt:1.5,$open1+grip:0.4,$open1`:3,$open1+rt:3,$lh+rat@0.22@-0.75@0.02+aim@0@-40:0.8,$lh+rat@0.22@-0.75@0.02+aim@0@-40+grip:1.5,$open1+grip:0.5,$open1+grip+rt:20")
    $seen = New-Object Collections.Generic.List[string]
    # Standing here this long, the Reaper's beam kills Shepard in the end (game mode 9): only what came before counts.
    $until = (Get-Date).AddSeconds(13); $lost = $false
    while ((Get-Date) -lt $until) {
        $v = See
        if (-not $v.ok) { continue }
        if ($v.mode -ne 0) { break }
        if (-not $v.s.held) { $lost = $true }
        $seen.Add($(if (-not $v.s.held) { 'lost' } elseif ($v.s.firing) { 'fires' } else { 'held' }))
    }
    # Fired with the grip, without it, and again after the squeeze at the hip: three separate bursts, the hand never empty.
    $bursts = [regex]::Matches(($seen -join ' '), 'fires( fires)*').Count
    $ok = -not $lost -and $bursts -ge 3
    Say ("let go: {0}: {1} bursts: {2}" -f ($seen -join ' '), $bursts, $(if ($ok) { 'the laser stays in the hand and fires on' } else { 'LOST or silent' }))
    if (-not $ok) { $fails.Add('letgo') }
}

if ($Steps -contains 'fight') {
    if ($Steps.Count -gt 1) { Start-Fight $true }  # the checks before it used the fight's time up
    $log = Join-Path (Get-MELEBinDir (Find-MELEInstall).Root 'LE3') 'Logs\LE3MEVR.log'
    $logFrom = (Get-Item -LiteralPath $log).Length
    # `mevr laser status` gives the game's own mark, the middle of its level view: the pawn's yaw, once.
    $base = (Bearing $v.pos $v.s.gameMark)[0]
    if ($v.s.marks -eq 0) { Play (Record "$ready+aim@0@0:0.4,$ready+aim@0@0+rt:20"); Start-Sleep -Milliseconds 2600; $v = See; $base = (Bearing $v.pos $v.s.gameMark)[0] }
    $right = @(-[Math]::Sin($base * [Math]::PI / 180), [Math]::Cos($base * [Math]::PI / 180))
    # The aim from `pos` at the core, then the trigger held and let go in turn: the laser goes dark at each hit and takes only a new
    # squeeze once it is back. With dir (1 right, -1 left) a sidestep first.
    function Paint($pos, $core, [int]$dir) {
        $to = @(($pos[0] + $dir * 340 * $AsideS * $right[0]), ($pos[1] + $dir * 340 * $AsideS * $right[1]), $pos[2])
        $b = Bearing $to $core
        $a = "$ready+aim@$(F (Turn $base $b[0]))@$(F $b[1])"
        $side = if ($dir -gt 0) { 90 } else { 270 }
        $plan = if ($dir) { "$a+stick@$side@1:$(F $AsideS),$a`:0.2" } else { "$a`:0.3" }
        $plan += (@(1..8) | ForEach-Object { ",$a+rt:6,$a`:0.3" }) -join ''
        [pscustomobject]@{ file = (Record $plan); at = $to }
    }
    $hits = 0; $beams = 0; $dir = 1; $cut = 0; $result = 'time ran out'; $end = (Get-Date).AddSeconds($Seconds)
    Play (Paint $v.pos $v.core 0).file
    $aimed = Get-Date; $busy = $aimed.AddSeconds(2)
    $next = $null; $ticks = $v.s.beamTicks; $quiet = 9; $dark = $false
    while ((Get-Date) -lt $end) {
        $v = See
        if (-not $v.ok) { continue }
        Say (Line $v)
        if ($v.mode -ne 0 -or -not $v.s.held) {
            $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite'); $null = $stream.Seek($logFrom, 'Begin')
            $since = (New-Object IO.StreamReader($stream)).ReadToEnd(); $stream.Dispose()
            if ($since -match 'world ui: GameOver up') { $result = 'Shepard died'; break }
            $cut++
            if ($cut -eq 4) { Shot 'after' }
            if ($cut -ge 30) { $result = 'the laser is away and nobody died: the fight is over'; break }
            continue
        }
        $cut = 0
        if ($v.s.offline -and -not $dark) {
            $hits++; $next = $null
            Say "HIT $hits"
        }
        $dark = $v.s.offline
        # A new beam: ticks after a pause. The sidestep was made ready before it, the other way each time.
        $new = $v.s.beamTicks -gt $ticks -and $quiet -ge 1
        if ($v.s.beamTicks -gt $ticks) { $quiet = 0 } else { $quiet++ }
        $ticks = $v.s.beamTicks
        if ($new) {
            $beams++
            if (-not $next) { $next = Paint $v.pos $v.core $dir }
            Play $next.file
            Say "beam $beams`: aside $(if ($dir -gt 0) { 'right' } else { 'left' }), then paint"
            $dir = -$dir
            $aimed = Get-Date; $busy = $aimed.AddSeconds($AsideS + 2)
            $next = Paint $next.at $v.core $dir
            continue
        }
        if ((Get-Date) -lt $busy) { continue }
        # No picture here: a snapshot holds the loop for seconds, and the next beam then takes Shepard.
        if ($v.s.firing -and (Off $v) -lt $v.s.coreRadius / 100 * 0.8) {
            continue
        }
        # Off the core (the Reaper walked), or not firing: aim again from here.
        if (((Get-Date) - $aimed).TotalSeconds -ge 1.6) {
            Play (Paint $v.pos $v.core 0).file
            $aimed = Get-Date
            if (-not $next) { $next = Paint $v.pos $v.core $dir }
        }
    }
    Shot 'end'
    Say ("fight: {0}: {1} hits, {2} beams" -f $result, $hits, $beams)
    if ($result -notmatch 'over$') { $fails.Add('fight') }
}
& (Join-Path $W 'tools\replay.ps1') -Stop *>$null
Say $(if ($fails.Count) { "FAILED: $($fails -join ', ')" } else { "ok: $($Steps -join ', ')" })
Write-Host $out
if ($fails.Count) { exit 1 }

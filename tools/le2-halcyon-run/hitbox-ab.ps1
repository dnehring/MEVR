# SPDX-License-Identifier: MIT
# The hitbox A/B (lane BETA8, research/23 section 10.8.5, with lane BETA6's counting method): do the enemies' shots test the drawn
# body (slid with a real step) or the pawn? On any game with a fight going on around the player (ME3: me3-combat.ps1's troopers;
# ME2: an encounter that fires at him in the open; ME1: UNC20's mercenaries by tools/mako-start.ps1 and tools/power-arena.ps1 -Here
# -NoPowers -Row, inside a tools/fake-headset-session.ps1 run; ME1's shot is OnWeaponFired by default), this
# replays tracked hands at the chest with the head standing still for -HalfS seconds, then the head stepped -StepM metres to the
# right for -HalfS seconds (`make-walk-recording.py --plan stand:H,step@S@0:H --ease E --hands chest --pitch 0`, the sticks still:
# the pawn never moves, only the drawn body slides, game/BodyFollow); the next round the other way round (step first), so a fight
# that drifts doesn't favour a half. All the while the call trace (`mevr calltrace`, restarted every -WindowS seconds so its 600
# lines a trace never cap a busy fight) logs the enemies' fire functions and every TakeDamage; the halves are split by the log's own
# clock from the replay's start line (`test loop: replaying ...`). Per half: shots fired (the fire functions entered from anything
# but themselves), hits taken (the player's TakeDamage, the most derived one), a snapshot whose torso names the slide (bodySlideM),
# the hostiles near (`mevr cover pawns`). Verdict (hitbox-ab-common.ps1 Get-HitboxVerdict): 'drawn body' when the stepped half
# takes hits at half the standing rate or more, 'pawn' under a fifth.
#
#   tools\le2-halcyon-run\hitbox-ab.ps1 [-Holder <you>] [-Game LE1|LE2|LE3] [-Out <folder>] [-HalfS 15] [-StepM 0.6] [-EaseS 0.5]
#       [-Rounds 2] [-WindowS 5] [-StandEye <m>] [-Words takedamage,instantfire,fireammunition,processinstanthit] [-NoCoverOff]
#
# It never toggles `god` (a toggle: the fixture sets it; with god on the game still calls TakeDamage, research/23 10.8.5) and turns
# VR cover off for the run (`mevr cover off`, back `on` at the end; -NoCoverOff leaves it). ME2/ME3: an open stretch of -Holder
# (results in its session folder, hitbox-ab-<time>\); ME1: -Out (default %LOCALAPPDATA%\MEVR\hitbox-ab-<time>). Writes
# results.md, results.json, calls.txt (the traced lines), console.txt, the recordings. No save is written.
param(
    [string]$Holder = '',
    [ValidateSet('', 'LE1', 'LE2', 'LE3')][string]$Game = '',
    [string]$Out = '',
    [double]$HalfS = 15,
    [double]$StepM = 0.6,
    [double]$EaseS = 0.5,
    [int]$Rounds = 2,
    [double]$WindowS = 5,
    [double]$StandEye = 0,
    [string[]]$Words = @('takedamage', 'instantfire', 'fireammunition', 'processinstanthit'),
    # The functions a shot enters once (the sequels' script fire path; ME1's guns fire natively: pass what its trace shows).
    [string[]]$FireFunctions = @('InstantFire', 'FireAmmunition'),
    [switch]$NoCoverOff,
    [switch]$NoSnapshots
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
. (Join-Path $W 'tools\common.ps1')
. (Join-Path $PSScriptRoot 'hitbox-ab-common.ps1')
if ($Words.Count -eq 1 -and $Words[0] -match ',') { $Words = @($Words[0] -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ }) }
if ($FireFunctions.Count -eq 1 -and $FireFunctions[0] -match ',') { $FireFunctions = @($FireFunctions[0] -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ }) }

if (-not $Game) {
    $running = @(Get-Process MassEffect1, MassEffect2, MassEffect3 -ErrorAction SilentlyContinue)
    if ($running.Count -ne 1) { throw 'pass -Game: not exactly one game runs' }
    $Game = 'LE' + $running[0].ProcessName.Substring($running[0].ProcessName.Length - 1)
}
# ME1's guns fire natively: its script sees a shot as `BioPawn.OnWeaponFired` (every pawn's, the squad's too: lane BETA8's
# UNC20 runs, research/23 10.8.5), unless the caller named its own.
if ($Game -eq 'LE1' -and -not $PSBoundParameters.ContainsKey('FireFunctions')) { $FireFunctions = @('OnWeaponFired') }
if ($Game -eq 'LE1' -and -not $PSBoundParameters.ContainsKey('Words')) { $Words = @('takedamage', 'onweaponfired') }
if (-not $Out) {
    if ($Game -ne 'LE1') {
        $current = Join-Path $env:LOCALAPPDATA ('MEVR\sessions\{0}-current.json' -f $Game.ToLowerInvariant())
        if (-not (Test-Path -LiteralPath $current)) { throw "no $Game stretch is open: prep.ps1, launch.ps1, load.ps1 first (or pass -Out)" }
        $open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
        if ($Holder -and $open.holder -ne $Holder) { throw "the open $Game stretch is held by '$($open.holder)', not '$Holder'" }
        $Out = Join-Path $open.session ('hitbox-ab-' + (Get-Date -Format 'HHmmss'))
    } else {
        $Out = Join-Path $env:LOCALAPPDATA ('MEVR\hitbox-ab-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
    }
}
if (-not (Get-Process ('MassEffect' + $Game.Substring(2)) -ErrorAction SilentlyContinue)) { throw "$Game is not running" }
New-Item -ItemType Directory -Force $Out | Out-Null
$root = (Find-MELEInstall).Root
$log = Join-Path (Get-MELEBinDir $root $Game) ("Logs\{0}MEVR.log" -f $Game)
if (-not (Test-Path -LiteralPath $log)) { throw "no log at $log" }

function Note([string]$text) {
    $line = '{0} {1}' -f (Get-Date -Format 'HH:mm:ss.fff'), $text
    Add-Content -LiteralPath (Join-Path $Out 'lines.txt') -Value $line -Encoding utf8
    Write-Output $text
}
function Ask([string]$command, [int]$timeout = 10) {
    $result = Join-Path $MevrDataDir 'console.result'
    if (Test-Path -LiteralPath $result) { Remove-Item -LiteralPath $result -Force }
    $request = Write-MevrRequest 'console.request' $command
    $deadline = (Get-Date).AddSeconds($timeout)
    while ((Get-Date) -lt $deadline -and -not (Test-Path -LiteralPath $result)) { Start-Sleep -Milliseconds 50 }
    $text = ''
    if (Test-Path -LiteralPath $result) { Start-Sleep -Milliseconds 30; $text = [IO.File]::ReadAllText($result) }
    elseif (Test-Path -LiteralPath $request) { Remove-Item -LiteralPath $request -Force }
    Add-Content -LiteralPath (Join-Path $Out 'console.txt') -Value "> $command`n$text`n" -Encoding utf8
    return $text
}
function LogLines {
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return @($reader.ReadToEnd() -split "`r?`n") } finally { $reader.Close() }
}
function PlayerName {
    if ($Game -ne 'LE1') {
        $s = Ask 'mevr state'
        # `... pawn <Class> <path> at (...)`: the object's name is the path's last part
        if ($s -match 'world World \S+; pawn \S+ (\S+) at') { return ($Matches[1] -split '\.')[-1] }
    }
    $s = Ask 'mevr findplayer pawn'   # ME1 (`[0] <Class> <path>`)
    if ($s -match '\[0\] \S+ (\S+)') { return ($Matches[1] -split '\.')[-1] }
    throw "the player's pawn can't be named: $s"
}
function Replay([string]$file) {
    $request = Write-MevrRequest 'replay.request' ((Resolve-Path -LiteralPath $file).Path + ' inputs=1')
    $deadline = (Get-Date).AddSeconds(5)
    while ((Test-Path -LiteralPath $request) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 50 }
    if (Test-Path -LiteralPath $request) { throw 'the game did not take the replay request' }
}
function Recording([string]$plan, [string]$name) {
    $file = Join-Path $Out $name
    $args = @((Join-Path $W 'tools\make-walk-recording.py'), $file, '--plan', $plan, '--ease', $EaseS, '--hands', 'chest', '--pitch', '0')
    if ($StandEye -gt 0) { $args += @('--stand-eye', $StandEye) }
    $made = & python @args
    if ($LASTEXITCODE -ne 0) { throw "make-walk-recording.py failed: $made" }
    return $file
}

$player = PlayerName
Note ("{0}: the player's pawn {1}; {2} rounds of {3} s standing and {3} s stepped {4} m right (ease {5} s), traced: {6}" -f $Game, $player,
    $Rounds, $HalfS, $StepM, $EaseS, ($Words -join ' '))
if (-not $NoCoverOff) { Note (Ask 'mevr cover off') }
$hold = Recording 'stand:600' 'hold.mevrrec'
Replay $hold
Start-Sleep -Seconds 2
$halfRows = New-Object Collections.ArrayList   # (never $rounds: PowerShell's names ignore case, -Rounds is an [int])
$calls = New-Object Collections.ArrayList
try {
    for ($r = 0; $r -lt $Rounds; $r++) {
        $first = if ($r % 2 -eq 0) { 'stand' } else { 'step' }
        $standPart = 'stand:{0}' -f $HalfS
        $stepPart = 'step@{0}@0:{1}' -f $StepM, $HalfS
        $plan = if ($first -eq 'stand') { "$standPart,$stepPart,stand:600" } else { "$stepPart,$standPart,stand:600" }
        $file = Recording $plan ('round-{0}.mevrrec' -f $r)
        $hostiles = (Ask 'mevr cover pawns') -split "`r?`n" | Where-Object { $_ -match 'hostile' } | Select-Object -First 8
        foreach ($h in $hostiles) { Note "  $h" }
        $from = (LogLines).Count
        Replay $file
        $began = Get-Date
        $next = 0.0
        $shots = @()
        while (((Get-Date) - $began).TotalSeconds -lt 2 * $HalfS + 0.5) {
            $t = ((Get-Date) - $began).TotalSeconds
            if ($t -ge $next) { Ask ("mevr calltrace {0} {1}" -f ($WindowS + 1), ($Words -join ' ')) 5 | Out-Null; $next += $WindowS }
            foreach ($at in @((0.5 * $HalfS), (1.5 * $HalfS))) {
                if (-not $NoSnapshots -and $t -ge $at -and $shots -notcontains $at) {
                    $shots += $at
                    $null = Write-MevrRequest 'snapshot.request' ("count=1 interval=1 delay=0 tag=hitbox-{0}-{1}" -f $r, $(if (($at -lt $HalfS) -eq ($first -eq 'stand')) { 'stand' } else { 'step' }))
                }
            }
            Start-Sleep -Milliseconds 200
        }
        Ask 'mevr calltrace off' 5 | Out-Null
        Start-Sleep -Seconds 1
        $lines = @(LogLines)
        $mine = if ($lines.Count -gt $from) { $lines[$from..($lines.Count - 1)] } else { @() }
        $start = $null
        foreach ($l in $mine) { if ($l -match 'test loop: replaying ' -and $l -match [regex]::Escape([IO.Path]::GetFileName($file))) { $start = Get-HitboxLogTime $l; break } }
        if ($null -eq $start) { foreach ($l in $mine) { if ($l -match 'test loop: replaying ') { $start = Get-HitboxLogTime $l; break } } }
        if ($null -eq $start) { throw "round ${r}: the replay's start line isn't in the log" }
        $traced = @($mine | ForEach-Object { Read-HitboxCall $_ } | Where-Object { $_ })
        $mine | Where-Object { $_ -match 'call trace:' } | Add-Content -LiteralPath (Join-Path $Out 'calls.txt') -Encoding utf8
        $capped = @($mine | Where-Object { $_ -match 'call trace: \S+: 600 lines, ([1-9]\d*) more' }).Count
        foreach ($c in $traced) { [void]$calls.Add($c) }
        foreach ($h in (Get-HitboxHalves $start $HalfS $EaseS $first)) {
            $m = Measure-HitboxHalf $traced $h.from $h.to $player $FireFunctions
            $row = [pscustomobject]@{ round = $r; half = $h.half; from = $h.from; to = $h.to; seconds = [Math]::Round($m.seconds, 2); shots = $m.shots; hits = $m.hits
                otherHits = $m.otherHits; impacts = $m.impacts; calls = $m.calls; busiest = ($m.busiest -join ', '); capped = $capped }
            [void]$halfRows.Add($row)
            Note ("round {0} {1,-5}: {2} shots, {3} hits on {4}, {5} on others, {6} instant hits ({7} calls; {8})" -f $r, $h.half, $m.shots,
                $m.hits, $player, $m.otherHits, $m.impacts, $m.calls, ($m.busiest -join ', '))
        }
        if ($capped) { Note "  [verify] $capped trace window(s) hit the 600-line cap: shorter -WindowS or fewer -Words" }
        Replay $hold
        Start-Sleep -Seconds 2
    }
} finally {
    Ask 'mevr calltrace off' 5 | Out-Null
    if (-not $NoCoverOff) { Note (Ask 'mevr cover on') }
}
# The snapshots' slide, by tag.
$slides = @()
$snapDir = Join-Path $MevrDataDir 'snapshots'
foreach ($f in @(Get-ChildItem -LiteralPath $snapDir -Filter '*.json' -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge (Get-Item -LiteralPath $Out).CreationTime })) {
    try { $j = Get-Content -LiteralPath $f.FullName -Raw | ConvertFrom-Json } catch { continue }
    if ($j.tag -notlike 'hitbox-*') { continue }
    $slides += [pscustomobject]@{ tag = $j.tag; file = $f.Name; bodySlideM = (Find-HitboxSlide $j) }
}
foreach ($s in $slides) { Note ("snapshot {0}: the body slid {1} m ({2})" -f $s.tag, $(if ($null -ne $s.bodySlideM) { '{0:0.00}' -f $s.bodySlideM } else { '?' }), $s.file) }
$sum = { param($half, $what) ($halfRows | Where-Object { $_.half -eq $half } | Measure-Object -Property $what -Sum).Sum }
$v = Get-HitboxVerdict (& $sum 'stand' 'shots') (& $sum 'stand' 'hits') (& $sum 'step' 'shots') (& $sum 'step' 'hits')
Note ("verdict: {0} ({1})" -f $v.verdict, $v.why)
[pscustomobject]@{ game = $Game; player = $player; halfS = $HalfS; stepM = $StepM; rounds = $halfRows; slides = $slides; verdict = $v } |
    ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $Out 'results.json') -Encoding utf8
$md = @("# Hitbox A/B ($Game)", '', ("Verdict: **{0}** ({1})" -f $v.verdict, $v.why), '', '| Round | Half | Seconds | Shots | Hits | Others hit | Instant hits | Busiest |',
    '|---|---|---|---|---|---|---|---|')
foreach ($row in $halfRows) { $md += ('| {0} | {1} | {2} | {3} | {4} | {5} | {6} | {7} |' -f $row.round, $row.half, $row.seconds, $row.shots, $row.hits, $row.otherHits, $row.impacts, $row.busiest) }
$md += ''
foreach ($s in $slides) { $md += ('- snapshot {0}: bodySlideM {1} ({2})' -f $s.tag, $s.bodySlideM, $s.file) }
$md | Set-Content -LiteralPath (Join-Path $Out 'results.md') -Encoding utf8
Note "results in $Out"

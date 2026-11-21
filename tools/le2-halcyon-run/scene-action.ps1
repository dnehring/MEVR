# SPDX-License-Identifier: MIT
# A scene action on ME2 or ME3 by script on the fake headset (research/75-scene-actions.md; game/SceneAction): with a stretch open
# (prep.ps1, launch.ps1, load.ps1) and Shepard where the scene plays, the world mode on, the scene's start fired, the prop's place
# read (`mevr action where`), a replay generated that reaches for it, grips, brings it to the mouth tipped toward the face, holds,
# lowers and lets go (tools/make-action-recording.py, replayed with its inputs), snapshots on the way, the mod's lines collected.
#
#   tools\le2-halcyon-run\scene-action.ps1 -Holder <you> [-Game LE2|LE3] -Start fire:<Class>:<text> [-StartInput 0] [-Fires 1]
#       [-Mode drink|reach|none|console] [-BAt <s>] [-Seconds 30] [-Tag what] [-Before 'console line', ...] [-Stances]
#       [-Yaw <deg right>] [-Pitch <deg down>]
#
# -Mode drink     the whole drink by the replayed right hand (make-action-recording.py --mode drink)
# -Mode reach     reach and squeeze, hold, let go at the bar (the put-back), then the offer runs on
# -Mode none      the hands at the chest, never squeezing: offerS runs out, the scene ends at once without the drink
# -Mode console   no replay of the grip: `mevr action grab`, `complete` and a put-down by `cancel`-free release (the console's steps)
# -BAt <s>        the right controller's B held 0.2 s that far into the replay (the cancel test)
# -Fires <n>      the start fired n times 1.5 s apart before the replay (ME3's first fire after the ride plays nothing)
# -Yaw, -Pitch    the replayed head turned right and down (make-action-recording.py --yaw/--pitch): -Yaw defaults to the prop's
#                 own direction (from `mevr action where`), -Pitch to 30, so the snapshots show the prop on the bar and the hand
# Results: the stretch's session folder, action-<tag>-<time>\ (steer.txt, console.txt, lines.txt: `scene action:` and
# `conversation world:` lines; the snapshots' names; findings.txt with -Stances).
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE3',
    [Parameter(Mandatory)][string]$Start,
    [int]$StartInput = 0,
    [int]$Fires = 1,
    [ValidateSet('drink', 'reach', 'none', 'console')][string]$Mode = 'drink',
    [double]$BAt = -1.0,
    [double]$Seconds = 30,
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'action',
    [string[]]$Before = @(),
    [double[]]$ShotsAt = @(1.0, 3.6, 5.8, 9.0),
    [double]$Yaw = [double]::NaN,
    [double]$Pitch = 30,
    [switch]$Stances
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
$out = Join-Path $open.session ('action-' + $Tag + '-' + (Get-Date -Format 'HHmmss'))
Steer-Init -Out $out -Hands chest
$bin = Get-MELEBinDir (Find-MELEInstall).Root $Game
$log = Join-Path $bin ('Logs\{0}MEVR.log' -f $Game)
function ReadLines([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return @() }
    $s = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite,Delete')
    try { return @((New-Object IO.StreamReader($s)).ReadToEnd() -split "`r?`n") } finally { $s.Dispose() }
}
$from = (ReadLines $log).Count
$started = Get-Date
Steer-Note ("scene action on {0}: start {1}, mode {2}" -f $name, $Start, $Mode)
Steer-Note ('world: ' + (Steer-Ask 'mevr convo world on').Trim())
if ($Stances) { Steer-Note ('stances: ' + (Steer-Ask 'mevr convo stances on').Trim()) }
Steer-Note ('action: ' + (Steer-Ask 'mevr action status').Trim())
Steer-Hold
Start-Sleep -Seconds 1
try {
    foreach ($line in $Before) {
        if ($line -match '^sleep:(\d+)$') { Start-Sleep -Seconds ([int]$Matches[1]); continue }
        Steer-Note ("before: {0}: {1}" -f $line, (Steer-Ask $line).Trim())
        Start-Sleep -Milliseconds 1500
    }
    if ($Start -notmatch '^fire:([A-Za-z0-9_.]+):(.*)$') { throw '-Start: fire:<Class>:<text>' }
    $class, $text = $Matches[1], $Matches[2]
    for ($i = 0; $i -lt $Fires; $i++) {
        if ($i -gt 0) { Start-Sleep -Milliseconds 1500 }
        Steer-Note ('instances: ' + (Steer-Ask ("mevr instances {0} {1}" -f $class, $text)).Trim())
        Steer-Note ('activate: ' + (Steer-Ask "mevr activate 0 $StartInput").Trim())
    }
    # The offer: the matinee held, the prop where it stands.
    $where = ''
    Start-Sleep -Seconds 2  # the offer holds the matinee up to 1 s in, then brings the prop within reach
    $deadline = (Get-Date).AddSeconds(6)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 400
        $where = (Steer-Ask 'mevr action where').Trim()
        if ($where -match 'prop (-?[\d.]+,-?[\d.]+,-?[\d.]+) mouth (-?[\d.]+,-?[\d.]+,-?[\d.]+)' -and $where -notmatch 'no action now') { break }
    }
    Steer-Note ('where: ' + $where)
    Steer-Note ('status: ' + (Steer-Ask 'mevr action status').Trim())
    $prop = $null; $mouth = $null
    if ($where -match 'prop (-?[\d.]+,-?[\d.]+,-?[\d.]+) mouth (-?[\d.]+,-?[\d.]+,-?[\d.]+)') { $prop = $Matches[1]; $mouth = $Matches[2] }
    $t0 = Get-Date
    if ($Mode -eq 'console') {
        Steer-Snapshot "$Tag-offer"
        Start-Sleep -Seconds 2
        Steer-Note ('grab: ' + (Steer-Ask 'mevr action grab').Trim())
        Start-Sleep -Seconds 1
        Steer-Note ('status: ' + (Steer-Ask 'mevr action status').Trim())
        Steer-Snapshot "$Tag-held"
        Start-Sleep -Seconds 1
        Steer-Note ('complete: ' + (Steer-Ask 'mevr action complete').Trim())
        Start-Sleep -Seconds 1
        Steer-Note ('status: ' + (Steer-Ask 'mevr action status').Trim())
        Steer-Snapshot "$Tag-done"
    } elseif ($prop) {
        $rec = Join-Path $out 'action.mevrrec'
        $yawHere = $Yaw
        if ([double]::IsNaN($yawHere)) {
            $xyz = @($prop -split ',' | ForEach-Object { [double]$_ })
            $yawHere = [math]::Round([math]::Atan2($xyz[0], -$xyz[2]) * 180.0 / [math]::PI, 1)
        }
        $made = & python (Join-Path $script:SteerRoot 'tools\make-action-recording.py') $rec --prop $prop --mouth $mouth --mode $Mode --b-at $BAt --seconds ($Seconds + 600) --yaw $yawHere --pitch $Pitch
        Steer-Note ('recording: ' + ($made -join ' '))
        $request = Write-MevrRequest 'replay.request' ((Resolve-Path -LiteralPath $rec).Path + ' inputs=1')
        $wait = (Get-Date).AddSeconds(5)
        while ((Test-Path -LiteralPath $request) -and (Get-Date) -lt $wait) { Start-Sleep -Milliseconds 50 }
        $t0 = Get-Date
        foreach ($at in $ShotsAt) {
            $left = $at - ((Get-Date) - $t0).TotalSeconds
            if ($left -gt 0) { Start-Sleep -Milliseconds ([int]($left * 1000)) }
            Steer-Note ('status: ' + (Steer-Ask 'mevr action status').Trim())
            Steer-Snapshot ("{0}-{1:0.0}s" -f $Tag, $at)
        }
    } else {
        Steer-Note 'no prop place: nothing replayed'
    }
    $deadline = $t0.AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 2
        Steer-Note ('status: ' + (Steer-Ask 'mevr action status').Trim() + ' | ' + (Steer-Ask 'mevr state').Trim())
    }
} finally {
    Steer-Hold
    if ($Stances) { Steer-Note ('stances back: ' + (Steer-Ask 'mevr convo stances auto').Trim()) }
    $lines = @(ReadLines $log | Select-Object -Skip $from | Select-String 'scene action:|conversation world:|console: mevr action' | ForEach-Object { $_.Line })
    Set-Content -LiteralPath (Join-Path $out 'lines.txt') -Value $lines -Encoding utf8
    Steer-Snapshots -Since $started | Out-Null
    Steer-Note ("lines: {0} -> {1}" -f $lines.Count, (Join-Path $out 'lines.txt'))
    if ($Stances) {
        $since = $started.ToString('yyyy-MM-ddTHH:mm:ss')
        $stance = Join-Path $script:SteerRoot 'tools\conversation-stance.py'
        $judged = @(& python -I $stance --findings --since $since 2>&1)
        Set-Content -LiteralPath (Join-Path $out 'findings.txt') -Value $judged -Encoding utf8
        Steer-Note ("findings: {0}" -f (($judged | Select-String 'findings$' | Select-Object -Last 1) -join ''))
    }
}

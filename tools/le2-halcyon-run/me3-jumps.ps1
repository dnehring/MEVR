# SPDX-License-Identifier: MIT
# The game's own test jumps (a mission script's SeqEvent_Console events, fired with the console's `ce <name>`): they put Shepard and
# the level's streaming at a part of a mission no save reaches (the final mission, the rides on the moving guns, Mars' gondola).
# `python tools/mission-saves.py jumps <map>` lists a mission's. With an ME3 renderer-preview stretch open (prep.ps1, launch.ps1):
#
#   tools\le2-halcyon-run\me3-jumps.ps1 -Holder <you> -Start open:BioP_End001 -Jumps ruins1,ruins8 [-WatchS 25] [-Tag a]
#   tools\le2-halcyon-run\me3-jumps.ps1 -Holder <you> -Start BioP_Gth002:7 -Jumps chase -Gun -WatchS 60
#
# -Start: a mission save (<map>:<number>, tools/mission-saves.py) or open:<map> (the console's own open: the squad selection is
#   confirmed as it stands and the briefing's wheels answered, as mounted-gun.ps1 does); `none` keeps the world that runs.
# -Gun: once the level puts the player on a gun (game mode 1), the replayed hands reach its grips, hold them, fire with the right
#   trigger and let go (a moving gun must keep the player: research/le3-mounted-guns.md section 15).
# -Trace: with -Gun, `mevr mountgun bodytrace` for 30 s from the moment the gun is manned.
# -Stream: packages streamed in before the first jump (a jump lives in a level package). Start from a save outside any scene:
#   a jump out of a conversation leaves the scene's black screen up, a black panel ahead (research/69 item 21).
# -EndCutscene: a jump out of a mission's opening scene keeps the game in its cutscene mode (London): once the jump's place
#   shows, the mode is switched off through the loaded BioSeqAct_BioToggleCinematicMode actions (input 1), the jump first. Ended before
#   the jump, London starts its opening again. Only in game mode 10: a jump during the opening's movie (8) stays in the movie.
#   London has not been brought to a fight this way yet (research/135 section 6).
# -Burst: with -Gun, that many pictures a second apart instead of the hands (a ride's effects).
# After each jump the world, the gun and the packages showing are asked every 5 s and a picture taken every 10 s, the hands hanging
# at the sides. Results: jumps-<tag>-<time>\ in the stretch's session folder (console.txt, watch.csv, snapshots.txt).
param(
    [Parameter(Mandatory)][string]$Holder,
    [Parameter(Mandatory)][string]$Start,
    [string[]]$Jumps = @(),
    [ValidateRange(5, 300)][int]$WatchS = 25,
    [string[]]$Stream = @(),
    [switch]$EndCutscene,
    [ValidateRange(0, 40)][int]$Burst = 0,
    [switch]$Trace,
    [switch]$Gun,
    [string]$Tag = 'a'
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open: prep.ps1 and launch.ps1 first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw 'ME3 is not running' }
$out = Join-Path $open.session ("jumps-$Tag-" + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value ((Get-Date -Format 'HH:mm:ss.fff') + " > $command`n$joined`n")
    return $joined
}
function Snap([string]$name) {
    $r = try { & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\snapshot.ps1') -Tag "$Tag-$name" 2>$null } catch { "snapshot: $_" }
    Add-Content -LiteralPath (Join-Path $out 'snapshots.txt') -Value ((Get-Date -Format 'HH:mm:ss.fff') + " $name`n" + (($r | Out-String).Trim()) + "`n")
}
function Replay([string]$path, [switch]$Loop) {
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $W 'tools\replay.ps1'), '-Path', $path, '-Inputs')
    if ($Loop) { $a += '-Loop' }
    & powershell @a | Out-Null
}
function StopReplay { & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Stop | Out-Null }
function Make([string]$path, [string]$plan, [string]$hands) {
    $r = & python (Join-Path $W 'tools\make-walk-recording.py') $path --hands $hands --plan $plan 2>&1
    Add-Content -LiteralPath (Join-Path $out 'recording.txt') -Value (($r | Out-String).Trim())
    if (-not (Test-Path -LiteralPath $path)) { throw "no recording: $r" }
}
function World {
    $s = Ask 'mevr state'
    $now = [ordered]@{ mode = -99; x = $null; y = $null; z = $null; pawn = '' }
    if ($s -match 'pawn (\S+) \S+ at \((-?\d+), (-?\d+), (-?\d+)\); game mode (-?\d+)') {
        $now.pawn = $Matches[1]; $now.x = [int]$Matches[2]; $now.y = [int]$Matches[3]; $now.z = [int]$Matches[4]; $now.mode = [int]$Matches[5]
    }
    return $now
}
function WaitMode([int]$want, [int]$seconds, [string]$what) {
    $until = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $until) {
        $m = (World).mode
        if ($m -eq $want) { return }
        if ($m -eq 7) { foreach ($p in 0..5) { if ((Ask "mevr convo pick $p") -match 'picked') { break } } }  # a briefing's wheel
        Start-Sleep -Seconds 3
    }
    throw "timed out after $seconds s waiting for $what (see $out\console.txt)"
}
# The hands on the gun's grips, held, fired, let go; the player must still be on the gun after it.
function Use-Gun([string]$name) {
    # The manned gun's own handles in tracking space (left, right): `near` lists only guns nobody mans.
    if ((Ask 'mevr mountgun status') -notmatch '"handlesTracking":\[\[([-\d.,]+)\],\[([-\d.,]+)\]\]') { Write-Host "$name`: no grips in tracking space (see console.txt)"; return }
    $l = $Matches[1] -replace ',', '@'
    $r = $Matches[2] -replace ',', '@'
    $rec = Join-Path $out "$name-grips.mevrrec"
    Make $rec "stand:1,lat@$l+rat@${r}:2,lat@$l+rat@$r+lgrip+grip:8,lat@$l+rat@$r+lgrip+grip+rt:6,lat@$l+rat@${r}:6,stand:6" 'view'
    StopReplay
    Replay $rec
    # Replay returns about 9 s into the recording (mounted-gun-use.ps1): held 3-11 s, fired 11-17 s, let go after. The Rannoch
    # chase is over 27 s after the gun is manned, so nothing waits longer than it must.
    $t1 = Get-Date
    foreach ($step in @(@('held', 0), @('firing', 3), @('let-go', 9))) {
        $k = $step[0]
        $left = $step[1] - ((Get-Date) - $t1).TotalSeconds
        if ($left -gt 0) { Start-Sleep -Milliseconds ([int]($left * 1000)) }
        Snap "$name-$k"
        Ask 'mevr mountgun status' | Out-Null
        $now = World
        Write-Host ("{0} {1}: game mode {2} at ({3}, {4}, {5})" -f $name, $k, $now.mode, $now.x, $now.y, $now.z)
    }
}

$rest = Join-Path $out 'rest.mevrrec'
Make $rest 'stand:600' 'sides'
if ($Start -like 'open:*') {
    $map = $Start.Substring(5)
    Ask "open $map" | Out-Null
    WaitMode 9 150 "$map's squad selection (game mode 9)"
    Start-Sleep -Seconds 3
    Ask 'mevr omni party' | Out-Null
    Start-Sleep -Seconds 6
    Ask 'mevr omni close' | Out-Null
    # The mission's own start (its opening scene) must be running before a jump: the same world twice, 5 s apart, no loading screen.
    $until = (Get-Date).AddSeconds(90)
    $steady = 0
    while ($steady -lt 2 -and (Get-Date) -lt $until) {
        Start-Sleep -Seconds 5
        $now = World
        if ($now.mode -notin @(-99, 8, 9) -and ($now.x -or $now.y)) { $steady++ } else { $steady = 0 }
    }
    Ask 'god' | Out-Null
} elseif ($Start -ne 'none') {
    $map, $number = $Start -split ':'
    $r = & (Join-Path $PSScriptRoot 'mission-saves.ps1') -Holder $Holder -Map $map -Only ([int]$number) -NoSnapshot
    $r | Out-File (Join-Path $out 'load.txt')
    Write-Host ($r | Select-Object -First 1)
}
Replay $rest -Loop
# A jump lives in a level package: one that isn't loaded yet is streamed in first.
foreach ($p in $Stream) { Ask "mevr mountgun stream $p" | Out-Null }
if ($Stream.Count) { Start-Sleep -Seconds 12; try { WaitMode 0 60 "the streamed part to give the player control" } catch { Write-Host "$_" } }
$began = Get-Date
$rows = @()
foreach ($jump in $(if ($Jumps.Count) { $Jumps } else { @('') })) {
    $name = if ($jump) { $jump } else { 'start' }
    $before = World
    if ($jump) { Ask "ce $jump" | Out-Null }
    if ($jump -and $EndCutscene) {
        Start-Sleep -Seconds 8
        if ((World).mode -eq 10) {
            $n = @((Ask 'mevr instances SFXGame.BioSeqAct_BioToggleCinematicMode') -split "`n" | Where-Object { $_ -match '^\[\d+\] ' }).Count
            for ($i = 0; $i -lt $n -and (World).mode -eq 10; $i++) { Ask "mevr activate $i 1" | Out-Null; Start-Sleep -Seconds 1 }
            Write-Host "$name`: $i of $n cutscene switches turned off, game mode now $((World).mode)"
        }
    }
    $t0 = Get-Date
    $used = $false
    $shot = 0
    while (((Get-Date) - $t0).TotalSeconds -lt $WatchS) {
        if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw "ME3 is gone after $name" }
        $now = World
        $shown = if ($Gun -and -not $used) { @() } else { @((Ask 'mevr stream chunks') -split "`n" | Where-Object { $_ -match 'visible=1' } | ForEach-Object { ($_ -split ' ')[0] }) }
        $rows += [pscustomobject]@{ t = [Math]::Round(((Get-Date) - $began).TotalSeconds, 1); jump = $name; mode = $now.mode; x = $now.x; y = $now.y; z = $now.z; shown = ($shown -join ' ') }
        if ($now.mode -eq 7) { foreach ($p in 0..5) { if ((Ask "mevr convo pick $p") -match 'picked') { break } } }
        if ($Gun -and -not $used -and $now.mode -eq 1) {
            $used = $true
            if ($Trace) { Ask "mevr mountgun bodytrace 30 $Tag" | Out-Null }
            if ($Burst) {
                & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\snapshot.ps1') -Count $Burst -Interval 1 -Tag "$Tag-burst" 2>&1 |
                    Out-File (Join-Path $out 'burst.txt')
                continue
            }
            Start-Sleep -Seconds 1   # a script's possession seats the view at once (the handles are asked after it)
            Use-Gun $name
            StopReplay
            Replay $rest -Loop
        }
        if (((Get-Date) - $t0).TotalSeconds -ge 10 * $shot + 4 -and ($used -or -not $Gun)) { Snap "$name-$shot"; $shot++ }
        Start-Sleep -Milliseconds $(if ($Gun -and -not $used) { 300 } else { 2000 })
    }
    $last = $rows[-1]
    $moved = if ($null -ne $before.x -and $null -ne $last.x) { [Math]::Round([Math]::Sqrt([Math]::Pow($last.x - $before.x, 2) + [Math]::Pow($last.y - $before.y, 2)) / 100, 0) } else { -1 }
    Write-Host ("{0,-14} game mode {1}, {2} m from before it, at ({3}, {4}, {5}); modes seen {6}; showing {7}" -f $name, $last.mode, $moved, $last.x, $last.y,
        $last.z, ((@($rows | Where-Object jump -eq $name).mode | Select-Object -Unique) -join ','), ((($last.shown -split ' ') | Where-Object { $_ -match 'BioD_' } | Select-Object -First 6) -join ' '))
}
StopReplay
$rows | Export-Csv -LiteralPath (Join-Path $out 'watch.csv')
Write-Host "results: $out"

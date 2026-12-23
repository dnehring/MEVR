# SPDX-License-Identifier: MIT
# ME3's Atlas as the player pilots it in VR, by script (trilogy plan T35, research/135): with an ME3 stretch open and a save
# loaded beside an empty Atlas (tools/mission-saves.py: BioP_OmgJck 1600), replayed controllers do what a player does: A at the
# Atlas, look left and down, back up, strafe both ways, turn, strafe again, fire, the left trigger, melee (B), and out with Y.
# After each step it notes the game mode (2 in the Atlas), the pawn, its place and the way it went, and the view's steps take a
# snapshot. Judged: boarded (and on the first A), the strafes against each other, never thrown out, on foot again. What the
# eyes and the guns do is read off the snapshots and the log. Results in the stretch's session folder, atlas-<tag>-<time>\.
#
#   tools\le2-halcyon-run\atlas-use.ps1 -Holder <you> [-Find Atlas] [-Tag a] [-NoPlace] [-StayIn] [-BoardOnly]
#
# -NoPlace: Shepard already stands within reach. -StayIn: don't get out at the end. -BoardOnly: only get in and stay in.
param(
    [Parameter(Mandatory)][string]$Holder,
    [string]$Find = 'Atlas',
    [double]$SearchM = 60,
    [double]$StandM = 1.9,   # the game's use reach: at 2.9 m from it A does nothing (2026-12-21)
    [string]$Tag = 'a',
    [switch]$NoPlace,
    [switch]$StayIn,
    [switch]$BoardOnly
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open: prep.ps1, launch.ps1, a save beside an Atlas first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw 'ME3 is not running' }
$out = Join-Path $open.session ("atlas-$Tag-" + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value ((Get-Date -Format 'HH:mm:ss.fff') + " > $command`n$joined`n")
    return $joined
}
function Read-State {
    $text = Ask 'mevr state'
    if ($text -notmatch 'pawn (\S+) .*? at \((-?\d+), (-?\d+), (-?\d+)\); game mode (-?\d+)') { return $null }
    return [pscustomobject]@{ pawn = $Matches[1]; x = [double]$Matches[2]; y = [double]$Matches[3]; z = [double]$Matches[4]; mode = [int]$Matches[5] }
}
function Step([string]$name, [string]$plan, [double]$seconds, [switch]$NoSnap) {
    $file = Join-Path $out "$name.mevrrec"
    & python (Join-Path $W 'tools\make-walk-recording.py') $file --hands view --plan "$plan,stand:30" | Out-Null
    $before = Read-State
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $file -Inputs | Out-Null
    Start-Sleep -Milliseconds ([int]($seconds * 1000))
    $after = Read-State
    if (-not $NoSnap) { & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\snapshot.ps1') -Tag "atlas-$Tag-$name" 2>$null | Add-Content -LiteralPath (Join-Path $out 'snapshots.txt') }
    $moved = 0.0; $heading = $null
    if ($before -and $after) {
        $dx = $after.x - $before.x; $dy = $after.y - $before.y
        $moved = [Math]::Round([Math]::Sqrt($dx * $dx + $dy * $dy) / 100, 2)
        if ($moved -gt 0.3) { $heading = [Math]::Round([Math]::Atan2($dy, $dx) * 180 / [Math]::PI) }   # the way it went, degrees
    }
    $row = [pscustomobject]@{ step = $name; mode = $after.mode; pawn = $after.pawn; movedM = $moved; heading = $heading }
    $rows.Add($row)
    Write-Output ('{0,-9} mode {1} {2} moved {3} m, heading {4}' -f $name, $row.mode, $row.pawn, $moved, $heading)
}

$rows = New-Object Collections.Generic.List[object]
$start = Read-State
if (-not $start) { throw 'no state from the game' }
# `mevr instances` lists the archetypes too (at 0 0 0): only the pawns of a loaded world count, the nearest first.
$list = Ask 'mevr instances SFXGame.SFXPawn'
if ($list -notmatch '\d+ instances') { throw "the game did not list its pawns: $list" }
$found = @([regex]::Matches($list, '\] (SFXPawn_\S+) (\S+\.TheWorld\.\S+) at (-?\d+) (-?\d+) (-?\d+)') | Where-Object { $_.Groups[1].Value -match $Find } | ForEach-Object {
        $dx = [double]$_.Groups[3].Value - $start.x; $dy = [double]$_.Groups[4].Value - $start.y
        [pscustomobject]@{ name = $_.Groups[2].Value; x = [double]$_.Groups[3].Value; y = [double]$_.Groups[4].Value; m = [Math]::Sqrt($dx * $dx + $dy * $dy) / 100 }
    } | Sort-Object m)
if (-not $found.Count -or $found[0].m -gt $SearchM) { throw "no '$Find' within $SearchM m (the world has $($found.Count))" }
$atlas = $found[0]
Write-Output ('the Atlas: {0}, {1:0.0} m away' -f $atlas.name, $atlas.m)
if (-not $NoPlace) {
    # Beside it, on the side Shepard already stands on, facing it.
    $ax = $atlas.x; $ay = $atlas.y
    $dx = $start.x - $ax; $dy = $start.y - $ay; $flat = [Math]::Max(1, [Math]::Sqrt($dx * $dx + $dy * $dy))
    $yaw = [int]([Math]::Atan2(-$dy, -$dx) / [Math]::PI * 32768)
    $own = [regex]::Match($list, '\[(\d+)\] ' + [regex]::Escape($start.pawn) + ' \S+\.TheWorld\.')   # `mevr setloc` numbers the last listing
    if (-not $own.Success) { throw "Shepard's pawn is not in the listing" }
    Ask ('mevr setloc {0} {1:0} {2:0} {3:0}' -f $own.Groups[1].Value, ($ax + $dx / $flat * $StandM * 100), ($ay + $dy / $flat * $StandM * 100), $start.z) | Out-Null
    Ask "set SFXPlayerController Rotation (Pitch=0,Yaw=$yaw,Roll=0)" | Out-Null
    Start-Sleep -Seconds 1
}
Step 'before' 'stand:1' 1.5 -NoSnap
. (Join-Path $W 'tools\owner-calibration.ps1')
if (Close-FirstRunMenuLe2 $out 'LE3') { Write-Output 'the first-run controller guide was open (the game paused): closed with B' }
Step 'enter' 'stand:1,a:0.25' 5
$firstA = $rows[$rows.Count - 1].mode -eq 2
if (-not $firstA) { Step 'enter2' 'stand:1,a:0.25' 5 }
$in = $rows[$rows.Count - 1].mode -eq 2
if ($in -and -not $BoardOnly) {
    # The head: held turned while the snapshot is taken, then ahead again.
    Step 'lookleft' 'look@-40@0:25' 1
    Step 'lookdown' 'look@0@-30:25' 1
    # Backwards first: the player walked up to it, so the way back is open (a wall ahead slid the first run's walk).
    Step 'back' 'stand:0.3,stick@180:2.5' 3.5 -NoSnap
    Step 'right' 'stand:0.3,stick@90:1.5' 2.5 -NoSnap
    Step 'left' 'stand:0.3,stick@-90:1.5' 2.5 -NoSnap
    Ask 'mevr reticles' | Out-Null   # seated: the game's own crosshair (its alpha, the Atlas's gun)
    Step 'turn' 'stand:0.3,stand+turn@0.8:1.5' 2.5
    Step 'right2' 'stand:0.3,stick@90:1.5' 2.5 -NoSnap
    Step 'fire' 'stand:0.3,rt:12' 1
    Step 'lt' 'stand:0.3,lt:0.6' 0.8
    Step 'melee' 'stand:0.3,b:0.2' 0.8
    if (-not $StayIn) { Step 'leave' 'stand:0.3,y:0.25' 6 }   # Y: the cockpit's own Exit prompt
}
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Stop | Out-Null
if (-not $BoardOnly) { Ask 'mevr reticles' | Out-Null }
$rows | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $out 'steps.json') -Encoding utf8

$by = @{}; foreach ($r in $rows) { $by[$r.step] = $r }
function Off($a, $b) { if ($null -eq $a -or $null -eq $b) { return $null }; return ((($b - $a + 540) % 360 + 360) % 360) - 180 }   # b against a, -180..180
$checks = [ordered]@{ entered = $in; firstA = $firstA }
if ($in -and -not $BoardOnly) {
    $checks.walked = $by.back.movedM -gt 1
    # The two strafes against each other, not against the walk back: the squad stands behind and bends that one (2026-12-21).
    $across = Off $by.right.heading $by.left.heading
    $checks.strafed = $null -ne $across -and [Math]::Abs($across) -gt 150
    $turned = Off $by.right.heading $by.right2.heading
    $checks.turned = $null -ne $turned -and $turned -gt 10   # the same stick after the right stick's turn walks another way
    $checks.stayedIn = @($rows | Where-Object { $_.step -notin 'before', 'enter', 'enter2', 'leave' -and $_.mode -ne 2 }).Count -eq 0
    if (-not $StayIn) { $checks.left = $by.leave.mode -eq 0 -and $by.leave.pawn -match 'Player' }
}
$checks | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $out 'checks.json') -Encoding utf8
Write-Output (($checks.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" }) -join ' ')
Write-Output "results: $out"

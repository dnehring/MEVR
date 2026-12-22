# SPDX-License-Identifier: MIT
# ME3's Atlas as the player pilots it in VR, by script (trilogy plan T35, research/135): with an ME3 stretch open and a save
# loaded beside an empty Atlas (tools/mission-saves.py: Grissom's BioD_OmgJck_600DockBay start, Cat004's hangar), replayed
# controllers do what a player does: A at the Atlas, look around, walk, strafe, turn, fire, the left trigger, melee (B), Y,
# and out again. After each step it notes the game mode (2 in the Atlas), the pawn and its place, and
# takes a snapshot. Judged at the end: it was entered and left, the stick walked it, the right stick turned it (the way it walks
# before and after) and Shepard was back on foot; what the eyes and the guns do is read off the snapshots and the log. Results in the stretch's session folder, atlas-<tag>-<time>\.
#
#   tools\le2-halcyon-run\atlas-use.ps1 -Holder <you> [-Find AtlasUnmanned] [-Tag a] [-NoPlace] [-StayIn]
#
# -NoPlace: Shepard already stands within reach. -StayIn: don't get out at the end.
param(
    [Parameter(Mandatory)][string]$Holder,
    [string]$Find = 'Atlas',
    [double]$SearchM = 60,
    [double]$StandM = 2.6,
    [string]$Tag = 'a',
    [switch]$NoPlace,
    [switch]$StayIn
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
$near = Ask ("mevr near {0} {1} {2} {3} {4}" -f $start.x, $start.y, $start.z, ($SearchM * 100), $Find)
$atlas = [regex]::Match($near, '\((-?\d+), (-?\d+), (-?\d+)\)\s+SFXPawn_\S*Atlas\S*')
if (-not $atlas.Success) { throw "no Atlas within $SearchM m: $($near.Split("`n")[0])" }
Write-Output "the Atlas: $($atlas.Value)"
if (-not $NoPlace) {
    # Beside it, on the side Shepard already stands on, facing it.
    $ax = [double]$atlas.Groups[1].Value; $ay = [double]$atlas.Groups[2].Value
    $dx = $start.x - $ax; $dy = $start.y - $ay; $flat = [Math]::Max(1, [Math]::Sqrt($dx * $dx + $dy * $dy))
    $yaw = [int]([Math]::Atan2(-$dy, -$dx) / [Math]::PI * 32768)
    Ask ("mevr instances {0}" -f ($start.pawn -replace '_\d+$', '')) | Out-Null   # `mevr setloc 0` is the first of them: the player's
    Ask ('mevr setloc 0 {0:0} {1:0} {2:0}' -f ($ax + $dx / $flat * $StandM * 100), ($ay + $dy / $flat * $StandM * 100), $start.z) | Out-Null
    Ask "set SFXPlayerController Rotation (Pitch=0,Yaw=$yaw,Roll=0)" | Out-Null
    Start-Sleep -Seconds 1
}
Step 'before' 'stand:1' 1.5
Step 'enter' 'stand:1,a:0.25' 7
if ($rows[$rows.Count - 1].mode -ne 2) { Step 'enter2' 'stand:1,a:0.25' 7 }
$in = $rows[$rows.Count - 1].mode -eq 2
if ($in) {
    Step 'look' 'look@40@0:6' 3
    Step 'walk' 'stand:0.5,forward:3' 4.5
    Step 'strafe' 'stand:0.5,stick@90:2' 3.5
    Step 'turn' 'stand:0.5,stand+turn@0.8:1.5' 3
    Step 'walk2' 'stand:0.5,forward:2' 3.5
    Step 'fire' 'stand:0.5,rt:0.4,stand:0.6,rt:0.4' 1.2
    Step 'lt' 'stand:0.5,lt:1' 1.2
    Step 'melee' 'stand:0.5,b:0.2' 1.2
    Step 'y' 'stand:0.5,y:0.2' 1.5
    if (-not $StayIn) { Step 'leave' 'stand:0.5,a:0.25' 7 }
}
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Stop | Out-Null
Ask 'mevr reticles' | Out-Null
$rows | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $out 'steps.json') -Encoding utf8

$by = @{}; foreach ($r in $rows) { $by[$r.step] = $r }
$checks = [ordered]@{ entered = $in }
if ($in) {
    $checks.walked = $by.walk.movedM -gt 1
    $checks.strafed = $by.strafe.movedM -gt 0.5
    $off = if ($null -ne $by.walk.heading -and $null -ne $by.walk2.heading) { [Math]::Abs((($by.walk2.heading - $by.walk.heading + 540) % 360) - 180) } else { 0 }
    $checks.turned = $off -gt 10   # the same stick after the right stick's turn walks another way
    $checks.stayedIn = @($rows | Where-Object { $_.step -in 'look', 'walk', 'strafe', 'turn', 'walk2', 'fire', 'lt', 'melee', 'y' -and $_.mode -ne 2 }).Count -eq 0
    if (-not $StayIn) { $checks.left = $by.leave.mode -eq 0 -and $by.leave.pawn -match 'Player' }
}
$checks | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $out 'checks.json') -Encoding utf8
Write-Output (($checks.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" }) -join ' ')
Write-Output "results: $out"

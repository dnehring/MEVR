# SPDX-License-Identifier: MIT
# The body never leaves at a mounted gun (research/le3-mounted-guns.md section 13): with an ME3 stretch open, the Rannoch N7 map
# on foot and Shepard behind the tower gun (mounted-gun.ps1 -NoEnter), a replay with tracked hands walks the player's hands to the
# gun's grips (their tracking points from `mevr mountgun near`, read under a standing replay so the frame is the replayed head's),
# squeezes both (the gun manned through its TryToDrive), carries them 10 cm left (the gun swings), fires with the left trigger and
# lets go (the turret shuts down). Meanwhile `mevr mountgun bodytrace` writes the drawn body tick by tick (the eyes, the pawn,
# eight bones, the grips and the gun's handles, the 'Driving' blend's weight) and snapshots are taken at each phase; then
# tools/gun-body-trace.py judges the trace (bones before against after the grab and the let-go, wrists against controllers and
# grips, the driving blend, the time from the let-go to on foot). Results in the stretch's session folder, gun-body-<time>\.
#
#   tools\le2-halcyon-run\mounted-gun-body.ps1 -Holder <you> [-Gun 1] [-Pitch -35] [-Tag a]
#
# -Gun: `mevr mountgun list`'s number of the gun (the tower gun 1 in BioD_GthN7a_310Turret). -Pitch: the replayed head pitched
# (+ up; -35 shows the body and the hands on the grips). -NoFace: Shepard isn't turned to the gun's facing first. -BehindM: where
# Shepard stands behind the gun (1.2: the grips 0.95 m ahead of the eyes, past a standing arm's reach, so the replayed hands are
# further than the drawn arms reach; 0.9: the grips about 0.7 m ahead, research/le3-mounted-guns.md section 14).
param(
    [Parameter(Mandatory)][string]$Holder,
    [int]$Gun = 1,
    [double]$Pitch = 0,
    [string]$Tag = 'a',
    [switch]$NoFace,
    [double]$BehindM = 1.2
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open: prep.ps1, launch.ps1, load.ps1, mounted-gun.ps1 -NoEnter first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw 'ME3 is not running' }
$out = Join-Path $open.session ("gun-body-$Tag-" + (Get-Date -Format 'HHmmss'))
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
function Make([string]$path, [string]$plan) {
    $a = @((Join-Path $W 'tools\make-walk-recording.py'), $path, '--hands', 'view', '--plan', $plan)
    if ($Pitch -ne 0) { $a += @('--pitch', "$Pitch") }
    $r = & python @a 2>&1
    Add-Content -LiteralPath (Join-Path $out 'recording.txt') -Value (($r | Out-String).Trim())
}

# Shepard faced to the gun (its yaw from the list), then a standing replay so `near` maps the grips through the replayed head.
$list = Ask 'mevr mountgun list'
$yaw = $null
foreach ($line in ($list -split "`n")) { if ($line -match "^\[$Gun\] .* yaw (-?\d+);") { $yaw = [int]$Matches[1] } }
if ($null -eq $yaw) { throw "no gun $Gun in mevr mountgun list (see $out\console.txt)" }
Ask "mevr mountgun place $Gun $BehindM" | Out-Null  # behind the gun on its platform (1.2 m: as mounted-gun.ps1 put him)
Start-Sleep -Seconds 2
if (-not $NoFace) { Ask "set SFXPlayerController Rotation (Pitch=0,Yaw=$yaw,Roll=0)" | Out-Null }
$stand = Join-Path $out 'stand.mevrrec'
Make $stand 'stand:600'
Replay $stand -Loop
Start-Sleep -Seconds 4
$near = Ask 'mevr mountgun near'
$l = $null; $r = $null
foreach ($line in ($near -split "`n")) {
    if ($line -match '^\s+left grip .* tracking (\S+)$') { $l = $Matches[1] }
    if ($line -match '^\s+right grip .* tracking (\S+)$') { $r = $Matches[1] }
}
if (-not $l -or -not $r) { StopReplay; throw "no grips in tracking space from mevr mountgun near (see $out\console.txt)" }
# The grips moved 10 cm left (the gun's swing) for the swing and the fire.
function Shift([string]$p, [double]$dx) { $v = $p -split '@'; return ('{0:0.###}@{1}@{2}' -f ([double]$v[0] + $dx), $v[1], $v[2]) }
$l2 = Shift $l -0.1; $r2 = Shift $r -0.1
$plan = "stand:4,lat@$l+rat@${r}:5,lat@$l+rat@$r+lgrip+grip:7,lat@$l2+rat@$r2+lgrip+grip:6,lat@$l2+rat@$r2+lgrip+grip+lt:3,lat@$l2+rat@${r2}:8,stand:7"
Set-Content -LiteralPath (Join-Path $out 'plan.txt') -Value $plan
$grab = Join-Path $out 'grab.mevrrec'
Make $grab $plan
Ask 'mevr mountgun status' | Out-Null
Ask "mevr mountgun bodytrace 44 $Tag" | Out-Null
StopReplay
Replay $grab
$t0 = Get-Date
# Phases (seconds into the replay): standing, at the grips, manned, swung, firing, let go (the shut-down at 30.5), after.
$phases = [ordered]@{ '0-standing' = 2.5; '1-at-grips' = 7.0; '2-manned' = 13.0; '3-swung' = 20.0; '4-firing' = 24.0; '5-let-go' = 29.5; '6-after' = 33.0; '7-on-foot' = 38.0 }
foreach ($k in $phases.Keys) {
    $wait = $phases[$k] - ((Get-Date) - $t0).TotalSeconds
    if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
    Snap $k
    Ask 'mevr mountgun status' | Out-Null
    Ask 'mevr state' | Out-Null
}
$rest = 45 - ((Get-Date) - $t0).TotalSeconds
if ($rest -gt 0) { Start-Sleep -Milliseconds ([int]($rest * 1000)) }
StopReplay
$trace = Get-ChildItem (Join-Path $env:LOCALAPPDATA 'MEVR') -Filter "gun-body-*-$Tag.csv" | Sort-Object LastWriteTime | Select-Object -Last 1
if ($trace) {
    Copy-Item -LiteralPath $trace.FullName -Destination $out
    & python (Join-Path $W 'tools\gun-body-trace.py') (Join-Path $out $trace.Name) | Tee-Object -FilePath (Join-Path $out 'judged.txt')
}
Write-Output "results: $out"

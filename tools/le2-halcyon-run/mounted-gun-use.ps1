# SPDX-License-Identifier: MIT
# A on a mounted gun never walks Shepard in VR on foot (research/le3-mounted-guns.md section 14, the owner's answer 2): with an ME3
# stretch open, the Rannoch N7 map on foot (mounted-gun.ps1 -Gun static -NoEnter), a standing replay with tracked hands (so the
# mod sees VR on foot with controllers) and Shepard placed behind the tower gun:
#   1. from afar (-FarM, 3 m behind the gun): the gun's Used as A calls it (`mevr mountgun use`, then the replay's own A button):
#      refused, Shepard not moved, still on foot;
#   2. within reach (-NearM, 0.9 m behind the gun: its grips about 0.7 m from the eyes, within useReachM): manned where he stands
#      (game mode 1, the walk-up seat, the eyes unmoved), snapshots looking down at the gun; the hands then reach the grips and
#      squeeze (they close on them: section 14's hands), swing the gun, fire with the right trigger, let go (the turret shuts down).
# Results (console, snapshots, the body trace and its judgement) in the stretch's session folder, gun-use-<tag>-<time>\.
#
#   tools\le2-halcyon-run\mounted-gun-use.ps1 -Holder <you> [-Gun 1] [-FarM 3] [-NearM 0.9] [-Pitch -35] [-Tag a]
param(
    [Parameter(Mandatory)][string]$Holder,
    [int]$Gun = 1,
    [double]$FarM = 3.0,
    [double]$NearM = 0.9,
    [double]$Pitch = -35,
    [string]$Tag = 'a'
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open: prep.ps1, launch.ps1, load.ps1, mounted-gun.ps1 -NoEnter first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw 'ME3 is not running' }
$out = Join-Path $open.session ("gun-use-$Tag-" + (Get-Date -Format 'HHmmss'))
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
function Make([string]$path, [string]$plan, [double]$pitch = 0) {
    $a = @((Join-Path $W 'tools\make-walk-recording.py'), $path, '--hands', 'view', '--plan', $plan)
    if ($pitch -ne 0) { $a += @('--pitch', "$pitch") }
    $r = & python @a 2>&1
    Add-Content -LiteralPath (Join-Path $out 'recording.txt') -Value (($r | Out-String).Trim())
}
function Where-Shepard {
    $s = Ask 'mevr state'
    if ($s -match 'pawn[^\n]*?(-?\d+(?:\.\d+)?)[ ,]+(-?\d+(?:\.\d+)?)[ ,]+(-?\d+(?:\.\d+)?)') { return @([double]$Matches[1], [double]$Matches[2], [double]$Matches[3]) }
    return $null
}

$list = Ask 'mevr mountgun list'
$yaw = $null
foreach ($line in ($list -split "`n")) { if ($line -match "^\[$Gun\] .* yaw (-?\d+);") { $yaw = [int]$Matches[1] } }
if ($null -eq $yaw) { throw "no gun $Gun in mevr mountgun list (see $out\console.txt)" }
$stand = Join-Path $out 'stand.mevrrec'
Make $stand 'stand:600'
$press = Join-Path $out 'press-a.mevrrec'
Make $press 'stand:2,a:0.25,stand:600'

# 1. From afar.
Ask "mevr mountgun place $Gun $FarM" | Out-Null
Start-Sleep -Seconds 2
Ask "set SFXPlayerController Rotation (Pitch=0,Yaw=$yaw,Roll=0)" | Out-Null
Replay $stand -Loop
Start-Sleep -Seconds 3
Ask 'mevr mountgun near' | Out-Null
$before = Ask 'mevr state'
Ask "mevr mountgun use $Gun" | Out-Null
Start-Sleep -Seconds 2.5
$after = Ask 'mevr state'
Ask 'mevr mountgun status' | Out-Null
Snap 'afar-after-use'
# The replay's own A (the game's use route, if the gun is what A would use from here).
StopReplay
Replay $press -Loop
Start-Sleep -Seconds 5
Ask 'mevr state' | Out-Null
Ask 'mevr mountgun status' | Out-Null
StopReplay

# 2. Within reach: manned where he stands.
Ask "mevr mountgun place $Gun $NearM" | Out-Null
Start-Sleep -Seconds 2
Ask "set SFXPlayerController Rotation (Pitch=0,Yaw=$yaw,Roll=0)" | Out-Null
$down = Join-Path $out 'stand-down.mevrrec'
Make $down 'stand:600' $Pitch
Replay $down -Loop
Start-Sleep -Seconds 3
$near = Ask 'mevr mountgun near'
Snap 'reach-before-use'
Ask "mevr mountgun bodytrace 60 $Tag" | Out-Null
Ask "mevr mountgun use $Gun" | Out-Null
Start-Sleep -Seconds 2.5
Ask 'mevr state' | Out-Null
Ask 'mevr mountgun status' | Out-Null
Snap 'reach-manned'
# The hands reach the grips and squeeze (they close on them), carried left, fire, let go (the shut-down).
$l = $null; $r = $null
foreach ($line in ($near -split "`n")) {
    if ($line -match '^\s+left grip .* tracking (\S+)$') { $l = $Matches[1] }
    if ($line -match '^\s+right grip .* tracking (\S+)$') { $r = $Matches[1] }
}
if ($l -and $r) {
    function Shift([string]$p, [double]$dx) { $v = $p -split '@'; return ('{0:0.###}@{1}@{2}' -f ([double]$v[0] + $dx), $v[1], $v[2]) }
    $l2 = Shift $l -0.1; $r2 = Shift $r -0.1
    $grab = Join-Path $out 'grab.mevrrec'
    $plan = "stand:2,lat@$l+rat@${r}:3,lat@$l+rat@$r+lgrip+grip:7,lat@$l2+rat@$r2+lgrip+grip:3,lat@$l2+rat@$r2+lgrip+grip+rt:9,lat@$l2+rat@${r2}:6,stand:6"
    Set-Content -LiteralPath (Join-Path $out 'plan.txt') -Value $plan
    Make $grab $plan $Pitch
    StopReplay
    Replay $grab
    $t0 = Get-Date
    # Replay returns about 9 s into the recording (2026-12-21: the log's grab and trigger lines against the pictures' stamps), so
    # these are seconds after that: held from 5 s, fired 15-24 s, let go after.
    $phases = [ordered]@{ 'reach-gripped' = 0.0; 'reach-firing' = 7.0; 'reach-after' = 22.0 }
    foreach ($k in $phases.GetEnumerator()) {
        $wait = $k.Value - ((Get-Date) - $t0).TotalSeconds
        if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
        Snap $k.Key
        Ask 'mevr mountgun status' | Out-Null
    }
    Start-Sleep -Seconds 4
}
StopReplay
Ask 'mevr state' | Out-Null
Start-Sleep -Seconds 12
$trace = Get-ChildItem (Join-Path $env:LOCALAPPDATA 'MEVR') -Filter "gun-body-*-$Tag.csv" | Sort-Object LastWriteTime | Select-Object -Last 1
if ($trace) {
    Copy-Item -LiteralPath $trace.FullName -Destination $out
    & python (Join-Path $W 'tools\gun-body-trace.py') (Join-Path $out $trace.Name) | Tee-Object -FilePath (Join-Path $out 'judged.txt')
}
Write-Output "before use from afar:`n$before`nafter:`n$after"
Write-Output "results: $out"

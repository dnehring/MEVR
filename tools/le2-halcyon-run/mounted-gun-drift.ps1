# SPDX-License-Identifier: MIT
# Drift at a mounted gun (research/le3-mounted-guns.md section 16): other VR mods' stationary turrets drift, the gun or the view
# creeping off with the hands still. With an ME3 stretch open and Shepard on foot behind the Rannoch tower gun
# (mounted-gun.ps1 -Gun static -NoEnter), a replay with tracked hands walks the hands to the grips and closes them (the walk-up
# grab), then: both hands still for -HoldS seconds, -HeadCycles of the head alone turning and leaning with the hands still (each
# 25 s: 60 degrees left, 60 right, 40 down, a lean 15 cm ahead and 10 cm right, back level; 5 s each), a sweep left and right (-SweepHz, -SweepM) for -SweepS, still again, each hand
# let go and taken again in turn (-Regrabs times; the other hand keeps the gun manned), still again, then both let go (the
# shut-down). `mevr mountgun bodytrace` writes every tick; tools/gun-drift.py judges it: the gun's aim, the eyes and the body
# against the gun, the fists against the drawn grips, each phase's creep and the sweep's returns to its centre.
#
#   tools\le2-halcyon-run\mounted-gun-drift.ps1 -Holder <you> [-Gun 1] [-BehindM 0.9] [-HoldS 90] [-HeadCycles 2] [-SweepS 60] [-Tag a]
#   tools\le2-halcyon-run\mounted-gun-drift.ps1 -Holder <you> -Seated ...   # a gun already manned (mounted-gun.ps1 -Gun shuttle):
#       the grips from `mevr mountgun status`'s handlesTracking, taken by a squeeze at them (section 8's grips); its let-go idles
param(
    [Parameter(Mandatory)][string]$Holder,
    [int]$Gun = 1,
    [double]$BehindM = 0.9,
    [double]$HoldS = 90,
    [int]$HeadCycles = 2,
    [double]$SweepS = 60,
    [double]$SweepHz = 0.25,
    [double]$SweepM = 0.3,
    [int]$Regrabs = 3,
    [double]$IdleS = 5,   # after the let-go, the hands away: with [MountedGun] releaseLeaves 0 (or a moving gun) the gun idles
    [double]$Pitch = 0,
    [string]$Tag = 'a',
    [switch]$Seated
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open: prep.ps1, launch.ps1, load.ps1, mounted-gun.ps1 -NoEnter first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw 'ME3 is not running' }
$out = Join-Path $open.session ("gun-drift-$Tag-" + (Get-Date -Format 'HHmmss'))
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
function Make([string]$path, [string]$plan, [switch]$Sweep) {
    $a = @((Join-Path $W 'tools\make-walk-recording.py'), $path, '--hands', 'view', '--plan', $plan)
    if ($Sweep) { $a += @('--sweep', ('{0}:{1}' -f $SweepHz, $SweepM)) }
    if ($Pitch -ne 0) { $a += @('--pitch', "$Pitch") }
    $r = & python @a 2>&1
    Add-Content -LiteralPath (Join-Path $out 'recording.txt') -Value (($r | Out-String).Trim())
}

$stand = Join-Path $out 'stand.mevrrec'
Make $stand 'stand:600'
$l = $null; $r = $null
if ($Seated) {
    # The gun is manned (section 8's seat): its handles where a replayed head puts them, from the status.
    Replay $stand -Loop
    Start-Sleep -Seconds 4
    $status = Ask 'mevr mountgun status'
    if ($status -notmatch '"seated":true') { StopReplay; throw "no gun manned (see $out\console.txt): mounted-gun.ps1 -Gun shuttle first" }
    if ($status -match '"handlesTracking":\[\[(-?[\d.]+),(-?[\d.]+),(-?[\d.]+)\],\[(-?[\d.]+),(-?[\d.]+),(-?[\d.]+)\]\]') {
        $l = "$($Matches[1])@$($Matches[2])@$($Matches[3])"; $r = "$($Matches[4])@$($Matches[5])@$($Matches[6])"
    }
} else {
    $list = Ask 'mevr mountgun list'
    $yaw = $null
    foreach ($line in ($list -split "`n")) { if ($line -match "^\[$Gun\] .* yaw (-?\d+);") { $yaw = [int]$Matches[1] } }
    if ($null -eq $yaw) { throw "no gun $Gun in mevr mountgun list (see $out\console.txt)" }
    Ask "mevr mountgun place $Gun $BehindM" | Out-Null
    Start-Sleep -Seconds 2
    Ask "set SFXPlayerController Rotation (Pitch=0,Yaw=$yaw,Roll=0)" | Out-Null
    Replay $stand -Loop
    Start-Sleep -Seconds 4
    $near = Ask 'mevr mountgun near'
    $l = $null; $r = $null
    foreach ($line in ($near -split "`n")) {
        if ($line -match '^\s+left grip .* tracking (\S+)$') { $l = $Matches[1] }
        if ($line -match '^\s+right grip .* tracking (\S+)$') { $r = $Matches[1] }
    }
    if (-not $l -or -not $r) { StopReplay; throw "no grips in tracking space from mevr mountgun near (see $out\console.txt)" }
}
if (-not $l -or -not $r) { StopReplay; throw "no grips in tracking space (see $out\console.txt)" }
$both = "lat@$l+rat@$r+lgrip+grip"
$segments = @('stand:4', "lat@$l+rat@${r}:5", "${both}:$HoldS")
for ($i = 0; $i -lt $HeadCycles; $i++) {
    foreach ($look in @('look@-60@0', 'look@60@0', 'look@0@-40', 'look@0@-10@0.1@0@0.15', 'look@0@0')) { $segments += "${both}+${look}:5" }
}
$segments += "${both}+sweep:$SweepS"; $segments += "${both}:20"
for ($i = 0; $i -lt $Regrabs; $i++) {
    $segments += "lat@$l+rat@$r+grip:2"; $segments += "${both}:3"     # the left hand let go and taken again
    $segments += "lat@$l+rat@$r+lgrip:2"; $segments += "${both}:3"    # the right hand
}
$segments += "${both}:20"; $segments += "lat@$l+rat@${r}:6"; $segments += "stand:$IdleS"
$plan = $segments -join ','
Set-Content -LiteralPath (Join-Path $out 'plan.txt') -Value $plan
$rec = Join-Path $out 'drift.mevrrec'
Make $rec $plan -Sweep
$total = 4 + 5 + $HoldS + $HeadCycles * 25 + $SweepS + 20 + $Regrabs * 10 + 20 + 6 + $IdleS
Ask 'mevr mountgun status' | Out-Null
Ask ("mevr mountgun bodytrace {0} $Tag" -f [int]($total + 4)) | Out-Null
StopReplay
Replay $rec
$t0 = Get-Date
$h = $HeadCycles * 25
$shots = [ordered]@{ 'manned' = 12.0; 'hold-end' = 8 + $HoldS; 'look-left' = 9 + $HoldS + 3; 'look-down' = 9 + $HoldS + 13; 'sweep-end' = 9 + $HoldS + $h + $SweepS + 2
    'regrabs-end' = 9 + $HoldS + $h + $SweepS + 20 + $Regrabs * 10 + 10 }
foreach ($k in $shots.Keys) {
    $wait = $shots[$k] - ((Get-Date) - $t0).TotalSeconds
    if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
    Snap $k
    Ask 'mevr mountgun status' | Out-Null
}
$rest = $total + 2 - ((Get-Date) - $t0).TotalSeconds
if ($rest -gt 0) { Start-Sleep -Milliseconds ([int]($rest * 1000)) }
StopReplay
Start-Sleep -Seconds 3
$trace = Get-ChildItem (Join-Path $env:LOCALAPPDATA 'MEVR') -Filter "gun-body-*-$Tag.csv" | Sort-Object LastWriteTime | Select-Object -Last 1
if ($trace) {
    Copy-Item -LiteralPath $trace.FullName -Destination $out
    $judge = @((Join-Path $W 'tools\gun-drift.py'), (Join-Path $out $trace.Name), '--hold', "$HoldS", '--head', "$HeadCycles", '--sweep', "$SweepS", '--sweep-hz', "$SweepHz",
        '--regrabs', "$Regrabs", '--idle', "$IdleS", '--json', (Join-Path $out 'drift.json'))
    & python @judge | Tee-Object -FilePath (Join-Path $out 'judged.txt')
}
Write-Output "results: $out"

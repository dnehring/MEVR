# SPDX-License-Identifier: MIT
# ME3's mounted guns by script (trilogy plan T35, research/le3-mounted-guns.md): with an ME3 renderer-preview stretch open and a
# save loaded (prep.ps1, launch.ps1, load.ps1 with Save 31), the console opens Rannoch's N7 map BioP_GthN7a (squad selection,
# the shuttle briefing's wheels answered with `mevr convo pick`, the crash site on foot), streams the gun's chunk in
# (`mevr mountgun stream`: the LevelStreaming's own bShouldBeLoaded/bShouldBeVisible, as the level's Kismet would), puts Shepard
# behind the gun and mans it with the gun's own Used (custom action 13, then DriverEnter: game mode 1). Then it records what the
# seat is: `mevr state`, `mevr mountgun status`, `mevr reticles` and a snapshot of both eyes. No save is written or edited; the
# map's own autosave lands in the career's folder, which the stretch's restore puts back. Results in the stretch's session
# folder, mounted-gun-<time>\.
#
#   tools\le2-halcyon-run\mounted-gun.ps1 -Holder <you> [-Gun static|shuttle] [-NoOpen] [-NoEnter] [-HandAim] [-TestAim '35 8'] [-Fire 2]
#
# -Gun static: BioD_GthN7a_310Turret's upper gun (SFXVehicle_MountedGun_Content_1, on the tower; allowed to leave).
# -Gun shuttle: BioD_GthN7a_450Shuttle2's gun, hard-attached to the circling shuttle SFXStuntActor_14 (locked in); the circling
#   matinee (ShuttleCirclingSequence.SeqAct_Interp_1) is played with `mevr activate` so the base moves.
# -NoOpen: the map is already open and on foot (a second gun in the same stretch).
# -NoEnter: stop with Shepard on foot behind the gun (the walk-up grab's fixture, section 12): `mevr mountgun near` gives its grips
#   in tracking space for a replay's `lat@`/`rat@` (tools/make-walk-recording.py; read them with a replay running, so the frame
#   is the replayed head's).
# -HandAim: the prototype on for this session (`mevr mountgun hand on`); -TestAim 'yaw pitch': the console's stand-in for the
#   hand (no tracked controller needed); -Fire s: Controller.bFire held s seconds after it.
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('static', 'shuttle')][string]$Gun = 'static',
    [switch]$NoOpen,
    [switch]$NoEnter,
    [switch]$HandAim,
    [string]$TestAim = '',
    [double]$Fire = 0
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open: prep.ps1, launch.ps1, load.ps1 first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw 'ME3 is not running' }
$out = Join-Path $open.session ('mounted-gun-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value "> $command`n$joined`n"
    return $joined
}
function Mode {
    $s = Ask 'mevr state'
    if ($s -match 'game mode (-?\d+)') { return [int]$Matches[1] }
    return -99
}
function WaitMode([int]$want, [int]$seconds, [string]$what, [switch]$PickReplies) {
    $until = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $until) {
        $m = Mode
        if ($m -eq $want) { return }
        if ($PickReplies -and $m -eq 7) {  # ME3's conversation mode: the briefing's wheels, the first reply each time
            foreach ($p in 0..5) { if ((Ask "mevr convo pick $p") -match 'picked') { break } }
        }
        Start-Sleep -Seconds 3
    }
    throw "timed out after $seconds s waiting for $what (see $out\console.txt)"
}
# The n-th gun of `mevr mountgun list` whose path holds $text.
function GunIndex([string]$text) {
    $list = Ask 'mevr mountgun list'
    foreach ($line in ($list -split "`n")) {
        if ($line -match '^\[(\d+)\] ' -and $line -like "*$text*") { return [int]$Matches[1] }
    }
    throw "no mounted gun matching '$text' (see $out\console.txt)"
}

if (-not $NoOpen) {
    Ask 'open BioP_GthN7a' | Out-Null
    WaitMode 9 150 "BioP_GthN7a's squad selection (game mode 9)"
    Start-Sleep -Seconds 3
    Ask 'mevr omni party' | Out-Null
    Start-Sleep -Seconds 6
    Ask 'mevr omni close' | Out-Null
    WaitMode 0 300 'the crash site on foot (game mode 0) after the briefing' -PickReplies
    Ask 'god' | Out-Null
}
if ($Gun -eq 'static') {
    foreach ($p in 'BioA_GthN7a_300', 'BioA_GthN7a_310', 'BioD_GthN7a_300Tower', 'BioD_GthN7a_310Turret') { Ask "mevr mountgun stream $p" | Out-Null }
    $match = 'BioD_GthN7a_310Turret.TheWorld.PersistentLevel.SFXVehicle_MountedGun_Content_1'
} else {
    foreach ($p in 'BioA_GthN7A_800Shuttle', 'BioD_GthN7a_400Shuttle', 'BioD_GthN7a_450Shuttle2') { Ask "mevr mountgun stream $p" | Out-Null }
    $match = 'BioD_GthN7a_450Shuttle2.TheWorld.PersistentLevel.SFXVehicle_MountedGun_Content_1'
}
Start-Sleep -Seconds 15
$n = GunIndex $match
Write-Output (Ask "mevr mountgun place $n")
Start-Sleep -Seconds 3
if ($Gun -eq 'shuttle') {
    $interps = Ask 'mevr instances Engine.SeqAct_Interp ShuttleCirclingSequence'
    if ($interps -match '\[(\d+)\] SeqAct_Interp \S+ShuttleCirclingSequence\.SeqAct_Interp_1') { Write-Output (Ask "mevr activate $($Matches[1]) 0") }
    Start-Sleep -Seconds 2
    $n = GunIndex $match
}
if ($NoEnter) {
    Write-Output (Ask 'mevr mountgun near')
    Write-Output "on foot behind gun $n; results: $out"
    return
}
Write-Output (Ask "mevr mountgun enter $n")
WaitMode 1 90 'game mode 1 (the gun manned)' -PickReplies  # the shuttle's own talk comes first
if ($HandAim) { Write-Output (Ask 'mevr mountgun hand on') }
if ($TestAim) { Write-Output (Ask "mevr mountgun aim $TestAim") }
if ($Fire -gt 0) { Write-Output (Ask "mevr mountgun fire $Fire"); Start-Sleep -Seconds ([Math]::Ceiling($Fire) + 1) }
Start-Sleep -Seconds 5  # first person at the gun takes its seat 1.2-3 s after entering (section 8)
Write-Output (Ask 'mevr state')
Write-Output (Ask 'mevr mountgun status')
Write-Output (Ask 'mevr reticles')
$snap = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\snapshot.ps1') -Tag "mounted-gun-$Gun" 2>&1
$snap | Out-File -LiteralPath (Join-Path $out 'snapshot.txt') -Encoding utf8
Write-Output ($snap | Select-Object -Index 2)
Write-Output "results: $out"

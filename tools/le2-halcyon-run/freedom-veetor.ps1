# SPDX-License-Identifier: MIT
# Freedom's Progress from the courtyard to Veetor's door, the way a VR player passes it (lane BETA9, research/le2-tutorial-gates.md
# "Lane BETA9"): the drones' fight ends, the follower tutorial (BioD_ProFre_400Turrets' Follower_Direction_Tutorial_Completion_Check:
# Jacob and Miranda inside BioTriggerVolume_3 and _1 by the B arc's ring, the player into BioTriggerVolume_4 at CoverLink_5), the
# heavy mech's reveal and fight, then Veetor's door: a fixture written there by the game (`mevr save`) before A uses the door (the
# authored autosave, then Veetor's conversation: T15). With a stretch open (prep.ps1, launch.ps1) and Shepard at the courtyard, past
# the drones' door (smoke-owner-save.ps1 -Phases door,stairs from the test career's AutoSave), replayed hands; Shepard walked by
# tools/steer-common.ps1.
#
#   tools\le2-halcyon-run\freedom-veetor.ps1 -Holder <you> [-Phases drones,follower,mech,veetor] [-SaveSlot 995] [-God] [-Tag what]
#
# Phases (each answer in steer.txt, the mod's lines since the start in log.txt):
#   drones    the pistol drawn and held by the replayed right grip, the nearest hostile shot at until none is listed within 40 m
#             (or -FightS); then down the second flight to the courtyard (smoke-owner-save.ps1's `down` points).
#   follower  Shepard walked to BioTriggerVolume_4 (-10408 4990), the view turned to each squad volume in turn, B held from the head
#             (`mevr place aim <pitch>`), the squad wheel's tile for one squadmate (`mevr place hand`), the arc's pitch adjusted
#             until its landing (`mevr place status`) is within 1 m of the volume's middle, B let go. Pass: `mevr plot bool 1928`
#             (the tutorial's success) or 2325 (the heavy mech's door open).
#   mech      the reveal, then the fight shot at until `mevr plot bool 1981` (the heavy mech dead) or -FightS.
#   veetor    Shepard walked to Veetor's door (SFXDoor_16, -9900 750: from the north, PathNode_145's platform), `mevr save <slot>`
#             (refused if the slot is there), A with the door selected. Pass: the save written; the door's conversation starts
#             (game mode not 0).
param(
    [Parameter(Mandatory)][string]$Holder,
    [string[]]$Phases = @('drones', 'follower', 'mech', 'veetor'),
    [ValidateRange(990, 999)][int]$SaveSlot = 995,
    [int]$FightS = 180,
    [switch]$God,
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'beta9'
)
$ErrorActionPreference = 'Stop'
$Phases = @($Phases | ForEach-Object { $_ -split ',' } | Where-Object { $_ })  # `powershell -File` hands a comma list as one string
. "$PSScriptRoot\..\common.ps1"
. "$PSScriptRoot\..\steer-common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$inv = [Globalization.CultureInfo]::InvariantCulture
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le2-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME2 stretch is open: prep.ps1 and launch.ps1 first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME2 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect2 -ErrorAction SilentlyContinue)) { throw 'ME2 is not running' }
$out = Join-Path $open.session ('freedom-veetor-' + $Tag + '-' + (Get-Date -Format 'HHmmss'))
$bin = Get-MELEBinDir (Find-MELEInstall).Root 'LE2'
$log = Join-Path $bin 'Logs\LE2MEVR.log'
Steer-Init -Out $out
$script:SteerShotLog = $log  # Steer-Shoot learns the replayed controller's pitch offset from the shots (a calibrated gun)

function ReadLines {
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return @($reader.ReadToEnd() -split "`r?`n") } finally { $reader.Close() }
}
function Plot([string]$kind, [int]$index) {
    $text = Steer-Ask "mevr plot $kind $index"
    if ($text -match "$kind $index = (\S+)") { return $Matches[1] }
    return '?'
}
function Mode {
    $text = Steer-Ask 'mevr state'
    if ($text -match 'game mode (\w+)') { return $Matches[1] }
    return 'none'
}
function Hostiles([double]$within) {
    return @((Steer-Pawns).pawns | Where-Object { $_.hostile -and $_.meters -le $within })
}
function Drawn {
    Steer-Note ('weapon: ' + (Steer-Ask 'mevr weapon pistol').Trim())
    Steer-Init -Out $out -Hold 'grip'
    Steer-Hold
    Start-Sleep -Seconds 1
}
# One squadmate sent by the B arc to a point: the view turned to it, B held from the head at a pitch, the squad wheel's tile, the
# pitch walked until the arc lands near the point, B let go.
function Place([double]$x, [double]$y, [double]$handX, [string]$label) {
    $at = Steer-Where
    $bearing = [Math]::Atan2($y - $at.y, $x - $at.x) * 180.0 / [Math]::PI
    Steer-Face -Yaw $bearing -NoCheck
    Start-Sleep -Milliseconds 600
    $pitch = 12.0
    Steer-Note ('place: ' + (Steer-Ask ('mevr place aim {0} 0' -f $pitch.ToString($inv))).Trim())
    Start-Sleep -Milliseconds 400
    Steer-Note ('place: ' + (Steer-Ask ('mevr place hand {0} 0' -f $handX.ToString($inv))).Trim())
    Start-Sleep -Milliseconds 800
    $best = $null
    for ($try = 0; $try -lt 10; $try++) {
        Start-Sleep -Milliseconds 500
        $status = Steer-Ask 'mevr place status'
        $land = $null
        try {
            $j = (($status -split "`r?`n") | Where-Object { $_ -notmatch '^>' }) -join "`n" | ConvertFrom-Json
            if ($j.point -and $j.landing -eq 'floor') { $land = @{ x = [double]$j.point[0]; y = [double]$j.point[1]; z = [double]$j.point[2] } }
        } catch { }
        if ($null -eq $land) { Steer-Note "place: no arc in the status: $status"; break }
        $miss = [Math]::Sqrt(($land.x - $x) * ($land.x - $x) + ($land.y - $y) * ($land.y - $y))
        $long = (($land.x - $at.x) * ($x - $at.x) + ($land.y - $at.y) * ($y - $at.y)) / [Math]::Max(1.0, [Math]::Sqrt(($x - $at.x) * ($x - $at.x) + ($y - $at.y) * ($y - $at.y)))
        $want = [Math]::Sqrt(($x - $at.x) * ($x - $at.x) + ($y - $at.y) * ($y - $at.y))
        Steer-Note ("place: {0}: pitch {1:0.0} lands at ({2:0}, {3:0}, {4:0}), {5:0} units from the volume's middle" -f $label, $pitch, $land.x, $land.y, $land.z, $miss)
        if ($miss -le 100) { break }
        $pitch += [Math]::Max(-6.0, [Math]::Min(6.0, ($want - $long) / 60.0))
        $null = Steer-Ask ('mevr place aim {0} 0' -f $pitch.ToString($inv))
    }
    Steer-Note ('place: ' + (Steer-Ask 'mevr place release').Trim())
    Start-Sleep -Seconds 1
    Steer-Note ('place: ' + ((ReadLines | Select-String 'squad place: ' | Select-Object -Last 1 | ForEach-Object { $_.Line }) -join ''))
}

$from = (ReadLines).Count
Steer-Note ("freedom-veetor {0}: phases {1}; {2}" -f $Tag, ($Phases -join ','), (Steer-Ask 'mevr state').Trim())
if ($God) { Steer-Note ('god mode: ' + (Steer-Ask 'mevr god on').Trim()) }  # the console's `god` needs a cheat manager
try {
    if ($Phases -contains 'drones') {
        Drawn
        $deadline = (Get-Date).AddSeconds($FightS)
        while ((Get-Date) -lt $deadline -and (Hostiles 40).Count -gt 0) { $null = Steer-Shoot 1 'drones' 40 }
        Steer-Note ("drones: {0} hostile(s) within 40 m left; RE_INIT_SQUAD_TUTORIAL's hint follows the fight" -f (Hostiles 40).Count)
        foreach ($p in @(@(-8800, 7800, 'the second flight'), @(-9050, 7810, 'its middle'), @(-9290, 7800, 'its foot'))) {
            $null = Walk-To -X $p[0] -Y $p[1] -Within 50 -MaxSteps 10 -Label $p[2]
        }
        Steer-Snapshot "$Tag-courtyard"
    }
    if ($Phases -contains 'follower') {
        Steer-Init -Out $out
        Steer-Hold
        $r = Walk-To -X -10408 -Y 4990 -Within 40 -MaxSteps 40 -Label 'BioTriggerVolume_4 (the player''s cover volume)'
        if (-not $r.arrived) {
            # The straight pushes stop on the courtyard's lower terrace (a drop the walk doesn't find): the smoke run's own stand-in,
            # Shepard put at CoverLink_5's slot 1 (the player's cover of this check), whose move fires the volume's touch as a walk would.
            Steer-Note ('follower: ' + (Steer-Ask 'mevr traversal place CoverLink_5 1 0.3').Trim())
            Start-Sleep -Seconds 2
        }
        Steer-Note ("follower: Cover_Slot_2 {0}, 1 {1}, 3 {2}" -f (Plot bool 1930), (Plot bool 1929), (Plot bool 1931))
        Place -10239 4050 -0.07 'the first squadmate to BioTriggerVolume_3 (trig_cover_1)'
        Place -9996 4060 0.07 'the second squadmate to BioTriggerVolume_1 (trig_cover_3)'
        $deadline = (Get-Date).AddSeconds(30)
        while ((Get-Date) -lt $deadline -and (Plot bool 2325) -ne 'true') { Start-Sleep -Seconds 2 }
        Steer-Note ("follower: Cover_Slot_1 {0}, 2 {1}, 3 {2}; success (1928) {3}; the heavy mech's door (2325) {4}; game mode {5}" -f
            (Plot bool 1929), (Plot bool 1930), (Plot bool 1931), (Plot bool 1928), (Plot bool 2325), (Mode))
        Steer-Snapshot "$Tag-follower"
    }
    if ($Phases -contains 'mech') {
        $deadline = (Get-Date).AddSeconds(60)
        while ((Get-Date) -lt $deadline -and (Mode) -ne '0') { Start-Sleep -Seconds 2 }   # the reveal's cinematic
        Steer-Note ('mech: after the reveal: ' + (Steer-Ask 'mevr state').Trim() + '; ' +
            ((ReadLines | Select-Object -Skip $from | Select-String 'scripted cover: a script asked' | Select-Object -Last 1 | ForEach-Object { $_.Line }) -join ''))
        Drawn
        $deadline = (Get-Date).AddSeconds($FightS)
        while ((Get-Date) -lt $deadline -and (Plot bool 1981) -ne 'true') { $null = Steer-Shoot 1 'mech' 60 }
        Steer-Note ("mech: dead (1981) {0}" -f (Plot bool 1981))
    }
    if ($Phases -contains 'veetor') {
        Steer-Init -Out $out
        Steer-Hold
        $null = Walk-To -X -9900 -Y 1000 -Within 40 -MaxSteps 40 -Label 'SFXDoor_16, 2.5 m north'
        Steer-Face -Yaw -90 -NoCheck
        Start-Sleep -Milliseconds 1200
        Steer-Note ('veetor: ' + (Steer-Ask "mevr save $SaveSlot").Trim())
        Start-Sleep -Seconds 3
        $selected = @(ReadLines | Select-Object -Skip $from | Select-String 'interact: (A would use|nothing to use)' | Select-Object -Last 1 | ForEach-Object { $_.Line })
        Steer-Note ('veetor: ' + ($selected -join ''))
        Steer-Play 'stand+a:0.15,stand:0.5'
        Start-Sleep -Seconds 4
        Steer-Note ("veetor: after A: game mode {0}; autosave guard (2431) {1}" -f (Mode), (Plot bool 2431))
        Steer-Snapshot "$Tag-veetor"
    }
} finally {
    Steer-Stop
    $lines = @(ReadLines | Select-Object -Skip $from)
    Set-Content -LiteralPath (Join-Path $out 'log.txt') -Value $lines -Encoding utf8
    Steer-Note ("done: {0} log lines in log.txt" -f $lines.Count)
}

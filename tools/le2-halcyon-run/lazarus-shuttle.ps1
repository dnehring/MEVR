# SPDX-License-Identifier: MIT
# Lazarus from the shuttle bay to the shuttle, the way a VR player passes it (lane BETA9, research/le2-tutorial-gates.md "Lane
# BETA9"): the level's states 90 (LS90, the door SFXDoor_13), 95 (LS95, the mechs' fight), 100 (LS100, Miranda by
# SFXPointOfInterest_3), 110 (LS110, the shuttle's conversation and its movies) and on. With a stretch open (prep.ps1
# -CalibrationKey owner, launch.ps1), replayed tracked hands; Shepard walked by tools/steer-common.ps1.
#
#   tools\le2-halcyon-run\lazarus-shuttle.ps1 -Holder <you> [-Phases fixture,ls90,ls95,ls100,ls110] [-Base <career>\Save_0001.pcsav]
#       [-Slot 95] [-State 90|100] [-God] [-Tag what]
#
# Phases (each answer in steer.txt, the console's in it too, the mod's lines since the start in log.txt):
#   fixture  tools/le2-halcyon-run/lazarus-fixture.py --state <State> of the base save (90 by default; 100: Shepard by Miranda's
#            SFXPointOfInterest_3, for ls100 and ls110 alone), written as <career>\Save_00<Slot>.pcsav (never over a file;
#            restore.ps1 moves it aside at the end), loaded with load.ps1, the drawn world awaited (game-watch.ps1).
#   ls90     the view north, Shepard walked up to the door (the corridor's end), A with the door selected (interact's line names
#            SFXDoor_13). Pass: `mevr plot int 477` 95 (the door's Opened set it).
#   ls95     the pistol drawn by the holsters' own draw and held by the replayed right grip, Shepard walked into the bay, the
#            nearest mech shot at in volleys (the bay's mechs stand deactivated until shot or walked up to: shot by name); until
#            the state is 100 or -FightS seconds. Pass: `mevr plot int 477` 100. (Seen 2026-11-27: the squad finished the last
#            mech once Shepard stood on the upper walkway in its sight; Steer-Shoot learns the replayed controller's pitch offset.)
#   ls100    Shepard walked to SFXPointOfInterest_3 (4990 -16896), the head pitched down at it, A; the replies of Miranda's
#            conversation, the shuttle's (LS110) and its movies taken by the reply wheel (the left stick and A) while the game
#            isn't on foot. Pass: the state 110, then 120 (seen: 120, Shepard at the Minuteman Station, the game's own autosave).
#   ls110    the same replies if LS100 left any. Pass: the state 120 or a level change.
param(
    [Parameter(Mandatory)][string]$Holder,
    [string[]]$Phases = @('fixture', 'ls90', 'ls95', 'ls100', 'ls110'),
    [string]$Base = 'John_32_Vanguard_261126_4c6fa39\Save_0001.pcsav',
    [ValidateRange(90, 99)][int]$Slot = 95,
    [ValidateSet(90, 100)][int]$State = 90,
    [int]$FightS = 240,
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
$out = Join-Path $open.session ('lazarus-shuttle-' + $Tag + '-' + (Get-Date -Format 'HHmmss'))
$bin = Get-MELEBinDir (Find-MELEInstall).Root 'LE2'
$log = Join-Path $bin 'Logs\LE2MEVR.log'
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'BioWare\Mass Effect Legendary Edition\Save\ME2'

Steer-Init -Out $out
$script:SteerShotLog = $log  # Steer-Shoot learns the replayed controller's pitch offset from the shots (a calibrated gun)

function ReadLines {
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return @($reader.ReadToEnd() -split "`r?`n") } finally { $reader.Close() }
}
function State {
    $text = Steer-Ask 'mevr plot int 477'
    if ($text -match 'int 477 = (-?\d+)') { return [int]$Matches[1] }
    return -1
}
function Mode {
    $text = Steer-Ask 'mevr state'
    if ($text -match 'game mode (\w+)') { return $Matches[1] }
    return 'none'
}
function WaitState([int]$want, [int]$seconds, [scriptblock]$each = $null) {
    $deadline = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $deadline) {
        $s = State
        if ($s -ge $want) { return $s }
        if ($each) { & $each }
        Start-Sleep -Milliseconds 700
    }
    return State
}
# The reply wheel while a conversation runs (game mode 5 on ME2's map: the conversation's own): the left stick toward the
# first reply's side and A, as BETA6 took Wilson's.
function TakeReplies([int]$seconds) {
    $deadline = (Get-Date).AddSeconds($seconds)
    $taken = 0
    while ((Get-Date) -lt $deadline) {
        $mode = Mode
        if ($mode -eq '0') { break }
        Steer-Play 'stand+stick@90:0.4,stand+stick@90+a:0.12,stand:0.6'
        Start-Sleep -Milliseconds 1400
        $taken++
    }
    Steer-Note ("replies: {0} stick-and-A pushes; game mode now {1}" -f $taken, (Mode))
}

$from = (ReadLines).Count
Steer-Note ("lazarus-shuttle {0}: phases {1}" -f $Tag, ($Phases -join ','))
try {
    if ($Phases -contains 'fixture') {
        $career = Split-Path $Base -Parent
        $name = 'Save_{0:0000}.pcsav' -f $Slot
        $target = Join-Path (Join-Path $saves $career) $name
        if (Test-Path -LiteralPath $target) { throw "$target is there: pick another -Slot (never over a save)" }
        $made = & python -I (Join-Path $W 'tools\le2-halcyon-run\lazarus-fixture.py') (Join-Path $saves $Base) $target --state $State 2>&1
        Steer-Note ("fixture: " + ($made -join ' '))
        if ($LASTEXITCODE -ne 0) { throw 'the fixture was not written' }
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'load.ps1') -Holder $Holder -Save (Join-Path $career $name) 2>&1 |
            ForEach-Object { Steer-Note "load: $_" }
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\game-watch.ps1') -UntilWorld -TimeoutS 120 | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "the world was not drawn after the load (game-watch exit $LASTEXITCODE)" }
        $from = [Math]::Min($from, (ReadLines).Count)
        Steer-Note ('state: ' + (Steer-Ask 'mevr state').Trim() + '; level state ' + (State))
    }
    if ($God) { Steer-Note ('god mode: ' + (Steer-Ask 'mevr god on').Trim()) }  # the console's `god` needs a cheat manager
    Steer-Hold
    Start-Sleep -Seconds 1
    if ($Phases -contains 'ls90') {
        Steer-Face -Yaw 90
        $null = Walk-To -X 8097 -Y -21100 -Within 40 -Label 'SFXDoor_13, 1.5 m'
        Steer-Face -Yaw 90 -NoCheck
        Start-Sleep -Milliseconds 1200
        $selected = @(ReadLines | Select-Object -Skip $from | Select-String 'interact: (A would use|nothing to use)' | Select-Object -Last 1 | ForEach-Object { $_.Line })
        Steer-Note ('ls90: ' + ($selected -join ''))
        Steer-Snapshot "$Tag-ls90"
        Steer-Play 'stand+a:0.15,stand:0.5'
        Start-Sleep -Seconds 3
        Steer-Note ("ls90: level state {0} after A" -f (State))
    }
    if ($Phases -contains 'ls95') {
        Steer-Note ('ls95: ' + (Steer-Ask 'mevr weapon pistol').Trim())
        Steer-Init -Out $out -Hold 'grip'
        Steer-Hold
        Start-Sleep -Seconds 1
        $null = Walk-To -X 8000 -Y -20000 -Within 60 -Label 'into the bay'
        # The bay's mechs stand deactivated (not hostile) until shot (LS95's SeqEvent_TakeDamage, the player only, on
        # BioSquadCombat_1), a power lands on them, or Shepard walks on into BioTriggerVolume_10 (7040 -17260 1360) or _8, on
        # the upper walkway the bay's floor doesn't reach by a straight walk: shot, as a player would (the sleeping ones by
        # name until they wake; the fixture's pistol is loaded with five clips).
        $s = WaitState 100 $FightS { $null = Steer-Shoot 1 'ls95' 60 'SabotagedMech' }
        Steer-Note ("ls95: level state {0}" -f $s)
        Steer-Snapshot "$Tag-ls95"
    }
    if ($Phases -contains 'ls100') {
        Steer-Init -Out $out
        $null = Walk-To -X 5150 -Y -16950 -Within 40 -Label 'SFXPointOfInterest_3, 1.6 m'
        Steer-Face -Yaw 180 -NoCheck
        $script:SteerPitch = -35.0
        Steer-Hold
        Start-Sleep -Milliseconds 1200
        $selected = @(ReadLines | Select-Object -Skip $from | Select-String 'interact: (A would use|nothing to use)' | Select-Object -Last 1 | ForEach-Object { $_.Line })
        Steer-Note ('ls100: ' + ($selected -join ''))
        Steer-Play 'stand+a:0.15,stand:0.5'
        $script:SteerPitch = 0.0
        Start-Sleep -Seconds 3
        TakeReplies 120
        Steer-Note ("ls100: level state {0}" -f (State))
    }
    if ($Phases -contains 'ls110') {
        TakeReplies 120
        $s = WaitState 120 90
        Steer-Note ("ls110: level state {0}; {1}" -f $s, (Steer-Ask 'mevr state').Trim())
    }
} finally {
    Steer-Stop
    $lines = @(ReadLines | Select-Object -Skip $from)
    Set-Content -LiteralPath (Join-Path $out 'log.txt') -Value $lines -Encoding utf8
    Steer-Note ("done: {0} log lines in log.txt" -f $lines.Count)
}

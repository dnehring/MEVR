# SPDX-License-Identifier: MIT
# Lane BETA3's checks of the tutorial gates ME2's Lazarus Station (BioP_ProCer) waits on, where VR routes the player's action
# differently (research/le2-tutorial-gates.md: the census, each gate's sequence and VR's route). In an open stretch (prep.ps1
# -CalibrationKey owner, launch.ps1, load.ps1 -Save <a Lazarus save>), replayed controllers at the owner's height.
#
#   tools\le2-halcyon-run\lazarus-gates.ps1 -Holder <you> [-Phases roster,reload,storm,recenter] [-Tag what]
#
# Phases (each answer in steps.txt, the console's in console.txt, the mod's lines since the start in log.txt):
#   roster    what the gates need here: `mevr state`, the hand wheel's powers (FirstAid for LS85, Pull for LS65), the reload
#             module, the live tutorial events and checks (`mevr instances`)
#   reload    the reload tutorial's event (LS10, SFXSeqEvt_TutorialReload: BioPlayerController.GenerateTutorialEvent(0) from
#             SFXWeapon.StartReload.TransitionToReload): a call trace over `mevr reload try` (the reload by hand's request)
#   storm     the storm tutorial's event (LS40, GenerateTutorialEvent(5) inside SFXGameModeDefault.StormOn): a call trace over a
#             replayed A held with the stick forward
#   ls10-draw LS10 with no trigger pull: put at the ammo container, the pistol drawn and held; [Reload] onEmpty reloads the
#             empty magazine, the tutorial's event and its save follow (`reload: the magazine is empty`). Run LS7 first
#             (`cover-crouch.ps1 -Phases step`): the event saves only at level state 10, which the cover tutorial sets
#   y         after ls10-draw: Y at a full magazine refused, one shot then Y reloads ([Reload] yButton), no TryUsePower
#   recenter  BETA2's right stick double-click (two r3 within 400 ms: `recenter (ME1's controller recenter)`), then a single
#             click and a 0.5 s hold (the power wheel's, never a recenter); the view's yaw before and after from `mevr state`
param(
    [Parameter(Mandatory)][string]$Holder,
    [string[]]$Phases = @('roster', 'reload', 'storm', 'recenter'),
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'beta3'
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$inv = [Globalization.CultureInfo]::InvariantCulture
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le2-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME2 stretch is open: prep.ps1, launch.ps1, load.ps1 first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME2 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect2 -ErrorAction SilentlyContinue)) { throw 'ME2 is not running' }
$out = Join-Path $open.session ('lazarus-gates-' + $Tag + '-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$journal = Join-Path $out 'steps.txt'
$bin = Get-MELEBinDir (Find-MELEInstall).Root 'LE2'
$log = Join-Path $bin 'Logs\LE2MEVR.log'

function Note([string]$text) {
    $line = '{0} {1}' -f (Get-Date -Format 'HH:mm:ss.fff'), $text
    Add-Content -LiteralPath $journal -Value $line -Encoding utf8
    Write-Output $line
}
function Ask([string]$command, [int]$timeout = 10) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds $timeout 2>$null
    $joined = (($text | Where-Object { $_ -and $_ -notmatch '^> ' }) -join "`n")
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value "> $command`n$joined`n" -Encoding utf8
    return $joined
}
function ReadLog {
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return @($reader.ReadToEnd() -split "`r?`n" | Where-Object { $_ -ne '' }) } finally { $reader.Close() }
}
function Play([string]$plan, [string]$file, [string[]]$extra = @(), [double]$extraSeconds = 0.6, [switch]$NoHold) {
    $path = Join-Path $out $file
    $made = & python (Join-Path $W 'tools\make-walk-recording.py') $path --plan $plan --pitch -20 --hands view @extra @script:standEye
    Add-Content -LiteralPath (Join-Path $out 'recordings.txt') -Value $made -Encoding utf8
    $seconds = 0.0
    foreach ($part in $plan -split ',') { $seconds += [double]::Parse($part.Substring($part.LastIndexOf(':') + 1), $inv) }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $path -Inputs | Out-Null
    Start-Sleep -Milliseconds ([int](($seconds + $extraSeconds) * 1000))
    if (-not $NoHold) { HoldStanding }
}
function HoldStanding {
    if (-not $script:standPath) {
        $script:standPath = Join-Path $out 'hold-standing.mevrrec'
        & python (Join-Path $W 'tools\make-walk-recording.py') $script:standPath --plan 'stand:10' --pitch -20 --hands view @script:standEye | Out-Null
    }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $script:standPath -Loop -Inputs | Out-Null
}
function NewLines([int]$from, [string]$pattern) {
    $all = ReadLog
    if ($all.Count -le $from) { return @() }
    return @($all[$from..($all.Count - 1)] | Where-Object { $_ -match $pattern })
}

. (Join-Path $W 'tools\owner-calibration.ps1')
$cal = Use-OwnerCalibrationLe2 -Holder $Holder
$script:standEye = @('--stand-eye', $cal.StandEyeM.ToString($inv))
$script:standPath = $null
HoldStanding
Start-Sleep -Seconds 2
if (Close-FirstRunMenuLe2 $out) { Note 'the first-run controller guide was open (the game paused): closed with B'; HoldStanding }
Start-Sleep -Seconds 4
$start = (ReadLog).Count
Note ("lazarus-gates {0}: phases {1}; {2}" -f $Tag, ($Phases -join ','), (Ask 'mevr state'))

if ($Phases -contains 'roster') {
    Note ("powers: " + ((Ask 'mevr powerwheel roster') -replace "`n", ' | '))
    Note ("reload: " + ((Ask 'mevr reload status') -replace "`n", ' | '))
    foreach ($class in @('SFXSeqEvt_TutorialReload', 'SFXSeqEvt_TutorialStorm', 'SFXSeqEvt_TutorialZoom', 'SFXSeqEvt_TutorialWeaponSwitch',
            'SFXSeqEvt_CastPower', 'SFXSeqEvt_OrderedPower', 'SFXSeqAct_IsPawnInCover', 'SFXSeqAct_ForcePlayerIntoCover')) {
        Note ("instances $class -> " + ((Ask "mevr instances SFXGame.$class" 30) -replace "`n", ' | '))
    }
}
if ($Phases -contains 'reload') {
    $from = (ReadLog).Count
    Note (Ask 'mevr calltrace 12 generatetutorialevent transitiontoreload tryreload')
    Note ("reload try -> " + ((Ask 'mevr reload try') -replace "`n", ' | '))
    Start-Sleep -Seconds 6
    Note ("reload status -> " + ((Ask 'mevr reload status') -replace "`n", ' | '))
    Start-Sleep -Seconds 7
    $lines = NewLines $from 'call trace:|reload:'
    $lines | Set-Content -LiteralPath (Join-Path $out 'reload-trace.txt') -Encoding utf8
    Note ("reload: {0} lines; GenerateTutorialEvent seen {1} times" -f $lines.Count, @($lines | Where-Object { $_ -match 'GenerateTutorialEvent' }).Count)
}
if ($Phases -contains 'storm') {
    $from = (ReadLog).Count
    Note (Ask 'mevr calltrace 12 generatetutorialevent stormon')
    Play 'stand:1,forward+sprint:3,stand:1' 'storm.mevrrec'
    Start-Sleep -Seconds 7
    $lines = NewLines $from 'call trace:|sprint:'
    $lines | Set-Content -LiteralPath (Join-Path $out 'storm-trace.txt') -Encoding utf8
    Note ("storm: {0} lines; GenerateTutorialEvent seen {1} times, StormOn {2}" -f $lines.Count,
        @($lines | Where-Object { $_ -match 'GenerateTutorialEvent' }).Count, @($lines | Where-Object { $_ -match 'StormOn' }).Count)
}
if ($Phases -contains 'recenter') {
    foreach ($case in @(
            @{ name = 'double'; plan = 'stand:2,r3:0.12,stand:0.12,r3:0.12,stand:4' },
            @{ name = 'single'; plan = 'stand:2,r3:0.12,stand:4' },
            @{ name = 'hold'; plan = 'stand:2,r3:0.6,stand:4' })) {
        $from = (ReadLog).Count
        $before = Ask 'mevr state'
        Play $case.plan ("recenter-{0}.mevrrec" -f $case.name) @('--live-head')
        $after = Ask 'mevr state'
        $lines = NewLines $from 'recenter|power wheel|powerwheel|stick click|R3'
        Note ("recenter {0}: before [{1}] after [{2}]" -f $case.name, $before, $after)
        foreach ($l in $lines) { Note "  $l" }
    }
}
if ($Phases -contains 'ls10') {
    # LS10 end to end: Shepard put at the ammo container (its touch shows the reload hint and gives the clip), then the trigger
    # pulled with the empty pistol drawn (the game's automatic reload: the route a default VR player has, [Reload] being off).
    $found = Ask 'mevr instances SFXGame.SFXAmmoContainer' 30
    Note ("ammo containers -> " + ($found -replace "`n", ' | '))
    if ($found -match '(?m)SFXAmmoContainer_1 at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)') {
        Note (Ask ('mevr cover put me {0} {1} {2}' -f $Matches[1], $Matches[2], ([double]::Parse($Matches[3], $inv) + 60)))
        Start-Sleep -Seconds 3
    } else { Note 'no place for SFXAmmoContainer_1 in the answer: the touch is not made by script' }
    Note ("reload status after the touch -> " + ((Ask 'mevr reload status') -replace "`n", ' | '))
    $from = (ReadLog).Count
    Note (Ask 'mevr calltrace 20 generatetutorialevent transitiontoreload savegame')
    Play 'stand+grip:1,stand+grip+rt:0.4,stand+grip:2,stand+grip+rt:0.4,stand+grip:4' 'ls10-fire.mevrrec'
    Start-Sleep -Seconds 8
    Note ("reload status after the shots -> " + ((Ask 'mevr reload status') -replace "`n", ' | '))
    $lines = NewLines $from 'call trace:|reload:'
    $lines | Set-Content -LiteralPath (Join-Path $out 'ls10-trace.txt') -Encoding utf8
    foreach ($l in $lines) { Note "  $l" }
}
if ($Phases -contains 'ls10-draw') {
    # LS10 with no trigger: Shepard put at the ammo container (the touch gives the clips), then the pistol only drawn and held
    # ([Reload] onEmpty: an empty magazine reloads itself once the gun is in the hand; the tutorial's event and save follow).
    # The trace starts before the touch: a pistol already in the hand reloads the moment the clips arrive.
    $found = Ask 'mevr instances SFXGame.SFXAmmoContainer' 30
    Note ("ammo containers -> " + ($found -replace "`n", ' | '))
    $from = (ReadLog).Count
    Note (Ask 'mevr calltrace 30 generatetutorialevent transitiontoreload savegame')
    if ($found -match '(?m)SFXAmmoContainer_1 at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)') {
        Note (Ask ('mevr cover put me {0} {1} {2}' -f $Matches[1], $Matches[2], ([double]::Parse($Matches[3], $inv) + 60)))
        Start-Sleep -Seconds 3
    } else { Note 'no place for SFXAmmoContainer_1 in the answer: the touch is not made by script' }
    Note ("reload status after the touch -> " + ((Ask 'mevr reload status') -replace "`n", ' | '))
    Play 'stand+grip:6' 'ls10-draw.mevrrec'
    Start-Sleep -Seconds 4
    Note ("reload status after the draw -> " + ((Ask 'mevr reload status') -replace "`n", ' | '))
    $lines = NewLines $from 'call trace:|reload:'
    $lines | Set-Content -LiteralPath (Join-Path $out 'ls10-draw-trace.txt') -Encoding utf8
    foreach ($l in $lines) { Note "  $l" }
}
if ($Phases -contains 'y') {
    # The Y reload ([Reload] yButton; after ls10-draw: the pistol in the hand with clips): Y at a full magazine is refused, one
    # shot then Y reloads, and the game never sees that Y (no TryUsePower: ME2's Y is quick power 3).
    $from = (ReadLog).Count
    Note (Ask 'mevr calltrace 25 tryreload tryusepower transitiontoreload')
    Note ("before -> " + ((Ask 'mevr reload status') -replace "`n", ' | '))
    Play 'stand+grip:1,stand+grip+y:0.2,stand+grip:2' 'y-full.mevrrec'
    Note ("Y at a full magazine -> " + ((Ask 'mevr reload status') -replace "`n", ' | '))
    Play 'stand+grip:1,stand+grip+rt:0.3,stand+grip:1.5,stand+grip+y:0.2,stand+grip:3' 'y-after-shot.mevrrec'
    Note ("one shot, then Y -> " + ((Ask 'mevr reload status') -replace "`n", ' | '))
    $lines = NewLines $from 'call trace:|reload:'
    $lines | Set-Content -LiteralPath (Join-Path $out 'y-trace.txt') -Encoding utf8
    foreach ($l in $lines) { Note "  $l" }
}
if ($Phases -contains 'bypass') {
    # B6: a bypass minigame opened by its Kismet action (`mevr activate`), the wrist screen, the pointer's moves and clicks.
    $found = Ask 'mevr instances SFXGame.BioSeqAct_SkillGame_Bypass' 30
    if ($found -notmatch '\[\d+\]') { $found = Ask 'mevr instances BIOGame.BioSeqAct_SkillGame_Bypass' 30 }
    Note ("bypass actions -> " + ($found -replace "`n", ' | '))
    if ($found -match '\[(\d+)\] ') {
        $from = (ReadLog).Count
        Note (Ask ("mevr activate {0} 0" -f $Matches[1]))
        Start-Sleep -Seconds 4
        Note (Ask 'mevr state')
        Note (Ask 'mevr guimouse')
        Play 'stand+aim@0@-15:2,stand+aim@0@-15+rt:0.3,stand+aim@0@-15:1,stand+aim@15@-15:1,stand+aim@15@-15+rt:0.3,stand:1' 'bypass-ray.mevrrec' -NoHold
        Note (Ask 'mevr guimouse')
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\snapshot.ps1') -Tag bypass | Out-Null
        HoldStanding
        $lines = NewLines $from 'game pointer|world ui|gui|skill|minigame|menus le2'
        $lines | Set-Content -LiteralPath (Join-Path $out 'bypass.txt') -Encoding utf8
        foreach ($l in ($lines | Select-Object -First 40)) { Note "  $l" }
    }
}
if ($Phases -contains 'pacing') {
    foreach ($l in (NewLines 0 'quest pacing|pacing')) { Note "  $l" }
}
$all = ReadLog
if ($all.Count -gt $start) { $all[$start..($all.Count - 1)] | Set-Content -LiteralPath (Join-Path $out 'log.txt') -Encoding utf8 }
Note "done: $out"

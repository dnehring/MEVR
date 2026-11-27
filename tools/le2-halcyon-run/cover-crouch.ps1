# SPDX-License-Identifier: MIT
# Lane CRCH1's checks of the crouch at cover on ME2 (research/23 section 10; the owner, 2026-11-27, ME2's Lazarus prologue: "I
# can't automatically have the game register me crouched as crouching against cover"). In an open stretch (prep.ps1 -CalibrationKey
# owner, launch.ps1, load.ps1 -Save <a Lazarus save>), replayed controllers at the owner's height (tools/owner-calibration.ps1:
# the replays' floor samples at his standing eye height, so his thresholds mean what they mean), each phase from a place behind a
# cover slot the level's scripts ask about (`mevr cover scripted test` names the slots within 4 m; `mevr cover put me` and the
# controller's yaw put Shepard there, facing into the cover).
#
#   tools\le2-halcyon-run\cover-crouch.ps1 -Holder <you> [-Phases step,together,pushes,l3] [-Link CoverLink_15] [-Slot 0]
#       [-BackM 1.3] [-StepM 0.5] [-DropM 0.45] [-Tag what]
#
# Phases (each answer in steps.txt; the mod's lines since the start in log.txt, the posture and scripted-cover lines in summary.txt):
#   step      -BackM behind the slot: a real step of -StepM toward it, then a squat of -DropM there (make-walk-recording.py
#             `step@0@S` then `step@0@S+crouch@D`). Pass: `posture: physical crouch`, Shepard crouched by the game, the scripts'
#             `scripted cover: ... yes (in cover ...; judged from Shepard's pawn and your real step of S m)`.
#   together  the same step and squat at once (eased in together over a second: a real knee bend with a step). Pass: as `step`
#             (before 2026-11-27 the lean guard called it a lean all the way down: no crouch).
#   pushes    crouched 2.6 m behind the slot, five short pushes of the stick toward it, then still. ME2 stands Shepard up at every
#             push (its explore set has no crouched walk). Pass: `posture: the game stood Shepard up while you are crouched (the
#             move stick pushed ...)`, a put-back after each, never `it wins here`, Shepard crouched at the end.
#   l3        0.8 m behind the slot, standing: the left stick click (the mod's crouch toggle on the sequels) crouches Shepard;
#             the scripts' yes; a second click stands him.
#   native    -Link/-Slot name a link of a native SFXSeqAct_IsPawnInCover's Targets (ME2's LS15 vault tutorial at the 110
#             hallway's barricade, CoverLink_0; LS25 in the 120 observation room): the check's own op (-NativeOp, e.g.
#             `LS15_VaultTutorial.SFXSeqAct_IsPawnInCover_0`) is fired by `mevr activate` (its Delay loop then keeps asking), and
#             the step-and-squat played there. Pass: `scripted cover: SFXSeqAct_IsPawnInCover ... yes`.
#   seated    `[Debug] playPosition = seated` in the stretch's own settings file (development builds; never the player's
#             calibration.ini), 0.8 m behind the slot: a real squat crouches nothing, L3 crouches (the scripts' yes), L3 again
#             stands; the key removed after. With -NativeOp the native check is fired first, as in `native`.
# Seen on 2026-11-27 (research/23 section 10.3): every phase passed at Lazarus (LS7 CoverLink_15 slot 0; LS15 CoverLink_0 slot 2;
# LS25 CoverLink_67 slot 2) from the owner's career, `prep.ps1 -CalibrationKey owner`.
# The stretch's restore puts the saves and files back; the phases leave Shepard where they put him.
param(
    [Parameter(Mandatory)][string]$Holder,
    [string[]]$Phases = @('step', 'together', 'pushes', 'l3'),
    [string]$Link = 'CoverLink_15',
    [int]$Slot = 0,
    [double]$BackM = 1.3,
    [double]$StepM = 0.5,
    [double]$DropM = 0.45,
    [string]$NativeOp = '',
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'crch1'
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
$out = Join-Path $open.session ('cover-crouch-' + $Tag + '-' + (Get-Date -Format 'HHmmss'))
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
# A plan replayed with its inputs at the owner's height; returns once it has played (then a standing hold replaces it).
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
# The slot from `mevr cover scripted test`: @{ x; y; z; yaw; height; text }.
function SlotOf([string]$link, [int]$index) {
    $text = Ask 'mevr cover scripted test'
    $pattern = '(?m)^\s*' + [regex]::Escape($link) + ' slot ' + $index + ': at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) facing (-?[\d.]+) deg, (\w+) cover'
    if ($text -notmatch $pattern) { return $null }
    return @{ x = [double]::Parse($Matches[1], $inv); y = [double]::Parse($Matches[2], $inv); z = [double]::Parse($Matches[3], $inv)
        yaw = [double]::Parse($Matches[4], $inv); height = $Matches[5]; text = $text }
}
function PawnAt {
    $text = Ask 'mevr state'
    if ($text -match 'at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)') {
        return @{ x = [double]::Parse($Matches[1], $inv); y = [double]::Parse($Matches[2], $inv); z = [double]::Parse($Matches[3], $inv) }
    }
    return $null
}
# Shepard `metres` behind the slot (against its facing into the cover), at his own height, the view turned into the cover.
function PutBehind($s, [double]$metres) {
    # (PowerShell's names are case-insensitive: $s, never $slot, beside the -Slot parameter.)
    $here = PawnAt
    $rad = $s.yaw * [Math]::PI / 180.0
    $x = $s.x - $metres * 100.0 * [Math]::Cos($rad)
    $y = $s.y - $metres * 100.0 * [Math]::Sin($rad)
    $z = $s.z + 35.0  # a slot stands 31 units under a standing pawn's centre on its floor (Lazarus); a little above, it settles
    Note (Ask ('mevr cover put me {0:0} {1:0} {2:0}' -f $x, $y, $z))
    Steer-Face -Yaw $s.yaw -NoCheck
    Start-Sleep -Milliseconds 800
    Note ('put {0:0.00} m behind {1} slot {2} (at ({3:0}, {4:0}, {5:0}) facing {6:0} deg, {7} cover), facing it' -f $metres, $Link, $Slot,
        $s.x, $s.y, $s.z, $s.yaw, $s.height)
}
function Verdict([string]$label) {
    $text = Ask 'mevr cover scripted test'
    $first = ($text -split "`n")[0]
    Note "$label -> $first"
    Note ("  " + (Ask 'mevr cover where'))
    return $first
}

# The owner's calibration (prep.ps1 -CalibrationKey owner puts its key in before the launch): the replays at his height.
. (Join-Path $W 'tools\owner-calibration.ps1')
. (Join-Path $W 'tools\steer-common.ps1')
Steer-Init -Out $out
$cal = Use-OwnerCalibrationLe2 -Holder $Holder
$stand = $cal.StandEyeM.ToString($inv)
$script:standEye = @('--stand-eye', $stand)
$script:standPath = $null
HoldStanding
Start-Sleep -Seconds 2
if (Close-FirstRunMenuLe2 $out) { Note 'the first-run controller guide was open (the game paused): closed with B'; HoldStanding }
Start-Sleep -Seconds 6  # the posture's standing reference rises toward the replay's eye with a 2 s time constant
$from = (ReadLog).Count
Note ("cover-crouch {0}: phases {1}; {2}; owner calibration [Calibration.{3}]: standing {4} m, crouched {5} m" -f $Tag,
    ($Phases -join ','), (Ask 'mevr state'), $cal.Key, $cal.StandEyeM, $cal.CrouchEyeM)
$slotNow = SlotOf $Link $Slot
if ($null -eq $slotNow) { Note "no $Link slot $Slot within 4 m: $((Ask 'mevr cover scripted test') -replace "`n", ' | ')"; throw "no $Link slot $Slot near Shepard" }
Note ("the slot: {0}" -f (($slotNow.text -split "`n")[0]))
$drop = $DropM.ToString($inv)
$step = $StepM.ToString($inv)

if ($Phases -contains 'native' -or $Phases -contains 'seated') {
    if ($NativeOp) {
        # The sequels' `mevr instances` (a class and a name's text), then `mevr activate <n> 0`: the op's own input fired.
        $found = Ask ("mevr instances SFXGame.SFXSeqAct_IsPawnInCover {0}" -f $NativeOp) 30
        Note "instances $NativeOp -> $($found -replace "`n", ' | ')"
        if ($found -match '\[(\d+)\] [^\n]*IsPawnInCover') { Note (Ask ("mevr activate {0} 0" -f $Matches[1])) }
        else { throw "no live SFXSeqAct_IsPawnInCover named $NativeOp (is its level streamed in?)" }
    }
}
foreach ($phase in @('native', 'step', 'together')) {
    if ($Phases -notcontains $phase) { continue }
    PutBehind $slotNow $BackM
    Verdict "$phase, standing $BackM m behind" | Out-Null
    $ease = if ($phase -eq 'together') { '1.0' } else { '0.5' }
    $plan = if ($phase -eq 'together') { "stand:2,step@0@$step+crouch@${drop}:6" } else { "stand:2,step@0@${step}:2,step@0@$step+crouch@${drop}:6" }
    Play $plan "$phase.mevrrec" @('--ease', $ease) -extraSeconds -3.5 -NoHold  # the verdict 2-3 s into the held squat
    Verdict "$phase, during the squat after the step ($step m, $drop m)" | Out-Null
    Start-Sleep -Seconds 3
    HoldStanding
    Start-Sleep -Seconds 3
    Verdict "$phase, standing again" | Out-Null
}
if ($Phases -contains 'pushes') {
    # With a weapon drawn ME2 walks crouched (CombatCrouched); with it away its explore set has no crouched walk and the game
    # stands Shepard up at every push: the owner's case. The weapon away first (the top bar's Holster, TryHolster).
    Note ("holster first: " + (Ask 'mevr omni holster'))
    Start-Sleep -Seconds 2
    PutBehind $slotNow 2.6
    $pulse = "crouch@${drop}+forward:0.2,crouch@${drop}:0.45"
    $plan = "stand:2,crouch@${drop}:2," + ((1..5 | ForEach-Object { $pulse }) -join ',') + ",crouch@${drop}:5"
    Play $plan 'pushes.mevrrec' @('--ease', '0.4', '--stick', '0.5') -extraSeconds -2.5 -NoHold
    Verdict 'pushes, crouched still after five pushes toward the slot' | Out-Null
    Note ("  " + (Ask 'mevr cover where'))
    Start-Sleep -Seconds 1.5
    HoldStanding
    Start-Sleep -Seconds 3
}
if ($Phases -contains 'l3') {
    PutBehind $slotNow 0.8
    Verdict 'l3, standing 0.8 m behind' | Out-Null
    Play 'stand:1,l3:0.06,stand:3' 'l3-crouch.mevrrec'
    Verdict 'l3, after a click' | Out-Null
    Play 'stand:1,l3:0.06,stand:3' 'l3-stand.mevrrec'
    Verdict 'l3, after a second click' | Out-Null
}
if ($Phases -contains 'seated') {
    # A seated player (the calibration's play position; here the development builds' [Debug] playPosition in the stretch's own
    # settings file, never the player's calibration.ini): the physical crouch is off, L3 crouches. 0.8 m behind the slot.
    $ini = Join-Path $bin 'ASI\LE2MEVR.ini'
    if (-not (Select-String -LiteralPath $ini -Pattern '^\s*shared\s*=\s*0' -Quiet)) { throw "$ini is not a stretch's own file ([Debug] shared = 0)" }
    Add-Type -Namespace Mevr -Name Profile -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern bool WritePrivateProfileString(string section, string key, string value, string file);
'@ -ErrorAction SilentlyContinue
    [void][Mevr.Profile]::WritePrivateProfileString('Debug', 'playPosition', 'seated', $ini)
    Note '[Debug] playPosition = seated'
    Start-Sleep -Seconds 3  # the mod's calibration re-reads the game's file within a second of a change
    PutBehind $slotNow 0.8
    Verdict 'seated, 0.8 m behind' | Out-Null
    Play "stand:2,crouch@${drop}:3" 'seated-squat.mevrrec' -extraSeconds -1.0
    Verdict 'seated, a real squat (the physical crouch is off seated)' | Out-Null
    Play 'stand:1,l3:0.06,stand:3' 'seated-l3.mevrrec'
    Verdict 'seated, after L3' | Out-Null
    Play 'stand:1,l3:0.06,stand:3' 'seated-l3-stand.mevrrec'
    Verdict 'seated, after a second L3' | Out-Null
    [void][Mevr.Profile]::WritePrivateProfileString('Debug', 'playPosition', $null, $ini)
    Note '[Debug] playPosition removed'
    Start-Sleep -Seconds 3
}
Start-Sleep -Seconds 2
$lines = @(ReadLog)
$mine = @($lines | Select-Object -Skip $from)
Set-Content -LiteralPath (Join-Path $out 'log.txt') -Value $mine -Encoding utf8
$keys = 'posture: (physical|crouch request|stand request|the game|putting back|a lean|L3|Shepard|standing eye|cover watch)|scripted cover:|replay drives the floor|floor lock: raw camera|console: mevr (activate|find)|calibration: position'
$summary = @($mine | Where-Object { $_ -match $keys })
Set-Content -LiteralPath (Join-Path $out 'summary.txt') -Value $summary -Encoding utf8
Note ("{0} log lines, {1} in the summary: {2}" -f $mine.Count, $summary.Count, (Join-Path $out 'summary.txt'))

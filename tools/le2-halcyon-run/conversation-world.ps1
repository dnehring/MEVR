# SPDX-License-Identifier: MIT
# First-person conversations in the world on ME2 and ME3 (docs/trilogy-plan.md T49, game/SequelConversationWorld; research/
# le2-conversations-in-world.md), by script on the fake headset: with a stretch open (prep.ps1, launch.ps1, load.ps1) the world
# mode set for this session (`mevr convo world on|off`), a conversation started, snapshots of the eyes while it plays, the
# module's and the renderer's lines collected, the setting given back.
#
#   tools\le2-halcyon-run\conversation-world.ps1 -Holder <you> [-Game LE2|LE3] [-World on|off] [-Start a|fire:<Class>:<text>]
#       [-FaceYaw <deg>] [-Seconds 40] [-Every 6] [-Walk 0] [-Tag what] [-Stances] [-Hide body|person] [-Hands view|chest]
#       [-StartInput 0] [-Before 'console line', ...] [-Finally 'console line', ...] [-Pick <position>] [-Replies] [-Skip]
#       [-Pitch <deg>] [-Yaw <deg>] [-StandEye <m>] [-LineSeconds 5]
# -Start plot:<fixture>:<map>:<level>:<index>:<expected>:<desired>
#                          LE2 development only, protected career. See research/normandy-debrief-height.md.
#
# -LineSeconds <s>         each line moves on after that long and the run ends once the conversation is over (line-pace.ps1;
#                          0, the default: every line its length, the run its whole -Seconds).
# -Start a                 the tracked hands stand still and A is pressed (the game's use of what the head looks at: the
#                          mod's interact line names it first); -FaceYaw turns the view there before (Steer-Face).
# -Start fire:<Class>:<t>  `mevr instances <Class> <t>`, then `mevr activate 0 0`: the level's own start action fired
#                          (SFXSeqAct_StartConversation / BioSeqAct_StartConversation, as ME1's conversation-launch fires it).
# -Walk <s>                during the conversation the left stick pushed forward that long (a player walking, never an
#                          automatic walk), once the first snapshot is taken.
# -Stances                 the scene's records from above (`mevr convo stances on`, ME1's records), judged at the end by
#                          tools/conversation-stance.py --findings and --heads (findings.txt; tools/scene_audit.py's rules).
# -Hide body|person        a broken run (`mevr convo hide ... on`): the player's body or the owner's mesh hidden while held; the
#                          findings must name body-not-drawn / person-not-drawn (the canary of those rules on the sequels).
# -Hands view|chest        where the replayed hands are held (view: up in front of the eyes, the drawn-body checks; chest: out of
#                          the eye snapshots, research/le2-conversations-in-world.md 7.1).
# -StartInput <n>          the start action's input fired (ME3's start: 1 preloads, then starts; 0 elsewhere).
# -Replies                 while the conversation plays, the wheel's first card picked as the stick and A pick it (`mevr convo
#                          pick <position>`, the wheel's own SelectConversationEntry), a second at a time; the lines themselves
#                          play as authored (a line's matinee, Shepard's walk in it).
# -Skip                    with -Replies, a line without a wheel is skipped too (`mevr convo exit skip`; ME3's SkipNode).
# -Pitch, -Yaw             the replayed head pitched (negative: down) or turned right that far for the whole run.
# -AfterStartYaw           replace the replayed yaw after the start input, so gaze can select an interaction
#                          before watching a different actor. Absolute replay angle, positive to the right.
# -Before 'line', ...      console lines run before the start (`god`, `mevr setloc ...`, a broken run's switch such as `mevr convo
#                          circle ownerwalks on`); `sleep:<s>` waits that long. -Finally lines run at the end (the switch off).
# -During 'line', ...      console lines run once the scene is under way, at the first snapshot (-Every seconds after the
#                          start): a broken run's test stick (`mevr convo walk to <x> <y> <s>`) sent before a scene that opens with
#                          a cut is a stick still out through the cut, and the walk rule holds it (lane RUNS2).
# -Pick <position>         each snapshot's wait, the wheel's reply at that position when a wheel is up (`mevr convo pick`), so
#                          the conversation goes on by itself (0: never).
# -Pitch <deg>             the replayed head pitched that far (negative: down; the wheel in front sits 26 degrees down).
# -StandEye <m>            the replays stand the player's eyes that high over the real floor (version 2 recordings, steer-common's
#                          Steer-Init -StandEye; the held view's height at the player's, research/69 item 50); 0: version 1.
# Results: the stretch's session folder, convo-<tag>-<time>\ (steer.txt, console.txt, snapshots.txt, lines.txt: the mod's
# `conversation world:` lines and the renderer's [VRSTATE] lines since the start).
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [ValidateSet('on', 'off')][string]$World = 'on',
    [string]$Start = 'a',
    [double]$FaceYaw = [double]::NaN,
    [double]$Seconds = 40,
    [double]$Every = 6,
    [double]$Walk = 0,
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'convo',
    [switch]$Stances,
    [ValidateSet('', 'body', 'person')][string]$Hide = '',
    [ValidateSet('view', 'chest')][string]$Hands = 'view',
    [int]$StartInput = 0,
    [string[]]$Before = @(),
    [string[]]$Finally = @(),
    [int]$Pick = 0,
    [switch]$Replies,
    [switch]$Skip,
    [double]$Pitch = 0.0,
    [double]$Yaw = 0.0,
    [string[]]$During = @(),
    [double]$StandEye = 0.0,
    [double]$LineSeconds = 0,
    [ValidateRange(-180,180)][double]$AfterStartYaw
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\common.ps1"
. "$PSScriptRoot\..\steer-common.ps1"
. "$PSScriptRoot\line-pace.ps1"
$name = if ($Game -eq 'LE3') { 'ME3' } else { 'ME2' }
$current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
if (-not (Test-Path -LiteralPath $current)) { throw "no $name stretch is open: prep.ps1, launch.ps1, load.ps1 first" }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open $name stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process ('MassEffect' + $Game.Substring(2)) -ErrorAction SilentlyContinue)) { throw "$name is not running" }
$out = Join-Path $open.session ('convo-' + $Tag + '-' + (Get-Date -Format 'HHmmss'))
Steer-Init -Out $out -Hands $Hands -Pitch $Pitch -Yaw $Yaw -StandEye $StandEye
$bin = Get-MELEBinDir (Find-MELEInstall).Root $Game
$log = Join-Path $bin ('Logs\{0}MEVR.log' -f $Game)
$halcyonLog = Join-Path $env:LOCALAPPDATA ('{0}\{0}_Log.txt' -f $(if ($Game -eq 'LE3') { 'MELE3VR' } else { 'MELE2VR' }))
function ReadLines([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return @() }
    $s = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite,Delete')
    try { return @((New-Object IO.StreamReader($s)).ReadToEnd() -split "`r?`n") } finally { $s.Dispose() }
}
$from = (ReadLines $log).Count
$fromHalcyon = (ReadLines $halcyonLog).Count
$started = Get-Date

Steer-Note ("conversation world on {0}: world {1}, start {2}" -f $name, $World, $Start)
Steer-Note ('state: ' + (Steer-Ask 'mevr state').Trim())
Steer-Note ('world: ' + (Steer-Ask "mevr convo world $World").Trim())
if ($Stances) { Steer-Note ('stances: ' + (Steer-Ask 'mevr convo stances on').Trim()) }
if ($Hide) { Steer-Note ('broken run: ' + (Steer-Ask "mevr convo hide $Hide on").Trim()) }
Steer-Hold
Start-Sleep -Seconds 1
try {
    foreach ($line in $Before) {
        if ($line -match '^sleep:(\d+)$') { Start-Sleep -Seconds ([int]$Matches[1]); continue }
        Steer-Note ("before: {0}: {1}" -f $line, (Steer-Ask $line).Trim())
        Start-Sleep -Milliseconds 1500
    }
    if (-not [double]::IsNaN($FaceYaw)) { Steer-Face -Yaw $FaceYaw -NoCheck; Start-Sleep -Milliseconds 800 }
    if ($Start -match '^plot:([\w-]+):(\w+):(\w+):(\d+):(-?\d+):(-?\d+)$') {
        $spec = $Matches.Clone()
        if ($Game -ne 'LE2' -or $World -ne 'on') { throw 'Plot starts require LE2 in world mode' }
        . "$PSScriptRoot\session-common.ps1"
        . "$PSScriptRoot\load-common.ps1"
        . "$PSScriptRoot\plot-start.ps1"
        . "$PSScriptRoot\..\owner-calibration.ps1"
        $null = Read-RunSession $Holder LE2 $false
        if (Close-FirstRunMenuLe2 $out) { Steer-Hold }
        Start-PlotScene $Holder $spec[1] $spec[2] $spec[3] $spec[4] $spec[5] $spec[6]
        & powershell -NoProfile -File "$PSScriptRoot\..\game-watch.ps1" -UntilWorld -TimeoutS 60
        if ($LASTEXITCODE) { throw 'World failed after plot start' }
        Assert-RunLock $Holder
        Steer-Note ('after plot start: ' + (Steer-Ask "mevr stream chunks $($spec[3])").Trim())
    } elseif ($Start -eq 'a') {
        $selected = @(ReadLines $log | Select-Object -Skip $from | Select-String 'interact: (A would use|nothing to use)' | Select-Object -Last 1 |
            ForEach-Object { $_.Line })
        Steer-Note ('interact: ' + ($selected -join ''))
        Steer-Play 'stand+a:0.15,stand:0.5'
    } elseif ($Start -match '^fire:([A-Za-z0-9_.]+):(.*)$') {
        Steer-Note ('instances: ' + (Steer-Ask ("mevr instances {0} {1}" -f $Matches[1], $Matches[2])).Trim())
        Steer-Note ('activate: ' + (Steer-Ask "mevr activate 0 $StartInput").Trim())
    } else {
        throw "-Start: a or fire:<Class>:<text>"
    }
    if ($PSBoundParameters.ContainsKey('AfterStartYaw')) {
        Start-Sleep -Milliseconds 1100
        $script:SteerYaw = $AfterStartYaw
        Steer-Hold
        Steer-Note "after start: replay yaw $AfterStartYaw degrees"
    }
    $deadline = (Get-Date).AddSeconds($Seconds)
    $n = 0
    $walked = $Walk -le 0
    $nextShot = (Get-Date).AddSeconds($Every)
    Pace-Init -LineSeconds $LineSeconds
    while ((Get-Date) -lt $deadline) {
        if ($Replies -or $LineSeconds -gt 0) {
            # A second at a time: the wheel's first card picked (a line skipped with -Skip, or once it played -LineSeconds); a
            # snapshot every -Every seconds; the scene over once its conversation is (-LineSeconds).
            Start-Sleep -Milliseconds 1000
            $cards = (Steer-Ask 'mevr thespian cards').Trim()
            if ($Replies -and $cards -match 'wheel up' -and $cards -match '\[(\d+)\] reply \d+ category \d+ style \d+( unskippable)?:') {
                Steer-Note ('reply: ' + (Steer-Ask ('mevr convo pick ' + $Matches[1])).Trim())
            } elseif ($Replies -and $Skip -and $cards -notmatch 'no conversation') {
                Steer-Note ('skip: ' + (Steer-Ask 'mevr convo exit skip').Trim())
            } elseif ((Pace-Poll -Cards $cards) -eq 'ended') {
                break
            }
            if ((Get-Date) -lt $nextShot) { continue }
            $nextShot = (Get-Date).AddSeconds($Every)
        } else {
            Start-Sleep -Milliseconds ([int]($Every * 1000))
        }
        ++$n
        Steer-Note ('state: ' + (Steer-Ask 'mevr state').Trim() + ' | ' + (Steer-Ask 'mevr convo world').Trim())
        Steer-Snapshot ("$Tag-$n")
        if ($Pick -gt 0) { Start-Sleep -Seconds 2; Steer-Note ('pick: ' + (Steer-Ask "mevr convo pick $Pick").Trim()) }
        if (-not $walked) {
            $walked = $true
            $null = Steer-Push -Angle 0 -Seconds $Walk
        }
        if ($n -eq 1) {
            foreach ($line in $During) { Steer-Note ("during: {0}: {1}" -f $line, (Steer-Ask $line).Trim()) }
        }
    }
} finally {
    # With -StandEye the replay (its floor sample) stops only after the world mode is given back (that ends the scene): stopped
    # first, the player's eye fell back to the null driver's 1.7526 m a second before the end, an 11.6 cm step at 1.869 m in every
    # scene's height measure (research/69 item 50, lane HEIGHT2).
    if ($StandEye -le 0) { Steer-Stop }
    foreach ($line in $Finally) { Steer-Note ("finally: {0}: {1}" -f $line, (Steer-Ask $line).Trim()) }
    if ($Hide) { Steer-Note ('broken run off: ' + (Steer-Ask "mevr convo hide $Hide off").Trim()) }
    if ($Stances) { Steer-Note ('stances back: ' + (Steer-Ask 'mevr convo stances auto').Trim()) }
    Steer-Note ('world back: ' + (Steer-Ask 'mevr convo world auto').Trim())
    if ($StandEye -gt 0) { Start-Sleep -Milliseconds 500; Steer-Stop }
    $lines = @(ReadLines $log | Select-Object -Skip $from | Select-String 'conversation world:|halcyon bridge: (a conversation|the conversation)|depth of field|letterbox') |
        ForEach-Object { $_.Line }
    $lines += '--- renderer'
    $lines += @(ReadLines $halcyonLog | Select-Object -Skip $fromHalcyon | Select-String '\[VRSTATE\]|\[MEVR-HELDVIEW\]|CAPTURE_STALL') | ForEach-Object { $_.Line }
    Set-Content -LiteralPath (Join-Path $out 'lines.txt') -Value $lines -Encoding utf8
    Steer-Snapshots -Since $started | Out-Null
    Steer-Note ("lines: {0} -> {1}" -f $lines.Count, (Join-Path $out 'lines.txt'))
    if ($Stances) {
        # The records since the start, judged by ME1's rules (tools/scene_audit.py) and listed head by head.
        $since = $started.ToString('yyyy-MM-ddTHH:mm:ss')
        $stance = Join-Path $script:SteerRoot 'tools\conversation-stance.py'
        $judged = @(& python -I $stance --findings --since $since 2>&1) + '--- heads' + @(& python -I $stance --heads --since $since 2>&1)
        Set-Content -LiteralPath (Join-Path $out 'findings.txt') -Value $judged -Encoding utf8
        $sheets = @(& python -I $stance --since $since --out $out 2>&1)
        Steer-Note ("findings: {0}; sheets: {1}" -f (($judged | Select-String 'findings$' | Select-Object -Last 1) -join ''), ($sheets -join '; '))
    }
}

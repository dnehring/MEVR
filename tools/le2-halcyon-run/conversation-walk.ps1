# SPDX-License-Identifier: MIT
# Walking in a first-person scene on ME2 and ME3, by script on the fake headset (research/97, lane AUD3; the rule the owner approved
# on 2026-11-28, research/97 section 5.6): with a stretch open (prep.ps1, launch.ps1, load.ps1) the world mode on for this session,
# the walk's guard set (`mevr convo walkguard on|off`), a scene started, and the stick pushed by the mod's test stick (`mevr convo walk
# x y s`, ME1's console word: no game pad, so the game's own wheel is not steered) at each wheel while it is up (the rule holds it:
# the `walk:` end line's metres with the wheel up read 0) and again during the line after the pick, then the walk's own account
# (`mevr convo walking`, the scene's `walk:` end line) and the records from above.
#
#   tools\le2-halcyon-run\conversation-walk.ps1 -Holder <you> [-Game LE2|LE3] -Start a|fire:<Class>:<text>[@<input>]|wait [-StartInput 0]
#       [-Guard on|off] [-Triggers auto|all|script|off] [-Wheels 2] [-PushS 3] [-Seconds 60] [-Tag walk] [-Stances] [-Before 'line', ...]
#       [-Moment] [-Pitch <deg>] [-FaceYaw <deg>] [-Expect <conversation name>] [-BeginWaitS 10] [-StandEye <m>] [-EyeBurst]
#       (through powershell -File: -Before 'line one | line two | sleep:3')
#
# -Start a      A pressed with the tracked hands still (the game's use of what the head looks at; the interact line names it).
#               Several starts joined by ' || ' are tried in order until a conversation begins (each waits -BeginWaitS for the
#               module's `conversation N (...) begins` line): tools/scene-reach.ps1's `a || fire:<the event's first action>@0 ||
#               fire:<the start>@0`. A fire's `@<input>` is the input fired (else -StartInput). `idle` presses and fires nothing
#               and waits for a begin (a trigger the approach walked into).
# -Before lines `walk:X,Y[,within]` walks there with the stick (steer-common's Walk-To: short pushes, never a teleport);
#               `face:<yaw>` turns the view to that world yaw, `faceat:X,Y` toward that point from where he stands; `sleep:<s>`;
#               anything else is a console line. A walk stuck before a point presses A once (a door that opens on use), then goes on.
# -Expect       a conversation name (or part of it): reach.json says whether the one that began is it (tools/scene-reach.ps1).
#
# -FaceYaw <deg> the view turned to that world yaw before the start (Steer-Face, as conversation-world.ps1's): a set entry's facing
#               where the route leaves another (ME3's Avina after the ride, lane CIRC1).
# -StandEye <m> the replays stand the player's eyes that high (version 2 recordings, conversation-world.ps1's; research/69 item 50).
# -Wheels <n>   the wheels walked at (each: forward while it is up, then the reply at its first card, then back during the line
#               that follows); later wheels are answered at once. -Moment: no wheel is waited for (a level cutscene): forward, then
#               sideways, every -PushS seconds.
# -Picks first|cover  each wheel's reply: `first` the first card (a hub wheel then loops on its first reply); `cover` the reply this
#               run took the fewest times, then -FlowPlan's rank, then the wheel's order, and once every card was taken a reply that
#               ends the conversation (research/110 section 11). -FlowPlan <json>: tools/scene-flow.py plan --out (its rank: the
#               fewest lines to the lines it targets; its ends). After the run: python -I tools/scene-flow.py report.
# -StartAt <entry>  the conversation (-Expect) begins at that start of its starting list, not the game's first whose condition
#               holds (`mevr convo startat`, a test: put back as it ends): the lines only another start reaches (research/110
#               section 11.1; tools/scene-flow.py plan names them, `plan --start <entry>` plans from there).
# -EyeBurst     at the scene's first wheel, before anything is pushed or picked, the pick is held for a burst of eye snapshots
#               judged for a picture problem in one eye only (tools/eye-burst.ps1, research/112): eyes.json and eyes.txt in the
#               run's folder, and an `eyes: <verdict> (...)` line at the end of findings.txt (written without -Stances too);
#               the scene's time is lengthened by the burst's. No wheel (a -Moment, a scene that never shows one): no eyes.json,
#               and findings.txt says `eyes: not taken (...)`.
# -LineSeconds <s>  a line without a wheel moves on after that long and the run ends once the conversation is over (line-pace.ps1;
#               0, the default: every line its length, the run its whole -Seconds; a -Moment never ends early).
# Results: the stretch's session folder, conversation-walk-<tag>-<time>\ (console.txt, steer.txt, walk.txt: the mod's walk lines,
# the end lines and `mevr convo walking`; findings.txt with -Stances or -EyeBurst; eyes.json with -EyeBurst).
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE3',
    [Parameter(Mandatory)][string]$Start,
    [int]$StartInput = 0,
    [ValidateSet('on', 'off')][string]$Guard = 'on',
    [ValidateSet('auto', 'all', 'script', 'off')][string]$Triggers = 'auto',
    [ValidateSet('cinema','world')][string]$Observe,
    [int]$Wheels = 2,
    [double]$PushS = 3.0,
    [double]$Seconds = 60,
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = 'walk',
    [switch]$Stances,
    [switch]$Moment,
    [string[]]$Before = @(),
    [double]$Pitch = 0.0,
    [double]$FaceYaw = [double]::NaN,
    [string]$Expect = '',
    [double]$BeginWaitS = 10,
    [double]$StandEye = 0.0,
    [ValidateSet('first', 'cover')][string]$Picks = 'first',
    [string]$FlowPlan = '',
    [int]$StartAt = -1,
    [switch]$EyeBurst,
    [double]$LineSeconds = 0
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
$out = Join-Path $open.session ('conversation-walk-' + $Tag + '-' + (Get-Date -Format 'HHmmss'))
Steer-Init -Out $out -Hands chest -Pitch $Pitch -StandEye $StandEye
$bin = Get-MELEBinDir (Find-MELEInstall).Root $Game
$log = Join-Path $bin ('Logs\{0}MEVR.log' -f $Game)
function ReadLines([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return @() }
    $s = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite,Delete')
    try { return @((New-Object IO.StreamReader($s)).ReadToEnd() -split "`r?`n") } finally { $s.Dispose() }
}
function WheelCard {
    $cards = (Steer-Ask 'mevr thespian cards').Trim()
    $script:lastCards = $cards   # (the lines' pace reads the same answer: line-pace.ps1)
    if ($cards -match 'wheel up' -and $cards -match '\[(\d+)\] reply \d+ category \d+ style \d+( unskippable)?:') { return [int]$Matches[1] }
    return -1
}
# The wheel's picks (research/110 section 11): `first` the first card (the runner's old way: a hub wheel loops on its first
# reply); `cover` the card whose reply this run took the fewest times, ties to the flow plan's rank (tools/scene-flow.py plan:
# the fewest lines to a target line), then the wheel's order; once every card was taken, a reply that ends the conversation.
# tools/scene-flow.py's choose() is the same rule (its plan prints the lines this should play).
$script:taken = @{}
$script:topicAttempted = $false
$script:flow = if ($FlowPlan) { Get-Content -LiteralPath $FlowPlan -Raw | ConvertFrom-Json } else { $null }
function Flow-Rank([int]$reply) {
    if ($null -eq $script:flow) { return $null }
    $p = $script:flow.rank.PSObject.Properties[[string]$reply]
    if ($null -eq $p) { return $null }
    return [int]$p.Value
}
function Get-Cards {
    $text = Steer-Ask 'mevr thespian cards'
    if ($text -notmatch 'wheel up') { return @() }
    $cards = @()
    foreach ($m in [regex]::Matches($text, '\[(\d+)\] reply (\d+) category \d+ style \d+( unskippable)?( NOT A CARD)?')) {
        if ($m.Groups[4].Success) { continue }
        $cards += [pscustomobject]@{ position = [int]$m.Groups[1].Value; reply = [int]$m.Groups[2].Value }
    }
    return $cards
}
function Pick-Card {
    $cards = @(Get-Cards)
    $topic = $null
    if (!$Observe -and $Game -eq 'LE2' -and $null -ne $script:flow -and $script:flow.PSObject.Properties['probeTopic']) {
        $topic = [int]$script:flow.probeTopic
        if ($script:taken.Count -eq 0 -and @($cards | Where-Object { $_.reply -eq $topic }).Count -eq 0) {
            if ($script:topicAttempted) { return $false }
            $script:topicAttempted = $true
            Steer-Note ("menu probe R{0}: {1}" -f $topic, (Steer-Ask "mevr thespian investigate $topic").Trim())
            $cards = @(Get-Cards)
            if (@($cards | Where-Object { $_.reply -eq $topic }).Count -eq 0) { return $false }
        }
    }
    if ($cards.Count -eq 0) { return $false }
    $order = $cards
    if ($Picks -eq 'cover') {
        $ends = if ($null -ne $script:flow) { @($script:flow.ends) } else { @() }
        $allTaken = @($cards | Where-Object { -not $script:taken.ContainsKey($_.reply) }).Count -eq 0
        $order = @($cards | Sort-Object @{ Expression = { if ($allTaken -and ($ends -contains $_.reply)) { 0 } else { 1 } } },
            @{ Expression = { if ($script:taken.ContainsKey($_.reply)) { $script:taken[$_.reply] } else { 0 } } },
            @{ Expression = { if ($null -eq (Flow-Rank $_.reply)) { 1 } else { 0 } } },
            @{ Expression = { $r = Flow-Rank $_.reply; if ($null -eq $r) { 0 } else { $r } } },
            @{ Expression = { $_.position } })
    }
    foreach ($c in $order) {
        if ($null -ne $topic -and $script:taken.Count -eq 0 -and $c.reply -ne $topic) { continue }
        $answer = (Steer-Ask "mevr convo pick $($c.position)").Trim()
        if ($answer -match 'picked position \d+ at wheel location \d+: called') {
            $script:taken[$c.reply] = 1 + $(if ($script:taken.ContainsKey($c.reply)) { $script:taken[$c.reply] } else { 0 })
            Steer-Note ("reply ({0}): card {1}, reply {2} (taken {3}x, rank {4}; the cards: {5}): {6}" -f $Picks, $c.position, $c.reply,
                $script:taken[$c.reply], (Flow-Rank $c.reply), (($cards | ForEach-Object { "$($_.position):R$($_.reply)" }) -join ' '), $answer)
            return $true
        }
        Steer-Note ("reply ({0}): card {1} (reply {2}) not picked: {3}" -f $Picks, $c.position, $c.reply, $answer)
        if ($answer -match "no wheel up") { return $false }
    }
    return $false
}
# -EyeBurst: the burst and its check in a process of its own (eyes.json, eyes.txt in the run's folder); its line kept for findings.txt.
$script:eyesLine = ''
function Take-EyeBurst([string]$at) {
    Steer-Note "eye burst at $at (the pick held)"
    $t0 = Get-Date
    $said = @(& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $script:SteerRoot 'tools\eye-burst.ps1') -Tag $Tag -Out $out -Holder $Holder 2>&1 |
        ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $line = $said | Where-Object { $_ -like 'eyes:*' } | Select-Object -Last 1
    if (-not $line) { $line = "eyes: unusable (eye-burst.ps1 said nothing; exit $code)" }
    $script:eyesLine = $line
    Steer-Note ("{0} [{1:0} s]" -f $line, ((Get-Date) - $t0).TotalSeconds)
    return ((Get-Date) - $t0).TotalSeconds
}
$from = (ReadLines $log).Count
$started = Get-Date
Steer-Note ("conversation walk on {0}: guard {1}, start {2}" -f $name, $Guard, $Start)
# Through `powershell -File` a list arrives as one string: lines may also be given as one string split by ' | '.
if ($Before.Count -eq 1 -and $Before[0] -like '* | *') { $Before = @($Before[0] -split ' \| ') }
if ($Observe -and ($Start -notin @('a','idle') -or $Moment -or $Stances -or $StartAt -ge 0 -or $LineSeconds -ne 0 -or $EyeBurst -or
    @($Before | Where-Object { $_ -notmatch '^(walk:|face:|faceat:|sleep:|mevr instances |mevr setloc )' }).Count)) {
    throw 'Observer needs natural A/trigger start, full lines and no scene overrides'
}
try {
    if ($Observe) {
        $wanted = if ($Observe -eq 'cinema') { 'off' } else { 'on' }
        Steer-Note ('world: ' + (Steer-Ask "mevr convo world $wanted").Trim())
        $armed = Steer-Ask "mevr convo observe $Observe"
        if ($armed -notmatch 'observer armed') { throw "Observer failed: $armed" }
    } else {
        Steer-Note ('world: ' + (Steer-Ask 'mevr convo world on').Trim())
        Steer-Note ('guard: ' + (Steer-Ask "mevr convo walkguard $Guard").Trim())
        Steer-Note ('triggers: ' + (Steer-Ask "mevr convo walktriggers $Triggers").Trim())
        if ($Stances) { Steer-Note ('stances: ' + (Steer-Ask 'mevr convo stances on').Trim()) }
    }
    Steer-Hold
    Start-Sleep -Seconds 1
    $prefix = if ($Observe) { 'director observer' } else { 'conversation world' }
    $walks = @()
    $walkStuck = $false
    foreach ($line in $Before) {
        if ($line -match '^sleep:(\d+)$') { Start-Sleep -Seconds ([int]$Matches[1]); continue }
        if ($line -match '^walk:(-?[\d.]+),(-?[\d.]+)(,([\d.]+))?$') {
            if ($walkStuck) { $walks += @{ to = @([double]$Matches[1], [double]$Matches[2]); arrived = $false; skipped = $true; distance = -1 }; continue }
            $within = if ($Matches[4]) { [double]$Matches[4] } else { 60.0 }
            $tx = [double]$Matches[1]; $ty = [double]$Matches[2]
            # Face the way first, as a player walking does: the view yaw is then known and locked (Steer-Face -NoCheck), so a push
            # that slides along a wall teaches no wrong heading (lane REACH1: the learned yaw swung 90 degrees push by push).
            $here = Steer-Where
            if ($here) { Steer-Face -Yaw ([Math]::Atan2($ty - $here.y, $tx - $here.x) * 180.0 / [Math]::PI) -NoCheck; Start-Sleep -Milliseconds 400 }
            $w = Walk-To -X $tx -Y $ty -Within $within -MaxSteps 12 -Label 'the approach'
            if (-not $w.arrived) {
                # Stuck before the way's next point: as a player at a closed door, A once (a door that opens on use), then on.
                Steer-Note 'the approach is stuck: A once (a door that opens on use), then the walk again'
                Steer-Play 'stand+a:0.15,stand:0.5'
                Start-Sleep -Milliseconds 2000
                $w = Walk-To -X $tx -Y $ty -Within $within -MaxSteps 6 -Label 'the approach, after A'
                # Still stuck: the rest of the way lies past what stops him; the start is tried from here.
                if (-not $w.arrived) { $walkStuck = $true; Steer-Note 'the approach stays stuck: the rest of the way skipped' }
            }
            $walks += @{ to = @([double]$Matches[1], [double]$Matches[2]); arrived = [bool]$w.arrived; distance = [double]$w.distance }
            continue
        }
        if ($line -match '^face:(-?[\d.]+)$') { Steer-Face -Yaw ([double]$Matches[1]) -NoCheck; Start-Sleep -Milliseconds 800; continue }
        if ($line -match '^faceat:(-?[\d.]+),(-?[\d.]+)$') {
            # The view turned toward a point from wherever the walk ended (a walk stopped short still faces the thing to use).
            $here = Steer-Where
            if ($here) { Steer-Face -Yaw ([Math]::Atan2([double]$Matches[2] - $here.y, [double]$Matches[1] - $here.x) * 180.0 / [Math]::PI) -NoCheck }
            Start-Sleep -Milliseconds 800
            continue
        }
        Steer-Note ("before: {0}: {1}" -f $line, (Steer-Ask $line).Trim())
        Start-Sleep -Milliseconds 1500
    }
    if (-not [double]::IsNaN($FaceYaw)) { Steer-Face -Yaw $FaceYaw -NoCheck; Start-Sleep -Milliseconds 800 }
    if ($StartAt -ge 0) {   # the conversation's other start (`mevr convo startat`; put back by the module as it ends)
        if (-not $Expect) { throw '-StartAt needs -Expect (the conversation whose start moves)' }
        Steer-Note ('startat: ' + (Steer-Ask "mevr convo startat $Expect $StartAt").Trim())
    }
    # Each start in turn until a conversation begins (the module's begin line in the mod's log since this run began).
    $attempts = @()
    $began = $null
    foreach ($one in @($Start -split ' \|\| ' | ForEach-Object { $_.Trim() } | Where-Object { $_ })) {
        # The first start also counts a begin since this run began (the walk's A at a door can start the scene itself).
        $mark = if ($attempts.Count -eq 0) { $from } else { (ReadLines $log).Count }
        if ($one -eq 'wait') {
            Steer-Note 'start: none fired (the level plays its own scene: the prologue)'
        } elseif ($one -eq 'idle') {
            Steer-Note 'start idle: nothing pressed or fired (a trigger the walk crossed starts it; a begin waited for)'
        } elseif ($one -eq 'a') {
            $selected = @(ReadLines $log | Select-Object -Skip $from | Select-String 'interact: (A would use|nothing to use)' | Select-Object -Last 1 |
                ForEach-Object { $_.Line })
            Steer-Note ('start a: interact: ' + ($selected -join ''))
            Steer-Play 'stand+a:0.15,stand:0.5'
        } elseif ($one -match '^fire:([A-Za-z0-9_.]+):([^@]*)(@(\d+))?$') {
            $fireInput = if ($Matches[4]) { [int]$Matches[4] } else { $StartInput }
            Steer-Note ('instances: ' + (Steer-Ask ("mevr instances {0} {1}" -f $Matches[1], $Matches[2])).Trim())
            Steer-Note ('activate: ' + (Steer-Ask "mevr activate 0 $fireInput").Trim())
        } else {
            throw '-Start: a, fire:<Class>:<text>[@<input>] or wait (several joined by '' || '')'
        }
        $t0 = Get-Date
        $hit = $null
        while ($one -ne 'wait' -and ((Get-Date) - $t0).TotalSeconds -lt $BeginWaitS) {
            Start-Sleep -Milliseconds 500
            $hit = @(ReadLines $log | Select-Object -Skip $mark | Select-String "$($prefix): conversation \d+ \((.+?)\) begins: (.+)$" | Select-Object -First 1)
            if ($hit.Count -gt 0) { $hit = $hit[0]; break }
            $hit = $null
        }
        $attempt = @{ start = $one; began = $null -ne $hit; afterS = [math]::Round(((Get-Date) - $t0).TotalSeconds, 1) }
        if ($hit) {
            $attempt.conversation = $hit.Matches[0].Groups[1].Value
            $attempt.mode = $hit.Matches[0].Groups[2].Value
            $began = $attempt
        }
        Steer-Note ("start {0}: {1}" -f $one, $(if ($hit) { 'began ' + $attempt.conversation + ': ' + $attempt.mode } else { "nothing began in $BeginWaitS s" }))
        $attempts += $attempt
        if ($began -or $one -eq 'wait') { break }
    }
    if ($StartAt -ge 0 -and -not $began) { Steer-Note ('startat: ' + (Steer-Ask 'mevr convo startat off').Trim()) }
    $reach = @{ attempts = $attempts; walks = $walks; began = $null -ne $began; expect = $Expect; startAt = $StartAt }
    if ($began) {
        $reach.conversation = $began.conversation
        $reach.mode = $began.mode
        $reach.start = $began.start
        $reach.world = $began.mode -match 'shown in the world'
        $reach.rightScene = (-not $Expect) -or ($began.conversation -like "*$Expect*")
    }
    $reach | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $out 'reach.json') -Encoding utf8
    # Nothing began from any start: nothing to walk in (the runner's reach.json says so).
    $deadline = if ($began -or $Start -eq 'wait') { (Get-Date).AddSeconds($Seconds) } else { Get-Date }
    if (-not ($began -or $Start -eq 'wait')) { Steer-Note 'no conversation began: the scene is not played' }
    # A push during the first lines (whatever the wheel: a scene may have none), once the opening has settled.
    if (!$Observe -and ($began -or $Start -eq 'wait')) {
        Start-Sleep -Seconds 4
        Steer-Note ("the first lines: push forward: {0}" -f (Steer-Ask ("mevr convo walk 0 1 {0}" -f $PushS)).Trim())
        Start-Sleep -Milliseconds ([int]($PushS * 1000 + 300))
        Steer-Note ('walking: ' + (Steer-Ask 'mevr convo walking').Trim())
    }
    $walked = 0
    $pushes = @(@(0, 1), @(1, 0), @(0, -1), @(-1, 0))
    $k = 0
    Pace-Init -LineSeconds $LineSeconds -Moment:$Moment
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 800
        if ($Moment) {
            $p = $pushes[$k % 4]; ++$k
            Steer-Note ("push ({0}, {1}): {2}" -f $p[0], $p[1], (Steer-Ask ("mevr convo walk {0} {1} {2}" -f $p[0], $p[1], $PushS)).Trim())
            Start-Sleep -Milliseconds ([int]($PushS * 1000 + 300))
            Steer-Note ('walking: ' + (Steer-Ask 'mevr convo walking').Trim())
            continue
        }
        $card = WheelCard
        if ($Observe) {
            if (@(ReadLines $log | Select-Object -Skip $from | Select-String 'director end: ').Count) { break }
            if ($card -ge 0) { Pick-Card | Out-Null }
            continue
        }
        if ($card -lt 0) {
            if ((Pace-Poll -Cards $script:lastCards) -eq 'ended') { break }
            continue
        }
        if ($EyeBurst -and -not $script:eyesLine) {
            # The first wheel: nothing pushed or picked yet, the head held still by the replay; the scene's time grows by the burst's.
            $deadline = $deadline.AddSeconds((Take-EyeBurst 'the first wheel'))
            $card = WheelCard
            if ($card -lt 0) { continue }
        }
        if ($walked -lt $Wheels) {
            ++$walked
            Steer-Note ("wheel {0} up: push forward with the wheel up: {1}" -f $walked, (Steer-Ask ("mevr convo walk 0 1 {0}" -f $PushS)).Trim())
            Start-Sleep -Milliseconds ([int]($PushS * 1000 + 300))
            Steer-Note ('walking: ' + (Steer-Ask 'mevr convo walking').Trim())
            if ((WheelCard) -ge 0) { Pick-Card | Out-Null }
            Start-Sleep -Milliseconds 1200
            Steer-Note ("after the pick: push back during the line: {0}" -f (Steer-Ask ("mevr convo walk 0 -1 {0}" -f $PushS)).Trim())
            Start-Sleep -Milliseconds ([int]($PushS * 1000 + 300))
            Steer-Note ('walking: ' + (Steer-Ask 'mevr convo walking').Trim())
            if ($walked -eq 1) { Steer-Snapshot "$Tag-wheel" }
        } else {
            Pick-Card | Out-Null
        }
    }
} finally {
    # Each step on its own: one that throws must not leave the mod's overrides on for the next scene (the 2026-12-04 sweep's
    # citasl_stalk_intro_c stopped after the replay's stop and never sent the rest, research/114 section 11).
    $back = {
        param([scriptblock]$step)
        try { & $step } catch { Write-Host "putting back failed: $($_.Exception.Message) at $(($_.InvocationInfo.PositionMessage -replace '\s+', ' ').Trim())" }
    }
    if ($Observe) {
        & $back { Steer-Note ((Steer-Ask 'mevr convo observe off').Trim()) }
    } else {
        & $back { Steer-Note ('walking at the end: ' + (Steer-Ask 'mevr convo walking').Trim()) }
        & $back { Steer-Ask 'mevr convo walk off' | Out-Null }
    }
    if ($StandEye -le 0) { & $back { Steer-Stop } }  # (with -StandEye after the world mode is given back: conversation-world.ps1's reason)
    if ($Stances) { & $back { Steer-Note ('stances back: ' + (Steer-Ask 'mevr convo stances auto').Trim()) } }
    if (!$Observe) {
        & $back { Steer-Note ('guard back: ' + (Steer-Ask 'mevr convo walkguard on').Trim()) }
        & $back { Steer-Note ('triggers back: ' + (Steer-Ask 'mevr convo walktriggers auto').Trim()) }
    }
    & $back { Steer-Note ('world back: ' + (Steer-Ask 'mevr convo world auto').Trim()) }
    if ($StandEye -gt 0) { Start-Sleep -Milliseconds 500; & $back { Steer-Stop } }
    $lines = @(ReadLines $log | Select-Object -Skip $from | Select-String 'conversation world: (walk:|conversation \d+ \(|conversation \d+: (opening|the stick|the walk|overheard)|moment \d+: (the stick|the walk|a matinee)|scene \d+: the walk|the test stick|conversation \d+: .*after|conversation \d+: .*: on the 3D screen|moment \d+: .* after)') |
        ForEach-Object { $_.Line }
    Set-Content -LiteralPath (Join-Path $out 'walk.txt') -Value $lines -Encoding utf8
    # The scene's final mode (lane RUNS2): the begin line says `shown in the world` before the presence rules at the opening ran,
    # and they can send it to the 3D screen a moment later (procer_illusive_intro_d): reach.json keeps the begin's as modeAtBegin.
    $reachFile = Join-Path $out 'reach.json'
    if (!$Observe -and $reach -and $reach.began -and (Test-Path -LiteralPath $reachFile)) {
        $final = & python -I (Join-Path $script:SteerRoot 'tools\scene-reach.py') mode --file (Join-Path $out 'walk.txt') --conversation $reach.conversation 2>&1 | Select-Object -Last 1
        try { $final = $final | ConvertFrom-Json } catch { $final = $null }
        if ($final -and $final.mode) {
            $reach.modeAtBegin = $reach.mode
            $reach.mode = $final.mode
            $reach.world = [bool]$final.world
            $reach | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $reachFile -Encoding utf8
            if (-not $final.world -and $reach.modeAtBegin -match 'shown in the world') { Steer-Note ("the scene's final mode: " + $final.mode) }
        }
    }
    Steer-Snapshots -Since $started | Out-Null
    Steer-Note ("walk lines: {0} -> {1}" -f $lines.Count, (Join-Path $out 'walk.txt'))
    if ($Stances) {
        $since = $started.ToString('yyyy-MM-ddTHH:mm:ss')
        $stance = Join-Path $script:SteerRoot 'tools\conversation-stance.py'
        $judged = @(& python -I $stance --findings --since $since 2>&1) + '--- audit' + @(& python -I $stance --audit --since $since 2>&1)
        Set-Content -LiteralPath (Join-Path $out 'findings.txt') -Value $judged -Encoding utf8
        Steer-Note ("findings: {0}" -f (($judged | Select-String 'findings$' | Select-Object -Last 1) -join ''))
    }
    if ($EyeBurst) {
        $eyes = if ($script:eyesLine) { $script:eyesLine } elseif ($Moment) { 'eyes: not taken (a moment: no wheel)' } else { 'eyes: not taken (no wheel came up)' }
        Add-Content -LiteralPath (Join-Path $out 'findings.txt') -Value $eyes -Encoding utf8
        Steer-Note $eyes
    }
}

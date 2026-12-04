# SPDX-License-Identifier: MIT
# The regression set of first-person scenes, played and judged (research/69 "Auditing scenes by rule"; the skill
# `first-person-scene-audit`): every scene of tools/conversation-audit-set.json from its save, with the overhead records on and a
# record at each of the first lines, through tools/fake-headset-session.ps1 (deploy, back up, fake headset, launch, restore);
# then what each scene measured and what it did not, with a contact sheet of its eye snapshots (tools/audit-report.py), the rules'
# findings (tools/scene_audit.py) and the comparison with the baseline. About 12 minutes, 15 with -Long.
#
#   tools/conversation-audit.ps1 [-Long] [-Only sta20_chorban_dlg,ice20_opold_dlg] [-IgnoreSlot] [-NoDeploy]
#   tools/conversation-audit.ps1 -Canaries [-Canary empty-chamber,no-hands]   the broken runs, each in a game of its own: each must
#                                                     be caught (research/69 "Broken runs the audit must catch")
#   tools/conversation-audit.ps1 -Plays 3 [-Holder <you>]   each scene played up to 3 times in the one game (its save loaded again
#                                                     each time; default 2): the next play only when the plays so far call for it
#                                                     (conversation-stance.py --replay-check; -AllPlays plays every one); a
#                                                     regression says how many plays showed it; -WriteBaseline merges the
#                                                     plays (scene_audit.merge_plays). -Holder: the run lock's holder (taken by the
#                                                     caller: this script does not take it): its deadline is pushed after each
#                                                     scene and no scene starts within 6 minutes of its hard cap
#   tools/conversation-audit.ps1 [-LineSeconds 5]    each line moves on after 5 s unless someone is walking (0: -Pace full, every
#                                                     line its length); the pace goes into a written baseline
#   tools/conversation-audit.ps1 -WriteBaseline      the run's numbers become the baseline (after a change judged good)
#   tools/conversation-audit.ps1 -Judge <yyyy-MM-ddTHH:mm:ss> [-JudgeUntil <time>] [-Session <folder>]   judge an earlier run
#                                                     again, no game (-JudgeUntil: only its records, not later runs')
#   tools/conversation-audit.ps1 -Plan [-Long] [-Canaries]   print the run scripts it would play, no game
#
# Exit code 1 when the comparison finds a regression, a scene's body was not measured, an expectation failed, or a broken run
# passed clean. The game must be free (another session's run would be disturbed).
param(
    [string]$Set = '',
    [string]$Baseline = '',
    [switch]$WriteBaseline,
    [switch]$Long,
    [string[]]$Only = @(),
    [switch]$IgnoreSlot,
    [switch]$NoDeploy,
    [string]$Judge = '',
    [string]$JudgeUntil = '',
    [string]$Session = '',
    [switch]$Plan,
    [switch]$Canaries,
    [string[]]$Canary = @(),
    [ValidateRange(1, 10)][int]$Plays = 2,
    [switch]$AllPlays,
    [double]$LineSeconds = 5,
    [string]$Holder = ''
)
$ErrorActionPreference = 'Stop'
$tools = $PSScriptRoot
# `powershell -File ... -Only a,b` passes one string "a,b" (2026-11-13: a pass that played nothing): lists split here.
$Only = @($Only | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$Canary = @($Canary | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if (-not $Set) { $Set = Join-Path $tools 'conversation-audit-set.json' }
if (-not $Baseline) { $Baseline = Join-Path $tools 'conversation-audit-baseline.json' }
# A baseline plays every play: its findingPlays are what a later run's one play is trusted against ("the baseline's plays split on").
if ($WriteBaseline -and -not $Judge) { $AllPlays = [switch]$true }

function Expand([string]$path) { [Environment]::ExpandEnvironmentVariables($path) }
function Q([string]$text) { $text -replace "'", "''" }

# Tracked hands in every scene (research/69 "The body that stayed at the mark", 2026-11-13): the fake headset has no
# controllers, so without a recording's hands arm IK and the body follower never run, and the council hearing's body left 5.7 m
# from the player in the owner's headset was a 1.3 s blip here. The set's `hands` (a scene's own, else the set's) is a
# tools/make-walk-recording.py --plan, replayed with its inputs from the moment each scene is fired, the hands held up in front of
# the eyes (--hands view) so every eye snapshot shows Shepard's drawn hands where the controllers are ("Seeing the body in the
# audit").
function Hands([string]$plan) {
    $dir = Join-Path $env:LOCALAPPDATA 'MEVR\audit-hands'
    New-Item -ItemType Directory -Force $dir | Out-Null
    # (A set's `eyeHeight` raises only the replayed head: the fake headset's floor reading stays its own, 0, so the view rose
    # with it, 2026-11-13. Kept for a runtime whose floor follows the replay.)
    $eye = if ($data.eyeHeight) { [double]$data.eyeHeight } else { 0.0 }
    $file = Join-Path $dir (($plan -replace '[^A-Za-z0-9]+', '-') + $(if ($eye) { '-eye' + ($eye -replace '[^0-9]', '') } else { '' }) + '-view.mevrrec')
    $maker = Join-Path $tools 'make-walk-recording.py'
    # Made again whenever the maker changed (the hands' pose is the maker's).
    if (-not (Test-Path $file) -or (Get-Item $file).LastWriteTime -lt (Get-Item $maker).LastWriteTime) { & python -I $maker $file --plan $plan --hands view --eye-height $eye | Out-Null }
    $file
}

# The run script's lines for one scene. $handsPlan '' replays no hands; $mustFind and $breaks make it a broken run.
function Scene-Lines($s, [string]$before, [string]$after, [string]$handsPlan, [string[]]$mustFind, [string]$breaks) {
    # With -Long a scene may play longer (`longSeconds`, `longEndAfter`: the council hearing to its own end and its fade to black).
    $seconds = if ($Long -and $s.longSeconds) { [int]$s.longSeconds } elseif ($s.seconds) { [int]$s.seconds } else { 75 }
    $endAfter = if ($Long -and $null -ne $s.longEndAfter) { [int]$s.longEndAfter } else { $s.endAfter }
    # (a scene's own `lineSeconds`: one whose finding needs its lines played out; 0 every line its length)
    $lineS = if ($null -ne $s.lineSeconds) { [double]$s.lineSeconds } else { $LineSeconds }
    $common = "-Pace full -LineSeconds $lineS -Seconds $seconds -Stances -Lines 4 -Key $($s.key)"
    if ($endAfter) { $common += " -EndAfter $endAfter" }
    if ($Long -and $s.longPlayOut) { $common += ' -PlayOut' }
    if ($s.turnAt) { $common += " -TurnAt $($s.turnAt)" }
    if ($s.wanderAt) { $common += " -WanderAt $($s.wanderAt)" }
    if ($s.holdThroughPick) { $common += ' -HoldThroughPick' }
    if ($s.stickTurnAt) { $common += " -StickTurnAt $($s.stickTurnAt)" }
    if ($null -ne $s.startEntry) { $common += " -StartEntry $($s.startEntry)" }
    $common += " -Before '$(Q $before)'"
    if ($after) { $common += " -After '$(Q $after)'" }
    if ($handsPlan) { $common += " -Replay '$(Hands $handsPlan)' -HandsPlan '$(Q "$handsPlan, held in view")'" }
    if ($data.snapshotEvery) { $common += " -SnapshotEvery $($data.snapshotEvery)" }
    if ($s.expect) { $common += ' -Expect ' + ((@($s.expect) | ForEach-Object { "'$(Q $_)'" }) -join ',') }
    if ($mustFind) { $common += ' -MustFind ' + ((@($mustFind) | ForEach-Object { "'$(Q $_)'" }) -join ',') + " -Breaks '$(Q $breaks)'" }
    # The scene's record goes to the session folder ($Session is the dot-sourcing session's: tools/fake-headset-session.ps1).
    $common += ' -Report (Join-Path $Session ''audit-report.jsonl'')'
    $title = if ($breaks) { "broken run, $breaks" } else { $s.kind }
    "Say '##### $($s.key): $(Q $title)'"
    if ($s.save) {
        "& tools\conversation-from-save.ps1 -Save '$(Expand $s.save)' -Action '$($s.action)' -Class '$($s.class)' $common 2>&1"
    } else {
        $l = $data.lists.($s.from)
        $saveDir = if ($l.saveDir) { " -SaveDir '$(Expand $l.saveDir)'" } else { '' }
        "& tools\conversation-from-save.ps1 -All -Career $($l.career) -List '$(Expand $l.list)' -FirstSlot $($l.firstSlot)$saveDir -Only $($s.slot) $common 2>&1"
    }
}

function Default-Before($s) {
    # A console line before the scene (a scripted walk's player walking along: `mevr convo follow on`); every other scene starts
    # with it off. The set's `bodyScale` draws the body at a tall player's size first (the fake headset has no height of its own,
    # so its body was never scaled: the owner's 1.185 put his view 1.2 m too high in the council hearing, 2026-11-13).
    $line = if ($s.before) { $s.before } else { 'mevr convo follow off' }
    if ($data.bodyScale) { $line = "mevr body scale $($data.bodyScale)`n" + $line }
    $line
}

function Default-Hands($s) { if ($s.hands) { $s.hands } elseif ($data.hands) { $data.hands } else { '' } }

# Plays a run script in a session of its own; returns that session's folder.
function Play([string[]]$lines, [string]$tag) {
    $run = Join-Path $env:TEMP ("conversation-audit-{0}-{1}.ps1" -f $tag, (Get-Date -Format 'yyyyMMdd-HHmmss'))
    [IO.File]::WriteAllLines($run, $lines)
    $from = Get-Date
    $sessionArgs = @{ Tag = $tag; Run = $run }
    if ($IgnoreSlot) { $sessionArgs.IgnoreSlot = $true }
    if ($NoDeploy) { $sessionArgs.NoDeploy = $true }
    # Printed, not returned (a function's output is its return value).
    & (Join-Path $tools 'fake-headset-session.ps1') @sessionArgs 2>&1 | ForEach-Object { Write-Host $_ }
    $root = Join-Path $env:LOCALAPPDATA 'MEVR\sessions'
    Get-ChildItem -LiteralPath $root -Directory | Where-Object { $_.Name -like "*-$tag" -and $_.CreationTime -ge $from.AddSeconds(-5) } |
        Sort-Object CreationTime | Select-Object -Last 1 -ExpandProperty FullName
}

# What each scene measured and what it did not, its contact sheet, and the broken runs' verdicts (tools/audit-report.py).
function Report-Session([string]$folder) {
    if (-not $folder) { Write-Host 'no session folder found: nothing measured'; return 1 }
    & python -I (Join-Path $tools 'audit-report.py') $folder | ForEach-Object { Write-Host $_ }
    return $LASTEXITCODE
}

# The lines' pace, written into a baseline and checked against a compared one (an earlier run judged again with -Judge has none
# unless -LineSeconds is given: its pace was the run's).
$pace = @()
if (-not $Judge -or $PSBoundParameters.ContainsKey('LineSeconds')) {
    $pace = @('--pace', $(if ($LineSeconds -gt 0) { 'lines {0:0.#} s' -f $LineSeconds } else { 'full' }))
}

function Judge-Run([string]$since) {
    # Printed to the host (Write-Host, which `*>&1` and Tee-Object also catch; Out-Host bypasses every stream): a function's
    # output is its return value, and only the exit code is returned.
    $stance = Join-Path $tools 'conversation-stance.py'
    $window = @('--since', $since, '--game', 'LE1')
    if ($JudgeUntil) { $window += @('--until', $JudgeUntil) }   # (tools/scene-check.ps1: the baseline's own run, judged again)
    Write-Host "##### findings since $since"
    & python -I $stance --findings @window | ForEach-Object { Write-Host $_ }
    if ($WriteBaseline) {
        & python -I $stance --baseline-write $Baseline @window @pace | ForEach-Object { Write-Host $_ }
        return 0
    }
    if (-not (Test-Path $Baseline)) {
        Write-Host "no baseline at $Baseline yet: run again with -WriteBaseline once this run is judged good"
        return 0
    }
    Write-Host "##### against the baseline ($Baseline)"
    & python -I $stance --baseline-compare $Baseline @window @pace | ForEach-Object { Write-Host $_ }
    return $LASTEXITCODE
}

if ($Judge) {
    $code = Judge-Run $Judge
    if ($Session) { $code = [math]::Max($code, (Report-Session $Session)) }
    exit $code
}

$data = Get-Content -Raw $Set | ConvertFrom-Json

if ($Canaries) {
    # Broken runs (research/69 "Broken runs the audit must catch"): each in a game of its own (a council run needs a fresh game
    # process, and a test switch must not outlive its run), unless the set gives several the same `game` (switches each scene
    # puts back itself: the drawn and stick rules' runs share one game).
    $code = 0
    $games = [ordered]@{}
    foreach ($c in $data.canaries) {
        if ($Canary.Count -gt 0 -and $Canary -notcontains $c.name) { continue }
        $g = if ($c.game) { $c.game } else { $c.name }
        if (-not $games.Contains($g)) { $games[$g] = New-Object System.Collections.ArrayList }
        [void]$games[$g].Add($c)
    }
    foreach ($g in $games.Keys) {
        $lines = @('# Written by tools/conversation-audit.ps1 -Canaries (dot-sourced by tools/fake-headset-session.ps1).')
        $names = @()
        foreach ($c in $games[$g]) {
            $s = $data.scenes | Where-Object { $_.key -eq $c.key } | Select-Object -First 1
            if (-not $s) { Write-Host "broken run $($c.name): no scene $($c.key) in the set"; $code = 1; continue }
            $before = Default-Before $s
            if ($c.switch) { $before += "`n" + $c.switch }
            $handsPlan = if ($null -ne $c.hands) { $c.hands } else { Default-Hands $s }
            # A broken run's `long`: its scene as with -Long (the council hearing to its own end: Udina's exit, popped-out).
            $wasLong = $Long
            if ($c.long) { $Long = $true }
            $lines += @(Scene-Lines $s $before $c.restore $handsPlan @($c.mustFind) $c.breaks)
            $Long = $wasLong
            $names += $c.name
        }
        if ($names.Count -eq 0) { continue }
        if ($Plan) { $lines; continue }
        Write-Host "##### broken runs in one game: $($names -join ', ')"
        $since = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
        $folder = Play $lines "canary-$g"
        # The broken runs' window (lane RUNS2): the scene ledger and the baselines leave its plays out (tools/scene-ledger.py).
        $row = [ordered]@{ game = 'LE1'; key = ($names -join ','); id = $null; canary = ($names -join ','); since = $since;
            until = (Get-Date -Format 'yyyy-MM-ddTHH:mm:ss') }
        [IO.File]::AppendAllText((Join-Path $env:LOCALAPPDATA 'MEVR\audit-entries.jsonl'), ($row | ConvertTo-Json -Compress) + "`n",
            (New-Object Text.UTF8Encoding $false))
        $code = [math]::Max($code, (Report-Session $folder))
    }
    exit $code
}

$lines = @('# Written by tools/conversation-audit.ps1 (dot-sourced by tools/fake-headset-session.ps1).')
if ($Holder) { $lines += @('. (Join-Path $PWD ''tools\le2-halcyon-run\lock-budget.ps1'')', '$auditRoom = $true') }
# The adaptive replay (research/114 section 9): the next play of a scene only when its plays so far call for it
# (tools/conversation-stance.py --replay-check against the baseline: a regression, a finding the baseline's plays split on, no
# baseline record, nothing judged; after two plays, only plays that disagree). -AllPlays plays every one.
$replayBase = if (Test-Path $Baseline) { $Baseline } else { 'none' }
foreach ($s in $data.scenes) {
    if ($Only.Count -gt 0 -and $Only -notcontains $s.key) { continue }
    if ($s.long -and -not $Long) { continue }
    $lines += "`$sceneFrom = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'; `$again = `$true"
    for ($play = 1; $play -le $Plays; $play++) {
        $adaptive = $play -gt 1 -and -not $AllPlays
        if ($adaptive) {
            $lines += "if (`$again) { `$why = @(& python -I tools\conversation-stance.py --replay-check '$(Q $replayBase)' --since `$sceneFrom --game LE1 --key '$(Q $s.key)' 2>&1); `$again = (`$LASTEXITCODE -eq 3); Say ('play $play of ${Plays}: ' + `$(if (`$again) { 'again: ' } else { 'not needed: ' }) + (`$why -join ' | ')) }"
            $lines += 'if ($again) {'
        }
        # (with -Holder: each scene only while the stretch has room, the deadline pushed after it)
        if ($Holder) {
            $lines += "if (`$auditRoom -and -not (Lock-Room '$(Q $Holder)' 6)) { Say 'stretch at its cap: the rest not played'; `$auditRoom = `$false }"
            $lines += 'if ($auditRoom) {'
        }
        if ($Plays -gt 1) { $lines += "Say 'play $play of $Plays'" }
        $lines += @(Scene-Lines $s (Default-Before $s) '' (Default-Hands $s) @() '')
        if ($Holder) { $lines += "Lock-Progress '$(Q $Holder)'"; $lines += '}' }
        if ($adaptive) { $lines += '}' }
    }
}
if ($Plan) { $lines; exit 0 }
$began = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
$folder = Play $lines 'audit'
$code = Report-Session $folder
exit ([math]::Max($code, (Judge-Run $began)))

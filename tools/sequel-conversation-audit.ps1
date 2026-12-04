# SPDX-License-Identifier: MIT
# The sequels' regression sets of first-person scenes, played and judged (research/96 for ME2, research/97 for ME3; ME1's twin is
# tools/conversation-audit.ps1, the skill `first-person-scene-audit`): every scene of the game's set
# (tools/conversation-audit-set-le2.json, tools/conversation-audit-set-le3.json) from its save or fixture, with the overhead
# records on, through the sequels' runner (tools/le2-halcyon-run: prep, launch, load, the set's route, the scene by
# conversation-world.ps1 or, for an entry with `walkCheck`, conversation-walk.ps1; finish), then the rules' findings
# (tools/scene_audit.py through tools/conversation-stance.py) compared with the game's baseline
# (tools/conversation-audit-baseline-le2.json, -le3.json). About 2 minutes a scene.
#
#   tools\sequel-conversation-audit.ps1 -Holder <you> [-Game LE2|LE3] [-Only <key>[#<id>],...] [-NoPrep] [-BuildDir <tree>]
#                                       (an entry's `id`: the set gives one to each entry of a conversation it plays twice; its
#                                       conversation is judged and baselined as <scene key>#<id>; every entry's window goes to
#                                       %LOCALAPPDATA%\MEVR\audit-entries.jsonl, a broken run's with its canary's name)
#   tools\sequel-conversation-audit.ps1 -Holder <you> [-Game ...] -Canaries [-Canary person-vanished] [-Results <file.jsonl>]
#                                       broken runs: each caught (a canary's `entry` picks among entries of one key, `set` overrides
#                                       the entry's fields; -Results appends a line per run: tools/scene-audit-canaries.ps1 reads it)
#   tools\sequel-conversation-audit.ps1 -Holder <you> [-Game ...] -Plays 3   each entry played up to 3 times in the stretch (the save
#                                       loaded again each time, no relaunch; default 2): the next play only when the plays so far
#                                       call for it (conversation-stance.py --replay-check: a regression, a finding the baseline's
#                                       plays split on, no baseline record, nothing judged; after two, plays that disagree);
#                                       -AllPlays plays every one. A regression says how many plays showed it, and -WriteBaseline
#                                       merges the plays (scene_audit.merge_plays: what any play showed is excused). The lock's
#                                       deadline is pushed after each play, and no play starts within 6 minutes of its hard cap.
#   ... [-LineSeconds 5]                each line moves on after 5 s (the runner's skip; 0: every line plays its length). The pace
#                                       is written into a baseline and a compared baseline of another pace is noted.
#   tools\sequel-conversation-audit.ps1 -Holder <you> [-Game ...] -WriteBaseline   the run's numbers become the baseline
#   tools\sequel-conversation-audit.ps1 [-Game ...] -Judge <yyyy-MM-ddTHH:mm:ss> [-JudgeUntil <time>] [-WriteBaseline]   judge
#                                       records already written (-JudgeUntil: only that run's, not later runs')
#   tools\sequel-conversation-audit.ps1 [-Game ...] -Plan                          what it would play, no game
#   ... [-StandEye 1.869] [-Before 'mevr convo eyeheight old']   every scene's replays standing the player's eyes that high (version 2
#                                       recordings, steer-common's Steer-Init -StandEye; research/69 item 50) and extra console
#                                       lines before each scene's start (after its own `before`)
#
# A set entry: `key` (the -Only word), `kind`, a `save` (<career>\<file>, or a file of the set's top-level `career`; loaded only,
# never written) or a `fixture` (written into the run's own slot 990-999 of a test career: lazarus-fixture.py with `state`, else
# copied), `route` (console lines after the load; after a `mevr convo pick` or an `open` the world is waited for), `before` (lines
# conversation-world.ps1 runs after the world mode is on), `start` (`a`, `fire:<Class>:<text>`, else waited for: the save or the
# level plays it), `startInput`, `seconds`, `faceYaw`, `pitch`, `replies`, `pick`, `walk`, `walkCheck` (true: played by
# conversation-walk.ps1, the stick pushed at each wheel and after the pick), `moment`. ME3 runs with -RendererPreview on every
# runner command (the skill `sequel-run`).
# -NoPrep plays in the stretch the holder already has open (prep.ps1 and launch.ps1 done; nothing restored at the end); without it
# the script opens a stretch (prep.ps1 -BuildDir, launch.ps1) and closes it (finish.ps1) whatever happened. Take the run lock first
# (tools\le2-halcyon-run\run-lock.ps1 -Take -Wait -Holder <you>). Exit code 1 on a regression or a broken run that passed clean.
param(
    [string]$Holder = '',
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [string]$Set = '',
    [string]$Baseline = '',
    [string[]]$Only = @(),
    [switch]$NoPrep,
    [string]$BuildDir = '',
    [switch]$WriteBaseline,
    [string]$Judge = '',
    [string]$JudgeUntil = '',
    [switch]$Plan,
    [switch]$Canaries,
    [string[]]$Canary = @(),
    [string]$Results = '',
    [double]$StandEye = 0.0,
    [string[]]$Before = @(),
    [ValidateRange(1, 10)][int]$Plays = 2,
    [switch]$AllPlays,
    [double]$LineSeconds = 5
)
# Continue: under Stop, PowerShell 5.1 turns a native command's stderr into a terminating error (a load whose receipt failed only
# because the level's own autosave changed the save descriptor stopped a whole run, 2026-11-28); exit codes are checked instead.
$ErrorActionPreference = 'Continue'
$tools = $PSScriptRoot
$top = Split-Path $tools -Parent
$runner = Join-Path $tools 'le2-halcyon-run'
. (Join-Path $runner 'lock-budget.ps1')
$Only =@($Only | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$Canary = @($Canary | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if (-not $Set) { $Set = Join-Path $tools ('conversation-audit-set-{0}.json' -f $Game.ToLowerInvariant()) }
if (-not $Baseline) { $Baseline = Join-Path $tools ('conversation-audit-baseline-{0}.json' -f $Game.ToLowerInvariant()) }
if (-not $BuildDir) { $BuildDir = Join-Path $top 'build-trilogy' }
# A baseline plays every play: its findingPlays are what a later run's one play is trusted against ("the baseline's plays split on").
if ($WriteBaseline -and -not $Judge) { $AllPlays = [switch]$true }
$stance = Join-Path $tools 'conversation-stance.py'
$data = Get-Content -Raw $Set | ConvertFrom-Json
$game = if ($data.game) { $data.game } else { $Game }
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) ("BioWare\Mass Effect Legendary Edition\Save\{0}" -f $(if ($game -eq 'LE3') { 'ME3' } else { 'ME2' }))
# The runner's mode switches on every prep, launch, load and finish (the skill `sequel-run`: ME3 is -RendererPreview).
$mode = @('-Holder', $Holder, '-Game', $game)
if ($game -eq 'LE3') { $mode += '-RendererPreview' }

function Expand([string]$path) { [Environment]::ExpandEnvironmentVariables($path) }

# Each entry played, its window appended to %LOCALAPPDATA%\MEVR\audit-entries.jsonl (lane RUNS2, research/98 section 12): the
# judge keys an entry's conversation by its `id` (two entries of one conversation no longer share a baseline key), and leaves a
# broken run's scenes out of baselines and the scene ledger's plays (`canary`).
$entries = Join-Path $env:LOCALAPPDATA 'MEVR\audit-entries.jsonl'
function Note-Entry($s, [string]$since, [string]$canary) {
    if ($Plan) { return }
    $row = [ordered]@{ game = $game; key = $s.key; id = $(if ($s.id) { $s.id } else { $null }); canary = $(if ($canary) { $canary } else { $null });
        since = $since; until = (Get-Date -Format 'yyyy-MM-ddTHH:mm:ss') }
    [IO.File]::AppendAllText($entries, ($row | ConvertTo-Json -Compress) + "`n", (New-Object Text.UTF8Encoding $false))
}

# The lines' pace, written into a baseline and checked against a compared one (a run judged again with -Judge has none unless
# -LineSeconds is given: its pace was the run's).
$pace = @()
if (-not $Judge -or $PSBoundParameters.ContainsKey('LineSeconds')) {
    $pace = @('--pace', $(if ($LineSeconds -gt 0) { 'lines {0:0.#} s' -f $LineSeconds } else { 'full' }))
}

function Judge-Run([string]$since) {
    $window = @('--since', $since, '--game', $Game)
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

if ($Judge) { exit (Judge-Run $Judge) }

# The save a scene loads: its own (a career's file, loaded only), or its fixture written into the run's slot.
function Scene-Save($s) {
    if ($s.save) {
        if ($s.save -notmatch '\\' -and $data.career) { return (Join-Path $data.career $s.save) }  # a file of the set's career
        return $s.save
    }
    $f = $s.fixture
    if (-not $f -or $f.slot -lt 990 -or $f.slot -gt 999) { throw "$($s.key): a fixture needs a slot 990-999 (the run's own)" }
    $name = 'Save_0{0}.pcsav' -f $f.slot
    $target = Join-Path (Join-Path $saves $f.career) $name
    if ($Plan) { return (Join-Path $f.career $name) }
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target }  # an earlier scene's (the run's own slot)
    if ($null -ne $f.state) {
        $made = & python -I (Join-Path $runner 'lazarus-fixture.py') (Expand $f.from) $target --state $f.state 2>&1
        Write-Host ("fixture: " + ($made -join ' '))
        if ($LASTEXITCODE -ne 0) { throw "$($s.key): the fixture was not written" }
    } else {
        Copy-Item -LiteralPath (Expand $f.from) -Destination $target
        Write-Host "fixture: $(Expand $f.from) -> $target"
    }
    return (Join-Path $f.career $name)
}

# One scene: load, its route, settle, play it in first person with the records on.
function Play-Scene($s, [string[]]$extraBefore, [string[]]$finally) {
    $save = Scene-Save $s
    $hands = if ($s.hands) { $s.hands } elseif ($data.hands) { $data.hands } else { 'view' }
    $tag = (($s.key -split '[:. ]')[-1] -replace '[^A-Za-z0-9_-]', '-')
    $start = if ($s.start -match '^(a|fire:.+)$') { $s.start } else { 'wait' }  # else the save or the level plays it
    $before = @($s.before) + @($extraBefore) + @($script:Before) | Where-Object { $_ }  # (-Before: the script's, every scene's)
    # An entry of the walking check (research/97 section 5.6, `walkCheck`) or one the save or level starts by itself:
    # conversation-walk.ps1 (it waits for a scene, `-Start wait`).
    $walkCheck = [bool]$s.walkCheck -or $start -eq 'wait'
    if ($walkCheck) {
        $cw = @{ Holder = $Holder; Game = $game; Start = $start; Stances = $true; Tag = $tag }
        if ($null -ne $s.startInput) { $cw.StartInput = [int]$s.startInput }
        if ($s.moment) { $cw.Moment = $true }
        if ($null -ne $s.faceYaw) { $cw.FaceYaw = [double]$s.faceYaw }
    } else {
        $cw = @{ Holder = $Holder; Game = $game; Start = $start; Stances = $true; Hands = $hands; Tag = $tag }
        if ($null -ne $s.startInput) { $cw.StartInput = [int]$s.startInput }
        if ($null -ne $s.faceYaw) { $cw.FaceYaw = [double]$s.faceYaw }
        if ($s.replies) { $cw.Replies = $true }
        if ($s.pick) { $cw.Pick = [int]$s.pick }
        if ($s.walk) { $cw.Walk = [double]$s.walk }
        if ($s.during) { $cw.During = [string[]]@($s.during) }   # (lines once the scene is under way: conversation-world.ps1 -During)
        if ($finally.Count -gt 0) { $cw.Finally = [string[]]$finally }
    }
    if ($StandEye -gt 0) { $cw.StandEye = $StandEye }
    # (an entry's own `lineSeconds`: a scene whose finding needs its lines played out; 0 every line its length)
    $cw.LineSeconds = if ($null -ne $s.lineSeconds) { [double]$s.lineSeconds } else { $LineSeconds }
    if ($s.seconds) { $cw.Seconds = [double]$s.seconds }
    if ($null -ne $s.pitch) { $cw.Pitch = [double]$s.pitch }
    if ($before.Count -gt 0) { $cw.Before = [string[]]$before }
    $script = if ($walkCheck) { 'conversation-walk.ps1' } else { 'conversation-world.ps1' }
    if ($Plan) {
        Write-Host ("{0}: load {1}; route [{2}]; {3} {4}" -f $s.key, $save, (@($s.route) -join '; '), $script,
            (($cw.GetEnumerator() | ForEach-Object { "-$($_.Key) $($_.Value -join ',')" }) -join ' '))
        return
    }
    Write-Host "##### $($s.key): $($s.kind)"
    # An entry's `loadArgs` (load.ps1's -AutosaveAtLoad, -ArriveAtWheel, -WheelPick -1): a save that writes its own save as it
    # loads, or one landing in the conversation the route answers, arrives in seconds instead of the load's whole timeout.
    $loadArgs = @($s.loadArgs | Where-Object { $_ } | ForEach-Object { [string]$_ })
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'load.ps1') @mode -Save $save @loadArgs 2>&1 | Select-Object -Last 2 | ForEach-Object { Write-Host $_ }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $tools 'game-watch.ps1') -UntilWorld -TimeoutS 120 2>&1 | Select-Object -Last 1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "$($s.key): the world was not drawn after the load (game-watch exit $LASTEXITCODE)" }
    foreach ($line in @($s.route) | Where-Object { $_ }) {
        & (Join-Path $tools 'console.ps1') $line 2>&1 | Select-Object -Last 1 | ForEach-Object { Write-Host "route: $line -> $_" }
        if ($line -match '^(mevr convo pick|open )') {
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $tools 'game-watch.ps1') -UntilWorld -TimeoutS 120 2>&1 | Select-Object -Last 1 | ForEach-Object { Write-Host $_ }
        }
        Start-Sleep -Milliseconds 1500
    }
    if ($s.settleS) { Start-Sleep -Seconds ([int]$s.settleS) }
    & (Join-Path $runner $script) @cw 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
}

$code = 0
$began = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
$opened = $false
try {
    if (-not $Plan) {
        if (-not $Holder) { throw '-Holder is required to play (the run lock''s holder)' }
        if (-not $NoPrep) {
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'prep.ps1') @mode -Tag 'sequel-audit' -BuildDir $BuildDir 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -ne 0) { throw 'prep failed' }
            $opened = $true
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'launch.ps1') @mode 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -ne 0) { throw 'launch failed' }
        }
    }
    if ($Canaries) {
        foreach ($c in $data.canaries) {
            if ($Canary.Count -gt 0 -and $Canary -notcontains $c.name) { continue }
            # `entry`: which of the set's entries with that key (0 the first: Tali's reintroduction and walk-up share theirs); `set`:
            # the entry's fields this broken run plays differently (a push, the hands, the facing; lane RULES1).
            $index = if ($null -ne $c.entry) { [int]$c.entry } else { 0 }
            $s = @($data.scenes | Where-Object { $_.key -eq $c.key }) | Select-Object -Skip $index -First 1
            if (-not $s) { Write-Host "broken run $($c.name): no scene $($c.key) (entry $index) in the set"; $code = 1; continue }
            if ($c.set) {
                $s = $s | ConvertTo-Json -Depth 8 | ConvertFrom-Json
                foreach ($p in $c.set.PSObject.Properties) { $s | Add-Member -NotePropertyName $p.Name -NotePropertyValue $p.Value -Force }
            }
            $from = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
            try { Play-Scene $s @($c.switch) @($c.restore) } catch { Write-Host "broken run $($c.name): not played: $($_.Exception.Message)" }
            if ($Plan) { continue }
            foreach ($line in @($c.restore) | Where-Object { $_ }) {
                # (put back here too: a walkCheck entry's runner has no `finally`, and a switch must not outlive its run)
                & (Join-Path $tools 'console.ps1') $line 2>&1 | Select-Object -Last 1 | Out-Null
            }
            Note-Entry $s $from $c.name
            $found = @(& python -I $stance --findings --since $from --game $Game 2>&1)
            $found | Where-Object { $_ -match '^\s*\[!+\] ' } | ForEach-Object { Write-Host "  $($c.name): $($_.Trim())" }
            $hit = @($c.mustFind | Where-Object { $rule = $_; $found | Where-Object { $_ -match ("\] {0}:" -f [regex]::Escape($rule)) } })
            $all = @($found | ForEach-Object { if ($_ -match '\] ([a-z-]+):') { $Matches[1] } } | Sort-Object -Unique)
            if ($Results) {
                $row = [ordered]@{ game = $game; canary = $c.name; key = $c.key; since = $from; until = (Get-Date -Format 'yyyy-MM-ddTHH:mm:ss');
                    mustFind = @($c.mustFind); caught = $hit; found = $all }
                Add-Content -LiteralPath $Results -Value ($row | ConvertTo-Json -Compress -Depth 4) -Encoding UTF8
            }
            if ($hit.Count -gt 0) {
                Write-Host "broken run $($c.name): caught by $($hit -join ', ')"
            } else {
                Write-Host "BLIND: broken run $($c.name) ($($c.breaks)) passed: none of $($c.mustFind -join ', ') found"
                $code = 1
            }
        }
    } else {
        $left = @($data.scenes | Where-Object { $Only.Count -eq 0 -or $Only -contains $_.key -or ($_.id -and $Only -contains "$($_.key)#$($_.id)") })
        $stopped = $false
        # The adaptive replay (research/114 section 9): the next play only when the plays so far call for it (a regression, a
        # finding the baseline's plays split on, no baseline record, nothing judged; after two, only plays that disagree).
        $replayBase = if (Test-Path $Baseline) { $Baseline } else { 'none' }
        foreach ($s in $left) {
            $sceneFrom = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
            for ($play = 1; $play -le $Plays -and -not $stopped; $play++) {
                if ($play -gt 1 -and -not $AllPlays -and -not $Plan) {
                    $why = @(& python -I $stance --replay-check $replayBase --since $sceneFrom --game $Game --key $s.key 2>&1)
                    $again = $LASTEXITCODE -eq 3
                    Write-Host ("play $play of ${Plays}: " + $(if ($again) { 'again: ' } else { 'not needed: ' }) + ($why -join ' | '))
                    if (-not $again) { break }
                }
                if (-not $Plan -and -not (Lock-Room $Holder 6)) {
                    Write-Host "stretch at its cap: stopped before $($s.key) play $play (run again with -Only for the rest)"; $stopped = $true; $code = 1; break
                }
                if ($Plays -gt 1) { Write-Host "play $play of $Plays" }
                $from = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
                $ok = $true
                try { Play-Scene $s @() @() } catch { Write-Host "scene $($s.key) not played: $($_.Exception.Message)"; $code = 1; $ok = $false }
                Note-Entry $s $from ''
                if ($ok -and -not $Plan) { Lock-Progress $Holder }
            }
            if ($stopped) { break }
        }
    }
} finally {
    if ($opened) {
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'finish.ps1') @mode 2>&1 | Select-Object -Last 4 | ForEach-Object { Write-Host $_ }
    }
}
if ($Plan -or $Canaries) { exit $code }
exit ([math]::Max($code, (Judge-Run $began)))

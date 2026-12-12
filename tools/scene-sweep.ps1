# SPDX-License-Identifier: MIT
# The scene sweep (2026-12-03, research/114; the owner: "an audit of a sampled percentage, run as quickly as possible, mostly scripted,
# no agent driving it"): one command samples each game's first-person scenes by kind and by what holds the player (tools/scene-sweep.py
# sample: a percentage of each stratum, a seat, a ride, a black screen, a walk-and-talk and a far scene in every sweep), plays them
# unattended on the fake headset, stretch by stretch under the run lock, and judges them as a sample (tools/scene-sweep.py report:
# per kind the share of plays with a finding and what it stands for in the whole game, what varied from play to play, the reach
# failures apart, the eye checks, the trend against the previous sweep). Nothing to decide while it runs.
#
#   tools\scene-sweep.ps1                                         ME1, ME2, ME3: 5% of each stratum, an hour of the game each at most
#   tools\scene-sweep.ps1 -Games LE2 -Percent 10 -Hours 0         ME2 alone, 10%, no time budget (several stretches)
#   tools\scene-sweep.ps1 -Plays 3 -AllPlays -Eyes                each scene three times (what varies), an eye burst at each first wheel
#   tools\scene-sweep.ps1 -Plan                                   the samples and their cost, no game
#   tools\scene-sweep.ps1 -Report <sweep folder>                  judge a sweep again (no game)
#
# -Games      LE1, LE2, LE3 (any of them, in that order)
# -Percent    of each stratum's startable scenes, rounded up, at least one a stratum
# -Hours      the game time each game may take (0: none); the strata are filled round by round so a budget that runs out still
#             leaves each its first scenes
# -Plays N    each scene up to N times in a row in the same launch (its save loaded again; default 2): the next play only when a
#             play found something of severity 2+ or the plays disagree (research/114 section 9); findings that come and go are named
# -AllPlays   every scene all N times (the variance study)
# -Seed       the sample's (default: today's date, so a day's reruns pick the same scenes)
# -ApproachM  ME2/ME3: the walk up starts this far before the place a player starts the scene from (scene-reach.ps1 -ApproachM;
#             0 the whole route); the walk-in and the opening are the same, the minute of walking across the level is not
# -Eyes       an eye burst at each scene's first wheel (tools/eye-pair-check.py: one eye unstable, the eyes swapped, a thing in one
#             eye only)
# -Explore N  the sample is drawn from the scenes proven to start in the world (scene-sweep.py's proven(): started before, the last
#             attempt no failure, shown in the world), and N more not proven yet are played to grow that pool, reported apart
#             (default 1 a game); -Unproven draws from every startable scene instead (the sweep before 2026-12-03)
# -Retry      scenes whose last reach run failed are sampled too
# -Include    scene keys always played (a scene under investigation)
# -NoDeploy   ME1: play the installed build instead of build-mono (the fake-headset session deploys build-mono by default)
# -BuildDir   ME2/ME3's tree (prep.ps1; default build-trilogy)
# -Follow     ME2/ME3: -BuildDir is a run worktree's tree that follows main (tools/run-build.ps1): host and mod built before each
#             stretch, the mod alone between scenes (hot reload; a host change waits for the next stretch); results name the build
#
# The rules it keeps: one game run at a time across sessions (run-lock.ps1 -Take -Wait before each stretch: it waits for another
# session's run to end), the cap (no scene starts unless it fits before the hour's hard cap, the deadline pushed after each scene),
# finish.ps1 (ME2/ME3) or the fake-headset session (ME1) restoring the saves, settings and installed build in a `finally`. ME3 runs
# with -RendererPreview (the skill sequel-run). A stretch that plays nothing twice in a row ends that game's part (the report says
# what was not played).
# Output: %LOCALAPPDATA%\MEVR\scene-sweep\sweep-<time>\ (run.json, sample-<game>.json, plan-le1.json, le1-p<play>\, report.md,
# summary.json, tour-candidates.json for tools/headset-tour.py plan --from-sweep). Everything there is game data: never commit it.
# Exit code: the report's (1 when a play had a severity-3 finding), 2 when nothing was played.
param(
    [string[]]$Games = @('LE1', 'LE2', 'LE3'),
    [double]$Percent = 5,
    [int]$Min = 1,         # at least this many a stratum (0: only -Include, a named list alone)
    [double]$Hours = 1,
    [ValidateRange(1, 5)][int]$Plays = 2,
    [switch]$AllPlays,
    [int]$Explore = 1,
    [switch]$Unproven,
    [int]$Seed = 0,
    [double]$ApproachM = 10,
    [switch]$Eyes,
    [switch]$Retry,
    [string[]]$Include = @(),
    [switch]$NoDeploy,
    [string]$Holder = 'scene-sweep',
    [string]$Out = '',
    [string]$BuildDir = '',
    [switch]$Plan,
    [string]$Report = '',
    [string[]]$Setup = @(),  # ME2/ME3: console lines before each scene (scene-reach.ps1 -Setup: a lever measured in this run only)
    [switch]$Spawn,          # ME2/ME3: Shepard set 1 m outside the scene's zone and walked in (scene-reach.ps1 -Spawn)
    [switch]$Follow,         # ME2/ME3: -BuildDir's worktree follows main (tools/run-build.ps1): built before each stretch, the mod between scenes
    [switch]$NoLedger        # skip the session ledger's rule (no game run without an open problem) for a session that keeps none
)
$ErrorActionPreference = 'Continue'   # a native command's stderr under Stop ends the run (sequel-conversation-audit.ps1's note)
$tools = $PSScriptRoot
$top = Split-Path $tools -Parent
$runner = Join-Path $tools 'le2-halcyon-run'
$sweepPy = Join-Path $tools 'scene-sweep.py'
. (Join-Path $runner 'lock-budget.ps1')
. (Join-Path $tools 'common.ps1')   # Get-MevrSceneData
$Games = @($Games | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim().ToUpperInvariant() } | Where-Object { $_ })
$Games = @('LE1', 'LE2', 'LE3' | Where-Object { $Games -contains $_ })
$Include = @($Include | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if (-not $BuildDir) { $BuildDir = Join-Path $top 'build-trilogy' }

function Say([string]$text) { Write-Host ("[{0}] {1}" -f (Get-Date -Format 'HH:mm:ss'), $text) }

if ($Report) {
    & python -I $sweepPy report --run $Report | ForEach-Object { Write-Host $_ }
    exit $LASTEXITCODE
}
if ($Games.Count -eq 0) { throw '-Games: LE1, LE2 or LE3' }
if (-not $Seed) { $Seed = [int](Get-Date -Format 'yyyyMMdd') }
$id = 'sweep-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
if (-not $Out) { $Out = Join-Path $env:LOCALAPPDATA ("MEVR\scene-sweep\{0}" -f $id) }
New-Item -ItemType Directory -Force $Out | Out-Null
$runFile = Join-Path $Out 'run.json'
$run = [ordered]@{ id = $id; started = (Get-Date -Format 's'); finished = $null; percent = $Percent; hours = $Hours; plays = $Plays; allPlays = [bool]$AllPlays;
    seed = $Seed; approachM = $ApproachM; eyes = [bool]$Eyes; games = [ordered]@{} }
function Save-Run { [IO.File]::WriteAllText($runFile, ($run | ConvertTo-Json -Depth 8), (New-Object Text.UTF8Encoding $false)) }
function Sample-File([string]$g) { Join-Path $Out ("sample-{0}.json" -f $g.ToLowerInvariant()) }

# ---- the samples
$sampled = @()
foreach ($g in $Games) {
    $a = @('sample', '--game', $g, '--percent', $Percent, '--min', $Min, '--seed', $Seed, '--plays', $Plays, '--hours', $Hours, '--out', (Sample-File $g))
    if ($Retry) { $a += '--retry' }
    if ($AllPlays) { $a += '--all-plays' }
    if ($Unproven) { $a += '--unproven' } else { $a += @('--explore', $Explore) }
    if ($Include.Count -gt 0) { $a += @('--include', ($Include -join ',')) }
    if ($g -eq 'LE1') { $a += @('--plan-out', (Join-Path $Out 'plan-le1.json')) }
    & python -I $sweepPy @a | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -eq 0 -and (Test-Path (Sample-File $g))) { $sampled += $g } else { Say "${g}: no sample (its routes, ledger or plan missing?)" }
}
Save-Run
if ($Plan) {
    & python -I $sweepPy estimate --run $Out | ForEach-Object { Write-Host $_ }
    Say "plan only: $Out"
    exit 0
}

function Take-Lock([string]$g) {
    # The session ledger's rule (docs/first-person-quality-block-plan.md phase 0): no game run without an open problem. Only a
    # ledger written in the last 24 h counts; a session that keeps none passes -NoLedger.
    $ledgerDir = if ($env:MEVR_SESSION_LEDGER) { $env:MEVR_SESSION_LEDGER } else { Join-Path $env:LOCALAPPDATA 'MEVR\session-ledger' }  # (session-ledger.py home())
    $current = Join-Path $ledgerDir 'current.txt'
    if (-not $NoLedger -and (Test-Path $current)) {
        $ledgerId = (Get-Content -Raw $current).Trim()
        $ledgerFile = Join-Path $ledgerDir ("{0}.jsonl" -f $ledgerId)
        if ((Test-Path $ledgerFile) -and ((Get-Date) - (Get-Item $ledgerFile).LastWriteTime).TotalHours -lt 24) {
            $check = & python -I (Join-Path $tools 'session-ledger.py') check 2>&1 | Out-String
            if ($check -match 'no open problem') {
                Say "${g}: REFUSED: session ledger $ledgerId has no open problem: start one (python tools\session-ledger.py start ...), or pass -NoLedger if this run is not that session's"
                return $false
            }
        }
    }
    Say "${g}: waiting for the run lock"
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'run-lock.ps1') -Take -Wait -Holder $Holder -Note "scene sweep $id ($g)" 2>&1 |
        ForEach-Object { Write-Host $_ }
    return ($LASTEXITCODE -eq 0)
}

# ---- ME2 and ME3: scene-reach.ps1 in stretches of our own
# -Follow: the run worktree's build on main's tip (tools/run-build.ps1); a failure keeps the last good build and the run goes on.
function Sync-Build([string]$g, [string]$when) {
    $line = try { & (Join-Path $tools 'run-build.ps1') -BuildDir $BuildDir -Game $g -When $when 2>&1 | Select-Object -Last 1 } catch { "BUILD failed ($($_.Exception.Message))" }
    Say "${g}: $line"
}

function Play-Sequel([string]$g) {
    $sample = Get-Content -Raw (Sample-File $g) | ConvertFrom-Json
    $todo = New-Object System.Collections.Generic.List[string]
    foreach ($s in $sample.scenes) { $todo.Add([string]$s.key) }
    $meta = [ordered]@{ since = (Get-Date -Format 's'); until = $null; stretches = @(); played = @(); notPlayed = @() }
    $run.games[$g] = $meta
    Save-Run
    $mode = @('-Holder', $Holder, '-Game', $g)
    if ($g -eq 'LE3') { $mode += '-RendererPreview' }
    $process = 'MassEffect' + $g.Substring(2)
    $perPlay = 6.0   # minutes a scene's play may take (scene-sweep.py's estimate plus room)
    $idle = 0
    while ($todo.Count -gt 0 -and $idle -lt 2) {
        if ($Follow) { Sync-Build $g 'stretch' }
        if (-not (Take-Lock $g)) { Say "${g}: the run lock was not taken: stopping this game's part"; break }
        $done = 0
        $took = Get-Date -Format 's'
        try {
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'prep.ps1') @mode -Tag 'scene-sweep' -BuildDir $BuildDir 2>&1 |
                Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -ne 0) { throw 'prep failed' }
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'launch.ps1') @mode 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -ne 0) { throw 'launch failed' }
            while ($todo.Count -gt 0) {
                if ($null -eq (Lock-MinutesLeft $Holder)) { Say "${g}: the run lock is no longer ours (the watchdog ended the run?)"; break }
                # (room for one play: scene-reach.ps1 checks the room again before each replay)
                if (-not (Lock-Room $Holder ($perPlay + 2))) { Say "${g}: the stretch is at its cap"; break }
                if (-not (Get-Process $process -ErrorAction SilentlyContinue)) { Say "${g}: the game is gone"; break }
                $key = $todo[0]
                Say ("{0}: {1} ({2} left)" -f $g, $key, $todo.Count)
                $sr = @{ Holder = $Holder; Game = $g; Scene = @($key); NoPrep = $true; Plays = $Plays; ApproachM = $ApproachM; RunId = $id }
                if ($Eyes) { $sr.EyeBurst = $true }
                if ($AllPlays) { $sr.AllPlays = $true }
                if ($Setup.Count) { $sr.Setup = $Setup }
                if ($Spawn) { $sr.Spawn = $true }
                $sr.BuildDir = $BuildDir
                try { & (Join-Path $tools 'scene-reach.ps1') @sr 2>&1 | ForEach-Object { Write-Host $_ } } catch { Say "${g}: ${key}: $($_.Exception.Message)" }
                $todo.RemoveAt(0)
                $meta.played += $key
                $done++
                Lock-Progress $Holder
                if ($Follow -and $todo.Count -gt 0) { Sync-Build $g 'between' }
                Save-Run
                # A load that never drew the world leaves the game on its loading screen: every scene after it fails the same way
                # until the watchdog ends the run 10 minutes on (the night of 2026-12-05). End the stretch now; the next one launches anew.
                $last = Join-Path (Get-MevrSceneData $g 'reach') 'results.jsonl'
                $tail = if (Test-Path $last) { Get-Content -LiteralPath $last -Tail 1 } else { '' }
                if ($tail -match '"key":"' + [regex]::Escape($key) + '"' -and $tail -match '"outcome":"load-failed"' -and $tail -match 'not drawn after') {
                    Say "${g}: ${key}: the world was not drawn after its load: this stretch ends (the next one launches the game again)"
                    break
                }
            }
        } catch {
            Say "${g}: the stretch stopped: $($_.Exception.Message)"
        } finally {
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'finish.ps1') @mode 2>&1 | Select-Object -Last 4 | ForEach-Object { Write-Host $_ }
            $finished = $LASTEXITCODE -eq 0
        }
        $meta.stretches += [ordered]@{ took = $took; ended = (Get-Date -Format 's'); scenes = $done }
        Save-Run
        if (-not $finished) { Say "${g}: finish.ps1 failed: stopping the sweep's part of this game (run finish.ps1 -Holder $Holder again)"; break }
        if ($done -eq 0) { $idle++ } else { $idle = 0 }
    }
    $meta.notPlayed = @($todo)
    $meta.until = Get-Date -Format 's'
    Save-Run
}

# ---- ME1: tools/conversation-sweep.ps1 a level at a time, each stretch a fake-headset session
function Play-Me1 {
    $sample = Get-Content -Raw (Sample-File 'LE1') | ConvertFrom-Json
    $planFile = Join-Path $Out 'plan-le1.json'
    $mapOf = @{}
    foreach ($s in $sample.scenes) { $mapOf[[string]$s.key] = [string]$s.map }
    $meta = [ordered]@{ since = (Get-Date -Format 's'); until = $null; stretches = @(); played = @(); notPlayed = @() }
    $run.games['LE1'] = $meta
    Save-Run
    $skipped = Join-Path $Out 'le1-notplayed.txt'
    $n = 0
    foreach ($stretch in @($sample.stretches)) {
        $n++
        $maps = @()
        foreach ($k in @($stretch)) { if ($maps -notcontains $mapOf[[string]$k]) { $maps += $mapOf[[string]$k] } }
        $lines = @('# Written by tools/scene-sweep.ps1 (dot-sourced by tools/fake-headset-session.ps1).',
            '. (Join-Path $PWD ''tools\le2-halcyon-run\lock-budget.ps1'')',
            'Say (''stances: '' + ((& tools\console.ps1 ''mevr convo stances on'') -join '' ''))')
        foreach ($m in $maps) {
            for ($p = 1; $p -le $Plays; $p++) {
                $o = Join-Path $Out "le1-p$p"
                $eb = if ($Eyes) { ' -EyeBurst' } else { '' }
                if ($p -gt 1 -and -not $AllPlays) {
                    # The adaptive replay (research/114 section 9): play p only for the level's scenes whose plays so far call for it
                    # (scene-sweep.py replays: a severity-2 finding, or plays that disagree).
                    $lines += "if (Lock-Room '$Holder' 10) { `$why = @(& python -I tools\scene-sweep.py replays --run '$Out' --game LE1 --map $m 2>&1); `$rc = `$LASTEXITCODE; `$why | Where-Object { `$_ -notlike 'only: *' } | ForEach-Object { Say `$_ }; `$only = @(`$why | Where-Object { `$_ -like 'only: *' }) | Select-Object -First 1"
                    $lines += "    if (`$rc -eq 3 -and `$only) { Say 'level $m, play $p'; & tools\conversation-sweep.ps1 -Plan '$planFile' -Maps $m -Only (`$only.Substring(6)) -Out '$o' -Seed $p$eb 2>&1 | ForEach-Object { Write-Host `$_ }; Lock-Progress '$Holder' } }"
                } else {
                    $lines += "if (Lock-Room '$Holder' 10) { Say 'level $m, play $p'; & tools\conversation-sweep.ps1 -Plan '$planFile' -Maps $m -Out '$o' -Seed $p$eb 2>&1 | ForEach-Object { Write-Host `$_ }; Lock-Progress '$Holder' }"
                }
                $lines += "else { Say 'stretch at its cap: level $m play $p not played'; Add-Content -LiteralPath '$skipped' -Value '$m' }"
            }
        }
        $lines += 'Say (''stances back: '' + ((& tools\console.ps1 ''mevr convo stances auto'') -join '' ''))'
        $script = Join-Path $Out "le1-stretch-$n.ps1"
        [IO.File]::WriteAllLines($script, $lines)
        if (-not (Take-Lock 'LE1')) { Say 'LE1: the run lock was not taken: stopping'; break }
        $took = Get-Date -Format 's'
        try {
            $sa = @{ Tag = 'scene-sweep'; Run = $script; IgnoreSlot = $true }
            if ($NoDeploy) { $sa.NoDeploy = $true }
            & (Join-Path $tools 'fake-headset-session.ps1') @sa 2>&1 | ForEach-Object { Write-Host $_ }
        } catch {
            Say "LE1: the session stopped: $($_.Exception.Message)"
        } finally {
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'run-lock.ps1') -Release -Holder $Holder 2>&1 | ForEach-Object { Write-Host $_ }
            # The session ledger's tick at the stretch's end (research/119; ME2 and ME3 tick in finish.ps1).
            $ledgerHome = if ($env:MEVR_SESSION_LEDGER) { $env:MEVR_SESSION_LEDGER } else { Join-Path $env:LOCALAPPDATA 'MEVR\session-ledger' }
            if (Test-Path -LiteralPath (Join-Path $ledgerHome 'current.txt')) {
                try { & python -I (Join-Path $tools 'session-ledger.py') tick --note 'finish LE1' 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host "ledger: $_" } } catch { }
            }
        }
        $meta.stretches += [ordered]@{ took = $took; ended = (Get-Date -Format 's'); maps = $maps }
        $meta.played += @($stretch)
        Save-Run
    }
    if (Test-Path $skipped) {
        $gone = @(Get-Content -LiteralPath $skipped | Sort-Object -Unique)
        $meta.notPlayed = @($sample.scenes | Where-Object { $gone -contains $_.map } | ForEach-Object { $_.key })
    }
    $meta.until = Get-Date -Format 's'
    Save-Run
}

foreach ($g in $sampled) {
    Say "##### $g"
    if ($g -eq 'LE1') { Play-Me1 } else { Play-Sequel $g }
}
$run.finished = Get-Date -Format 's'
Save-Run
Say "##### the report"
& python -I $sweepPy report --run $Out | ForEach-Object { Write-Host $_ }
$code = $LASTEXITCODE
$anyPlayed = @($run.games.Values | Where-Object { @($_.played).Count -gt 0 }).Count -gt 0
Say "done: $Out"
if (-not $anyPlayed) { exit 2 }
exit $code

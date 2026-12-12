# SPDX-License-Identifier: MIT
# Any scene the scene ledger lists, started on demand the way a player reaches it (docs/scene-confidence-plan.md step 1, lane
# REACH1, 2026-11-28; research/99-scene-reach.md): the scene's route from tools/scene-reach.py (the save or fixture that brings its
# level, a ride or the game's own `open`, the nav graph's walk from a door or a node to where the player stands, how a player starts
# it), then on ME2 or ME3 through the sequels' runner (tools/le2-halcyon-run): the load, the route's console lines, the player put at
# the walk's first point (`mevr setloc`: where a player would come from), walked up with the stick (Walk-To), faced to it, A pressed
# (or the trigger walked into), else the level's script fired from its event's first action, else the start itself; then the scene
# played by conversation-walk.ps1 with the records from above (-Stances: the stick pushed at each wheel, the wheel answered).
#
#   tools\scene-reach.ps1 -Holder <you> -Game LE2|LE3 -Scene <key or conversation name>[,<another>...] [-NoPrep] [-Seconds 45]
#       [-BuildDir <tree>] [-Plan] [-NoFallback]
#
# -Scene     ledger keys (`procer_vixen_intro_d`) or conversation names; several play one after another in one stretch.
# -NoPrep    play in the stretch the holder already has open (prep.ps1 and launch.ps1 done; nothing restored at the end); without
#            it the script opens one (prep.ps1 -BuildDir, launch.ps1) and closes it (finish.ps1) whatever happened. Take the run lock
#            first (tools\le2-halcyon-run\run-lock.ps1 -Take -Wait -Holder <you>). ME3 runs with -RendererPreview (the skill sequel-run).
# -Plan      print each route and what would be run; no game.
# -NoFallback  only the player's own start (A or the trigger): no script fired when it doesn't begin (the strict count).
# -Picks cover|first  the wheel's replies (conversation-walk.ps1): `cover` (the default since 2026-12-03) the reply taken the fewest
#            times, so a hub wheel's replies are each played; -FlowPlans <folder>: `<key>.json` from tools/scene-flow.py plan --out,
#            its rank steering toward the lines it targets (research/110 section 11). Judge the flow after: scene-flow.py report.
# -StartAt <entry>  the conversation begins at that start of its starting list (`mevr convo startat`, conversation-walk.ps1's): a
#            line only another start reaches (Lazarus's E4: Miranda's walk-in; scene-flow.py plan names them).
# -Plays N    each scene played up to N times, its arrival loaded again each time (no relaunch): the plays' findings side by side
#            show what varies from play to play (the squad's sides, the AI's arrivals); each result line carries `play`. The next
#            play only when one found something of severity 2+ or the plays disagree (conversation-stance.py --replay-check none);
#            -AllPlays plays every one.
# -LineSeconds 5  each line moves on after 5 s (conversation-walk.ps1's; 0: every line its length).
# -ApproachM <m>  a shorter walk up (the scene sweep's, 2026-12-03): a route that already starts by putting the player at its first
#            point (a door marker, a node) puts him this many metres before the place he uses it from instead, on the same path, and
#            walks the rest; a walk from where the arrival left him (`from: here`) is walked whole (the level streams on the way).
#            0 (the default): the whole route.
# -RunId <id> written as `run` on each result line (the scene sweep's run: tools/scene-sweep.py report picks its lines by it).
# -EyeBurst   passed to conversation-walk.ps1: a burst of eye snapshots at the scene's first wheel, judged by tools/eye-pair-check.py.
# -Setup <console lines>  sent before each scene's walk up (a lever measured in this run only: 'mevr convo noplace presence',
#            'mevr convo watch on'); the overrides are the game process's, so the stretch's restart drops them. Recorded as `setup`.
# -Spawn     a player's arrival instead of the route's walk (research/119): Shepard set 1 m outside the zone that starts the scene
#            (a touch: the trigger volume's box from `mevr convo zone`, entered from the route's last leg; a use: 1 m behind where a
#            player stands to press A), then walked in; the start is still the player's (the trigger, A), the fired start the fallback.
#            Recorded as `spawn`.
# -NearScene  for a test that needs the scene held in the world: the player walks up to the scene's people (the stage, else the owner)
#            and its start is fired there, not at its point of use; each route prints its `presence at the opening` (the owner farther
#            than worldAbsentM, 15 m, plays it on the 3D screen: research/110 section 11.2).
# After a route's `open`: the squad screen finalized, its loadout left with B and a landing conversation answered until the
#            player is on foot (Reach-OnFoot; research/110 section 11.1); not on foot in 180 s is `load-failed`. A wheel answered
#            before (the same cards) gets a card not yet tried, else its last (a hub's card 0 looped, 2026-12-04).
# A scene's level the arrival left undrawn, with no drawn floor leading there: streamed in by its own volume or named state
#            (Stream-In, conversation-launch.ps1's rule) and walked from there; its result line carries `streamed` (else `not-streamed`).
# -Learn [-Open BioP_A,BioP_B]  no scene: each ride of tools/scene-reach-arrivals.json (and each map named, loaded by the game's own
#            `open` from the game's open arrival) loaded and read: what it streams and where it leaves the player, into
#            arrivals-seen.json (then `python -I tools/scene-reach.py routes --game <game>` again).
# Results: one line per scene appended to the durable home's <game>\reach\results.jsonl (tools/scene_data.py) (outcome: started | other-scene | not-started |
# not-streamed | approach-blocked | no-route | refused | load-failed; `python -I tools/scene-reach.py tally --game <game>` counts them
# per kind), each run's folder conversation-walk-reach-<time> in the stretch's session folder (reach.json, walk.txt, steer.txt,
# findings.txt). What each arrival streamed: <game>\reach\arrivals-seen.json there (used by later routes).
# -FixtureRecipe <file>  prepare a new LE2 test slot from a hash-bound le2-save.py recipe.
# One direct fixture and one play only. A populated slot is never overwritten in this mode.
param(
    [string]$Holder = '',
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [string[]]$Scene = @(),
    [switch]$NoPrep,
    [string]$BuildDir = '',
    [double]$Seconds = 45,
    [switch]$Plan,
    [ValidateSet('cinema','world')][string]$Observe,
    [switch]$NoFallback,
    [switch]$Learn,
    [string[]]$Open = @(),
    [ValidateSet('first', 'cover')][string]$Picks = 'cover',
    [string]$FlowPlans = '',
    [int]$StartAt = -1,
    [switch]$NearScene,
    [ValidateRange(1, 10)][int]$Plays = 1,
    [switch]$AllPlays,
    [double]$LineSeconds = 5,
    [double]$ApproachM = 0,
    [string]$RunId = '',
    [string]$FixtureRecipe = '',
    [switch]$EyeBurst,
    [string[]]$Setup = @(),
    [switch]$Spawn
)
$ErrorActionPreference = 'Continue'   # a native command's stderr under Stop ends the run (sequel-conversation-audit.ps1's note)
$tools = $PSScriptRoot
$top = Split-Path $tools -Parent
$runner = Join-Path $tools 'le2-halcyon-run'
. (Join-Path $runner 'lock-budget.ps1')
. (Join-Path $tools 'common.ps1')   # Invoke-FileRetry
$Scene =@($Scene | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if ($Observe -and ($Game -eq 'LE1' -or !$NoFallback -or $Learn -or $Scene.Count -ne 1 -or $Plays -ne 1 -or
    $Setup.Count -or $StartAt -ge 0 -or $LineSeconds -ne 0 -or $Spawn -or $NearScene -or $EyeBurst)) {
    throw '-Observe requires one sequel scene, -NoFallback -LineSeconds 0 and no setup, start, spawn or eye overrides'
}
if ($FixtureRecipe -and ($Game -ne 'LE2' -or $Learn -or $Scene.Count -ne 1 -or $Plays -ne 1)) {
    throw '-FixtureRecipe needs a single LE2 fixture route and one play'
}
$Open = @($Open | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if ($Scene.Count -eq 0 -and -not $Learn) { throw '-Scene <key or conversation name> (python -I tools/scene-reach.py sample --game <game> lists candidates), or -Learn' }
if (-not $BuildDir) { $BuildDir = Join-Path $top 'build-trilogy' }
$outDir = Get-MevrSceneData $Game 'reach'   # the durable home (tools/scene_data.py), never scratch/
$results = Join-Path $outDir 'results.jsonl'
$seenFile = Join-Path $outDir 'arrivals-seen.json'
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) ("BioWare\Mass Effect Legendary Edition\Save\{0}" -f $(if ($Game -eq 'LE3') { 'ME3' } else { 'ME2' }))
$mode = @('-Holder', $Holder, '-Game', $Game)
if ($Game -eq 'LE3') { $mode += '-RendererPreview' }
$sessions = Join-Path $env:LOCALAPPDATA 'MEVR\sessions'

function Console-Line([string]$line) {
    return ((& (Join-Path $tools 'console.ps1') $line 2>&1) | Out-String).Trim()
}

function Wait-World {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $tools 'game-watch.ps1') -UntilWorld -TimeoutS 150 2>&1 | Select-Object -Last 1 | ForEach-Object { Write-Host $_ }
    return $LASTEXITCODE
}

function Get-Route([string]$name, [string[]]$live = @()) {
    if ($NearScene) { $live += '--near-scene' }
    $json = & python -I (Join-Path $tools 'scene-reach.py') route --game $Game --scene $name @live 2>&1 | Select-Object -Last 1
    try { return ($json | ConvertFrom-Json) } catch { return [pscustomobject]@{ id = "${Game}:$name"; reach = 'none'; why = "scene-reach.py: $json" } }
}

# The save an arrival loads: its own (loaded only), or its fixture written into the run's slot 990-999.
function Arrival-Save($a) {
    if ($FixtureRecipe -and ($a.save -or !$a.fixture -or $null -ne $a.fixture.state)) {
        throw '-FixtureRecipe requires a direct fixture without a state conversion'
    }
    if ($a.save) { return $a.save }
    $f = $a.fixture
    if (-not $f -or $f.slot -lt 990 -or $f.slot -gt 999) { throw "arrival $($a.id): a fixture needs a slot 990-999 (the run's own)" }
    $name = 'Save_0{0}.pcsav' -f $f.slot
    $target = Join-Path (Join-Path $saves $f.career) $name
    if ($FixtureRecipe) {
        $from = [Environment]::ExpandEnvironmentVariables($f.from)
        $script:RecipeHash = (Get-FileHash -LiteralPath $FixtureRecipe -ErrorAction Stop).Hash
        if (Test-Path -LiteralPath $target) { throw 'Fixture slot occupied' }
        Write-Host "fixture recipe SHA256 $script:RecipeHash"
        if (!$Plan) {
            . (Join-Path $runner 'session-common.ps1')
            $session = Read-RunSession $Holder 'LE2' $false
            $receipt = Join-Path $session.session ("fixture-{0}.json" -f [guid]::NewGuid())
            & python -I (Join-Path $tools 'le2-save.py') prepare $from $target --recipe $FixtureRecipe --receipt $receipt | Out-Host
            if ($LASTEXITCODE -ne 0) { throw 'Fixture preparation failed' }
            $proof = Get-Content -Raw -LiteralPath $receipt -ErrorAction Stop | ConvertFrom-Json
            if ($proof.recipe_sha256 -ne $script:RecipeHash) { throw 'Recipe changed during preparation' }
            if ($proof.output_sha256 -ne (Get-FileHash -LiteralPath $target -ErrorAction Stop).Hash) {
                throw 'Prepared fixture differs from receipt'
            }
            Write-Host "Private fixture receipt: $receipt"
        }
        return (Join-Path $f.career $name)
    }
    if ($Plan) { return (Join-Path $f.career $name) }
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target }   # an earlier scene's (the run's own slot)
    $from = [Environment]::ExpandEnvironmentVariables($f.from)
    if ($null -ne $f.state) {
        $made = & python -I (Join-Path $runner 'lazarus-fixture.py') $from $target --state $f.state 2>&1
        Write-Host ("fixture: " + ($made -join ' '))
        if ($LASTEXITCODE -ne 0) { throw "arrival $($a.id): the fixture was not written" }
    } else {
        Copy-Item -LiteralPath $from -Destination $target
        Write-Host "fixture: $from -> $target"
    }
    return (Join-Path $f.career $name)
}

# What the level streams now (`mevr stream chunks`): the visible and loaded packages, lower case.
function Read-Chunks {
    $text = Console-Line 'mevr stream chunks'
    $visible = @(); $loaded = @()
    foreach ($l in ($text -split "`r?`n")) {
        if ($l -match '^(\S+) loaded=(\d) visible=(\d)') {
            if ($Matches[3] -eq '1') { $visible += $Matches[1].ToLowerInvariant() }
            if ($Matches[2] -eq '1') { $loaded += $Matches[1].ToLowerInvariant() }
        }
    }
    return @{ visible = $visible; loaded = $loaded }
}

# The sequels' `open` lands on the squad screen (PartySelect, game mode 7: 2026-12-03, all five open-late routes of a run stood
# there, the player frozen, every approach "stuck"): the screen's own FinalizeParty as the player's pick (`mevr omni party`; the
# save's squad, else -Squad1/-Squad2 as tools/le2-halcyon-run/skycar-chase.ps1 does), then B on a loadout screen after it,
# until the player is on foot (game mode 0). The same run's next step: B on the loadout (CharacterRecord) is followed by the
# mission's landing conversation (game mode 5, on the 3D screen: Tuchanka's and the Citadel's), answered at each wheel with its
# first card as the runners' old picks did, while its lines play at their own pace.
# What holds the game is read from the focused panel, not the game mode's number: the numbers differ by game (ME2's squad
# screen is mode 7 and its landing conversation 5; ME3's squad screen is mode 9 and its conversation 7: the 2026-12-04 ME3 sweep
# slept 180 s on PartySelect in mode 9 four times and sent B four times to a Conversation in mode 7, research/114 section 11).
# The panel: ME1's `mevr panel list`; on the sequels `mevr omni party`'s answer (it names the focused panel, and finalizes a squad
# screen). The numbers stay the fallback when neither names one.
$script:HeldBy = @()
function Focus-Tag {
    $text = Console-Line 'mevr panel list'
    foreach ($l in ($text -split "`r?`n")) {
        if ($l -match '^\s*(\S+) \(.*focus true') { return $Matches[1] }
    }
    return $null
}
function Pick-Me3Squad {
    # ME3 with an empty squad: the pick stands until the screen's Party has two (`mevr omni party list`, then two ids).
    $list = Console-Line 'mevr omni party list'
    $ids = @([regex]::Matches($list, '(?m)^\s+(-?\d+) \S+') | ForEach-Object { $_.Groups[1].Value } | Select-Object -First 2)
    if ($ids.Count -ge 2) { return (Console-Line "mevr omni party $($ids[0]) $($ids[1])") }
    return "no two squadmates in the list: $(($list -split "`r?`n")[0])"
}
function Reach-OnFoot {
    $deadline = (Get-Date).AddSeconds(180); $party = 0; $closes = 0; $picks = 0; $m = -99; $tried = @{}
    $squadMode = if ($Game -eq 'LE3') { 9 } else { 7 }
    $convoMode = if ($Game -eq 'LE3') { 7 } else { 5 }
    $script:HeldBy = @()
    while ((Get-Date) -lt $deadline) {
        $s = Console-Line 'mevr state'
        $m = if ($s -match 'game mode (-?\d+)') { [int]$Matches[1] } else { -99 }
        if ($m -eq 0) {
            if ($party + $closes + $picks -gt 0) { Write-Host "arrival: on foot (game mode 0) after $party squad pick(s), $closes screen(s) left with B, $picks reply(ies); held by: $($script:HeldBy -join ', ')" }
            return $true
        }
        $tag = if ($Game -eq 'LE1') { Focus-Tag } else { $null }
        $probed = $null
        if ($Game -ne 'LE1') {
            # `mevr panel list` is ME1's only; on the sequels `mevr omni party` is the probe: it finalizes a squad screen in focus
            # (what the runner does there anyway) and otherwise names the focused panel.
            $probed = Console-Line 'mevr omni party'
            if ($probed -match "the focused panel is '([^']*)'") { $tag = $Matches[1]; if (-not $tag) { $tag = $null } }
            elseif ($probed -match 'FinalizeParty') { $tag = 'PartySelect' }
        }
        if ($tag -and $script:HeldBy -notcontains $tag) { $script:HeldBy += $tag }
        $squad = if ($tag) { $tag -eq 'PartySelect' } else { $m -eq $squadMode }
        $talk = if ($tag) { $tag -eq 'Conversation' } else { $m -eq $convoMode }
        if ($squad) {
            if ($party -ge 1 -and $Game -eq 'LE2') {   # the pick stood: the save's squad was empty, so pick as the skycar runner does
                $null = Console-Line 'set BioSFHandler_PCPartySelection m_nPartyMember1 5'
                $null = Console-Line 'set BioSFHandler_PCPartySelection m_nPartyMember2 -1'
                $probed = Console-Line 'mevr omni party'
            }
            $said = if ($party -ge 1 -and $Game -eq 'LE3') { Pick-Me3Squad } elseif ($probed) { $probed } else { Console-Line 'mevr omni party' }
            if ($party -lt 4) { Write-Host "arrival: squad screen (game mode $m): $said"; $party++ }
            Start-Sleep -Seconds 4; continue
        }
        if ($tag -and -not $talk -and $tag -notmatch '^(HUD|Splash|none)$') {
            # Any other screen in focus (a loadout, a message box): B, as a player leaves it.
            if ($closes -lt 4) { Write-Host "arrival: $tag in focus (game mode $m); B: $(Console-Line 'mevr omni close')"; $closes++ }
            Start-Sleep -Seconds 3; continue
        }
        if ($talk) {
            $cards = Console-Line 'mevr thespian cards'
            if ($cards -match 'wheel up') {
                # A card this wheel (the same cards) hasn't been answered with yet, else its last (2026-12-04's sweep: card 0 of a hub
                # wheel asked the same question 7 and 11 times over, twrasa_pinnacle_d and arvlvl2_arrivaltimer_d, until the 180 s ran out).
                $found = @([regex]::Matches($cards, '\[(\d+)\] reply \d+ category \d+ style \d+(?: unskippable)?:([^\r\n]*)') |
                    ForEach-Object { @{ index = $_.Groups[1].Value; text = $_.Groups[2].Value.Trim() } })
                if ($found.Count -gt 0) {
                    $sig = ($found | ForEach-Object { $_.text }) -join '|'
                    if (-not $tried.ContainsKey($sig)) { $tried[$sig] = @() }
                    $next = @($found | Where-Object { $tried[$sig] -notcontains $_.index })
                    $pick = if ($next.Count -gt 0) { $next[0].index } else { $found[-1].index }
                    $tried[$sig] += $pick
                    Write-Host ('arrival: the landing conversation''s wheel: ' + (Console-Line "mevr convo pick $pick")); $picks++
                }
            }
        }
        Start-Sleep -Seconds 2
    }
    Write-Host "arrival: not on foot after the open (game mode $m)"
    return $false
}

# A scene's level the arrival didn't draw, streamed in the level's own way (conversation-launch.ps1's rule, research/59): the loaded
# streaming volume whose plain state (None, Default) lists the package is touched, else one whose named state lists it has that
# state switched on (`mevr stream state`) and is touched; then until `mevr stream chunks` says loaded=1 visible=1 (a teleport into a
# level whose floor isn't there drops Shepard to the kill plane). Never `streamlevelin` (it froze the game). 2026-12-04's sweep: 7 of
# 19 scenes not started were a level behind a door (Omega's VIP den three times) the walk refused to teleport into undrawn.
function Stream-In([string]$pkg) {
    $want = $pkg.ToLowerInvariant()
    $touch = $null; $stateVolume = $null; $stateName = $null; $current = $null
    foreach ($line in ((Console-Line 'mevr stream list') -split "`r?`n")) {
        $v = [regex]::Match($line, '^\[(\d+)\] (\S+) at ')
        if ($v.Success) { $current = $v.Groups[2].Value; continue }
        if ($null -eq $current) { continue }
        $s = [regex]::Match($line, '^\s*state (\S+) \(in [^)]*\): visible ([^;]*);')
        if (-not $s.Success) { continue }
        if (-not @(($s.Groups[2].Value -split ',') | ForEach-Object { $_.Trim().ToLowerInvariant() } | Where-Object { $_ -eq $want }).Count) { continue }
        if ($s.Groups[1].Value -in @('None', 'Default')) { if ($null -eq $touch) { $touch = $current } }
        elseif ($null -eq $stateVolume) { $stateVolume = $current; $stateName = $s.Groups[1].Value }
    }
    if ($touch) {
        Write-Host "stream: ${pkg} through ${touch}: $(Console-Line "mevr stream touch $touch")"
    } elseif ($stateName) {
        Write-Host "stream: ${pkg} by its state ${stateName}: $(Console-Line "mevr stream state $stateName on")"
        Start-Sleep -Seconds 1
        Write-Host "stream: then ${stateVolume} touched: $(Console-Line "mevr stream touch $stateVolume")"
    } elseif ($Game -ne 'LE1') {
        # The sequels' console has no `stream list` (volumes; ME1's): the streaming level's own flags instead (`mevr stream show`,
        # what the level's script does when the mission streams it; Mars' gondolas, research/81 section 9.9). The night of
        # 2026-12-05: 5 of 9 ME3 scenes were `not-streamed` for want of it. A test aid: the result says `streamed`.
        $said = Console-Line "mevr stream show $pkg on"
        Write-Host "stream: ${pkg} by its streaming level's flags: $said"
        if ($said -notmatch 'bShouldBeLoaded \d -> 1') { return $false }   # not one of this world's streaming levels
    } else {
        Write-Host "stream: no loaded streaming volume lists $pkg"
        return $false
    }
    $deadline = (Get-Date).AddSeconds(40)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 2
        if ((Read-Chunks).visible -contains $want) { Write-Host "stream: $pkg loaded and visible"; Start-Sleep -Seconds 2; return $true }
    }
    Write-Host "stream: $pkg not visible 40 s after"
    return $false
}

# The player's base pose learned before the scene (game/BodyBase): it learns only on foot, still, holstered, outside a scene, and a
# stretch begins with none saved (the restore moves the last stretch's aside). Lazarus' and Freedom's Progress' saves begin at a
# scene or with a gun drawn, so every play there ran with the game's idle on Shepard's upper body: `authored-motion` in 32% of the
# recent ME2 plays, 7 scenes, a chest moving 5 cm on a 17 s cycle (the night of 2026-12-05). Holster, stand, and wait for it.
$script:BodyBase = $null
function Ensure-BodyBase {
    if ($Game -eq 'LE1') { return }
    $known = { param($t) $t -match '"known": true(?!, "provisional": true)' }   # a provisional base (a scene's frozen pose) is not learned
    $s = Console-Line 'mevr body base status'
    if (& $known $s) { $script:BodyBase = 'known'; return }
    if ($s -notmatch '"on": true') { $script:BodyBase = 'off'; return }
    Write-Host "body base: not learned yet: holster and stand: $(Console-Line 'mevr omni holster')"
    # The base is learned only while the body is driven, and the fake headset has no controllers until a replay gives it some
    # (conversation-walk's own starts later): tracked hands held still at the chest for the wait ("not driving", 2026-12-05).
    $stand = Join-Path $MevrDataDir 'scene-reach-stand.mevrrec'
    $made = & python -I (Join-Path $tools 'make-walk-recording.py') $stand --plan 'stand:30' --hands chest 2>&1
    if ($LASTEXITCODE -eq 0) { $null = Write-MevrRequest 'replay.request' ($stand + ' inputs=1') } else { Write-Host "body base: no stand recording: $made" }
    $deadline = (Get-Date).AddSeconds(15)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 1
        $s = Console-Line 'mevr body base status'
        if (& $known $s) { Write-Host 'body base: learned'; $script:BodyBase = 'learned'; return }
    }
    $why = if ($s -match '"why": "([^"]*)"') { $Matches[1] } else { $s }
    Write-Host "body base: still not learned after 15 s ($why)"
    $script:BodyBase = "not learned: $why"
}

function Player-At {
    $s = Console-Line 'mevr state'   # steer-common's Steer-Where reading
    if ($s -match 'at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)') { return @([double]$Matches[1], [double]$Matches[2], [double]$Matches[3]) }
    return $null
}

function Zone-Spawn($r, $path) {
    # -Spawn (research/119, the owner's ask 2026-12-05): Shepard set 1 m outside the zone that starts the scene, facing it, and walked
    # in as a player arrives, instead of the route's long walk (approach-blocked) or a fired start. A touch: the trigger volume's box
    # (`mevr convo zone`), entered from the side the route's last leg comes from; a use: 1 m behind where a player stands to press A.
    # The lines for conversation-walk's -Before, or $null (no place to start from: the route's own walk then).
    # Every place is on the route's own path (the floor its walk follows): a box's edge is mostly a wall, and 1 m past it was the
    # far side of that wall (2026-12-05: ProEar's Shepard slid along X at a constant Y for 20 pushes, 194 units from a 2 m walk;
    # every touch and use spawn stalled the same way).
    if (-not $r.use) { return $null }
    $u = @([double]$r.use[0], [double]$r.use[1], [double]$r.use[2])
    $s = @([double]$r.stand[0], [double]$r.stand[1], [double]$r.stand[2])
    $p = @($path | ForEach-Object { , @([double]$_[0], [double]$_[1], [double]$_[2]) })
    if ($p.Count -lt 2) { Write-Host 'spawn: the route has no path to start on (the route''s own walk)'; return $null }
    $cum = @(0.0)
    for ($i = 1; $i -lt $p.Count; $i++) {
        $cum += $cum[$i - 1] + [Math]::Sqrt([Math]::Pow($p[$i][0] - $p[$i - 1][0], 2) + [Math]::Pow($p[$i][1] - $p[$i - 1][1], 2))
    }
    $total = $cum[-1]
    $at = {   # the path's point $d units from its start (clamped)
        param([double]$d)
        $d = [Math]::Max(0.0, [Math]::Min($total, $d))
        for ($k = 1; $k -lt $p.Count; $k++) {
            if ($cum[$k] -ge $d) {
                $f = if ($cum[$k] - $cum[$k - 1] -gt 1e-6) { ($d - $cum[$k - 1]) / ($cum[$k] - $cum[$k - 1]) } else { 1.0 }
                return , @(($p[$k - 1][0] + $f * ($p[$k][0] - $p[$k - 1][0])), ($p[$k - 1][1] + $f * ($p[$k][1] - $p[$k - 1][1])), ($p[$k - 1][2] + $f * ($p[$k][2] - $p[$k - 1][2])))
            }
        }
        return , $p[-1]
    }
    $lines = {
        param($spawn, $then)
        @('mevr instances SFXGame.SFXPawn_Player TheWorld', ("mevr setloc 0 {0:0} {1:0} {2:0}" -f $spawn[0], $spawn[1], ($spawn[2] + 40)), 'sleep:2') + @($then)
    }
    if ($r.method -eq 'touch') {
        $cls = if ($r.useClass) { " $($r.useClass)" } else { '' }
        $z = Console-Line ("mevr convo zone {0:0} {1:0} {2:0}{3}" -f $u[0], $u[1], $u[2], $cls)
        $j = $null
        if ($z -match '(\{.*\})') { try { $j = $Matches[1] | ConvertFrom-Json } catch { $j = $null } }
        if (-not $j -or -not $j.zone) { Write-Host "spawn: no zone at the trigger ($z)"; return $null }
        $o = @([double]$j.origin[0], [double]$j.origin[1]); $e = @([double]$j.extent[0], [double]$j.extent[1])
        $inBox = { param($q) [Math]::Abs($q[0] - $o[0]) -le $e[0] -and [Math]::Abs($q[1] - $o[1]) -le $e[1] }
        $name = ($j.zone -split ' ')[-1]
        if (& $inBox $p[0]) { Write-Host "spawn: the route's path starts inside $name ($(2 * $e[0])x$(2 * $e[1]) units): the route's own walk"; return $null }
        # Where the path enters the box, to 5 units.
        $entry = $null
        for ($d = 0.0; $d -le $total; $d += 5.0) { if (& $inBox (& $at $d)) { $entry = $d; break } }
        if ($null -eq $entry) { Write-Host "spawn: the route's path never enters ${name}: the route's own walk"; return $null }
        $spawn = & $at ($entry - 100.0); $inside = & $at ($entry + 100.0)
        Write-Host ("spawn: {0} ({1:0}x{2:0} units), Shepard on the route's path 1 m before it at ({3:0}, {4:0}), walked 1 m into it" -f $name, (2 * $e[0]), (2 * $e[1]), $spawn[0], $spawn[1])
        return & $lines $spawn @(("faceat:{0:0},{1:0}" -f $inside[0], $inside[1]), ("walk:{0:0},{1:0},40" -f $inside[0], $inside[1]))
    }
    # A use: on the route's path 1 m before the place a player stands to press A, then the step up to it, facing what is used.
    $spawn = & $at ($total - 100.0)
    Write-Host ("spawn: Shepard on the route's path 1 m before the place to use it, at ({0:0}, {1:0})" -f $spawn[0], $spawn[1])
    return & $lines $spawn @(("walk:{0:0},{1:0},40" -f $s[0], $s[1]), ("faceat:{0:0},{1:0}" -f $u[0], $u[1]))
}


function Learn-Arrival($a, $chunks) {
    if ($chunks.visible.Count -eq 0) { return }   # the console didn't answer: nothing measured
    $seen = @{}
    if (Test-Path $seenFile) { (Get-Content -Raw $seenFile | ConvertFrom-Json).PSObject.Properties | ForEach-Object { $seen[$_.Name] = $_.Value } }
    $id = if (@($a.route | Where-Object { $_ -match '^open ' }).Count -gt 0) { "${Game}:" + ($a.id -replace ':[^:]+$', '') + ':' + ((@($a.route | Where-Object { $_ -match '^open ' })[-1]) -replace '^open ', '') } else { "${Game}:$($a.id)" }
    $entry = @{ visible = $chunks.visible; loaded = $chunks.loaded; when = (Get-Date -Format 's') }
    $at = Player-At
    if ($at) { $entry.location = $at }
    $seen[$id] = $entry
    [IO.File]::WriteAllText($seenFile, ($seen | ConvertTo-Json -Depth 4), (New-Object Text.UTF8Encoding $false))
}

function Write-Result($r, [hashtable]$extra) {
    $line = [ordered]@{ key = $r.key; id = $r.id; kind = $r.kind; hold = @($r.hold); method = $r.method; reach = $r.reach;
        arrival = $(if ($r.arrival) { $r.arrival.id } else { $null }); when = (Get-Date -Format 's') }
    if ($script:PlayIndex -gt 0) { $line.play = $script:PlayIndex }
    if ($RunId) { $line.run = $RunId }
    if ($script:RecipeHash) { $line.fixtureRecipeSha256 = $script:RecipeHash }
    if ($script:PlayFrom) { $line.since = $script:PlayFrom }
    if ($r.start) { $line.plannedStart = "$($r.package).$($r.start)" }
    if ($script:Streamed) { $line.streamed = $true }   # its level streamed in by the runner (Stream-In), not by the player's walk
    if ($Observe) { $line.observer = $Observe }
    if ($Setup.Count) { $line.setup = @($Setup) }
    if ($script:BodyBase) { $line.bodyBase = $script:BodyBase }
    # The commit the game played (tools/run-build.ps1's stamp in the tree), so a result says which fixes it had.
    $stampFile = Join-Path $BuildDir "mevr-run-build-$Game.json"
    if (Test-Path $stampFile) { try { $line.build = ((Get-Content -Raw $stampFile | ConvertFrom-Json).commit).Substring(0, 8) } catch { } }
    foreach ($k in $extra.Keys) { $line[$k] = $extra[$k] }
    $text = ($line | ConvertTo-Json -Compress -Depth 5)
    Invoke-FileRetry { [IO.File]::AppendAllText($results, $text + "`n", (New-Object Text.UTF8Encoding $false)) }
    Write-Host "result: $text"
}

# The path's last `units` (along the floor, flat): its first point moved up to that far before the end, the points before it dropped.
function Shorten-Path($path, [double]$units) {
    $left = $units
    for ($i = $path.Count - 1; $i -ge 1; $i--) {
        $a = $path[$i - 1]; $b = $path[$i]
        $leg = [math]::Sqrt([math]::Pow($b[0] - $a[0], 2) + [math]::Pow($b[1] - $a[1], 2))
        if ($leg -ge $left) {
            $t = if ($leg -gt 0) { $left / $leg } else { 0 }
            $start = @(($b[0] + ($a[0] - $b[0]) * $t), ($b[1] + ($a[1] - $b[1]) * $t), ($b[2] + ($a[2] - $b[2]) * $t))
            return @(, $start) + @($path[$i..($path.Count - 1)])
        }
        $left -= $leg
    }
    return $path
}

function Play-Route($r) {
    $script:Streamed = $false
    $script:BodyBase = $null
    if ($r.reach -in @('none', 'refused') -or -not $r.arrival -or -not $r.stand) {
        $why = if ($r.why) { $r.why } else { 'no arrival or place' }
        Write-Host "##### $($r.id): no route ($($r.reach): $why)"
        if (-not $Plan) { Write-Result $r @{ outcome = $(if ($r.reach -eq 'refused') { 'refused' } else { 'no-route' }); detail = $why } }
        return
    }
    $save = Arrival-Save $r.arrival
    $fires = @($r.fires | ForEach-Object { "fire:$($_.class):$($_.text)@$($_.input)" })
    $starts = switch ($r.method) {
        'use' { @('a') + $(if ($NoFallback) { @() } else { $fires }) }
        'touch' { @('idle') + $(if ($NoFallback) { @() } else { $fires }) }   # the walk into the trigger starts it
        # A fired start the ledger says begins before its owner: a player standing there presses A first (research/117 section 6).
        default { if ($r.engageHow -eq 'before the owner') { @('a') + $fires } else { $fires } }
    }
    $startText = ($starts -join ' || ')
    if ($Plan) {
        if ($r.prerequisites -and !($NoFallback -and $r.method -in @('use','touch'))) {
            $p = $r.prerequisites
            $steps = @($p.steps | ForEach-Object {
                $index = if ($null -ne $_.storyBool) { "[story bool $($_.storyBool)]" }
                         elseif ($null -ne $_.plot) { "[$($_.plot)]" } else { '' }
                "$($_.class)$index -> $($_.out)"
            })
            $chain = if ($p.chainEndsAtStart) { ($steps + "start input $($p.startInput)") -join ', ' } else { 'incomplete chain' }
            $binding = ("{0} {1}" -f $p.ownerTag, $p.owner).Trim()
            $trigger = ("{0} {1}" -f $p.event, $p.eventName).Trim()
            if (!$binding) { $binding = 'unknown owner' }
            if (!$trigger) { $trigger = 'unknown event' }
            Write-Host ("authored path (unverified) {0} via {1}, {2}" -f $binding, $trigger, $chain)
        }
        Write-Host ("{0} ({1}; {2}): {3} {4}; route [{5}]; walk {6} m from {7}; start {8}" -f $r.id, $r.kind, ($r.hold -join ','), $r.reach,
            $save, (@($r.arrival.route) -join '; '), $r.approach.lengthM, $r.approach.from, $startText)
        return
    }
    Write-Host "##### $($r.id) ($($r.kind); holds $($r.hold -join ', ')): $($r.reach) via $($r.arrival.id), $($r.method)"
    # The arrival's `loadArgs` (load.ps1 -AutosaveAtLoad, -ArriveAtWheel): ME3's rides land on the docking wheel their route answers.
    # (A plan written before the arrival had them: the committed table's, by the arrival's id.)
    $listed = @((Get-Content -Raw (Join-Path $tools 'scene-reach-arrivals.json') | ConvertFrom-Json).$Game | Where-Object { $_.id -eq $r.arrival.id })
    $loadArgs = @($(if ($r.arrival.loadArgs) { $r.arrival.loadArgs } elseif ($listed.Count) { $listed[0].loadArgs }) |
        Where-Object { $_ } | ForEach-Object { [string]$_ })
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'load.ps1') @mode -Save $save @loadArgs 2>&1 | Select-Object -Last 2 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) {
        Write-Result $r @{ outcome = 'load-failed'; detail = "load.ps1 exited $LASTEXITCODE before the approach. Check the load receipt." }
        return
    }
    if ((Wait-World) -ne 0) { Write-Result $r @{ outcome = 'load-failed'; detail = "the world was not drawn after loading $save" }; return }
    foreach ($line in @($r.arrival.route) | Where-Object { $_ }) {
        Write-Host ("route: {0} -> {1}" -f $line, (Console-Line $line))
        if ($line -match '^(mevr convo pick|open )') {
            if ((Wait-World) -ne 0) { Write-Result $r @{ outcome = 'load-failed'; detail = "the world was not drawn after: $line" }; return }
            Start-Sleep -Seconds 4
            if ($line -match '^open ' -and -not (Reach-OnFoot)) {
                Write-Result $r @{ outcome = 'load-failed'; heldBy = @($script:HeldBy); detail = "not on foot after: $line (held by: $(if ($script:HeldBy.Count) { $script:HeldBy -join ', ' } else { 'no panel in focus' }))" }; return
            }
        }
        Start-Sleep -Milliseconds 1500
    }
    Ensure-BodyBase
    $chunks = Read-Chunks
    Learn-Arrival $r.arrival $chunks
    # The walk from what the arrival left: where the player stands and what is drawn (the floor's way from here up to 40 m, else
    # from the drawn node nearest the scene along the floor: never a teleport into a level that isn't drawn).
    $here = Player-At
    $visFile = Join-Path $outDir 'visible-now.json'
    $vis = ConvertTo-Json -InputObject @($chunks.visible)
    Invoke-FileRetry { Set-Content -LiteralPath $visFile -Value $vis -Encoding utf8 -ErrorAction Stop }
    $live =@('--visible-file', $visFile)
    if ($here) { $live += @('--here', ('{0},{1},{2}' -f $here[0], $here[1], $here[2])) }
    $lr = Get-Route $r.key $live
    $pkg = $r.package.ToLowerInvariant()
    $drawn = $chunks.visible.Count -eq 0 -or $chunks.visible -contains $pkg
    $walkable = $lr.approach -and ($lr.approach.from -eq 'here' -or ($lr.approach.teleport -and $lr.approach.from -ne 'line' -and
        $chunks.visible -contains "$($lr.approach.fromPackage)".ToLowerInvariant()))
    if (-not $drawn -and -not $walkable -and (Stream-In $r.package)) {
        # Drawn now by its own volume: the route again from what is drawn (the walk may now start in the scene's level).
        $script:Streamed = $true
        $chunks = Read-Chunks
        $vis = ConvertTo-Json -InputObject @($chunks.visible)
        Invoke-FileRetry { Set-Content -LiteralPath $visFile -Value $vis -Encoding utf8 -ErrorAction Stop }
        $lr = Get-Route $r.key $live
        $drawn = $chunks.visible -contains $pkg
    }
    if ($lr.approach -and ($lr.approach.from -eq 'here' -or ($lr.approach.teleport -and $lr.approach.from -ne 'line' -and $chunks.visible -contains "$($lr.approach.fromPackage)".ToLowerInvariant()))) {
        $r = $lr   # a walk from here, or from a drawn node: through the level's own streaming if the scene isn't drawn yet
    } elseif (-not $drawn) {
        $state = if ($chunks.loaded -contains $pkg) { 'loaded, not visible' } else { 'not loaded' }
        Write-Result $r @{ outcome = 'not-streamed'; detail = "$($r.package) $state after the arrival, and no drawn floor leads there (no teleport into a level not drawn)" }
        return
    }
    $path = @($r.approach.path)
    if ($ApproachM -gt 0 -and $r.approach.from -ne 'here' -and $path.Count -ge 2) { $path = @(Shorten-Path $path ($ApproachM * 100.0)) }
    $first = $path[0]
    $before = @($Setup)
    if ($r.approach.from -ne 'here' -and $null -ne $first) {   # (no path at all: walk from here; omghub_gra_driver_a threw on it)
        $before += @('mevr instances SFXGame.SFXPawn_Player TheWorld', ("mevr setloc 0 {0:0} {1:0} {2:0}" -f $first[0], $first[1], ($first[2] + 40)), 'sleep:2')
    }
    for ($i = 1; $i -lt $path.Count; $i++) {
        $within = if ($i -eq $path.Count - 1) { 40 } else { 90 }
        $before += ("walk:{0:0},{1:0},{2}" -f $path[$i][0], $path[$i][1], $within)
    }
    $before += $(if ($r.use) { "faceat:{0:0},{1:0}" -f $r.use[0], $r.use[1] } else { "face:{0}" -f $r.face })
    $spawned = $null
    if ($Spawn) { $spawned = Zone-Spawn $r $path; if ($spawned) { $before = @($Setup) + @($spawned) } }
    Write-Host ("approach: {0} m from {1} ({2}), {3} waypoints{4}" -f $r.approach.lengthM, $r.approach.from, $r.approach.fromClass, ($path.Count - 1),
        $(if ($r.approach.from -eq 'here') { ', no teleport' } else { '' }))
    $since = Get-Date
    $tag = 'reach'
    if ($r.presence) { Write-Host ("presence at the opening: {0}{1}" -f $r.presence, $(if ($r.nearScene) { ' (-NearScene: walked to the scene, the start fired there; not the player''s way in)' } else { '' })) }
    $cw = @{ Holder = $Holder; Game = $Game; Start = $startText; Stances = $true; Tag = $tag; Seconds = $Seconds; Before = [string[]]$before;
        Expect = ($r.name -split '\.')[-1]; Pitch = [double]$r.pitch; BeginWaitS = 10; Picks = $Picks; StartAt = $StartAt; LineSeconds = $LineSeconds }
    if ($Observe) { $cw.Observe = $Observe; $cw.Stances = $false }
    if ($EyeBurst) { $cw.EyeBurst = $true }
    if ($FlowPlans) {
        $flowPlan = Join-Path $FlowPlans ("{0}.json" -f $r.key)
        if (Test-Path -LiteralPath $flowPlan) { $cw.FlowPlan = $flowPlan; Write-Host "flow plan: $flowPlan" }
    }
    & (Join-Path $runner 'conversation-walk.ps1') @cw 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
    $open = Get-Content -Raw (Join-Path $sessions ("{0}-current.json" -f $Game.ToLowerInvariant())) | ConvertFrom-Json
    $folder = Get-ChildItem -Directory (Join-Path $open.session "conversation-walk-$tag-*") -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $since } | Sort-Object LastWriteTime | Select-Object -Last 1
    $reach = if ($folder -and (Test-Path (Join-Path $folder.FullName 'reach.json'))) { Get-Content -Raw (Join-Path $folder.FullName 'reach.json') | ConvertFrom-Json } else { $null }
    if (-not $reach) { Write-Result $r @{ outcome = 'not-started'; detail = 'the runner wrote no reach.json (it stopped before the start)'; folder = "$folder" }; return }
    $walked = @($reach.walks)
    $stuck = @($walked | Where-Object { -not $_.arrived })
    $extra = @{ folder = $folder.Name; session = (Split-Path $open.session -Leaf); walks = $walked.Count; walksStuck = $stuck.Count;
        engage = $r.engage; engageHow = $r.engageHow; spawn = [bool]$spawned;
        attempts = @($reach.attempts | ForEach-Object { "$($_.start -replace '^fire:Engine\.SequenceOp:', 'fire:'): $(if ($_.began) { 'began ' + $_.conversation } else { 'nothing' })" }) }
    if ($reach.began -and $reach.rightScene) {
        $extra.outcome = if ($Observe) { 'observed-start' } else { 'started' }
        $extra.mode = $reach.mode
        $extra.world = [bool]$reach.world
        $extra.by = $(if ($reach.start -eq 'a') { 'A' } elseif ($reach.start -eq 'idle') { 'the trigger' } elseif ($reach.start -eq $fires[-1]) { 'the start fired' } else { 'the event fired' })
    } elseif ($reach.began) {
        $extra.outcome = 'other-scene'
        $extra.detail = "began $($reach.conversation) instead"
    } elseif ($stuck.Count -gt 0) {
        $extra.outcome = 'approach-blocked'
        # (A distance below 0: the walk measured none, as Omega's second boss did on 2026-12-03's sweep.)
        $extra.detail = $(if ([double]$stuck[-1].distance -ge 0) { "the walk stopped {0:0} units short of a waypoint" -f $stuck[-1].distance }
            else { 'the walk stopped short of a waypoint (no distance measured)' })
    } else {
        $extra.outcome = 'not-started'
        $extra.detail = 'no start began it (the level state, the owner absent, a gate)'
    }
    Write-Result $r $extra
}

$opened = $false
try {
    if (-not $Plan) {
        if (-not $Holder) { throw '-Holder is required to play (the run lock''s holder)' }
        if (-not $NoPrep) {
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'prep.ps1') @mode -Tag 'scene-reach' -BuildDir $BuildDir 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -ne 0) { throw 'prep failed' }
            $opened = $true
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'launch.ps1') @mode 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -ne 0) { throw 'launch failed' }
        }
    }
    if ($Learn) {
        # What each ride (and each map -Open names, loaded from the game's `open` arrival) streams: loaded, routed, read.
        $config = (Get-Content -Raw (Join-Path $tools 'scene-reach-arrivals.json') | ConvertFrom-Json).$Game
        $todo = @($config | Where-Object { $_.route })
        $base = $config | Where-Object { $_.open } | Select-Object -First 1
        foreach ($m in $Open) { if ($base) { $todo += [pscustomobject]@{ id = "$($base.id):$m"; save = $base.save; route = @("open $m") } } }
        foreach ($a in $todo) {
            Write-Host "##### learn $($a.id): $($a.save); $(@($a.route) -join '; ')"
            if ($Plan) { continue }
            $loadArgs = @($a.loadArgs | Where-Object { $_ })
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'load.ps1') @mode -Save $a.save @loadArgs 2>&1 | Select-Object -Last 1 | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -ne 0) { Write-Host "learn $($a.id): load.ps1 failed. Check the load receipt."; continue }
            if ((Wait-World) -ne 0) { Write-Host "learn $($a.id): the world was not drawn after the load"; continue }
            $ok = $true
            foreach ($line in @($a.route)) {
                Write-Host ("route: {0} -> {1}" -f $line, (Console-Line $line))
                if ((Wait-World) -ne 0) { $ok = $false; break }
                Start-Sleep -Seconds 4
            }
            if (-not $ok) { Write-Host "learn $($a.id): the world was not drawn after the route"; continue }
            $chunks = Read-Chunks
            Learn-Arrival $a $chunks
            Write-Host ("learn {0}: {1} visible, {2} loaded; at {3}" -f $a.id, $chunks.visible.Count, $chunks.loaded.Count, ((Player-At) -join ' '))
        }
    }
    foreach ($name in $Scene) {
        $r = Get-Route $name
        $sceneFrom = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
        for ($play = 1; $play -le $Plays; $play++) {
            if ($play -gt 1 -and -not $Plan) {
                if (-not $AllPlays) {
                    # The adaptive replay (research/114 section 9; no baseline here): another play only when a play found something
                    # of severity 2 or more, or the plays so far disagree. A scene that did not start is not played again.
                    $why = @(& python -I (Join-Path $tools 'conversation-stance.py') --replay-check none --since $sceneFrom --game $Game 2>&1)
                    $again = $LASTEXITCODE -eq 3
                    Write-Host ("play $play of ${Plays}: " + $(if ($again) { 'again: ' } else { 'not needed: ' }) + ($why -join ' | '))
                    if (-not $again) { break }
                }
                # (the stretch's room for it, the deadline pushed: the caller budgets one play a scene)
                if (-not (Lock-Room $Holder 7)) { Write-Host "play $play of ${Plays}: no room before the run lock's cap"; break }
                Lock-Progress $Holder
            }
            $script:PlayIndex = if ($Plays -gt 1) { $play } else { 0 }
            $script:PlayFrom = Get-Date -Format 's'
            if ($Plays -gt 1) { Write-Host "play $play of $Plays" }
            try { Play-Route $r } catch {
                # The failing line, not only the message (two 2026-12-04 throws said only "Access is denied", research/114 s. 11).
                $why = "$($_.Exception.Message) at $(($_.InvocationInfo.PositionMessage -replace '\s+', ' ').Trim())"
                Write-Host "scene $name not played: $why"
                Write-Host $_.ScriptStackTrace
                if ($Plan -and $FixtureRecipe) { throw }
                if (-not $Plan) { Write-Result $r @{ outcome = 'not-started'; detail = "runner: $why" } }
            }
            if ($Plan) { break }
        }
    }
} finally {
    if ($opened) {
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'finish.ps1') @mode 2>&1 | Select-Object -Last 4 | ForEach-Object { Write-Host $_ }
    }
}

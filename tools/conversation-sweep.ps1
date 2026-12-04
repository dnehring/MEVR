# SPDX-License-Identifier: MIT
# The conversation sweep's runner (LE1, research/69 "The sweep: plan"): plays the work list of tools/conversation-sweep.py
# (`plan scan.jsonl --out plan.json`) in a running game, unattended, and writes one result per scene for the judge
# (`conversation-sweep.py judge`).
#
#   tools/conversation-sweep.ps1 -Plan plan.json -ReachOnly          the reach matrix: open each level, stream each chunk,
#                                                                    look for each start action; fire nothing
#   tools/conversation-sweep.ps1 -Plan plan.json                     the pass: every scene played to its end
#   tools/conversation-sweep.ps1 -Plan plan.json -Resume             go on where the last run in the same folder stopped
#   tools/conversation-sweep.ps1 -Plan plan.json -Maps BIOA_STA00 -Only sta20_chorban,sta70_garrus
#   tools/conversation-sweep.ps1 -Plan plan.json -Out <folder> -Seed 2    another choice of replies (the branch pass)
#   tools/conversation-sweep.ps1 -Plan plan.json -EyeBurst          also, at each scene's first wheel, the pick held for a burst
#                                                                    of eye snapshots judged for a problem in one eye only
#                                                                    (tools/eye-burst.ps1, research/112): <Out>\eyes\<conversation>.json
#                                                                    and .txt, and the record's `eyes` field (verdict, verdicts,
#                                                                    exit, file; verdict `not-taken` when no wheel came up)
#
# Per level: `disconnect`, `open <level>`, wait for gameplay (a level waiting in the party screen is sent on with the squad
# screen's own FinalizeParty; a conversation that starts by itself is played and recorded as "(by itself)"). Per chunk: the
# loaded streaming volume whose plain state shows it is touched (`mevr stream touch`), or its named streaming state set
# first (`mevr stream state <name> on`), then the wait until `mevr stream chunks` says loaded and visible. Per scene:
# Shepard 1.5 m in front of the owner facing it (else on the stage), the start action fired (`mevr activate <n> 0`), the
# conversation driven to its end (a reply picked while the wheel is up, in an order seeded by the conversation's name and
# -Seed; the line skipped otherwise), a flowed scene waited out by its `convo flow: summary` line and its follow-up driven
# too. The record takes the mod's `convo: summary` and `convo flow: summary` lines from the scene's stretch of the log, which
# is also saved whole (logs\<conversation>.log) for whoever reads the exceptions.
#
# A watchdog: when the game's process is gone (a crash) or its console stops answering (a hang: the process is ended), the
# scene is recorded so, the game started again (tools/launch-game.ps1 -Steam), the level and chunk brought back and the run
# goes on with the next scene. Results: <Out>\results.jsonl, reach.jsonl, runner.log; Out defaults to
# %LOCALAPPDATA%\MEVR\sweep\<date>. Game data: nothing of it goes into the repository.
#
# Needs the game folder (tools/game-slot.ps1 take ... -Set 'Cinematics.conversations=world'), the fake headset and the game
# running (tools/launch-game.ps1 -Steam). It opens levels: the slot's backup covers the saves. Never `streamlevelin`.
param(
    [Parameter(Mandatory = $true)] [string]$Plan,
    [string]$Out = '',
    [string[]]$Maps = @(),
    [string[]]$Only = @(),
    [switch]$ReachOnly,
    [switch]$Resume,
    [int]$Seed = 1,
    # How lines are paced. skip: every line is skipped about two seconds in (the smoke pass: fast, but what a line does
    # after its start, an authored walk, a camera move, a late facing key, is cut short). shepard: only Shepard's own lines
    # are skipped. full: nothing is skipped, every line plays its length, as a player who listens hears it.
    [ValidateSet('skip', 'shepard', 'full', 'opening')] [string]$Pace = 'skip',
    [int]$SceneSeconds = 0,
    [int]$LoadSeconds = 240,
    [int]$StreamSeconds = 45,
    [double]$StandM = 1.5,
    [int]$Limit = 0,
    [switch]$NoRestart,
    # What is fired. action: the scene's BioSeqAct_StartConversation itself (the script before it skipped). event: the first
    # action behind the player's own event that leads to it (the plan's `via`), so the level's script runs as authored, with
    # its plot checks, teleports and matinees; if no conversation follows, the bare start is fired after all.
    [ValidateSet('action', 'event')] [string]$Fire = 'action',
    # A conversation that starts by itself and is not a scene of the plan is ended instead of played (a targeted run).
    [switch]$EndUnplanned,
    # At each scene's first wheel: a burst of eye snapshots and the one-eye check before the pick (research/112).
    [switch]$EyeBurst
)
$ErrorActionPreference = 'Stop'
$tools = $PSScriptRoot
if ($SceneSeconds -le 0) { $SceneSeconds = $(if ($Pace -eq 'skip') { 150 } elseif ($Pace -eq 'shepard') { 420 } elseif ($Pace -eq 'opening') { 60 } else { 720 }) }
$win64 = 'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition\Game\ME1\Binaries\Win64'
$log = Join-Path $win64 'Logs\LE1MEVR.log'
if (-not $Out) { $Out = Join-Path $env:LOCALAPPDATA ("MEVR\sweep\{0}" -f (Get-Date -Format 'yyyy-MM-dd')) }
New-Item -ItemType Directory -Force (Join-Path $Out 'logs') | Out-Null
$resultsFile = Join-Path $Out $(if ($ReachOnly) { 'reach-scenes.jsonl' } else { 'results.jsonl' })
$reachFile = Join-Path $Out 'reach.jsonl'
$runnerLog = Join-Path $Out 'runner.log'
$doc = Get-Content -LiteralPath $Plan -Raw | ConvertFrom-Json
# (powershell -File passes 'a,b' as one string: split the lists here.)
$Maps = @($Maps | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

# A line added to a file someone may be reading right now (a `tail` of the runner's log ended the first run, 2026-11-09:
# Add-Content wants the file to itself): opened for append with readers and writers let in, tried again for a few seconds.
function AddLine([string]$file, [string]$line) {
    for ($try = 0; $try -lt 40; $try++) {
        try {
            $fs = [IO.File]::Open($file, 'Append', 'Write', 'ReadWrite')
            try { $bytes = [Text.Encoding]::UTF8.GetBytes($line + "`r`n"); $fs.Write($bytes, 0, $bytes.Length) } finally { $fs.Close() }
            return
        } catch { Start-Sleep -Milliseconds 250 }
    }
    Write-Warning "could not write to $file in 10 s: $line"
}
function Say([string]$text) {
    $line = "{0} {1}" -f (Get-Date -Format 'HH:mm:ss'), $text
    Write-Host $line
    AddLine $runnerLog $line
}
function Append([string]$file, $record) { AddLine $file ($record | ConvertTo-Json -Compress -Depth 8) }

$script:silent = 0
function Console([string]$line, [int]$timeout = 10) {
    $r = ((& (Join-Path $tools 'console.ps1') $line -TimeoutSeconds $timeout 2>$null 3>$null) | Out-String).Trim()
    if ($r) { $script:silent = 0 } else { $script:silent++ }
    return $r
}
function Running() { [bool](Get-Process MassEffect1 -ErrorAction SilentlyContinue) }
function State() {
    $r = Console 'mevr convo'
    $m = [regex]::Match($r, 'game mode (-?\d+)')
    $c = [regex]::Match($r, 'conversation (\d+) \(([^)]*)\)')
    $e = [regex]::Match($r, 'entry (-?\d+), wheel (up|down)')
    [pscustomobject]@{
        answered = [bool]$r; mode = $(if ($m.Success) { [int]$m.Groups[1].Value } else { -2 }); convo = $c.Success
        name = $(if ($c.Success) { $c.Groups[2].Value } else { '' }); entry = $(if ($e.Success) { [int]$e.Groups[1].Value } else { -1 })
        wheel = ($e.Success -and $e.Groups[2].Value -eq 'up'); text = $r
        shepardSpeaks = [bool]([regex]::Match($r, 'speaker SFXPawn_Player').Success)
    }
}

# The mod's log from a position on (the file is shared with the game; a log that shrank started anew).
function LogMark() { if (Test-Path -LiteralPath $log) { (Get-Item -LiteralPath $log).Length } else { 0 } }
function LogSince([long]$from) {
    if (-not (Test-Path -LiteralPath $log)) { return @() }
    $fs = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    try {
        if ($from -gt $fs.Length) { $from = 0 }
        [void]$fs.Seek($from, 'Begin')
        $reader = New-Object IO.StreamReader($fs, [Text.Encoding]::UTF8)
        return @($reader.ReadToEnd() -split "`r?`n")
    } finally { $fs.Close() }
}
function Summaries([string[]]$lines, [string]$pattern) {
    $out = @()
    foreach ($line in $lines) {
        $m = [regex]::Match($line, $pattern)
        if ($m.Success) { try { $out += ($m.Groups[1].Value | ConvertFrom-Json) } catch { } }
    }
    return $out
}
function Key([string]$name) {
    # 'BioConversation sta20_chorban_D.sta20_chorban_dlg' -> 'sta20_chorban'
    $tail = ($name -split ' ')[-1]
    return (($tail -split '\.')[0] -replace '_[Dd]$', '').ToLower()
}

# -EyeBurst: the burst at a scene's first wheel and its check (tools/eye-burst.ps1 in a process of its own), into
# <Out>\eyes\<conversation>.json and .txt; what the record's `eyes` field holds.
function Take-EyeBurst([string]$name) {
    $k = Key $name
    $dir = Join-Path $Out 'eyes'
    $json = Join-Path $dir "$k.json"
    $said = @(& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $tools 'eye-burst.ps1') -Tag ($k -replace '[^A-Za-z0-9_-]', '-') `
        -Out $dir -Json $json 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $line = $said | Where-Object { $_ -like 'eyes:*' } | Select-Object -Last 1
    if (-not $line) { $line = "eyes: unusable (eye-burst.ps1 said nothing; exit $code)" }
    Say "   $line"
    $verdict = 'unusable'; $kinds = @()
    if (Test-Path -LiteralPath $json) { try { $j = Get-Content -Raw -LiteralPath $json | ConvertFrom-Json; $verdict = $j.verdict; $kinds = @($j.verdicts) } catch { } }
    return [ordered]@{ verdict = $verdict; verdicts = $kinds; exit = $code; file = "eyes\$k.json"; line = $line }
}
function NoEyes() { return [ordered]@{ verdict = 'not-taken'; why = 'no wheel came up while the runner drove the scene' } }

# A stable seed per conversation and -Seed, so a re-run takes the same replies.
function SceneSeed([string]$name) { $h = $Seed * 7919; foreach ($ch in $name.ToCharArray()) { $h = ($h * 31 + [int]$ch) % 1000003 }; return [int]$h }

# Drives the running conversation to its end: a used wheel slot picked while the wheel is up, the line skipped otherwise.
function Drive([string]$name, [datetime]$deadline, $walk = $null) {
    $rng = New-Object System.Random (SceneSeed $name)
    $picks = 0; $skips = 0; $quiet = 0; $forced = $false
    $eyes = $null
    $began = Get-Date
    # -Pace opening (the owner, 2026-11-10: "we just care about the transition"): the scene is ended by the runner once its
    # opening has settled: a stay or a cut 6 s in; a walk-in when the player has arrived (walked, guided, or the guide gave
    # up), at most 45 s in. Nothing is skipped or picked before that.
    if ($Pace -eq 'opening') {
        $mark0 = $script:openingMark
        $settled = $false
        while (-not $settled -and ((Get-Date) - $began).TotalSeconds -lt 45 -and (State).convo) {
            Start-Sleep -Seconds 1
            $lines = @(LogSince $mark0)
            $walkIn = [bool]($lines -match 'convo: the opening.*(walk in|his view walks)')
            $arrived = [bool]($lines -match "the player's view (reached|was put on)|the player reached Shepard's mark|the guided walk stops")
            $age = ((Get-Date) - $began).TotalSeconds
            if ($walkIn) { $settled = $arrived } else { $settled = $age -ge 6 }
        }
        Start-Sleep -Seconds 1
        if ((State).convo) { Console 'mevr convo end' | Out-Null; Start-Sleep -Seconds 3 }
        return [pscustomobject]@{ picks = 0; skips = 0; forced = $false; opening = $true }
    }
    $walks = @($walk | Where-Object { $null -ne $_ })
    while ($quiet -lt 2) {
        $s = State
        if (-not $s.answered) { if (-not (Running) -or $script:silent -ge 3) { break }; Start-Sleep -Seconds 1; continue }
        if (-not $s.convo) { $quiet++; Start-Sleep -Milliseconds 700; continue }
        $quiet = 0
        if ((Get-Date) -gt $deadline) { $forced = $true; Console 'mevr convo end' | Out-Null; Start-Sleep -Seconds 3; break }
        # A scene's `walks` (each x, y, seconds; the canary set): the stick without controllers, one after the other from 6 s
        # in, each while the wheel is down (the wheel takes the stick); the lines play on by themselves meanwhile.
        if ($walks.Count -gt 0 -and -not $s.wheel -and ((Get-Date) - $began).TotalSeconds -ge 6) {
            $w = $walks[0]; $walks = @($walks | Select-Object -Skip 1)
            Say ('   walk: ' + ((Console ("mevr convo walk {0} {1} {2}" -f $w[0], $w[1], $w[2])) -replace '^.*convo: ', ''))
            Start-Sleep -Seconds ([int][double]$w[2] + 1)
            continue
        }
        if ($s.wheel) {
            if ($EyeBurst -and $null -eq $eyes) {
                # The first wheel: the pick held for the burst; the scene's limit grows by the burst's time.
                $t0 = Get-Date
                $eyes = Take-EyeBurst $name
                $deadline = $deadline.AddSeconds(((Get-Date) - $t0).TotalSeconds)
                continue
            }
            foreach ($slot in (0..5 | Sort-Object { $rng.Next() })) {
                $r = Console "mevr convo pick $slot"
                if ($r -match 'called true') { $picks++; break }
                if ($r -match "the wheel isn't up|no conversation") { break }
            }
        } elseif ($Pace -eq 'skip' -or ($Pace -eq 'shepard' -and $s.shepardSpeaks)) {
            $r = Console 'mevr convo skip'
            if ($r -match 'called true') { $skips++ }
        }
        Start-Sleep -Milliseconds 900
    }
    return [pscustomobject]@{ picks = $picks; skips = $skips; forced = $forced; eyes = $eyes }
}

# Plays whatever conversation is running now to its end and records it (a scene that started by itself).
function PlayByItself([string]$map) {
    $mark = [math]::Max(0, (LogMark) - 200000)
    $s = State
    $k = Key $s.name
    $planned = $script:sceneByName[$k]
    $drive = Drive $s.name ((Get-Date).AddSeconds([math]::Max($SceneSeconds, 300))) $(if ($planned) { $planned.walks } else { $null })
    Start-Sleep -Seconds 1
    $window = @(LogSince $mark)
    $sum = @(Summaries $window 'convo: summary (\{.*\})') | Select-Object -Last 1
    if ($sum) { $k = Key $sum.name }
    Set-Content -LiteralPath (Join-Path $Out "logs\$k.log") -Value $window -Encoding utf8
    $script:done[$k] = $true  # the plan's own scene of it is not fired again
    $record = [ordered]@{ conversation = $k; map = $map; action = '(by itself)'; route = 'open'; outcome = 'played'
        ended = $(if ($drive.forced) { 'forced' } else { 'itself' }); summary = $sum; driver = [ordered]@{ picks = $drive.picks; skips = $drive.skips } }
    if ($EyeBurst) { $record.eyes = $(if ($drive.eyes) { $drive.eyes } else { NoEyes }) }
    Append $resultsFile $record
    Say ("   (by itself) {0}: {1}" -f $k, $(if ($drive.forced) { 'forced end' } else { 'played' }))
    $script:byItself += $k
}

# Waits for gameplay (mode 0 three polls in a row); the party screen is sent on; a conversation that starts is played.
function Settle([string]$map, [int]$seconds) {
    $deadline = (Get-Date).AddSeconds($seconds)
    $steady = 0; $guiSince = $null; $mako = 0
    while ((Get-Date) -lt $deadline -and $steady -lt 3) {
        $s = State
        if (-not $s.answered) { if (-not (Running)) { return $false }; Start-Sleep -Seconds 2; continue }
        # A side world drops the squad in the Mako (game mode 1): Shepard gets out (the game's own exit, then the forced one).
        if ($s.mode -eq 1) {
            $mako++
            if ($mako -eq 3) { Say '   in the Mako: getting out'; Console 'mevr vehicle exit' | Out-Null }
            elseif ($mako -eq 6) { Say ('   still in the Mako: ' + ((Console 'mevr vehicle exit force') -replace '^.*
', '')) }
        } else { $mako = 0 }
        if ($s.convo) {
            # A scene that starts by itself is played out; the wait for gameplay begins anew after it (the wake-up scene at
            # full length outlasted the level's whole waiting time, and the level was taken for one that never opened).
            # ... unless the plan does not ask for it (a targeted run: the Citadel's five-minute wake-up scene is ended).
            $own = Key $s.name
            if ($ReachOnly -or ($EndUnplanned -and -not $script:sceneByName.ContainsKey($own))) { Say "   (by itself) ${own}: ended, not in the plan"; Console 'mevr convo end' | Out-Null; Start-Sleep -Seconds 3 }
            else { PlayByItself $map; $deadline = (Get-Date).AddSeconds([math]::Max($seconds, 60)) }
            $steady = 0; continue
        }
        if ($s.mode -eq 0) { $steady++ } else { $steady = 0 }
        if ($s.mode -eq 7) {
            if ($null -eq $guiSince) { $guiSince = Get-Date }
            elseif (((Get-Date) - $guiSince).TotalSeconds -gt 20) {
                $panels = Console 'mevr panel'
                if ($panels -match 'GameOver') { return $false }
                Console 'mevr vehicle party' | Out-Null; $guiSince = $null; Start-Sleep -Seconds 5
            }
        } else { $guiSince = $null }
        Start-Sleep -Seconds 1
    }
    return $steady -ge 3
}

function Open([string]$map) {
    Console 'disconnect' | Out-Null
    Start-Sleep -Seconds 15
    Console "open $map" | Out-Null
    Start-Sleep -Seconds 5
    $ok = Settle $map $LoadSeconds
    if ($ok) { Start-Sleep -Seconds 2; Console 'god' | Out-Null }
    return $ok
}
# Shepard is there (a pawn the console can ask about). A volume touched from afar streams out the floor he stands on: he
# falls to the kill plane and the level has no player (`mevr stream list` then answers "(no pawn)": the first reach run lost
# most of the Citadel and Noveria to it, 2026-11-09). So he floats while chunks stream (the `ghost` cheat: flying, no
# collision) and walks again once he stands by the scene's owner (`walk`).
function PawnOk() { $r = Console 'mevr loc'; return ([bool]$r -and $r -notmatch 'no pawn') }

# The game back after a crash or a hang.
function Restart() {
    if ($NoRestart) { throw 'the game is gone and -NoRestart was given' }
    $p = Get-Process MassEffect1 -ErrorAction SilentlyContinue
    if ($p) { Say '   the console is silent: ending the game process'; $p | Stop-Process -Force -Confirm:$false; Start-Sleep -Seconds 8 }
    Say '   starting the game again'
    $script:restarts++
    try { & (Join-Path $tools 'launch-game.ps1') -Steam 2>&1 | Out-Null } catch { Say "   launch-game: $_" }
    $deadline = (Get-Date).AddSeconds(120)
    while ((Get-Date) -lt $deadline -and -not (State).answered) { Start-Sleep -Seconds 5 }
    $script:silent = 0
    return (State).answered
}
function Dead() { return (-not (Running)) -or $script:silent -ge 3 }

function ChunkOf([string]$package) {
    # BIOA_STA60_05A_DSG -> sta60_05a (a state's chunk names are spelled so, with or without the bioa_)
    return (($package -replace '^(?i)BIOA_', '') -replace '(?i)_(DSG|LAY|ART|SND|PLC|CIN|DS\d).*$', '').ToLower()
}
function VisibleChunks() {
    $set = @{}
    foreach ($line in ((Console 'mevr stream chunks') -split "`n")) {
        $m = [regex]::Match($line, '^\s*(\S+) loaded=(\d) visible=(\d)')
        if ($m.Success -and $m.Groups[2].Value -eq '1' -and $m.Groups[3].Value -eq '1') { $set[(ChunkOf $m.Groups[1].Value)] = $true; $set[$m.Groups[1].Value.ToLower()] = $true }
    }
    return $set
}
# The loaded streaming volumes: index (for `mevr stream touch`, valid until the next change), and per state its name and the
# chunks it shows.
function LoadedVolumes() {
    $list = @(); $current = $null
    foreach ($line in ((Console 'mevr stream list') -split "`n")) {
        $m = [regex]::Match($line, '^\[(\d+)\] (\S+) at ')
        if ($m.Success) { $current = [pscustomobject]@{ index = [int]$m.Groups[1].Value; name = $m.Groups[2].Value; states = @() }; $list += $current; continue }
        if ($null -eq $current) { continue }
        $s = [regex]::Match($line, '^\s*state (\S+) \(in [^)]*\): visible ([^;]*);')
        if ($s.Success) { $current.states += [pscustomobject]@{ state = $s.Groups[1].Value; shows = @(($s.Groups[2].Value -split ',') | ForEach-Object { ($_ -replace '^(?i)bioa_', '').ToLower() } | Where-Object { $_ }) } }
    }
    return $list
}

# Streams a chunk in: `ready`, the route taken, the seconds it took. A chunk deep in a hub is reached in hops (the plan's
# `streamVia`: the chunks on the way, from the scan's volumes): at each step the farthest chunk of the way that a loaded
# volume shows is streamed in (a plain state by a touch; a named one with its streaming state set first), which loads the
# volumes for the next. Volumes are touched by their index in the listing just made: their names repeat across packages.
function Stream($scene) {
    $t0 = Get-Date
    $tail = ($scene.actionTail -split '\.')[-1]
    $before = Console ("mevr instances BioSeqAct_StartConversation " + $tail)
    if ($before -match [regex]::Escape($scene.actionTail)) { return [pscustomobject]@{ ready = $true; route = 'loaded'; seconds = 0 } }
    $target = (ChunkOf $scene.package)
    $way = @(@($scene.streamVia) | Where-Object { $_ } | ForEach-Object { $_.ToLower() })
    if ($way.Count -eq 0 -or $way[-1] -ne $target) { $way += $target }
    $route = @()
    $ready = $false
    $volumeAt = $null
    for ($step = 0; $step -lt ($way.Count + 2) -and -not $ready; $step++) {
        if ((VisibleChunks).ContainsKey($target)) { $ready = $true; break }
        $volumes = LoadedVolumes
        $hit = $null
        for ($i = $way.Count - 1; $i -ge 0 -and $null -eq $hit; $i--) {
            foreach ($plain in $true, $false) {
                foreach ($v in $volumes) {
                    foreach ($st in $v.states) {
                        $isPlain = ($st.state -eq 'None' -or $st.state -eq 'Default')
                        if ($isPlain -eq $plain -and $st.shows -contains $way[$i]) { $hit = [pscustomobject]@{ hop = $way[$i]; volume = $v; state = $(if ($isPlain) { $null } else { $st.state }) }; break }
                    }
                    if ($hit) { break }
                }
                if ($hit) { break }
            }
        }
        if ($null -eq $hit) {
            # No loaded volume shows any chunk of the way: the catalogue's named state alone, once.
            if ($step -eq 0 -and $scene.streamStates -and @($scene.streamStates).Count -gt 0) {
                $name = @($scene.streamStates)[0]
                Console "mevr stream state $name on" | Out-Null
                $route += "state $name (no volume)"
                Start-Sleep -Seconds 4
                continue
            }
            break
        }
        if ($hit.state) { Console "mevr stream state $($hit.state) on" | Out-Null; Start-Sleep -Seconds 1 }
        $touched = Console ("mevr stream touch " + $hit.volume.index)
        $vm = [regex]::Match($touched, 'the volume is at (-?\d+) (-?\d+) (-?\d+)')
        if ($vm.Success) { $volumeAt = @([double]$vm.Groups[1].Value, [double]$vm.Groups[2].Value, [double]$vm.Groups[3].Value) }
        $route += $(if ($hit.state) { "$($hit.hop) by state $($hit.state) and $($hit.volume.name)" } else { "$($hit.hop) by $($hit.volume.name)" })
        $deadline = (Get-Date).AddSeconds($StreamSeconds)
        $arrived = $false
        while ((Get-Date) -lt $deadline -and -not $arrived) {
            Start-Sleep -Seconds 1
            $arrived = (VisibleChunks).ContainsKey($hit.hop)
            if (Dead) { break }
        }
        if (-not $arrived) { $route += "($($hit.hop) never became visible)"; break }
        if ($hit.hop -eq $target) { $ready = $true }
        Start-Sleep -Seconds 1
    }
    if ($ready) { Start-Sleep -Seconds 2 }
    return [pscustomobject]@{ ready = $ready; route = $(if ($route.Count) { $route -join '; ' } else { 'none' }); seconds = [int]((Get-Date) - $t0).TotalSeconds; volumeAt = $volumeAt }
}

function Place($scene, $streamed = $null) {
    $x = $null
    if ($scene.ownerAt) {
        $yaw = [double]($(if ($null -ne $scene.ownerYaw) { $scene.ownerYaw } else { 0 }))
        $rad = $yaw * [math]::PI / 180
        $x = [double]$scene.ownerAt[0] + [math]::Cos($rad) * $StandM * 100; $y = [double]$scene.ownerAt[1] + [math]::Sin($rad) * $StandM * 100
        $z = [double]$scene.ownerAt[2]; $face = ((($yaw + 180) % 360) + 360) % 360
    } elseif ($scene.stageAt) { $x = [double]$scene.stageAt[0]; $y = [double]$scene.stageAt[1]; $z = [double]$scene.stageAt[2] + 90; $face = $null }
    elseif ($scene.moment -and $streamed -and $streamed.volumeAt) {
        # A moment with no place of its own (an event with no originator, a remote event: the gambler on the Citadel): Shepard
        # in the streaming volume that brought its chunk in, so the chunk stays (left where `open` put him, it streamed out again
        # once the volume was let go; research/69 "The scripted walks, named"). He falls to the floor from its middle.
        $x = $streamed.volumeAt[0]; $y = $streamed.volumeAt[1]; $z = $streamed.volumeAt[2]; $face = $null
        Say "   no place of its own: Shepard stands in the volume that streamed its chunk in ($([int]$x) $([int]$y) $([int]$z))"
    }
    if ($null -eq $x) { return $false }
    Console ("mevr setloc {0:0} {1:0} {2:0}" -f $x, $y, ($z + 10)) | Out-Null  # 0.1 m up: from 0.5 m he hovered there after `ghost` and `walk` (2026-11-10)
    if ($null -ne $face) {
        $unreal = [int][math]::Round($face * 65536 / 360) % 65536
        Console ("set SFXPawn_Player Rotation (Pitch=0,Yaw={0},Roll=0)" -f $unreal) | Out-Null
        Console ("set BioPlayerController Rotation (Pitch=0,Yaw={0},Roll=0)" -f $unreal) | Out-Null
    }
    return $true
}

function FindAction($scene) {
    # (A moment's action is the first action behind its event, of whatever class: the plan's actionClass.)
    $class = $(if ($scene.actionClass) { $scene.actionClass } else { 'BioSeqAct_StartConversation' })
    $found = Console ("mevr instances $class " + ($scene.actionTail -split '\.')[-1])
    foreach ($line in ($found -split "`n")) {
        $m = [regex]::Match($line, '^\[(\d+)\] ' + [regex]::Escape($class) + ' (\S+)')
        if ($m.Success -and $m.Groups[2].Value -like ("*" + $scene.actionTail)) { return [int]$m.Groups[1].Value }
    }
    return $null
}

function RunScene([string]$map, $scene, $streamed) {
    $record = [ordered]@{
        conversation = $scene.conversation; map = $map; chunk = $scene.chunk; action = $scene.actionTail; route = 'open'; seed = $Seed; pace = $Pace
        expect = [ordered]@{ verdict = $scene.verdict; flowed = [bool]$scene.flowed }; stream = $streamed.route
    }
    if (-not $streamed.ready) { $record.outcome = 'not reached'; $record.detail = "the chunk never became loaded and visible ($($streamed.route))"; return $record }
    $index = FindAction $scene
    if ($null -eq $index) { $record.outcome = 'action not loaded'; $record.detail = 'the chunk is visible, the start action is not among the loaded ones'; return $record }
    if ($ReachOnly) { $record.outcome = 'reached'; return $record }
    $placed = Place $scene $streamed
    Console 'walk' | Out-Null
    # (After `ghost` and `walk` he hung in the air where he was put until something moved him: falling says so at once.)
    Console 'set SFXPawn_Player Physics PHYS_Falling' | Out-Null
    Start-Sleep -Seconds 2
    $s = State
    if ($s.convo) { PlayByItself $map; $s = State }
    if ($s.mode -ne 0) { if (-not (Settle $map 30)) { $record.outcome = 'not reached'; $record.detail = "not in gameplay before firing (game mode $($s.mode))"; return $record } }
    $index = FindAction $scene
    if ($null -eq $index) { $record.outcome = 'action not loaded'; $record.detail = 'gone after Shepard was placed'; return $record }
    # A scene that starts only with Shepard at the wheel (Feros's first creeper from the Mako: its script teleports the vehicle
    # and waits for him to leave it; research/69 "The scripted walks, named"): the plan's `enterVehicle` puts him in the level's
    # nearest vehicle just before the start is fired.
    if ($scene.enterVehicle) {
        $entered = Console 'mevr vehicle enter'
        Say "   into a vehicle first: $(($entered -split "`n" | Where-Object { $_ -match '\S' } | Select-Object -Last 1))"
        Start-Sleep -Seconds 4
    }
    # The game mode before the fire: a scene marked `enterVehicle` starts in the Mako's mode 1, which is not a sign that anything
    # began (the Codex review, 2026-11-11: the fallback past the plot checks never fired, and the record said "played").
    $modeBefore = (State).mode
    $mark = LogMark
    $t0 = Get-Date
    $fired = 'action'
    if ($Fire -eq 'event' -and $scene.via) {
        $name = ($scene.via.opTail -split '\.')[-1]
        $listing = Console ("mevr instances $($scene.via.opClass) $name")
        $vm = [regex]::Match($listing, '(?m)^\[(\d+)\] \S+ \S*' + [regex]::Escape($scene.via.opTail) + '\s*$')
        if ($vm.Success) {
            Console ("mevr activate $($vm.Groups[1].Value) $($scene.via.input)") | Out-Null
            $fired = 'event'
            # The script may take a while to reach the start (a matinee, a teleport): up to 40 s for a conversation.
            $until = (Get-Date).AddSeconds(40)
            while ((Get-Date) -lt $until -and -not (State).convo -and -not (@(LogSince $mark) -match 'convo flow: .* plays as barks')) { Start-Sleep -Seconds 1 }
            if (-not (State).convo -and -not (@(LogSince $mark) -match 'convo flow: .* plays as barks')) { $fired = 'event, then action'; Console ("mevr activate $index 0") | Out-Null }
        } else { Console ("mevr activate $index 0") | Out-Null }
    } else { Console ("mevr activate $index $(if ($null -ne $scene.actionInput) { [int]$scene.actionInput } else { 0 })") | Out-Null }
    $record.fired = $fired
    # A moment whose way from its event passes a plot check (PMCheckState, a gate, a condition) the fresh level does not
    # pass: when nothing came of the first action in 8 s, the action behind the last check on the way is fired instead (the
    # plan's `chain`, from the scan). A test rig's shortcut: the plot is not set, only the scene is made to play.
    if ($scene.moment -and $scene.chain) {
        $chain = @($scene.chain); $last = -1
        for ($i = 0; $i -lt $chain.Count - 1; $i++) { if ($chain[$i].class -match 'PMCheck|SeqCond|Gate') { $last = $i } }
        if ($last -ge 0) {
            $until = (Get-Date).AddSeconds(8); $moved = $false
            while ((Get-Date) -lt $until -and -not $moved) {
                Start-Sleep -Seconds 1
                $st = State
                if ($st.convo -or ($st.mode -ne 0 -and $st.mode -ne $modeBefore)) { $moved = $true }
            }
            if (-not $moved) {
                $op = $chain[$last + 1]
                $name = ($op.tail -split '\.')[-1]
                $listing = Console ("mevr instances $($op.class) $name")
                $pm = [regex]::Match($listing, '(?m)^\[(\d+)\] \S+ \S*' + [regex]::Escape($op.tail) + '(\s|$)')
                if ($pm.Success) {
                    Console ("mevr activate $($pm.Groups[1].Value) $([int]$op.input)") | Out-Null
                    $record.fired = "past the plot check: $($op.class) $name"
                    Say "   nothing came of the first action (a check on the way): fired $($op.class) $name"
                } else { $record.fired = "$fired; the action past the check ($($op.class) $name) is not loaded" }
            }
        }
    }
    # A moment (a matinee that walks Shepard, then whatever the script does): the game modes it passes through, sampled
    # once a second until a conversation starts or its length and 25 s have passed.
    if ($scene.moment) {
        $modes = @(); $until = (Get-Date).AddSeconds([double]$scene.lengthS + 25)
        while ((Get-Date) -lt $until -and -not (Dead)) {
            $st = State
            if ($st.convo) { break }
            if ($modes.Count -eq 0 -or $modes[-1] -ne $st.mode) { $modes += $st.mode }
            Start-Sleep -Seconds 1
        }
        $record.modes = $modes
        $record.playerAt = ((Console 'mevr loc') -replace '^[^\n]*\n', '').Trim()
    }
    # A scene's `alsoFire` (the canary set: a bark and another scene's start over a flowed scene): fired half a second later.
    if ($scene.alsoFire) {
        Start-Sleep -Milliseconds 500
        foreach ($tail in @($scene.alsoFire)) {
            $other = Console ("mevr instances BioSeqAct_StartConversation " + ($tail -split '\.')[-1])
            $om = [regex]::Match($other, '(?m)^\[(\d+)\] BioSeqAct_StartConversation \S*' + [regex]::Escape($tail))
            if ($om.Success) { Console ("mevr activate $($om.Groups[1].Value) 0") | Out-Null; Say "   also fired $tail" } else { Say "   alsoFire: $tail is not loaded" }
        }
    }
    # A long conversation gets more time than the usual limit (Vigil's 123 entries were ended by the runner at 150 s).
    $limit = $SceneSeconds
    if ($scene.lines -and $Pace -eq 'skip') { $limit = [math]::Max($SceneSeconds, [math]::Min(600, 3 * [int]$scene.lines)) }
    $deadline = $t0.AddSeconds($limit)
    # Up to 12 s for a conversation, or for the flow module's line that a chain of ours plays as barks.
    $started = $false; $barks = $false
    $wait = $t0.AddSeconds(12)
    while ((Get-Date) -lt $wait -and -not $started) {
        Start-Sleep -Seconds 1
        if ((State).convo) { $started = $true; break }
        if (@(LogSince $mark) -match 'convo flow: .* plays as barks') { $started = $true; $barks = $true }
        if (Dead) { break }
    }
    $drive = [pscustomobject]@{ picks = 0; skips = 0; forced = $false }
    if ($barks) {
        # The chain plays in game mode 0: wait for its summary, then for the level's follow-up (a conversation), and drive that.
        # (An opening-only run does not wait a chain out: 15 s of it.)
        $chainUntil = $(if ($Pace -eq 'opening') { (Get-Date).AddSeconds(15) } else { $deadline })
        while ((Get-Date) -lt $chainUntil -and -not (@(LogSince $mark) -match 'convo flow: summary') -and -not (Dead)) {
            if ((State).convo) { break }
            Start-Sleep -Seconds 1
        }
        $follow = (Get-Date).AddSeconds(6)
        while ((Get-Date) -lt $follow -and -not (State).convo) { Start-Sleep -Seconds 1 }
    }
    $script:openingMark = $mark
    if ((State).convo) { $drive = Drive $scene.conversation $deadline $scene.walks }
    # A moment behind a conversation and a plot check (Noveria's double homicide: Anoleis's conversation, check 2713, then the
    # cutscene; research/69 "The scripted walks, named"): when the conversation is over and no track has moved Shepard in 8 s,
    # the action behind the last check is fired (the test rig's shortcut again: the plot is not set).
    $tookShepard = "matinee's move track takes Shepard"
    if ($scene.moment -and $scene.chain -and @($scene.chain)[0].class -match 'StartConversation' -and -not (@(LogSince $mark) -match $tookShepard)) {
        $chain = @($scene.chain); $last = -1
        for ($i = 1; $i -lt $chain.Count - 1; $i++) { if ($chain[$i].class -match 'PMCheck|SeqCond|Gate') { $last = $i } }
        if ($last -ge 1) {
            $until = (Get-Date).AddSeconds(8)
            while ((Get-Date) -lt $until -and -not (@(LogSince $mark) -match $tookShepard) -and -not (Dead)) { Start-Sleep -Seconds 1 }
            if (-not (@(LogSince $mark) -match $tookShepard)) {
                $op = $chain[$last + 1]; $name = ($op.tail -split '\.')[-1]
                $listing = Console ("mevr instances $($op.class) $name")
                $pm = [regex]::Match($listing, '(?m)^\[(\d+)\] \S+ \S*' + [regex]::Escape($op.tail) + '(\s|$)')
                if ($pm.Success) {
                    Console ("mevr activate $($pm.Groups[1].Value) $([int]$op.input)") | Out-Null
                    $record.fired = "$($record.fired); after its conversation, past the plot check: $($op.class) $name"
                    Say "   the conversation ended and no track moved Shepard: fired $($op.class) $name (past the check)"
                    $until = (Get-Date).AddSeconds([double]$scene.lengthS + 20)
                    while ((Get-Date) -lt $until -and -not (Dead) -and -not (@(LogSince $mark) -match 'moment: view summary')) {
                        Start-Sleep -Seconds 1
                        if ((State).convo) { Drive $scene.conversation $deadline $scene.walks | Out-Null }
                    }
                } else { $record.fired = "$($record.fired); the action past the check after its conversation ($($op.class) $name) is not loaded" }
            }
        }
    }
    Start-Sleep -Seconds 2
    $window = @(LogSince $mark)
    Set-Content -LiteralPath (Join-Path $Out "logs\$($scene.conversation).log") -Value $window -Encoding utf8
    $sums = @(Summaries $window 'convo: summary (\{.*\})')
    $flows = @(Summaries $window 'convo flow: summary (\{.*\})')
    $mine = @($sums | Where-Object { (Key $_.name) -eq $scene.conversation }) | Select-Object -Last 1
    if (-not $mine) { $mine = $sums | Select-Object -Last 1 }
    $record.seconds = [int]((Get-Date) - $t0).TotalSeconds
    $record.placed = $placed
    $record.ended = $(if ($drive.forced) { 'forced' } elseif ($drive.opening) { 'opening' } else { 'itself' })
    $record.driver = [ordered]@{ picks = $drive.picks; skips = $drive.skips }
    if ($EyeBurst) { $record.eyes = $(if ($drive.eyes) { $drive.eyes } else { NoEyes }) }
    if ($mine) { $record.summary = $mine }
    if ($sums.Count -gt 1) { $record.summaries = @($sums | ForEach-Object { [ordered]@{ name = (Key $_.name); why = $_.why; seconds = $_.seconds; lines = $_.lines; world = $_.world } }) }
    $flow = @($flows | Where-Object { $_.name -eq $scene.conversation }) | Select-Object -Last 1
    if ($flow) { $record.flow = $flow }
    # A moment: what the track did as authored (or would have), and the first-person view of it (game/AuthoredMoment,
    # game/ConversationWorld's TickMoment); the conversations it led to, in order, with how each opened.
    if ($scene.moment) {
        $track = @(Summaries $window 'moment: summary (\{.*\})') | Select-Object -Last 1
        $held = @(Summaries $window 'moment: view summary (\{.*\})') | Select-Object -Last 1
        if ($track) { $record.track = $track }
        if ($held) { $record.view = $held }
        $record.led = @($sums | ForEach-Object { [ordered]@{ name = (Key $_.name); world = $_.world; opening = $_.opening; markM = $_.markM; lines = $_.lines; cuts = $_.cuts } })
        $record.script = @($window | Select-String -Pattern 'moment: the script (teleported|moved) Shepard|moment: the way to|moment: Shepard is where' | ForEach-Object { ($_.Line -replace '^.*moment: ', '') } | Select-Object -First 8)
    }
    # Another conversation that played inside this scene's stretch (a held start fired after it, the level's own follow-up):
    # its own record, so the judge sees it, and the plan's scene of it is not fired again.
    foreach ($other in $sums) {
        $k = Key $other.name
        if ($k -eq $scene.conversation -or $script:done.ContainsKey($k)) { continue }
        Append $resultsFile ([ordered]@{ conversation = $k; map = $map; action = "(during $($scene.conversation))"; route = 'open'; pace = $Pace
            outcome = 'played'; ended = $(if ($drive.forced) { 'forced' } else { 'itself' }); summary = $other })
        $script:done[$k] = $true
        Say "   (during $($scene.conversation)) ${k}: played"
    }
    $record.notes = @($window | Select-String -Pattern 'convo flow: .*(held|refused|fired again|let through)|convo: .*(no place for the player|goes to the 3D screen|set piece)' | ForEach-Object { $_.Line.Substring([math]::Min(15, $_.Line.Length)) } | Select-Object -First 12)
    if (Dead) { $record.outcome = $(if (Running) { 'hang' } else { 'crash' }); $record.detail = 'during the scene' }
    # A moment is judged by its own matinee before any conversation around it (the second Codex review, 2026-11-11: a
    # prerequisite conversation's summary, or another matinee's move of Shepard, made an unplayed moment "played"). The
    # moment's line names the matinee playing (game/AuthoredMoment): it must be the plan's.
    elseif ($scene.moment) {
        $tookLines = @(@(LogSince $mark) -match "matinee's move track takes Shepard")
        $matineeTail = ($scene.matinee -split '\.')[-1]
        $ours = @($tookLines | Where-Object { $scene.matinee -and $_ -match ([regex]::Escape(($scene.matinee -replace '^.*?(\w+\.SeqAct_Interp_\d+)$', '$1'))) })
        if ($ours.Count -gt 0) { $record.outcome = 'played' }
        elseif ($tookLines.Count -gt 0) { $record.outcome = 'another matinee moved Shepard'; $record.detail = "not $matineeTail" }
        elseif (@($record.modes | Where-Object { $_ -ne 0 -and $_ -ne $modeBefore }).Count -gt 0) { $record.outcome = 'played (no track took Shepard)' }
        else { $record.outcome = 'not played' }
    }
    elseif ($mine -or $flow) { $record.outcome = 'played' }
    else { $record.outcome = 'no conversation' }
    return $record
}

# ---- the run ----
$script:done = @{}
if ($Resume -and (Test-Path -LiteralPath $resultsFile)) {
    foreach ($line in Get-Content -LiteralPath $resultsFile) { if ($line.Trim()) { $script:done[(($line | ConvertFrom-Json).conversation)] = $true } }
}
$done = $script:done
$script:sceneByName = @{}
foreach ($level in $doc.maps) { foreach ($chunk in $level.chunks) { foreach ($scene in $chunk.scenes) { $script:sceneByName[$scene.conversation] = $scene } } }
$script:restarts = 0
$script:byItself = @()
$total = 0
Say ("the sweep: {0} scenes in the plan; {1}; out {2}" -f $doc.scenes, $(if ($ReachOnly) { 'reach only' } else { "seed $Seed, pace $Pace, $SceneSeconds s a scene at most" }), $Out)
if (-not (State).answered) { if (-not (Restart)) { throw 'the game does not answer its console (start it: tools/launch-game.ps1 -Steam)' } }
foreach ($level in $doc.maps) {
    $map = $level.map
    if ($Maps.Count -gt 0 -and $Maps -notcontains $map) { continue }
    $scenes = @($level.chunks | ForEach-Object { $_.scenes } | Where-Object { ($Only.Count -eq 0 -or $Only -contains $_.conversation) -and -not $done.ContainsKey($_.conversation) })
    if ($scenes.Count -eq 0) { continue }
    Say "== $map ($($scenes.Count) scenes)"
    $t0 = Get-Date
    $opened = Open $map
    if (-not $opened -and (Dead)) { if (Restart) { $opened = Open $map } }
    $volumes = if ($opened) { @((Console 'mevr stream list') -split "`n" | Where-Object { $_ -match '^\[\d+\] ' }).Count } else { 0 }
    Append $reachFile ([ordered]@{ kind = 'level'; map = $map; opened = $opened; seconds = [int]((Get-Date) - $t0).TotalSeconds; mode = (State).mode; volumes = $volumes; byItself = @($script:byItself) })
    $script:byItself = @()
    if (-not $opened) {
        Say "   $map never reached gameplay"
        foreach ($scene in @($scenes | Where-Object { -not $done.ContainsKey($_.conversation) })) { Append $resultsFile ([ordered]@{ conversation = $scene.conversation; map = $map; chunk = $scene.chunk; action = $scene.actionTail; route = 'open'; outcome = 'not reached'; detail = "open $map never reached gameplay"; expect = [ordered]@{ verdict = $scene.verdict; flowed = [bool]$scene.flowed } }) }
        continue
    }
    foreach ($chunk in $level.chunks) {
        $mine = @($chunk.scenes | Where-Object { ($Only.Count -eq 0 -or $Only -contains $_.conversation) -and -not $done.ContainsKey($_.conversation) })
        if ($mine.Count -eq 0) { continue }
        $streamed = $null
        foreach ($scene in $mine) {
            if ($Limit -gt 0 -and $total -ge $Limit) { break }
            if ($done.ContainsKey($scene.conversation)) { continue }  # played by itself meanwhile
            $total++
            if (Dead) {
                if (-not (Restart)) { throw 'the game did not come back' }
                if (-not (Open $map)) { Say "   $map never reached gameplay after the restart"; break }
                $streamed = $null
            }
            if (-not $ReachOnly -and -not (Settle $map 40)) {
                Say "   not in gameplay before $($scene.conversation): the level again"
                if (-not (Open $map)) { if ((Dead) -and (Restart)) { [void](Open $map) } }
                $streamed = $null
            }
            if ($null -eq $streamed -or -not $streamed.ready -or $null -eq (FindAction $scene)) {
                if (-not (PawnOk)) {
                    Say "   no pawn before $($scene.conversation) (Shepard fell or died): the level again"
                    if (-not (Open $map)) { if ((Dead) -and (Restart)) { [void](Open $map) } }
                }
                Console 'ghost' | Out-Null
                $streamed = Stream $scene
                if ($null -eq (FindAction $scene) -and $streamed.ready -and -not $ReachOnly) {
                    # Gone with a scene's follow-up (it left the level or streamed the chunk out): the level again, once.
                    if (Open $map) { $streamed = Stream $scene }
                }
                Append $reachFile ([ordered]@{ kind = 'chunk'; map = $map; chunk = $chunk.chunk; ready = $streamed.ready; route = $streamed.route; seconds = $streamed.seconds })
            }
            $record = RunScene $map $scene $streamed
            Append $resultsFile $record
            Say ("   {0,-34} {1,-18} {2}" -f $scene.conversation, $record.outcome, $(if ($record.summary) { "{0} lines, kept {1}, withheld {2}{3}" -f $record.summary.lines, $record.summary.kept, $record.summary.sourceKept, $(if ($record.flow) { ', flowed' } else { '' }) } elseif ($record.flow) { 'flowed' } else { [string]$record.detail }))
        }
    }
}
Say ("done: {0} scenes, {1} restarts; {2}" -f $total, $script:restarts, $resultsFile)

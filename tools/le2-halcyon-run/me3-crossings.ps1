# SPDX-License-Identifier: MIT
# ME3's first hours crossed by the double A (lane BETA7, research/81 section 9.5 "The check"): the 18 places where only a vault (6)
# or a climb up (12) leads on (research/81 section 9.3), read from the player's own installed game at run time (tools/conversation-
# scan's --nav-graph: never committed, game data), each crossed by a replayed double A on the fake headset. With an ME3 renderer-
# preview stretch open (prep.ps1 -Game LE3 -RendererPreview, launch.ps1, load.ps1 with a career's save: the console needs a player),
# per mission (Earth BioP_ProEar, Mars BioP_ProMar, Menae BioP_KroGar) this:
#   1. reads the mission's crossings (the scan into the run folder; -Scanner, else a private build of tools/conversation-scan);
#   2. opens the mission (`open BioP_<level>`) and waits for gameplay (game mode 0), answering each conversation wheel on the way
#      with its first reply (`mevr convo pick`: the prologue's committee has two), picking Menae's squad, and then waits while
#      the double A's guard says the game ignores move input (Menae's opening, about 1.5 minutes after game mode 0);
#   3. per place: holds Shepard floating (`mevr stream hold`), puts him -BackM metres before the spec's start facing its end
#      (`mevr setloc`, Steer-Face), waits until the place's package is loaded and visible (`mevr stream chunks`; the player's
#      position streams it on the sequels, else each BioTriggerStream is touched in turn), lets him land (`mevr stream drop`);
#   4. replays the double A (`stand:2,a:0.15,stand:0.1,a:0.15,stand:6` through tools/make-walk-recording.py), follows `mevr
#      traversal status` every 0.25 s and judges: the game's custom action 31/32 (vault) or 33 (climb up) began and Shepard ended
#      on the far side (Test-Me3Crossed); a failed try is tried again at the place's next spec (-Tries);
#   5. with -Ladders, the required ladders of the same scan by grip (ladder.ps1 -Ladder <n> -Grip hand), after streaming them in.
# -GunHeld replays the double A with the right grip held throughout (`stand+grip:2,a+grip:0.15,...`): the gun held in the hand, which
# lets the double A through on ME3 as on ME2 (the owner, 2026-11-27; research/81 section 9.8.6).
# The double A is off by default on ME3 until this run passes (research/81 section 9.5 "The default's flip"): the script turns it
# on for the session (`mevr traversal requests on`, `mevr traversal gestures on`) and off again at the end. No save is written by
# the script (the missions' own autosaves land in the career's folder, which the stretch's restore puts back). Results in the
# stretch's session folder, me3-crossings-<time>\: places.json, results.json and results.md, lines-<n>.txt (the try's `traversal`
# log lines), status-<n>.jsonl, console.txt, steer.txt, the snapshots' tags (-Snapshots).
#
#   tools\le2-halcyon-run\me3-crossings.ps1 -Holder <you> [-Levels ProEar,ProMar,KroGar] [-Only <place index>] [-BackM 0.6]
#       [-Tries 2] [-Scanner <conversation-scan.exe>] [-Snapshots] [-Ladders] [-GunHeld] [-NoOpen] [-WaitS 600] [-AsShipped]
#       [-FromSaves] [-Before <console line>,...] [-PlanOnly [-Out <folder>]]
#
# -AsShipped sends no `mevr traversal requests/gestures on|off`: the double A as the build has it (the default's flip, checked
# after a fresh start or a hot reload, which puts the default back).
#
# -FromSaves (2026-12-24): each place in its mission's own state: the mission save of its package nearest to it (else the last one
# of an earlier package) loaded first, Shepard kept alive (`mevr god on`), then the same try. From the mission's opening Menae's
# later places killed him and Mars' gondola had no car. Write the saves once: tools/mission-saves.py (the skill mission-saves).
#
# -PlanOnly writes places.json and stops (no game needed). What it can't know before it runs: whether a mission's opening reaches
# gameplay by itself (the prologue opens on cinematics: -WaitS), how long a load and its streaming take, whether the player's place
# streams a package in on ME3 (else the triggers are touched), each slot's facing as the game reads it (the head is replayed facing
# the spec's end), whether FindCover finds the slot from -BackM, and whether a script blocks a place the graph calls a bridge.
param(
    [Parameter(Mandatory)][string]$Holder,
    [string[]]$Levels = @('ProEar', 'ProMar', 'KroGar'),
    [int[]]$Only = @(),   # place indexes (they count from 0 over the -Levels given)
    [switch]$FromSaves,   # each place from the mission save next to it (tools/mission-saves.py), not from the mission's opening
    [double]$BackM = 0.6,
    [int]$Tries = 2,
    [string]$Scanner = '',
    [switch]$Snapshots,
    [switch]$Ladders,
    [switch]$GunHeld,
    [switch]$NoOpen,
    [switch]$AsShipped,   # the double A as the build has it: no `mevr traversal requests/gestures on|off` (the flip's check)
    [string[]]$Before = @(),   # console lines run at each try once the place streamed in (a mission script's state the teleport skips)
    [int]$WaitS = 600,   # the prologue's opening (intro, the elevator, the committee) took 8 minutes to gameplay (2026-11-27)
    [switch]$PlanOnly,
    [string]$Out = ''
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
. (Join-Path $W 'tools\common.ps1')
. (Join-Path $PSScriptRoot 'me3-crossings-common.ps1')
$game = (Find-MELEInstall).Root
$bioGame = Join-Path $game 'Game\ME3\BioGame'
if ($PlanOnly) {
    $out = if ($Out) { $Out } else { Join-Path $env:LOCALAPPDATA ('MEVR\me3-crossings-plan-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
} else {
    $current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
    if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open: prep.ps1 -Game LE3 -RendererPreview, launch.ps1, load.ps1 first' }
    $open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
    if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
    if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw 'ME3 is not running' }
    $out = Join-Path $open.session ('me3-crossings-' + (Get-Date -Format 'HHmmss'))
}
New-Item -ItemType Directory -Force $out | Out-Null

function Line([string]$text) {
    Add-Content -LiteralPath (Join-Path $out 'lines.txt') -Value $text -Encoding utf8
    Write-Output $text
}

# ---- 1. The places, from the player's own game files ----
if (-not $Scanner) {
    $Scanner = Join-Path $env:LOCALAPPDATA 'MEVR\scanner-me3-crossings\conversation-scan.exe'
    if (-not (Test-Path -LiteralPath $Scanner)) {
        $dir = Split-Path -Parent $Scanner
        & dotnet build (Join-Path $W 'tools\conversation-scan\ConversationScan.csproj') -c Release -o $dir "-p:BaseIntermediateOutputPath=$dir-obj\" | Out-Null
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $Scanner)) { throw "the scanner didn't build (dotnet build tools\conversation-scan): pass -Scanner" }
    }
}
$scans = @()
foreach ($level in $Levels) {
    $scan = Join-Path $out "nav-$level.jsonl"
    & $Scanner $bioGame $scan --game LE3 --nav-graph "BioP_$level" --threads 6 | Out-Null
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $scan)) { throw "the scan of BioP_$level failed ($Scanner)" }
    $scans += $scan
}
$crossings = @(Read-Me3Crossings $scans)
$places = @(Get-Me3Places $crossings)
$ladderPlaces = @(Get-Me3Places $crossings -Moves @('ladder'))
$counts = $places | Group-Object move | ForEach-Object { '{0} {1}' -f $_.Name, $_.Count }
Line ('{0} places to cross ({1}); {2} required ladders' -f $places.Count, ($counts -join ', '), $ladderPlaces.Count)
$allThree = @('ProEar', 'ProMar', 'KroGar' | Where-Object { $Levels -contains $_ }).Count -eq 3
if ($allThree -and $places.Count -ne 18) { Line ('  [verify] research/81 section 9.3 counted 18 (vault 6, climb up 12): the game files differ (an update?)') }
$plan = foreach ($p in $places) {
    [pscustomobject]@{ index = $p.index; level = $p.level; move = $p.move; package = $p.package; need = $p.need; regions = $p.regions
        specs = $p.specs.Count; first = $p.specs[0].spec; fromAt = $p.specs[0].fromAt; toAt = $p.specs[0].toAt }
}
$plan | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $out 'places.json') -Encoding utf8
foreach ($p in $plan) { Line ('  [{0}] {1} {2} in {3} ({4}, regions {5}, {6} specs)' -f $p.index, $p.level, $p.move, $p.package, $p.need, $p.regions, $p.specs) }
if ($PlanOnly) { Line "plan in $out"; return }

# ---- The game ----
. (Join-Path $W 'tools\steer-common.ps1')
# -GunHeld: the hands held up in view, out of every holster slot (at the chest the replayed right hand sat in the pistol's slot,
# and a grip held there is a holster's, which refuses the double A: lane BETA8, 2026-11-27).
Steer-Init -Out $out -Hands $(if ($GunHeld) { 'view' } else { 'chest' })
$log = Join-Path (Get-MELEBinDir $game 'LE3') 'Logs\LE3MEVR.log'
function Ask([string]$command, [int]$timeout = 10) {
    $text = Steer-Ask $command $timeout
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value "> $command`n$text`n" -Encoding utf8
    return $text
}
function Status {
    $t = Ask 'mevr traversal status' 5
    $at = $t.IndexOf('{')  # the result file echoes the command first
    if ($at -lt 0) { return $null }
    try { return ($t.Substring($at) | ConvertFrom-Json) } catch { return $null }
}
function State {
    $s = Ask 'mevr state'
    if ($s -match 'world World (\S+); pawn (\S+) .* game mode (-?\d+)') { return @{ world = $Matches[1]; pawn = $Matches[2]; mode = [int]$Matches[3] } }
    return $null
}
function LogCount {
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return @($reader.ReadToEnd() -split "`r?`n") } finally { $reader.Close() }
}
function PawnIndex {
    $state = Ask 'mevr state'
    if ($state -notmatch 'pawn (\S+)') { throw "no pawn: $state" }
    $class = ($Matches[1] -split '_\d+$')[0] -replace '^.*\.', ''
    Ask ("mevr instances {0}" -f $class) | Out-Null  # `mevr setloc 0` is the first of them: the player's
}
# The mission save to try a place from: its package's nearest, else the last of an earlier package (the number in the name).
function SaveFor($place) {
    $file = Join-Path $env:LOCALAPPDATA "MEVR\scene-data\le3\missions\saves\biop_$($place.level.ToLowerInvariant())\manifest.json"
    if (-not (Test-Path -LiteralPath $file)) { return $null }
    $saves = @((Get-Content -LiteralPath $file -Raw -Encoding UTF8 | ConvertFrom-Json).saves)
    $at = $place.specs[0].fromAt
    $own = @($saves | Where-Object { $_.package -eq $place.package } | Sort-Object { [Math]::Pow($_.at[0] - $at[0], 2) + [Math]::Pow($_.at[1] - $at[1], 2) })
    if ($own.Count) { return [int]$own[0].number }
    $order = { param($name) if ($name -match '_(\d+)') { [int]$Matches[1] } else { 0 } }
    $wanted = & $order $place.package
    $earlier = @($saves | Where-Object { (& $order $_.package) -le $wanted } | Sort-Object { & $order $_.package }, { [int]$_.number })
    if ($earlier.Count) { return [int]$earlier[-1].number }
    return $null
}
function StreamIn($place, [double]$x, [double]$y, [double]$z) {
    Ask 'mevr stream hold' | Out-Null
    PawnIndex
    Ask ("mevr setloc 0 {0:0} {1:0} {2:0}" -f $x, $y, $z) | Out-Null
    # The chunks of the place's design and art levels (`BioD_X`, `BioA_X`: the filter is the name without its prefix).
    $chunks = $place.package -replace '^Bio[ADP]_', ''
    $until = (Get-Date).AddSeconds(25)
    while ((Get-Date) -lt $until) {
        if (Test-Me3ChunkReady (Ask "mevr stream chunks $chunks") $place.package $place.level) { return $true }
        Start-Sleep -Seconds 1
    }
    # Not by the place: each of the level's BioTriggerStreams touched in turn until the package shows.
    $list = Ask 'mevr instances BioTriggerStream' 15
    $n = @([regex]::Matches($list, '(?m)^\[(\d+)\]')).Count  # `mevr instances` lists them as [n] name
    for ($i = 0; $i -lt [Math]::Min($n, 60); $i++) {
        Ask "mevr stream touch $i" | Out-Null
        Start-Sleep -Seconds 2
        if (Test-Me3ChunkReady (Ask "mevr stream chunks $chunks") $place.package $place.level) {
            PawnIndex
            Ask ("mevr setloc 0 {0:0} {1:0} {2:0}" -f $x, $y, $z) | Out-Null
            return $true
        }
        Ask 'mevr instances BioTriggerStream' 15 | Out-Null
    }
    # Not by a trigger either (Mars' gondolas stream by the cable car's script): the streaming level asked for directly
    # (`mevr stream show <package> on`: its bShouldBeLoaded and bShouldBeVisible), a test aid.
    foreach ($pkg in @($place.package, (Get-Me3ArtPackage $place.package)) | Where-Object { $_ }) {
        Line ("    {0}: {1}" -f $pkg, ((Ask "mevr stream show $pkg on") -split "`r?`n" | Where-Object { $_ -and $_ -notmatch '^>' } | Select-Object -Last 1))
    }
    $until = (Get-Date).AddSeconds(30)
    while ((Get-Date) -lt $until) {
        if (Test-Me3ChunkReady (Ask "mevr stream chunks $chunks") $place.package $place.level) {
            PawnIndex
            Ask ("mevr setloc 0 {0:0} {1:0} {2:0}" -f $x, $y, $z) | Out-Null
            return $true
        }
        Start-Sleep -Seconds 1
    }
    return $false
}

if ($AsShipped) {
    Line ('as shipped (nothing turned on by console): {0}' -f ((Select-String -LiteralPath $log -Pattern 'traversal LE3: the double A at cover' |
        Select-Object -Last 1).Line))
} else {
    Line (Ask 'mevr traversal requests on')
    Line (Ask 'mevr traversal gestures on')
}
$results = New-Object Collections.ArrayList
$try = 0
try {
    foreach ($level in $Levels) {
        $here = @($places | Where-Object { $_.level -eq $level -and ($Only.Count -eq 0 -or $Only -contains $_.index) })
        $ladderHere = @($ladderPlaces | Where-Object { $_.level -eq $level })
        if ($here.Count -eq 0 -and -not ($Ladders -and $ladderHere.Count)) { continue }
        # ---- 2. The mission ----
        if (-not $NoOpen -and -not $FromSaves) {
            Ask "open BioP_$level" | Out-Null
            $until = (Get-Date).AddSeconds($WaitS)
            $s = $null
            $lastMode = $null
            $partied = $false
            while ((Get-Date) -lt $until) {
                Start-Sleep -Seconds 3
                $s = State
                if ($s -and $s.mode -ne $lastMode) { Line ("BioP_{0}: game mode {1}" -f $level, $s.mode); $lastMode = $s.mode }
                if ($s -and $s.world -like "BioP_$level*" -and $s.mode -eq 0) { break }
                # The missions open on cinematics and conversations (the prologue's committee, research/81 section 9.9): a wheel
                # that comes up is answered with its first reply, as a player picking would (`mevr convo pick`).
                if ($s -and $s.mode -eq 7) {
                    $pick = Ask 'mevr convo pick 0'
                    if ($pick -match 'locations hold:([-\d ]+)') {
                        $first = @($Matches[1].Trim() -split '\s+' | Where-Object { [int]$_ -ge 0 }) | Select-Object -First 1
                        if ($null -ne $first) { $pick = Ask "mevr convo pick $first" }
                    }
                    if ($pick -match 'picked position (\d+)') { Line ("BioP_{0}: a wheel answered with position {1}" -f $level, $Matches[1]) }
                }
                # Menae opens on the squad selection (game mode 9), then the weapon loadout (me3-combat.ps1's way: the screen's own
                # FinalizeParty, then B keeps the loadout).
                if ($s -and $s.mode -eq 9) {
                    if (-not $partied) {
                        # Two squadmates, as a player picks them (with none Menae's shuttle opening waited for ever: research/81
                        # section 9.9): the pool's ids (`mevr omni party list`), Liara and James first.
                        $pool = Ask 'mevr omni party list'
                        $ids = @([regex]::Matches($pool, '(?m)^\s+(\d+) (\S+)') | Sort-Object { $t = $_.Groups[2].Value; if ($t -match 'liara') { 0 } elseif ($t -match 'vega|marine') { 1 } else { 2 } } |
                            ForEach-Object { $_.Groups[1].Value } | Select-Object -First 2)
                        $pick = if ($ids.Count -eq 2) { "mevr omni party $($ids[0]) $($ids[1])" } else { 'mevr omni party' }
                        Line ("BioP_{0}: {1}: {2}" -f $level, $pick, ((Ask $pick) -split "`r?`n" | Select-Object -Last 1)); $partied = $true
                    }
                    else { Line ("BioP_{0}: {1}" -f $level, ((Ask 'mevr omni close') -split "`r?`n" | Select-Object -Last 1)) }
                    Start-Sleep -Seconds 3
                }
            }
            if (-not ($s -and $s.mode -eq 0)) {
                Line ("BioP_{0}: no gameplay within {1} s (game mode {2}): its places skipped (a save in the mission, or a longer -WaitS)" -f
                    $level, $WaitS, $(if ($s) { $s.mode } else { '?' }))
                foreach ($p in $here) { [void]$results.Add([pscustomobject]@{ index = $p.index; level = $level; move = $p.move; package = $p.package; crossed = $false; why = 'the mission never reached gameplay' }) }
                continue
            }
            Line ("BioP_{0} open: {1}" -f $level, $s.pawn)
            Start-Sleep -Seconds 3
            # Menae's opening ignores the player's move input for about a minute and a half after game mode 0 (its script, the
            # guard's `native movement ignored`: lane BETA8, 2026-11-28): the tries wait until the guard's last word isn't that.
            $since = Get-Date
            while (((Get-Date) - $since).TotalSeconds -lt 240) {
                $word = (Select-String -LiteralPath $log -Pattern 'traversal LE3: the double A (stands down|is admitted)' | Select-Object -Last 1).Line
                if ($word -notmatch 'movement ignored') { break }
                Start-Sleep -Seconds 3
            }
            if (((Get-Date) - $since).TotalSeconds -ge 3) { Line ("BioP_{0}: the game's move input ignored for {1:0} s after the opening" -f $level, ((Get-Date) - $since).TotalSeconds) }
        }
        # ---- 3 and 4. Each place ----
        $left = $false
        foreach ($p in $here) {
            $verdict = $null
            if ($FromSaves) {
                $n = SaveFor $p
                if ($null -eq $n) { Line ("[{0}] no mission save of BioP_{1} for {2}" -f $p.index, $level, $p.package) }
                else {
                    $said = & (Join-Path $PSScriptRoot 'mission-saves.ps1') -Holder $Holder -Map "BioP_$level" -Only $n -SettleS 3 -NoSnapshot
                    Line ("[{0}] from mission save {1}: {2}" -f $p.index, $n, ($said -join ' | '))
                    $left = $false
                    if (-not $AsShipped) { Ask 'mevr traversal requests on' | Out-Null; Ask 'mevr traversal gestures on' | Out-Null }
                }
            }
            # A death on the way (Menae's 600WalkA killed Shepard twice when put there: lane BETA8) loads the career's last autosave,
            # another world: the level's remaining places are not reached, never tried in that world.
            $w = State
            if ($left -or -not ($w -and $w.world -like "BioP_$level*")) {
                if (-not $left) { Line ("BioP_{0}: the mission's world was left ({1}): its remaining places not reached" -f $level, $(if ($w) { "$($w.world), game mode $($w.mode)" } else { 'no state' })) }
                $left = $true
                [void]$results.Add([pscustomobject]@{ index = $p.index; level = $level; move = $p.move; package = $p.package; crossed = $false
                    why = 'not reached: the mission''s world was left (a death loads the last autosave)'; tries = 0 })
                continue
            }
            for ($t = 0; $t -lt [Math]::Min($Tries, $p.specs.Count); $t++) {
                $try++
                $spec = $p.specs[$t]
                $stand = Get-Me3Stand $spec $BackM
                Line ("[{0}.{1}] {2} {3} in {4}: {5} -> {6}; Shepard {7:0.00} m before it facing {8:0} deg" -f $p.index, $t, $level, $p.move,
                    $p.package, $spec.from, $spec.to, $BackM, $stand.yaw)
                if (-not (StreamIn $p $stand.x $stand.y $stand.z)) {
                    Ask 'mevr stream drop' | Out-Null
                    $verdict = [pscustomobject]@{ crossed = $false; began = $false; farSide = $false; why = "$($p.package) never streamed in" }
                    Line "    $($verdict.why)"
                    break
                }
                # -Before: console lines the place needs from its mission's script (Mars' gondola slots are switched on by the cable
                # car's own Kismet as it docks, `Cablecar1_MainBase`'s SeqAct_Toggle: `mevr instances Engine.SeqAct_Toggle
                # 530Gondolas` lists it, then `mevr activate <its index> 0`, its Turn On; lane BETA8 ran those two by hand, since
                # the instances asked in the run once answered none).
                foreach ($b in $Before) { Line ('    before: {0}' -f (((Ask $b) -split "`r?`n" | Where-Object { $_ -and $_ -notmatch '^>' }) -join ' | ')) }
                Steer-Hold
                Steer-Face -Yaw $stand.yaw -NoCheck
                Ask 'mevr stream drop' | Out-Null
                Start-Sleep -Seconds 2
                $before = Steer-Where
                Line ('    near: {0}' -f (Ask 'mevr traversal near'))
                $from = (LogCount).Count
                $statusFile = Join-Path $out ("status-{0}.jsonl" -f $try)
                $seen = @()
                # The status keeps the last move's actionId after it ended: only a move begun in this try counts (its serial).
                $s0 = Status
                $serial0 = if ($s0 -and $null -ne $s0.serial) { [int]$s0.serial } else { 0 }
                # -GunHeld: a pistol drawn (the holsters' own draw, `mevr weapon pistol`) and kept by the grip the replay holds.
                if ($GunHeld) { Line ('    gun: {0}' -f ((Ask 'mevr weapon pistol') -split "`r?`n" | Where-Object { $_ -and $_ -notmatch '^>' } | Select-Object -Last 1)) }
                Steer-Play $(if ($GunHeld) { 'stand+grip:2,a+grip:0.15,stand+grip:0.1,a+grip:0.15,stand+grip:6' } else { 'stand:2,a:0.15,stand:0.1,a:0.15,stand:6' })
                $start = Get-Date
                while (((Get-Date) - $start).TotalSeconds -lt 10) {
                    $s = Status
                    if ($s) {
                        Add-Content -LiteralPath $statusFile -Value (($s | ConvertTo-Json -Depth 6 -Compress)) -Encoding utf8
                        if ($s.actionId -and [int]$s.serial -gt $serial0) { $seen += [int]$s.actionId }
                        if ($Snapshots -and $s.phase -eq 'started' -and -not $snapped) { Steer-Snapshot ("crossing-{0}-move" -f $try); $snapped = $true }
                    }
                    Start-Sleep -Milliseconds 250
                }
                $snapped = $false
                Start-Sleep -Seconds 1
                $after = Steer-Where
                $all = LogCount
                $lines = @(Select-Me3TraversalLines $(if ($all.Count -gt $from) { $all[$from..($all.Count - 1)] } else { @() }))
                $lines | Set-Content -LiteralPath (Join-Path $out ("lines-{0}.txt" -f $try)) -Encoding utf8
                $verdict = Test-Me3Crossed $spec $before $after $seen $lines
                if ($Snapshots) { Steer-Snapshot ("crossing-{0}-after" -f $try) -Wait }
                Line ('    {0}: {1}' -f $(if ($verdict.crossed) { 'CROSSED' } else { 'not crossed' }), $(if ($verdict.why) { $verdict.why } else { 'the action began, Shepard on the far side' }))
                foreach ($l in $lines | Select-Object -Last 8) { Line "      $l" }
                if ($verdict.crossed) { break }
            }
            [void]$results.Add([pscustomobject]@{ index = $p.index; level = $level; move = $p.move; package = $p.package; crossed = [bool]$verdict.crossed
                why = $verdict.why; tries = [Math]::Min($Tries, $p.specs.Count) })
            Steer-Hold
        }
        # ---- 5. The ladders by grip ----
        if ($Ladders) {
            foreach ($lp in $ladderHere) {
                $spec = $lp.specs[0]
                $node = ($spec.from -split '\.')[-1]
                if (-not (StreamIn $lp ([double]$spec.fromAt[0]) ([double]$spec.fromAt[1]) ([double]$spec.fromAt[2] + 60))) {
                    Ask 'mevr stream drop' | Out-Null; Line "  ladder $node in $($lp.package): never streamed in"; continue
                }
                Ask 'mevr stream drop' | Out-Null
                $list = Ask 'mevr traversal climb ladders'
                $index = Find-Me3LadderIndex $list $node
                if ($index -lt 0) { Line "  ladder $node in $($lp.package): not in ``mevr traversal climb ladders``"; continue }
                Line ("  ladder {0} ({1}): ladder.ps1 -Ladder {2} -Grip hand" -f $node, $lp.package, $index)
                & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'ladder.ps1') -Holder $Holder -Ladder $index -Modes dip -Grip hand |
                    ForEach-Object { Line "    $_" }
            }
        }
    }
} finally {
    if (-not $AsShipped) {
        Line (Ask 'mevr traversal gestures off')
        Line (Ask 'mevr traversal requests off')
    }
    $results | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $out 'results.json') -Encoding utf8
    $md = @('# ME3 crossings', '', ('{0} of {1} places crossed' -f @($results | Where-Object { $_.crossed }).Count, $results.Count), '',
        '| Place | Level | Move | Package | Crossed | Why |', '|---|---|---|---|---|---|')
    foreach ($r in $results) { $md += ('| {0} | {1} | {2} | {3} | {4} | {5} |' -f $r.index, $r.level, $r.move, $r.package, $(if ($r.crossed) { 'yes' } else { 'no' }), $r.why) }
    $md | Set-Content -LiteralPath (Join-Path $out 'results.md') -Encoding utf8
    Line ('{0} of {1} places crossed; results in {2}' -f @($results | Where-Object { $_.crossed }).Count, $results.Count, $out)
}

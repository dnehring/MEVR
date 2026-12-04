# SPDX-License-Identifier: MIT
# The headset tour (research/113-headset-tour.md): the owner walks through first-person scenes of ME1, ME2 and ME3 in the real
# headset while this script loads each stop's save and starts its scene; our menu's Tour section (plugin/HeadsetTour, the menu
# opens on it while a tour runs) shows the stop and takes the verdict in one click.
#
#   python -I tools\headset-tour.py plan --games LE1,LE2,LE3 --only-started     (%LOCALAPPDATA%\MEVR\tour\tour-<time>.json)
#   tools\headset-tour.ps1 -Tour <tour.json> [-Games LE2,LE3] [-From 4] [-WaitLock]
#   tools\headset-tour.ps1 -Tour <tour.json> -Plan                               what each stop would do; nothing runs
#
# Per game, in the order LE1, LE2, LE3 (each game's stops in one launch): its saves backed up once before its first load
# (ME1: tools\fake-headset-session.ps1 -RealHeadset, which runs this script again inside with -Inner LE1; ME2/ME3: the
# runner's prep.ps1 -RealHeadset), the game launched through Steam on the build it has installed (nothing deployed, no fake
# headset, the owner's settings as they are), `mevr convo world on` for the segment, then per stop:
#   1. %LOCALAPPDATA%\MEVR\tour\stop.json written (a heartbeat rewrites it every 15 s; the menu hides a stale one);
#   2. the stop's save loaded and its scene reached and started: ME1 by conversation-from-save.ps1 -StartOnly (the numbered
#      John02 save, its first action fired), ME2/ME3 by load.ps1 (a fixture written into slot 990-999 first), the arrival's
#      console lines, the player put at the scene's place and faced to it, then its starts in turn (`a`: the owner presses A,
#      -PressASeconds; `fire:<class>:<object>@<input>`: the level's own start fired) until the mod logs a begin;
#   3. tour\answer.json waited for (no cap; a line every minute): good (Looks right), problem, again (Play again: the stop
#      once more), skip (Next), end (End tour). A Problem with a report waits for the report's folder (reports\inbox, its
#      description tagged [tour:<id>]) and then closes the menu;
#   4. the answer appended to tour\<time>\verdicts.jsonl; the run lock extended (-Extend: 15 min from now, never past the hour).
# At the end, whatever happened: the game closed and the saves put back (fake-headset-session's put-back; finish.ps1
# -RealHeadset), stop.json removed, the run lock released, then tools\headset-tour.py summary: verdicts.md (per stop, per kind)
# and the lines it proposes for notes/headset-checklist.md (printed, never written).
#
# Needs: no game running, the run lock free (-WaitLock waits for it), the installed builds' request files read
# ([Debug.LEn] requests = 1 in settings.ini; the script refuses rather than write it) and a build with the Tour section
# installed (tools\play-latest.ps1); the plan's saves on this machine (conversation-sweep.py saves for ME1's, the scene-reach
# fixtures under %LOCALAPPDATA%\MEVR\beta-fixtures).
#
# The driver's own check, with no person and the fake headset (this checkout's build-mono for ME1, build-trilogy for ME2,
# deployed and put back as the runners do; ME3 with -RendererPreview):
#   tools\headset-tour.ps1 -Tour <tour.json> -Test -Holder tour-lane -AutoAnswer 'menu:good,again,menu:problem,good,end' -PressASeconds 8
#   -AutoAnswer: one answer per presented stop, in turn, -AutoAfterSeconds after it settled: good|problem|again|skip|end written
#   to answer.json as the menu writes it, or menu:<good|again|skip|end|problem|report> pressed in the menu through
#   mainmenu.request (menu:problem: Problem then Only mark it; menu:report: Problem then Send, a tagged report in the inbox).
#   When the list runs out the tour ends.
param(
    [string]$Tour = '',
    [string]$Games = '',
    [ValidateRange(1, 10000)][int]$From = 1,
    [ValidatePattern('^[A-Za-z0-9_-]+$')][string]$Holder = 'headset-tour',
    [switch]$Plan,
    [switch]$WaitLock,
    [switch]$Test,
    [string]$AutoAnswer = '',
    [ValidateRange(0, 600)][int]$AutoAfterSeconds = 6,
    [ValidateRange(3, 600)][int]$PressASeconds = 45,
    [ValidateRange(5, 120)][int]$BeginWaitSeconds = 12,
    [ValidateRange(30, 600)][int]$ReportWaitSeconds = 120,
    # Inside fake-headset-session.ps1 (the ME1 segment): this script again, in the same process (the tour's state in
    # $global:MevrTour, the heartbeat's runspace shared).
    [ValidateSet('', 'LE1')][string]$Inner = ''
)
$ErrorActionPreference = 'Continue'   # native calls (python, powershell -File) report through $LASTEXITCODE; failures throw below
$tools = $PSScriptRoot
$repo = Split-Path -Parent $tools
$runner = Join-Path $tools 'le2-halcyon-run'
$mevrDir = Join-Path $env:LOCALAPPDATA 'MEVR'
$tourDir = Join-Path $mevrDir 'tour'
$stopFile = Join-Path $tourDir 'stop.json'
$answerFile = Join-Path $tourDir 'answer.json'
$inbox = Join-Path $mevrDir 'reports\inbox'
$lockFile = Join-Path $mevrDir 'game-run.lock'
$answers = @('good', 'problem', 'again', 'skip', 'end')
. (Join-Path $tools 'common.ps1')

function Say([string]$text) {
    $line = '{0} tour: {1}' -f (Get-Date -Format HH:mm:ss), $text
    Write-Host $line
    if ($global:MevrTour -and $global:MevrTour.runDir) {
        [IO.File]::AppendAllText((Join-Path $global:MevrTour.runDir 'driver.log'), $line + "`r`n", (New-Object Text.UTF8Encoding $false))
    }
}

function Quote([string]$text) { return $text -replace "'", "''" }

# A file replaced whole (a temporary file renamed over it), so the game never reads half of it.
function Write-Atomic([string]$path, [string]$text) {
    $temp = "$path.$PID.writing"
    [IO.File]::WriteAllText($temp, $text, (New-Object Text.UTF8Encoding $false))
    for ($try = 0; ; $try++) {
        try {
            if (Test-Path -LiteralPath $path) { [IO.File]::Replace($temp, $path, [NullString]::Value) } else { [IO.File]::Move($temp, $path) }
            return
        } catch {
            if ($try -ge 8) { throw }
            Start-Sleep -Milliseconds 100
        }
    }
}

# ---- stop.json and its heartbeat ------------------------------------------------------------------------------------------
# One writer: a runspace of this process rewrites stop.json once a second when the stop changed, else every 15 s with a new
# heartbeat (the menu shows a stop only while its heartbeat is under 90 s old and this process lives), so a load or a launch
# that blocks the script for minutes leaves the menu's stop fresh.
function Start-Heartbeat {
    if ($global:MevrTourBeat) { return }
    $sync = [hashtable]::Synchronized(@{ stop = $null; version = 0; quit = $false; path = $stopFile; error = '' })
    $ps = [powershell]::Create()
    [void]$ps.AddScript({
        param($sync)
        $enc = New-Object Text.UTF8Encoding $false
        $written = -1
        $last = [DateTime]::MinValue
        while (-not $sync.quit) {
            $version = $sync.version
            if ($version -ne $written -or ([DateTime]::UtcNow - $last).TotalSeconds -ge 15) {
                try {
                    $stop = $sync.stop
                    if ($null -eq $stop) {
                        if (Test-Path -LiteralPath $sync.path) { Remove-Item -LiteralPath $sync.path -Force }
                    } else {
                        $o = [ordered]@{}
                        foreach ($k in $stop.Keys) { $o[$k] = $stop[$k] }
                        $o['heartbeat'] = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() / 1000.0
                        $temp = $sync.path + '.beat.writing'
                        [IO.File]::WriteAllText($temp, ($o | ConvertTo-Json -Compress), $enc)
                        if (Test-Path -LiteralPath $sync.path) { [IO.File]::Replace($temp, $sync.path, [NullString]::Value) } else { [IO.File]::Move($temp, $sync.path) }
                    }
                    $written = $version
                    $last = [DateTime]::UtcNow
                } catch { $sync.error = $_.Exception.Message }
            }
            Start-Sleep -Milliseconds 1000
        }
        if (Test-Path -LiteralPath $sync.path) { Remove-Item -LiteralPath $sync.path -Force -ErrorAction SilentlyContinue }
    }).AddArgument($sync)
    $global:MevrTourBeat = @{ sync = $sync; ps = $ps; handle = $ps.BeginInvoke() }
}

function Stop-Heartbeat {
    $beat = $global:MevrTourBeat
    if (-not $beat) { return }
    $beat.sync.quit = $true
    try { [void]$beat.ps.EndInvoke($beat.handle) } catch { }
    $beat.ps.Dispose()
    $global:MevrTourBeat = $null
    if (Test-Path -LiteralPath $stopFile) { Remove-Item -LiteralPath $stopFile -Force -ErrorAction SilentlyContinue }
}

function Set-Stop($stop, [string]$state, [string]$message) {
    $t = $global:MevrTour
    $t.state = $state
    $t.message = $message
    $global:MevrTourBeat.sync.stop = [ordered]@{ id = "$($stop.id)"; game = "$($stop.game)"; key = "$($stop.key)"; kind = "$($stop.kind)";
        title = "$($stop.title)"; check = "$($stop.check)"; how = "$($stop.how)"; state = $state; message = $message;
        index = [int]$stop.index; count = [int]$t.count; seq = [int64]$t.seq; pid = $PID }
    $global:MevrTourBeat.sync.version = $global:MevrTourBeat.sync.version + 1
}

# ---- the game ----------------------------------------------------------------------------------------------------------------
function Console-Line([string]$line) {
    return ((& (Join-Path $tools 'console.ps1') $line -TimeoutSeconds 10 2>&1) | Out-String).Trim()
}

function Wait-World {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $tools 'game-watch.ps1') -UntilWorld -TimeoutS 150 2>&1 |
        Select-Object -Last 1 | ForEach-Object { Say "game-watch: $_" }
    return $LASTEXITCODE
}

function Game-Running([string]$game) {
    return [bool](Get-Process ('MassEffect' + $game.Substring(2)) -ErrorAction SilentlyContinue)
}

function Mod-Log([string]$game) {
    $bin = Get-MELEBinDir (Find-MELEInstall).Root $game
    $candidates = @((Join-Path $bin ("Logs\{0}MEVR.log" -f $game)), (Join-Path $mevrDir ("{0}MEVR.log" -f $game))) |
        Where-Object { Test-Path -LiteralPath $_ }
    return @($candidates | Sort-Object { (Get-Item -LiteralPath $_).LastWriteTimeUtc } | Select-Object -Last 1)[0]
}

# The log's text since a byte offset (the game keeps it open; a new launch starts it again).
function Read-LogFrom($r) {
    if (-not $r.log -or -not (Test-Path -LiteralPath $r.log)) { return '' }
    $s = [IO.File]::Open($r.log, 'Open', 'Read', 'ReadWrite,Delete')
    try {
        if ($s.Length -lt $r.offset) { $r.offset = 0 }
        [void]$s.Seek($r.offset, 'Begin')
        $text = (New-Object IO.StreamReader($s)).ReadToEnd()
        $r.offset = $s.Length
        return $text
    } finally { $s.Dispose() }
}

function Log-Length([string]$path) {
    if (-not $path -or -not (Test-Path -LiteralPath $path)) { return 0 }
    return (Get-Item -LiteralPath $path).Length
}

function Face-Yaw([double]$yaw) {
    if (-not $script:PcClass) {
        $t = Console-Line 'mevr instances Engine.PlayerController'
        if ($t -match '\[0\] (\w+) ') { $script:PcClass = $Matches[1] }
    }
    if (-not $script:PcClass) { Say 'face: no PlayerController found; the view is left as it is'; return }
    $d = $yaw % 360.0
    if ($d -gt 180.0) { $d -= 360.0 }
    if ($d -le -180.0) { $d += 360.0 }
    $units = [int][Math]::Round($d * 65536.0 / 360.0)
    Console-Line ('set {0} Rotation (Pitch=0,Yaw={1},Roll=0)' -f $script:PcClass, $units) | Out-Null
    Say ('faced {0:0} deg' -f $d)
}

function Player-At {
    $s = Console-Line 'mevr state'
    if ($s -match 'at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)') { return @([double]$Matches[1], [double]$Matches[2], [double]$Matches[3]) }
    return $null
}

# The player put at the scene's place. SetLocation refuses a spot where the pawn's cylinder would touch the floor or a wall
# (2026-12-03, both ME2 test stops: the Normandy's stand point 10 units under a standing pawn's centre, Veetor's by the closed
# door), so the spot is tried higher (the pawn falls onto the floor), then stepped toward where the pawn stands. Returns '' when
# put there, else the line the owner reads: how far from the scene's place they start.
function Put-Player([double]$x, [double]$y, [double]$z) {
    $here = Player-At
    $tries = @(, @($x, $y, $z))
    $tries += , @($x, $y, ($z + 50))
    $tries += , @($x, $y, ($z + 110))
    if ($here) {
        foreach ($f in 0.15, 0.3, 0.5) {
            $tries += , @(($x + ($here[0] - $x) * $f), ($y + ($here[1] - $y) * $f), ([Math]::Max($z, $here[2]) + 20))
        }
    }
    foreach ($p in $tries) {
        $line = 'mevr setloc 0 {0:0} {1:0} {2:0}' -f $p[0], $p[1], $p[2]
        $answer = Console-Line $line
        if ($answer -match 'returned true') {
            $off = [Math]::Sqrt([Math]::Pow($p[0] - $x, 2) + [Math]::Pow($p[1] - $y, 2)) / 100.0
            Say ('before: {0} -> put there{1}' -f $line, $(if ($off -ge 0.05) { (' ({0:0.0} m short of the stand point)' -f $off) } else { '' }))
            return ''
        }
    }
    $now = Player-At
    if (-not $now) { Say 'before: the player could not be put at the scene''s place (and is not found)'; return '' }
    $far = [Math]::Sqrt([Math]::Pow($now[0] - $x, 2) + [Math]::Pow($now[1] - $y, 2)) / 100.0
    Say ('before: the player could not be put at the scene''s place: {0:0.0} m from it, where the save left him' -f $far)
    if ($far -lt 1.5) { return '' }
    return ('You start {0:0} m from the scene''s place: walk up to it if the scene waits for you.' -f $far)
}

# A conversation still playing from the stop before (the owner answered during it): the world's own end where the game has
# one (ME1, ME2), so the next load or quicksave isn't refused.
function End-Conversation([string]$game) {
    if ($game -eq 'LE3') { return }   # ME3 has no BioWorldInfo.EndCurrentConversation: the load ends it
    $now = Console-Line 'mevr convo'
    # ME1's `mevr convo`: "conversation N (BioConversation x), ..."; the sequels' module: "...; now: conversation N held ...".
    if ($now -match 'conversation \d+ \(|now: conversation \d+') {
        $end = if ($game -eq 'LE1') { 'mevr convo end' } else { 'mevr convo exit end' }
        Say ('a conversation still plays: ' + (Console-Line $end))
        Start-Sleep -Seconds 2
    }
}

# ---- reaching a stop ------------------------------------------------------------------------------------------------------
function New-Reach([string]$state, [string]$message) {
    return @{ state = $state; message = $message; pending = @(); began = $null; current = $null; until = $null; log = $null;
        offset = 0; expect = ''; exhausted = $false; settled = $null; placeNote = '' }
}

# ME1: the numbered save of the headset sample (John02_<slot>) loaded through the career's quicksave and its first action
# fired (tools/conversation-from-save.ps1 -StartOnly); it returns once the scene plays.
function Reach-Me1($stop) {
    $r = $stop.reach
    End-Conversation 'LE1'
    $list = "$($r.list)"
    if (-not [IO.Path]::IsPathRooted($list)) { $list = Join-Path $repo $list }
    $first = if ($r.firstSlot) { [int]$r.firstSlot } else { 80 }
    $out = @(& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $tools 'conversation-from-save.ps1') -All -Career "$($r.career)" `
        -List $list -FirstSlot $first -Only ([int]$r.slot) -StartOnly 2>&1 | ForEach-Object { "$_" })
    $out | Select-Object -Last 4 | ForEach-Object { Say "  $_" }
    $began = @($out | Where-Object { $_ -match 'the scene began (\d+) s in' })
    if ($began.Count -gt 0) {
        $x = New-Reach 'ready' ''
        $x.began = "slot $($r.slot)"
        $x.settled = Get-Date
        return $x
    }
    $why = @($out | Where-Object { $_ -match 'nothing came of the action|no plan knows|did not start' } | Select-Object -First 1)
    $x = New-Reach 'not-started' 'Nothing began. Choose Play again to try once more, or Next.'
    $x.detail = "$($why -join '')"
    $x.settled = Get-Date
    return $x
}

# A fixture written into the career's runner slot (990-999): as tools/scene-reach.ps1's arrivals do.
function Write-Fixture($f, [string]$game) {
    $slot = [int]$f.slot
    if ($slot -lt 990 -or $slot -gt 999) { throw "a fixture needs a slot 990-999 (the run's own): $slot" }
    $saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) ("BioWare\Mass Effect Legendary Edition\Save\{0}" -f $(if ($game -eq 'LE3') { 'ME3' } else { 'ME2' }))
    $name = 'Save_0{0}.pcsav' -f $slot
    $target = Join-Path (Join-Path $saves "$($f.career)") $name
    $from = [Environment]::ExpandEnvironmentVariables("$($f.from)")
    if (-not (Test-Path -LiteralPath $from)) { throw "the fixture's save isn't on this machine: $from" }
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Force }
    if ($null -ne $f.state) {
        $made = & python -I (Join-Path $runner 'lazarus-fixture.py') $from $target --state $f.state 2>&1
        if ($LASTEXITCODE -ne 0) { throw "the fixture was not written: $($made -join ' ')" }
    } else {
        Copy-Item -LiteralPath $from -Destination $target
    }
    return (Join-Path "$($f.career)" $name)
}

# ME2/ME3: the save (or fixture) loaded by the runner's load.ps1, the arrival's console lines, the player put at the scene's
# place and faced to it; the starts are then tried by Step-Starts while the answer is awaited. No replay is played (it would
# take the head from the real headset): an `a` start waits for the owner's own A.
function Reach-Sequel($stop, [string]$game, [string[]]$mode) {
    $r = $stop.reach
    try {
        $save = "$($r.save)"
        if (-not $save -and $r.fixture) { $save = Write-Fixture $r.fixture $game }
        if (-not $save) { return (New-Reach 'not-started' 'The stop names no save to load.') }
        End-Conversation $game
        Say "load $save"
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'load.ps1') @mode -Save $save 2>&1 |
            Select-Object -Last 2 | ForEach-Object { Say "  $_" }
        if ($LASTEXITCODE -ne 0) { return (New-Reach 'not-started' 'The save did not load.') }
        if ((Wait-World) -ne 0) { return (New-Reach 'not-started' 'The world was not drawn after the load.') }
        foreach ($line in @($r.route) | Where-Object { $_ }) {
            Say ('route: {0} -> {1}' -f $line, (Console-Line $line))
            if ($line -match '^(mevr convo pick|open )') {
                if ((Wait-World) -ne 0) { return (New-Reach 'not-started' "The world was not drawn after: $line") }
                Start-Sleep -Seconds 4
            }
            Start-Sleep -Milliseconds 1500
        }
        $placeNote = ''
        foreach ($line in @($r.before) | Where-Object { $_ }) {
            if ($line -match '^sleep:(\d+)$') { Start-Sleep -Seconds ([int]$Matches[1]); continue }
            if ($line -match '^face:(-?[\d.]+)$') { Face-Yaw ([double]$Matches[1]); continue }
            if ($line -match '^faceat:(-?[\d.]+),(-?[\d.]+)$') {
                $x = [double]$Matches[1]; $y = [double]$Matches[2]
                $here = Player-At
                if ($here) { Face-Yaw ([Math]::Atan2($y - $here[1], $x - $here[0]) * 180.0 / [Math]::PI) }
                continue
            }
            if ($line -match '^walk:') { Say "before: $line skipped (a walk needs the stick: the owner walks)"; continue }
            if ($line -match '^mevr setloc 0 (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)$') {
                $placeNote = Put-Player ([double]$Matches[1]) ([double]$Matches[2]) ([double]$Matches[3])
                Start-Sleep -Milliseconds 1500
                continue
            }
            Say ('before: {0} -> {1}' -f $line, (Console-Line $line))
            Start-Sleep -Milliseconds 1500
        }
        if ($null -ne $r.face) { Face-Yaw ([double]$r.face) }
        $x = New-Reach 'starting' $placeNote
        $x.placeNote = $placeNote
        $x.pending = @($r.starts | Where-Object { $_ })
        $x.log = Mod-Log $game
        $x.offset = Log-Length $x.log
        $x.expect = "$($r.expect)"
        return $x
    } catch {
        Say "reach: $($_.Exception.Message)"
        return (New-Reach 'not-started' 'The tour could not reach this scene.')
    }
}

# Once a second while the answer is awaited: a begin in the mod's log settles the stop; else the next start when the one
# before had its time.
function Step-Starts($x, $stop) {
    if ($x.began -or $x.state -eq 'ready' -or -not $x.log) { return }   # (a late A after every start was tried still counts)
    $text = Read-LogFrom $x
    foreach ($line in ($text -split "`r?`n")) {
        if ($line -match 'conversation world: conversation \d+ \((.+?)\) begins: (.+)$') { $x.began = "$($Matches[1]): $($Matches[2])"; break }
        if ($line -match 'conversation world: moment (\d+): ') { $x.began = "moment $($Matches[1])"; break }
    }
    if ($x.began) {
        $other = $x.expect -and $x.began -notlike "*$($x.expect)*" -and $x.began -notlike 'moment *'
        $x.state = 'ready'
        $x.message = $(if ($other) { 'Another scene began than the one planned.' } else { "$($x.placeNote)" })
        $x.settled = Get-Date
        Say ("began: {0}{1}" -f $x.began, $(if ($other) { " (not $($x.expect))" } else { '' }))
        Set-Stop $stop $x.state $x.message
        return
    }
    if ($x.exhausted) { return }
    if ($x.current -and (Get-Date) -lt $x.until) { return }
    if (@($x.pending).Count -eq 0) {
        $x.exhausted = $true
        $x.state = 'not-started'
        $x.message = 'Nothing began. Choose Play again to try once more, or Next.'
        $x.settled = Get-Date
        Say 'nothing began after every start'
        Set-Stop $stop $x.state $x.message
        return
    }
    $one = "$(@($x.pending)[0])"
    $x.pending = @($x.pending | Select-Object -Skip 1)
    $x.current = $one
    if ($one -eq 'a') {
        $x.until = (Get-Date).AddSeconds($PressASeconds)
        Say "start: the owner's A (up to $PressASeconds s)"
        Set-Stop $stop 'press-a' ''
    } elseif ($one -match '^fire:([A-Za-z0-9_.]+):([^@]*)(@(\d+))?$') {
        $class = $Matches[1]; $object = $Matches[2]
        $in = if ($Matches[4]) { [int]$Matches[4] } else { 0 }
        $found = Console-Line ('mevr instances {0} {1}' -f $class, $object)
        $fired = Console-Line ('mevr activate 0 {0}' -f $in)
        Say ('start: fire {0} input {1}: {2}' -f $object, $in, (($fired -split "`r?`n") | Select-Object -First 1))
        if ($found -notmatch '\[0\]') { Say "  instances: $((($found -split "`r?`n") | Select-Object -First 1))" }
        $x.until = (Get-Date).AddSeconds($BeginWaitSeconds)
        Set-Stop $stop 'loading' ''
    } else {
        $x.until = (Get-Date).AddSeconds(20)   # wait / idle: the level (or the save) starts it by itself
        Say "start: $one (the level starts it)"
    }
}

# ---- answers ------------------------------------------------------------------------------------------------------------
function Read-Answer($stop) {
    if (-not (Test-Path -LiteralPath $answerFile)) { return $null }
    try { $a = [IO.File]::ReadAllText($answerFile) | ConvertFrom-Json } catch { return $null }
    if ("$($a.id)" -ne "$($stop.id)" -or [int64]$a.seq -ne [int64]$global:MevrTour.seq) { return $null }
    if ($answers -notcontains "$($a.answer)") { return $null }
    return $a
}

function Menu-Request([string]$line) {
    Write-MevrRequest 'mainmenu.request' $line | Out-Null
    Say "menu request: $line"
}

# The test's answer (-AutoAnswer), the next one once the stop settled: written as the menu writes it, or pressed in the menu.
function Auto-Answer($stop) {
    $t = $global:MevrTour
    $token = if ($t.autoIndex -lt @($t.auto).Count) { "$(@($t.auto)[$t.autoIndex])" } else { 'end' }
    $t.autoIndex++
    Say "auto answer: $token"
    if ($token -match '^menu:(.+)$') {
        $what = $Matches[1]
        # If the menu gives no answer in 40 s, Wait-Answer writes it itself and says so (the check failed, the run goes on).
        $t.autoMenu = @{ answer = $(if ($what -eq 'report') { 'problem' } else { $what }); at = (Get-Date).AddSeconds(40) }
        Menu-Request 'open tour'
        Start-Sleep -Seconds 3
        switch ($what) {
            'problem' { Menu-Request 'press tour-problem'; Start-Sleep -Seconds 3; Menu-Request 'press tour-mark' }
            'report' { Menu-Request 'press tour-problem'; Start-Sleep -Seconds 3; Menu-Request 'press bug-send' }
            default { Menu-Request "press tour-$what" }
        }
        return
    }
    Write-Answer $stop $(if ($answers -contains $token) { $token } else { 'skip' })
}

# answer.json as the menu writes it (plugin/HeadsetTour: core/vr/HeadsetTour AnswerJson).
function Write-Answer($stop, [string]$answer) {
    $json = [ordered]@{ answer = $answer; at = [Math]::Floor([DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() / 1000.0); id = "$($stop.id)";
        report = $false; seq = [int64]$global:MevrTour.seq } | ConvertTo-Json -Compress
    Write-Atomic $answerFile $json
}

function Wait-Answer($stop, $x, [string]$game) {
    $t = $global:MevrTour
    $since = Get-Date
    $said = Get-Date
    $autoAt = $null
    while ($true) {
        $a = Read-Answer $stop
        if ($a) { $t.autoMenu = $null; return $a }
        if (-not (Game-Running $game)) {
            Say 'the game is gone (it closed, crashed or the run lock''s watchdog ended it): the tour ends'
            return [pscustomobject]@{ answer = 'end'; report = $false; gone = $true }
        }
        Step-Starts $x $stop
        if ($t.auto -and $x.settled -and -not $autoAt) { $autoAt = $x.settled.AddSeconds($AutoAfterSeconds) }
        if ($autoAt -and (Get-Date) -ge $autoAt) { $autoAt = [DateTime]::MaxValue; $t.autoMenu = $null; Auto-Answer $stop }
        if ($t.autoMenu -and (Get-Date) -ge $t.autoMenu.at) {
            Say "the menu gave no answer in 40 s (the check failed): '$($t.autoMenu.answer)' written for it"
            $t.menuFailures = [int]$t.menuFailures + 1
            Write-Answer $stop $t.autoMenu.answer
            $t.autoMenu = $null
        }
        if (((Get-Date) - $said).TotalSeconds -ge 60) {
            $said = Get-Date
            Say ('waiting for the answer to stop {0} ({1:0} min; {2})' -f $stop.index, ((Get-Date) - $since).TotalMinutes, $t.state)
        }
        Start-Sleep -Seconds 1
    }
}

# A Problem with a report: the report's folder in reports\inbox whose description carries the stop's tag (Send in the
# development mode), else the newest report written since (Save: a zip in reports). Then the menu closed.
function Wait-Report($stop, [datetime]$after) {
    $tag = "[tour:$($stop.id)]"
    $until = (Get-Date).AddSeconds($ReportWaitSeconds)
    $found = $null
    while (-not $found -and (Get-Date) -lt $until) {
        Start-Sleep -Seconds 1
        foreach ($d in @(Get-ChildItem -LiteralPath $inbox -Directory -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $after.AddSeconds(-5) })) {
            $json = Join-Path $d.FullName 'report.json'
            if (-not (Test-Path -LiteralPath $json)) { continue }
            try { $rep = [IO.File]::ReadAllText($json) | ConvertFrom-Json } catch { continue }
            if ("$($rep.description)".StartsWith($tag)) { $found = "reports\inbox\$($d.Name)"; break }
        }
        if (-not $found) {
            $zip = @(Get-ChildItem -LiteralPath (Join-Path $mevrDir 'reports') -File -Filter '*.zip' -ErrorAction SilentlyContinue |
                Where-Object { $_.LastWriteTime -ge $after.AddSeconds(-5) } | Sort-Object LastWriteTime | Select-Object -Last 1)
            if ($zip.Count -gt 0 -and ((Get-Date) - $zip[0].LastWriteTime).TotalSeconds -ge 3) { $found = "reports\$($zip[0].Name)" }
        }
    }
    Menu-Request 'close'
    if ($found) { Say "the report: $found" } else { Say "no report with $tag appeared in $ReportWaitSeconds s" }
    return $found
}

function Extend-Lock {
    try {
        $out = & (Join-Path $runner 'run-lock.ps1') -Extend -Holder $Holder 2>&1 | Out-String
        Say ('run lock: ' + (($out -split "`r?`n") | Where-Object { $_ -match '\S' } | Select-Object -First 1))
    } catch { Say "run lock: not extended ($($_.Exception.Message))" }
    # Near the hour's hard cap the tour ends after this stop (the watchdog would end the run there).
    try {
        $held = [IO.File]::ReadAllText($lockFile) | ConvertFrom-Json
        if ($held.holder -eq $Holder -and $held.hardDeadline -and ([datetime]$held.hardDeadline - (Get-Date)).TotalMinutes -lt 5) {
            Say 'the run lock''s hour is nearly up: the tour ends after this stop (-From resumes it)'
            $global:MevrTour.ended = $true
        }
    } catch { }
}

function Record-Verdict($stop, $x, $a, [string]$report, [datetime]$shown, [datetime]$asked) {
    $t = $global:MevrTour
    $v = [ordered]@{ stop = "$($stop.id)"; game = "$($stop.game)"; key = "$($stop.key)"; kind = "$($stop.kind)"; index = [int]$stop.index;
        seq = [int64]$t.seq; answer = "$($a.answer)"; state = "$($x.state)"; began = $x.began; message = "$($x.message)";
        report = $(if ($report) { $report } else { $null }); at = (Get-Date -Format 's');
        reachSeconds = [Math]::Round(($asked - $shown).TotalSeconds, 1); answerSeconds = [Math]::Round(((Get-Date) - $asked).TotalSeconds, 1);
        auto = [bool]$t.auto; gameGone = [bool]$a.gone }
    if ($x.detail) { $v.detail = "$($x.detail)" }
    [IO.File]::AppendAllText((Join-Path $t.runDir 'verdicts.jsonl'), ($v | ConvertTo-Json -Compress) + "`n", (New-Object Text.UTF8Encoding $false))
}

# One stop: shown, reached, answered (again: once more), recorded. Returns the last answer.
function Present-Stop($stop, [string]$game, [string[]]$mode) {
    $t = $global:MevrTour
    while ($true) {
        $t.seq = [int64]$t.seq + 1
        if (Test-Path -LiteralPath $answerFile) { Remove-Item -LiteralPath $answerFile -Force }
        Say ("===== stop {0} of {1}: {2} ({3}, {4})" -f $stop.index, $t.count, $stop.id, $stop.kind, $stop.source)
        Set-Stop $stop 'loading' ''
        $shown = Get-Date
        $x = if ($game -eq 'LE1') { Reach-Me1 $stop } else { Reach-Sequel $stop $game $mode }
        if ($x.state -ne 'starting') { Set-Stop $stop $x.state $x.message; Say "the stop is $($x.state)" }
        $asked = Get-Date
        Extend-Lock
        $a = Wait-Answer $stop $x $game
        Say ("answer: {0}{1}" -f $a.answer, $(if ($a.report) { ' (with a report)' } else { '' }))
        $report = $null
        if ($a.answer -eq 'problem' -and $a.report) { $report = Wait-Report $stop $asked }
        Record-Verdict $stop $x $a $report $shown $asked
        if ($a.answer -ne 'again') { Extend-Lock }
        if ($a.answer -ne 'again' -or $a.gone) { return $a }
    }
}

# The stops of one game, in one launch.
function Play-Stops([string]$game, [string[]]$mode) {
    $t = $global:MevrTour
    $script:PcClass = $null
    Say ('convo: ' + ((Console-Line 'mevr convo world on') -split "`r?`n" | Select-Object -First 1))
    try {
        foreach ($stop in @($t.stops | Where-Object { $_.game -eq $game -and [int]$_.index -ge $From })) {
            if ($t.ended) { break }
            $a = Present-Stop $stop $game $mode
            if ($a.answer -eq 'end') { $t.ended = $true; break }
        }
    } finally {
        if (Game-Running $game) {
            $back = if ($game -eq 'LE1') { 'mevr convo world off' } else { 'mevr convo world auto' }
            Console-Line $back | Out-Null
        }
    }
}

# ---- the ME1 segment, inside fake-headset-session.ps1 ------------------------------------------------------------------------
if ($Inner -eq 'LE1') {
    if (-not $global:MevrTour) { throw '-Inner is the tour''s own: run tools\headset-tour.ps1 -Tour <tour.json>' }
    Start-Heartbeat
    Play-Stops 'LE1' @()
    return
}

# ---- the tour ------------------------------------------------------------------------------------------------------------
if (-not $Tour) { throw '-Tour <tour.json> (python -I tools\headset-tour.py plan writes one)' }
$data = [IO.File]::ReadAllText((Resolve-Path -LiteralPath $Tour).Path) | ConvertFrom-Json
$wanted = @($Games -split ',' | ForEach-Object { $_.Trim().ToUpperInvariant() } | Where-Object { $_ })
foreach ($g in $wanted) { if (@('LE1', 'LE2', 'LE3') -notcontains $g) { throw "-Games: $g is not LE1, LE2 or LE3" } }
# One launch per game: the games in order, each game's stops in the plan's order (Windows PowerShell's Sort-Object isn't
# stable: the plan's position is part of the key).
$order = @{ LE1 = 0; LE2 = 1; LE3 = 2 }
$position = 0
$all = @($data.stops | Where-Object { $_ -and ($wanted.Count -eq 0 -or $wanted -contains $_.game) } |
    ForEach-Object { $position++; [pscustomobject]@{ key = $order["$($_.game)"] * 100000 + $position; stop = $_ } } |
    Sort-Object key | ForEach-Object { $_.stop })
if ($all.Count -eq 0) { throw 'the tour has no stop for these games' }
$n = 0
foreach ($s in $all) { $n++; $s | Add-Member -NotePropertyName index -NotePropertyValue $n -Force }
if ($From -gt $all.Count) { throw "-From ${From}: the tour has $($all.Count) stops" }
$gamesNow = @('LE1', 'LE2', 'LE3' | Where-Object { $g = $_; @($all | Where-Object { $_.game -eq $g -and [int]$_.index -ge $From }).Count -gt 0 })

if ($Plan) {
    foreach ($s in $all) {
        $r = $s.reach
        $how = if ($s.game -eq 'LE1') { "save $($r.career)_$($r.slot) (conversation-from-save -StartOnly)" } else {
            $save = if ($r.save) { "$($r.save)" } elseif ($r.fixture) { "fixture $($r.fixture.career) slot $($r.fixture.slot) from $($r.fixture.from)" } else { '(no save)' }
            "$save; route [$(@($r.route) -join '; ')]; before [$(@($r.before) -join '; ')]; face $($r.face); starts [$(@($r.starts) -join ' || ')]"
        }
        "{0,2}{1} {2} ({3}): {4}" -f $s.index, $(if ([int]$s.index -lt $From) { ' (done)' } else { '' }), $s.id, $s.kind, $how
        "     {0}" -f $s.check
    }
    return
}

# Before anything is touched: no game, the request files read, a build with the Tour section (or the test's own deploy).
if (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue) { throw 'a game or its launcher runs: close it first (tools\mevr-status.ps1 says whose)' }
$settings = Join-Path $mevrDir 'settings.ini'
$install = (Find-MELEInstall).Root
foreach ($g in $gamesNow) {
    $reads = $false
    if (Test-Path -LiteralPath $settings) {
        $section = ''
        foreach ($line in [IO.File]::ReadAllLines($settings)) {
            if ($line -match '^\s*\[([^\]]+)\]') { $section = $Matches[1].Trim() }
            elseif (($section -eq 'Debug' -or $section -eq "Debug.$g") -and $line -match '^\s*requests\s*=\s*1\s*$') { $reads = $true }
        }
    }
    $asi = Join-Path (Get-MELEBinDir $install $g) 'ASI'
    if (-not $reads -and -not (Test-Path -LiteralPath (Join-Path $asi "${g}MEVR.modpath"))) {
        throw "the $g build reads no request files: add [Debug.$g] requests = 1 to %LOCALAPPDATA%\MEVR\settings.ini first (the tour never writes the owner's settings)"
    }
    $rml = Join-Path $asi 'menu\main.rml'
    if (-not $Test -and -not ((Test-Path -LiteralPath $rml) -and ([IO.File]::ReadAllText($rml) -match 'nav-tour'))) {
        throw "the build $g has installed has no Tour section in its menu: install one first (tools\play-latest.ps1)"
    }
}

$runDir = Join-Path $tourDir (Get-Date -Format 'yyyyMMdd-HHmmss')
New-Item -ItemType Directory -Force $runDir | Out-Null
[IO.File]::WriteAllText((Join-Path $runDir 'tour.json'), ([pscustomobject]@{ source = (Resolve-Path -LiteralPath $Tour).Path; from = $From;
    test = [bool]$Test; stops = $all } | ConvertTo-Json -Depth 8), (New-Object Text.UTF8Encoding $false))
$global:MevrTour = @{ runDir = $runDir; stops = $all; count = $all.Count; seq = [int64]([DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) * 100;
    auto = @($AutoAnswer -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ }); autoIndex = 0; ended = $false; state = ''; message = '' }
if (-not $AutoAnswer) { $global:MevrTour.auto = $null }
New-Item -ItemType Directory -Force $tourDir | Out-Null
Say ("{0} stops from {1} ({2}){3}; the run in {4}" -f ($all.Count - $From + 1), $Tour, ($gamesNow -join ', '), $(if ($Test) { ', the fake headset (-Test)' } else { ', the real headset' }), $runDir)

$lockArgs = @{ Take = $true; Holder = $Holder }
if ($WaitLock) { $lockArgs.Wait = $true }
try {
    Start-Heartbeat
    foreach ($g in $gamesNow) {
        if ($global:MevrTour.ended) { break }
        if ($g -eq 'LE1') {
            # fake-headset-session.ps1 takes no lock: taken around it, its put-back named for the watchdog.
            $sessions = Join-Path $mevrDir 'sessions'
            $restore = "& '$(Quote (Join-Path $tools 'fake-headset-session.ps1'))' -Restore (Get-ChildItem -LiteralPath '$(Quote $sessions)' -Directory | " +
                "Where-Object { `$_.Name -match '^\d{4}-\d\d-\d\d_\d\d-\d\d-\d\d-tour$' } | Sort-Object Name | Select-Object -Last 1).FullName; " +
                "& '$(Quote (Join-Path $runner 'run-lock.ps1'))' -Release -Holder '$Holder'"
            try { & (Join-Path $runner 'run-lock.ps1') @lockArgs -Note 'LE1: the headset tour' -Restore $restore 2>&1 | ForEach-Object { Say "run lock: $_" } }
            catch { throw "the run lock isn't ours: $($_.Exception.Message)" }
            # Not $inner: PowerShell's names ignore case, so that is -Inner, whose ValidateSet refuses this text (2026-12-03).
            $innerCommand = "& '$(Quote $PSCommandPath)' -Inner LE1 -Holder '$Holder' -From $From -PressASeconds $PressASeconds -AutoAfterSeconds $AutoAfterSeconds " +
                "-BeginWaitSeconds $BeginWaitSeconds -ReportWaitSeconds $ReportWaitSeconds"
            $session = @{ Tag = 'tour'; Command = $innerCommand }
            if (-not $Test) { $session.RealHeadset = $true }
            & (Join-Path $tools 'fake-headset-session.ps1') @session 2>&1 | ForEach-Object { Write-Host "  $_" }
            Set-Location $repo
        } else {
            $mode = @('-Holder', $Holder, '-Game', $g)
            $prep = @('-Tag', 'tour')
            if ($Test) {
                if ($g -eq 'LE3') { $mode += '-RendererPreview' }
                $prep += @('-BuildDir', (Join-Path $repo 'build-trilogy'))
            } else { $mode += '-RealHeadset' }
            $opened = $false
            try {
                & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'prep.ps1') @mode @prep 2>&1 | Select-Object -Last 3 | ForEach-Object { Say "prep: $_" }
                if ($LASTEXITCODE -ne 0) { throw "prep $g failed (the run lock busy? tools\mevr-status.ps1)" }
                $opened = $true
                & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'launch.ps1') @mode 2>&1 | Select-Object -Last 3 | ForEach-Object { Say "launch: $_" }
                if ($LASTEXITCODE -ne 0) { throw "launch $g failed" }
                Play-Stops $g $mode
            } finally {
                if ($opened) {
                    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'finish.ps1') @mode 2>&1 | Select-Object -Last 4 | ForEach-Object { Say "finish: $_" }
                }
            }
        }
    }
} catch {
    Say "stopped: $($_.Exception.Message)"
    $tourStopped = $true
} finally {
    Stop-Heartbeat
    if (Test-Path -LiteralPath $answerFile) { Remove-Item -LiteralPath $answerFile -Force -ErrorAction SilentlyContinue }
    try {
        $held = if (Test-Path -LiteralPath $lockFile) { [IO.File]::ReadAllText($lockFile) | ConvertFrom-Json } else { $null }
        if ($held -and $held.holder -eq $Holder) {
            if (Get-Process MassEffect1, MassEffect2, MassEffect3 -ErrorAction SilentlyContinue) { Say 'a game still runs: the run lock is kept (its watchdog restores at the deadline)' }
            else { & (Join-Path $runner 'run-lock.ps1') -Release -Holder $Holder 2>&1 | ForEach-Object { Say "run lock: $_" } }
        }
    } catch { Say "run lock: $($_.Exception.Message)" }
    Say 'the summary:'
    & python -I (Join-Path $tools 'headset-tour.py') summary $runDir 2>&1 | ForEach-Object { Write-Host "  $_" }
    $global:MevrTour = $null
}
if ($tourStopped) { exit 1 }   # a tour that stopped on an error says so to its caller (it said 0 until 2026-12-03)

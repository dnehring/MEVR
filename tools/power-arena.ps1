# SPDX-License-Identifier: MIT
# A powers QA arena in one command (research/55 "Spawning enemies for a powers arena", 2026-11-07): backs up the saves and
# settings, starts the game, lands at UNC20, gets Shepard out of the Mako, turns on god mode, gives the powers we know the
# cheats for, wakes the level's mercenary squad and spawns a ring of hostile soldiers around Shepard that fight. Put the headset on once it
# says READY.
#
#   tools/power-arena.ps1                    the whole run (the game must be closed; SteamVR with the headset should be up)
#   tools/power-arena.ps1 -Count 25          more soldiers (at most 40 a call)
#   tools/power-arena.ps1 -Here              the game already running at UNC20 (a save loaded there): out of the Mako, god
#                                            mode, powers, the squad awake, soldiers; no backup, no launch
#   tools/power-arena.ps1 -Refill            the game already in the arena: more soldiers, nothing else
#   tools/power-arena.ps1 -Waves             waves instead of one ring (the owner, 2026-11-25: "I kill 10, then wave 2 starts
#                                            with 12"): wave 1 has -WaveSize soldiers, each later one -WaveGrow more; the next
#                                            comes once as many hostiles as the last wave had are down (or none is left), a
#                                            -WaveGapS breather after; -WaveEveryS > 0 also sends one after that long; never more
#                                            than -MaxAlive alive. Runs until the game closes (or -WaveCount waves; Ctrl+C stops
#                                            it). With -Here or -Refill in a running arena too. Counts the living by `mevr
#                                            context` (VR on foot).
#   tools/power-arena.ps1 -Refill -Waves -NoCooldown   waves, and every power's cooldown zeroed each second
#   tools/power-arena.ps1 -Refill -Waves -Continue -WaveSize 12   a restarted loop: the hostiles alive are this wave, the
#                                            next one -WaveGrow larger than -WaveSize
#   tools/power-arena.ps1 -Restore           after closing the game: the saves and settings put back from the last backup
#
# The powers given: the six biotics (Throw, Lift, Warp, Singularity, Barrier, Stasis) and Overload, as bonus talents.
#
# Opening UNC20 and the Mako's landing autosave into the career: always -Restore after the session (the backup is in
# %LOCALAPPDATA%\MEVR\arena-backup\<stamp>, its path in latest.txt). The players' build needs [Debug] requests = 1 for the
# console: the run sets it and -Restore puts the file back. Needs a build with `mevr spawnpawn` (main 34c8209 or later).
param(
    [int]$Count = 15,
    [double]$DistanceM = 20,
    [double]$SpreadM = 2.5,
    [string]$Type = 'BIOA_UNC_C.Mercenary.MIN_MercenaryHumanMaleRocketSoldier',
    [switch]$Refill,
    [switch]$Here,
    [switch]$Restore,
    [switch]$NoPowers,
    [switch]$Row,             # a row ahead instead of a ring all around (Shepard leaves the Mako facing it)
    [switch]$Waves,
    [int]$WaveSize = 10,      # the first wave; each later one -WaveGrow more
    [int]$WaveGrow = 2,
    [double]$WaveEveryS = 0,  # > 0: also a wave this long after the last, however many are down
    [double]$WaveGapS = 3,    # the breather between a wave's last kill and the next
    [int]$MaxAlive = 40,      # a wave is cut so the living never pass this
    [int]$WaveCount = 0,      # 0: until the game closes
    [switch]$NoCooldown,      # with -Waves: every power's cooldown zeroed each second (`set BioPower m_fCooldownRemaining 0`)
    [switch]$Continue,        # with -Waves in a running fight: the hostiles alive are wave 1 (its size -WaveSize for the count)
    [double]$WaveDistanceM = 12, # -Waves: each wave this far out (20 m hung part of a ring over UNC20's drop: they fell)
    [switch]$AllDistances     # -Waves: count hostiles beyond 30 m too (by default only the near and mid bands count)
)
$ErrorActionPreference = 'Stop'

function Enable-DebugRequests([string]$Text) {
    # Like core/Ini: case-insensitive names, whitespace-tolerant headers, first section and first key win.
    $headers = [regex]::Matches($Text, '(?m)^[ \t]*\[([^\]\r\n]+)\][^\r\n]*(?:\r?\n|\z)')
    for ($i = 0; $i -lt $headers.Count; ++$i) {
        $header = $headers[$i]
        if ($header.Groups[1].Value.Trim() -ine 'Debug') { continue }
        $start = $header.Index + $header.Length
        $end = if ($i + 1 -lt $headers.Count) { $headers[$i + 1].Index } else { $Text.Length }
        $body = $Text.Substring($start, $end - $start)
        $key = [regex]::Match($body, '(?im)^[ \t]*requests[ \t]*=[^\r\n]*')
        if ($key.Success) {
            $body = $body.Substring(0, $key.Index) + 'requests = 1' + $body.Substring($key.Index + $key.Length)
        } else {
            $prefix = if ($header.Value.EndsWith("`n")) { '' } else { "`r`n" }
            $body = $prefix + "requests = 1`r`n" + $body
        }
        return $Text.Substring(0, $start) + $body + $Text.Substring($end)
    }
    return $Text.TrimEnd() + "`r`n`r`n[Debug]`r`nrequests = 1`r`n"
}

$game = $null
foreach ($root in @("${env:ProgramFiles(x86)}\Steam\steamapps\common\Mass Effect Legendary Edition", "$env:ProgramFiles\EA Games\Mass Effect Legendary Edition")) {
    if (Test-Path "$root\Game\ME1\Binaries\Win64\MassEffect1.exe") { $game = "$root\Game\ME1"; break }
}
if (-not $game) { throw 'Mass Effect Legendary Edition not found (Steam or EA app default folder)' }
$asi = "$game\Binaries\Win64\ASI"
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'BioWare\Mass Effect Legendary Edition\Save'
$backupRoot = "$env:LOCALAPPDATA\MEVR\arena-backup"
$settings = @("$asi\LE1MEVR.ini", "$asi\MELEVR.ini", "$game\BioGame\Config\GamerSettings.ini", "$game\BioGame\Config\BIOEngine.ini")

function Invoke-Console([string[]]$lines) {
    $out = & "$PSScriptRoot\console.ps1" @lines 2>$null
    return ($out -join "`n")
}
function Get-Mode {
    $state = Invoke-Console @('mevr vehicle')
    if ($state -match 'map (\S+), game mode (-?\d+),') { return @{ map = $Matches[1]; mode = [int]$Matches[2] } }
    return $null
}
function Wait-Mode([int]$mode, [int]$seconds) {
    $deadline = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $deadline) {
        $m = Get-Mode
        if ($m -and $m.mode -eq $mode) { return $m }
        Start-Sleep -Seconds 2
    }
    return $null
}
function Spawn-Row([int]$n = $Count, [double]$at = $DistanceM) {
    $layout = if ($Row) { 'hostile' } else { 'hostile,ring' }
    $out = Invoke-Console @("mevr spawnpawn $Type $n $at $SpreadM $layout")
    $made = ([regex]::Matches($out, 'hostile, ChangeSquads\(\w+\) true')).Count
    Write-Host ("spawned $made of $n hostile soldiers $at m " + $(if ($Row) { 'ahead' } else { 'around you' }))
    if ($made -eq 0) { Write-Warning $out }
    return $made
}
function Get-Alive([string]$out = (Invoke-Console @('mevr context'))) {
    # The living hostiles: the squad context's groups (`E<id> <type> x<n> | ...`), read every 0.25 s on foot in VR; -1 when
    # the console doesn't answer.
    if ($out -notmatch '(?m)^NOW ') { return -1 }
    $n = 0
    # Only groups within 30 m (the context's near and mid bands): soldiers that fell off a ledge or the level's own on a
    # far rise can't be reached, and held a wave up for good (2026-11-25).
    foreach ($g in [regex]::Matches($out, '(?m)^E\d+ .*? x(\d+) \| \S+ (\S+) ')) {
        if (-not $AllDistances -and $g.Groups[2].Value -eq 'far') { continue }
        $n += [int]$g.Groups[1].Value
    }
    return $n
}
function Run-Waves {
    $wave = 0
    $made = 0               # the last wave's soldiers
    $peak = 0               # the most alive counted since it came (the context counts a spawn a moment late)
    $down = 0               # hostiles down since it came: the peak less the living
    $cleared = $null        # when the last wave was cleared (its count down), for the breather
    $before = 0             # the living as it came
    $visible = $true        # its soldiers counted (the context is a few seconds late with new ones)
    $last = [datetime]::MinValue
    $first = $null          # the first wave's time
    $everCounted = $false   # a hostile counted since: else the context can't see them (VR off, the module off)
    Write-Host ("waves: {0} first, each {1} more; the next once as many as the last wave had are down (or none is left), {2:N0} s after; at most {3} alive; Ctrl+C stops" -f $WaveSize, $WaveGrow, $WaveGapS, $MaxAlive)
    if ($NoCooldown) { Write-Host 'waves: no cooldowns (every power ready again within a second)' }
    while (Get-Process MassEffect1 -ErrorAction SilentlyContinue) {
        Start-Sleep -Seconds $(if ($NoCooldown) { 1 } else { 2 })
        # One console call a poll (console.ps1 has no lock: two callers at once would race on the request file).
        $lines = @('mevr vehicle', 'mevr context')
        if ($NoCooldown) { $lines += 'set BioPower m_fCooldownRemaining 0' }
        $out = Invoke-Console $lines
        $m = if ($out -match 'map (\S+), game mode (-?\d+),') { @{ map = $Matches[1]; mode = [int]$Matches[2] } } else { $null }
        if (-not $m -or $m.mode -ne 0) { continue }   # a menu, a conversation, the Mako, a load: no wave
        $alive = Get-Alive $out
        if ($alive -lt 0) { continue }
        if ($alive -gt 0) { $everCounted = $true }
        elseif (-not $everCounted -and $first -and ((Get-Date) - $first).TotalSeconds -gt 20) {
            Write-Warning "waves: the squad context counted no hostile in the 20 s after the first wave (is VR on? [SquadContext] enabled?): stopping"
            return
        }
        if ($wave -eq 0 -and $Continue) {
            # The hostiles already alive are the current wave (a restarted loop in a running fight).
            $wave = 1; $made = $alive; $before = 0; $peak = $alive; $visible = $true; $down = 0; $last = Get-Date; $first = $last
            Write-Host ("waves: the {0} alive are wave 1; the next ({1}) once they're down" -f $alive, ($WaveSize + $WaveGrow))
            continue
        }
        if ($wave -gt 0) {
            if (-not $visible) {
                # The squad context counts a new wave's soldiers 3-6 s late (seen 2026-11-25): no downs until they show.
                if ($alive -gt $before -or ((Get-Date) - $last).TotalSeconds -ge 15) { $visible = $true } else { continue }
            }
            $peak = [Math]::Max($peak, $alive)
            $nowDown = [Math]::Max(0, $peak - $alive)
            if ($nowDown -ne $down) {
                $down = $nowDown
                Write-Host ("wave {0}: {1} of {2} down ({3} alive)" -f $wave, [Math]::Min($down, $made), $made, $alive)
            }
            $done = $down -ge $made -or $alive -eq 0
            $timed = $WaveEveryS -gt 0 -and ((Get-Date) - $last).TotalSeconds -ge $WaveEveryS
            if (-not $done -and -not $timed) { $cleared = $null; continue }
            if ($done -and -not $cleared) { $cleared = Get-Date; Write-Host ("wave {0} cleared" -f $wave) }
            if (-not $timed -and ((Get-Date) - $cleared).TotalSeconds -lt $WaveGapS) { continue }
        }
        $size = [Math]::Min($WaveSize + $wave * $WaveGrow, [Math]::Min(40, $MaxAlive - $alive))
        if ($size -le 0) { continue }
        ++$wave
        Write-Host ("wave {0} ({1:HH:mm:ss}, {2} alive): " -f $wave, (Get-Date), $alive) -NoNewline
        $made = Spawn-Row $size $WaveDistanceM
        if ($made -le 0) { $made = $size }   # the console's answer unread: count the wave as asked
        $before = $alive    # the living before it came: its soldiers show once the count passes this
        $peak = $alive
        $visible = $false
        $down = 0
        $cleared = $null
        $last = Get-Date
        if (-not $first) { $first = $last }
        if ($WaveCount -gt 0 -and $wave -ge $WaveCount) { Write-Host "waves: $wave sent, done"; return }
    }
    Write-Host 'waves: the game closed'
}

if ($Restore) {
    if (Get-Process MassEffect1 -ErrorAction SilentlyContinue) { throw 'Close the game first: its files are in use and it would write over the restore' }
    $latest = Get-Content "$backupRoot\latest.txt" -ErrorAction Stop
    if (-not (Test-Path "$latest\Save")) { throw "no backup at $latest" }
    # The saves exactly as they were: files the run made are removed, changed ones copied back.
    $before = Get-ChildItem "$latest\Save" -Recurse -File | ForEach-Object { $_.FullName.Substring("$latest\Save".Length) }
    Get-ChildItem $saves -Recurse -File | Where-Object { $before -notcontains $_.FullName.Substring($saves.Length) } | Remove-Item -Force
    Copy-Item "$latest\Save\*" $saves -Recurse -Force
    foreach ($f in $settings) { $b = Join-Path $latest (Split-Path $f -Leaf); if (Test-Path $b) { Copy-Item $b $f -Force } }
    $diff = Compare-Object (Get-ChildItem "$latest\Save" -Recurse -File | ForEach-Object { (Get-FileHash $_.FullName).Hash }) (Get-ChildItem $saves -Recurse -File | ForEach-Object { (Get-FileHash $_.FullName).Hash })
    Write-Host ("restored from $latest; saves " + $(if ($diff) { "DIFFER in $(($diff | Measure-Object).Count) file(s)" } else { 'identical to the backup' }))
    exit 0
}

if ($Refill) {
    if ($Waves) { Run-Waves; exit 0 }   # the loop waits out a menu, the Mako or a conversation itself
    $m = Get-Mode
    if (-not $m -or $m.mode -ne 0) { throw "not on foot in the game (mevr vehicle: $($m.map) mode $($m.mode))" }
    $null = Spawn-Row
    exit 0
}

$started = Get-Date
if (-not $Here) {
if (Get-Process MassEffect1 -ErrorAction SilentlyContinue) { throw 'Close the game first (or -Here / -Refill in a running game)' }

# 1. The backup, outside the game and save trees.
$stamp = Get-Date -Format 'yyyy-MM-dd_HH-mm-ss'
$backup = "$backupRoot\$stamp"
New-Item -ItemType Directory -Force $backup | Out-Null
Copy-Item $saves "$backup\Save" -Recurse
foreach ($f in $settings) { if (Test-Path $f) { Copy-Item $f $backup } }
Set-Content "$backupRoot\latest.txt" $backup
Write-Host "backed up the saves and settings to $backup"

# 2. The console for the players' build ([Debug] requests = 1; -Restore puts the file back).
$ini = "$asi\LE1MEVR.ini"
$text = [IO.File]::ReadAllText($ini)
$updated = Enable-DebugRequests $text
if ($updated -cne $text) { [IO.File]::WriteAllText($ini, $updated) }

# 3. The game, the landing, on foot.
& "$PSScriptRoot\launch-game.ps1" -Steam | Select-Object -Last 1 | Write-Host
if (-not (Get-Mode)) { throw 'the game did not answer its console after the launch' }
& "$PSScriptRoot\mako-start.ps1" *> $null
}
$m = Get-Mode
if (-not $m) { throw 'the game does not answer its console (is it running, with [Debug] requests = 1 in ASI\LE1MEVR.ini?)' }
if ($m -and $m.mode -eq 1) {
    Invoke-Console @('mevr vehicle exit') | Out-Null
    $m = Wait-Mode 0 30
}
if (-not $m -or $m.map -ne 'BIOA_UNC20' -or $m.mode -ne 0) { throw "not on foot at UNC20 (mevr vehicle: $($m.map) mode $($m.mode))" }

# 4. God mode, the powers, the level's mercenaries awake, a row of ours.
Invoke-Console @('god') | Out-Null
if (-not $NoPowers) {
    # Bonus talents: GiveBonusTalent then ScaleTalentByIncrement (research/55; the ids as tools/qa-combos/specs/le1-biotics-audit.json:
    # Throw 49, Lift 50, Warp 56, Singularity 57, Barrier 63, Stasis 64; Overload 84).
    $grant = @()
    foreach ($id in 49, 50, 56, 57, 63, 64, 84) { $grant += "GiveBonusTalent $id"; $grant += "ScaleTalentByIncrement $id 1" }
    Invoke-Console $grant | Out-Null
    Write-Host 'powers given: Throw, Lift, Warp, Singularity, Barrier, Stasis, Overload (plus the class own)'
}
$list = Invoke-Console @('mevr instances BioSeqAct_ModifyPropertyPawn 00_DSG.TheWorld.PersistentLevel.Main_Sequence.BioSeq')
if ($list -match '\[(\d+)\][^\n]*ModifyPropertyPawn_1\b') {
    Invoke-Console @("mevr instances BioSeqAct_ModifyPropertyPawn 00_DSG.TheWorld.PersistentLevel.Main_Sequence.BioSeq", "mevr activate $($Matches[1]) 0") | Out-Null
    Write-Host "woke the level's mercenary squad"
} else {
    Write-Warning "UNC20's wake action wasn't found: the spawned soldiers may stand idle"
}
if ($Waves) {
    Write-Host ("READY in {0:N0} s: put the headset on; the first wave comes now. After closing the game: tools/power-arena.ps1 -Restore" -f ((Get-Date) - $started).TotalSeconds)
    Run-Waves
    exit 0
}
$null = Spawn-Row
Write-Host ("READY in {0:N0} s: put the headset on. More: tools/power-arena.ps1 -Refill. After closing the game: tools/power-arena.ps1 -Restore" -f ((Get-Date) - $started).TotalSeconds)

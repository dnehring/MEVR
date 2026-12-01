# SPDX-License-Identifier: MIT
# Biotics by gesture on ME2 and ME3 under a replayed left hand (research/88 section 10; ME1's run is tools/biotics-check-le1.ps1).
# With a stretch open (prep.ps1, launch.ps1, load.ps1, the class's powers in: tools/qa-combos/run.ps1 with a spec whose equip is
# "Biotics"), each gesture is replayed alone (tools/make-biotics-recording.py --only <gesture>), the sequels' shared cooldown
# waited out between them, and the mod's per-gesture counts (`mevr powerwheel biotics`: cast N, refused M) and its
# `power wheel: biotics:` lines say what happened:
#   - a gesture with a power assigned casts it (a targeted power at the hostile the recording faces);
#   - a gesture with nothing assigned is refused by name ("no power of the player's is assigned to it");
#   - the lift without the trigger casts nothing.
# Targets: -Drone (ME2's Save 4: the level's drone factory makes an assault drone, brought 10 m ahead as each targeted
# gesture's replay starts, as powers.ps1 -Drone); otherwise the recording is turned toward the nearest non-squad pawn the
# lock's scan lists. ME3 has none after a load (research/88-qa-combinations section 6: the fight's enemies come from the map's
# start, and `open BioP_SPDish` puts the career's class back), so there a targeted gesture ends in "needs a locked enemy".
# Results in the stretch's session folder, biotics-<time>\ (recordings, console.txt, lines.txt, verdicts.txt).
#
# -Tile Tech: the Tech tile instead (research/88 section 15; a spec with the class's tech powers, e.g. le2-engineer-tech), its
# assignment from `mevr powerwheel tech`, results in tech-<time>\.
#
#   tools\le2-halcyon-run\biotics.ps1 -Holder <you> [-Game LE3] [-Tile Biotics|Tech] [-Drone] [-RestS 9] [-Only lift,push,...]
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [ValidateSet('Biotics', 'Tech')][string]$Tile = 'Biotics',
    [switch]$Drone,
    # ME3: a Cerberus trooper spawned 10 m ahead from the level's archetype (`mevr spawnarch`, research/86 section 10.10) as each
    # targeted gesture's replay starts: ME3's loaded saves have no live encounter (the Firebase Dagger quicksave carries the template).
    [switch]$Trooper,
    [string]$TrooperTemplate = 'SFXGame.SFXPawn Archetypes.Cerberus.AssaultTrooper',
    [double]$RestS = 9,
    [string[]]$Only = @('lift', 'push', 'pull', 'slam', 'shield', 'fistpush', 'fistlift', 'fistpull', 'fistslam', 'lift-no-trigger')
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$name = if ($Game -eq 'LE3') { 'ME3' } else { 'ME2' }
$current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
if (-not (Test-Path -LiteralPath $current)) { throw "no $name stretch is open: prep.ps1, launch.ps1, load.ps1 first" }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open $name stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process ("MassEffect" + $Game.Substring(2)) -ErrorAction SilentlyContinue)) { throw "$name is not running" }
$kind = $Tile.ToLowerInvariant()  # biotics | tech: the console verb and the logs' word
$tileLabel = if ($Tile -eq 'Tech') { '__MEVR_TECH__' } else { '__MEVR_BIOTICS__' }
$out = Join-Path $open.session ($kind + '-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$log = Join-Path (Get-MELEBinDir (Find-MELEInstall).Root $Game) ("Logs\{0}MEVR.log" -f $Game)
if ($Only.Count -eq 1 -and $Only[0] -match ',') { $Only = $Only[0] -split ',' }

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value "> $command`n$joined`n"
    return $joined
}
function Tool([string]$tool, [string[]]$arguments) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W "tools\$tool") @arguments
}
function Status {
    $line = (Ask 'mevr powerwheel status') -split "`n" | Where-Object { $_ -match '^\s*\{' } | Select-Object -First 1
    if (-not $line) { throw 'no power wheel status (is the mod up?)' }
    return $line | ConvertFrom-Json
}
function ReadLog {
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return ($reader.ReadToEnd() -split "`r?`n") } finally { $reader.Close() }
}
# The assignment's first line ("lift Singularity (Singularity), push Throw (ThrowProjectile), slam nothing, ...") and each
# gesture's "cast N, refused M".
function Biotics {
    $text = Ask "mevr powerwheel $kind"
    $assigned = @{}
    $counts = @{}
    $first = ($text -split "`n" | Where-Object { $_ -match "$kind by gesture" } | Select-Object -First 1)
    foreach ($g in 'fistlift', 'fistpush', 'fistpull', 'fistslam', 'lift', 'push', 'pull', 'shield', 'slam') {
        $m = [regex]::Match($first, "(?:; |, )$g (nothing|[^,(]+) ?\(?")
        $assigned[$g] = if ($m.Success -and $m.Groups[1].Value.Trim() -ne 'nothing') { $m.Groups[1].Value.Trim() } else { '' }
        $c = [regex]::Match($text, "\n\s+${g}: .*cast (\d+), refused (\d+)")
        $counts[$g] = if ($c.Success) { @([int]$c.Groups[1].Value, [int]$c.Groups[2].Value) } else { @(0, 0) }
    }
    return [pscustomobject]@{ text = $text; assigned = $assigned; counts = $counts }
}
# A short replay of the hand held out (the scan runs only with a tracked hand), the lock's scan read while it runs.
function Scan([string]$tag) {
    $recording = Join-Path $out ($tag + '.mevrrec')
    & python (Join-Path $W 'tools\make-biotics-recording.py') $recording --only push --lead 3 | Out-Null
    Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
    Start-Sleep -Seconds 2
    $text = Ask 'mevr powerwheel lock'
    Tool 'replay.ps1' @('-Stop') | Out-Null
    Start-Sleep -Milliseconds 800
    return $text
}
# The nearest pawn the scan lists beyond 3 m that isn't a squadmate, and the --yaw that faces it (positive to the left).
function Nearest([string]$scan) {
    $squadText = Ask 'mevr place status'
    $squadLine = $squadText -split "`n" | Where-Object { $_ -match '^\s*\{' } | Select-Object -First 1
    $squad = if ($squadLine) { @(($squadLine | ConvertFrom-Json).squad | ForEach-Object { $_.name }) } else { @() }
    $eyes = [regex]::Match($scan, 'the eyes at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) looking along \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)')
    $best = $null
    foreach ($m in [regex]::Matches($scan, '\n\s+(\S+) at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\): ([\d.]+) m')) {
        $who = $m.Groups[1].Value
        if ([double]$m.Groups[5].Value -lt 3) { continue }
        if (@($squad | Where-Object { $_ -and $who -match [regex]::Escape($_) }).Count -gt 0) { continue }
        if ($best -eq $null -or [double]$m.Groups[5].Value -lt [double]$best.Groups[5].Value) { $best = $m }
    }
    if (-not $eyes.Success -or -not $best) { return $null }
    $look = [Math]::Atan2([double]$eyes.Groups[5].Value, [double]$eyes.Groups[4].Value)
    $to = [Math]::Atan2([double]$best.Groups[3].Value - [double]$eyes.Groups[2].Value, [double]$best.Groups[2].Value - [double]$eyes.Groups[1].Value)
    $d = ($to - $look) * 180 / [Math]::PI
    while ($d -gt 180) { $d -= 360 }
    while ($d -le -180) { $d += 360 }
    return [pscustomobject]@{ name = $best.Groups[1].Value; m = [double]$best.Groups[5].Value; yaw = -$d }
}
# ME2's Save 4: one of the level's drone factories makes an assault drone at its spawn point; returns the `mevr setloc` line
# that brings it 10 m ahead of the eyes (sent once the replay has started: the squad shoots it down within seconds).
function MakeDrone {
    $scan = Scan 'drone-look'
    $eyes = [regex]::Match($scan, 'the eyes at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) looking along \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)')
    if (-not $eyes.Success) { throw 'no view for the drone''s place (the lock scan saw no eyes)' }
    $ex, $ey, $ez = [double]$eyes.Groups[1].Value, [double]$eyes.Groups[2].Value, [double]$eyes.Groups[3].Value
    $fx, $fy = [double]$eyes.Groups[4].Value, [double]$eyes.Groups[5].Value
    $n = [Math]::Sqrt($fx * $fx + $fy * $fy)
    $factories = [regex]::Matches((Ask 'mevr instances SFXGame.SFXSeqAct_AIFactory Drone_Combat_A'), '\n\[(\d+)\] ') | ForEach-Object { $_.Groups[1].Value }
    if (@($factories).Count -eq 0) { throw 'no drone factory in this level' }
    foreach ($factory in $factories) {
        $null = Ask 'mevr instances SFXGame.SFXSeqAct_AIFactory Drone_Combat_A'
        $null = Ask "mevr activate $factory 0"
        Start-Sleep -Seconds 3
        $drones = Ask 'mevr instances SFXGame.SFXPawn_AssaultDrone'
        $far = $null
        foreach ($m in [regex]::Matches($drones, '\n\[(\d+)\] \S+ \S+ at (-?\d+) (-?\d+) (-?\d+)')) {
            $d = [Math]::Sqrt([Math]::Pow([double]$m.Groups[2].Value - $ex, 2) + [Math]::Pow([double]$m.Groups[3].Value - $ey, 2))
            if ($d -gt 3000 -and ($far -eq $null -or $d -gt $far.d)) { $far = [pscustomobject]@{ n = $m.Groups[1].Value; d = $d } }
        }
        if ($far) { return ('mevr setloc {0} {1:F0} {2:F0} {3:F0}' -f $far.n, ($ex + 1000 * $fx / $n), ($ey + 1000 * $fy / $n), ($ez + 40)) }
    }
    throw 'no drone factory made a drone (they ran out: load the save again)'
}
# ME3: the `mevr spawnarch` line that makes a trooper 10 m ahead of the eyes, facing them (sent once the replay has started).
function MakeTrooper {
    $scan = Scan 'trooper-look'
    $eyes = [regex]::Match($scan, 'the eyes at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) looking along \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)')
    if (-not $eyes.Success) { throw 'no view for the trooper''s place (the lock scan saw no eyes)' }
    $ex, $ey, $ez = [double]$eyes.Groups[1].Value, [double]$eyes.Groups[2].Value, [double]$eyes.Groups[3].Value
    $fx, $fy = [double]$eyes.Groups[4].Value, [double]$eyes.Groups[5].Value
    $n = [Math]::Sqrt($fx * $fx + $fy * $fy)
    $templates = @([regex]::Matches((Ask "mevr instances $TrooperTemplate"), '\n\[(\d+)\] \S+ (\S+)') |
        Where-Object { $_.Groups[2].Value -notmatch '\.TheWorld\.' })
    if ($templates.Count -eq 0) { throw "no trooper archetype in memory ($TrooperTemplate)" }
    $yaw = [Math]::Atan2(-$fy, -$fx) * 180 / [Math]::PI
    return ('mevr spawnarch {0} {1:F0} {2:F0} {3:F0} {4:F0}' -f $templates[0].Groups[1].Value, ($ex + 1000 * $fx / $n),
        ($ey + 1000 * $fy / $n), ($ez - 80), $yaw)
}
$verdicts = New-Object System.Collections.Generic.List[string]
function Verdict([string]$what, [bool]$ok, [string]$detail) {
    $line = '{0} {1}: {2}' -f ($(if ($ok) { 'PASS' } else { 'FAIL' }), $what, $detail)
    $verdicts.Add($line)
    Write-Output $line
}

$from = (ReadLog).Count
Ask 'mevr state' | Write-Output
$status = Status
if ($status.equipped -ne $tileLabel) {
    # Equip the tile through the wheel's console (its roster is read while it is open).
    $null = Ask 'mevr powerwheel open'
    Start-Sleep -Milliseconds 1200
    $roster = @((Status).roster)
    $index = [array]::IndexOf($roster, $Tile)
    if ($index -lt 0) { $null = Ask 'mevr powerwheel close'; throw "no $Tile tile on the wheel ($($roster -join ', ')): no such power, or [PowerWheel] $kind = 0" }
    $null = Ask "mevr powerwheel pick $index"
    Start-Sleep -Milliseconds 600
    $null = Ask 'mevr powerwheel equip'
    Start-Sleep -Milliseconds 1500
    if ((Status).equipped -ne $tileLabel) { throw "$Tile did not equip" }
}
$state = Biotics
$state.text | Set-Content -LiteralPath (Join-Path $out 'assignment.txt') -Encoding utf8
Write-Output (($state.text -split "`n")[0])

foreach ($g in $Only) {
    $key = if ($g -eq 'lift-no-trigger') { 'lift' } else { $g }
    $power = $state.assigned[$key]
    $targeted = $power -and $g -ne 'shield' -and $g -ne 'lift-no-trigger'
    $bring = $null
    $yaw = 0.0
    if ($targeted -and $Drone) {
        $bring = MakeDrone
    } elseif ($targeted -and $Trooper) {
        $bring = MakeTrooper
    } elseif ($targeted) {
        $target = Nearest (Scan "$g-scan")
        if ($target) { $yaw = $target.yaw; Write-Output "$g`: facing $($target.name), $($target.m) m (--yaw $([Math]::Round($yaw, 1)))" }
        else { Write-Output "$g`: no hostile in the scan: facing ahead" }
    }
    $before = Biotics
    $mark = (ReadLog).Count
    $recording = Join-Path $out "$g.mevrrec"
    & python (Join-Path $W 'tools\make-biotics-recording.py') $recording --only $g --lead 1.5 --yaw "$yaw" | Out-Null
    if ($LASTEXITCODE) { throw "the $g recording failed" }
    $started = Get-Date
    Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
    if ($bring) { $null = Ask $bring }
    Start-Sleep -Milliseconds 9200
    Tool 'replay.ps1' @('-Stop') | Out-Null
    $after = Biotics
    $lines = @((ReadLog) | Select-Object -Skip $mark | Where-Object { $_ -match 'power wheel: (biotics|tech|cast refused)' -and $_ -notmatch 'is the focus|by gesture (equipped|not equipped):' })
    $said = ($lines | ForEach-Object { ($_ -replace '^\[[^\]]*\] \[\w+\] ', '') }) -join ' | '
    $cast = $after.counts[$key][0] - $before.counts[$key][0]
    $refused = $after.counts[$key][1] - $before.counts[$key][1]
    if ($g -eq 'lift-no-trigger') {
        Verdict 'lift without the trigger: nothing cast' ($cast -eq 0 -and $said -match 'without the left trigger') $said
    } elseif (-not $power) {
        Verdict "$g (nothing assigned): refused by name" ($cast -eq 0 -and $said -match 'no power of the player''s is assigned') $said
    } else {
        Verdict "$g casts $power" ($cast -eq 1) "cast +$cast, refused +$refused | $said"
    }
    # The shared cooldown (and the arm's return) before the next.
    Start-Sleep -Milliseconds ([int](1000 * $RestS))
}

$lines = ReadLog
$new = if ($lines.Count -gt $from) { $lines[$from..($lines.Count - 1)] } else { @() }
@($new | Where-Object { $_ -match '\] \[\w+\] power wheel:' }) | Set-Content -LiteralPath (Join-Path $out 'lines.txt') -Encoding utf8
$verdicts | Set-Content -LiteralPath (Join-Path $out 'verdicts.txt') -Encoding utf8
(Ask "mevr powerwheel $kind") | Set-Content -LiteralPath (Join-Path $out 'after.txt') -Encoding utf8
"results: $out"

# SPDX-License-Identifier: MIT
# Individual power cooldowns on ME2 and ME3 (research/107 section 7; game/SequelCooldowns): with a stretch open (prep.ps1,
# launch.ps1, load.ps1, the class's powers in: tools/qa-combos/run.ps1 -Spec tools/qa-combos/specs/le2-adept-cooldowns.json, or
# le3-adept-cooldowns / le3-sentinel-cooldowns with -Game LE3), the Biotics tile is equipped and two of its gestures are cast from
# the console (`mevr powerwheel biotic <gesture>`, the head's ray standing in for the hand: `aimhead on`), and `mevr cooldowns
# status` is read after each:
#   1. the first power cast; then, in one console request, the status (what the second cast meets) and the second cast: the
#      first cools, the second is ready (ME2: the manager's shared timer stays 0)
#   2. the second cast accepted (its gesture's cast count +1), cooling with its own total
#   3. `mevr cooldowns off`, the first cast again: the second waits too (the game's shared cooldown); `auto` again
#   4. (-TechArmor, ME3's Sentinel) the Tech tile's shield gesture twice (Tech Armor on, then detonated): only Tech Armor cools,
#      by OnShieldExplode's own SetSharedCooldown narrowed to it; a grenade's bit stays false and its timer untouched
# The casts need no hostile when the powers are aimed at a place (ME2's Singularity and Shockwave; every aimed power on ME3); -Drone
# (ME2's Save 4) or -Trooper (ME3) brings one 10 m ahead first. A snapshot after the second cast shows what the game's own HUD
# says (research/107 risk 3). Results in the stretch's session folder, cooldowns-<time>\ (console.txt, status-*.txt, lines.txt,
# verdicts.txt).
#
#   tools\le2-halcyon-run\cooldowns.ps1 -Holder <you> [-Game LE3] [-Drone | -Trooper] [-First fistslam] [-Second lift] [-TechArmor]
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [switch]$Drone,
    [switch]$Trooper,
    [string]$TrooperTemplate = 'SFXGame.SFXPawn Archetypes.Cerberus.AssaultTrooper',
    # The two gestures (their powers from the Biotics tile's assignment). ME2's defaults are place powers (Shockwave on the fist
    # slam, 6 s; Singularity on the lift, 4.5 s); ME3: -First fistpush -Second push (Warp 8 s, Throw 4 s).
    [string]$First = 'fistslam',
    [string]$Second = 'lift',
    [switch]$TechArmor,
    [switch]$NoShared,
    [double]$CastWaitS = 1.0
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
$out = Join-Path $open.session ('cooldowns-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$log = Join-Path (Get-MELEBinDir (Find-MELEInstall).Root $Game) ("Logs\{0}MEVR.log" -f $Game)
$shots = Join-Path $env:LOCALAPPDATA 'MEVR\snapshots'

# One console request: its commands run in order on one game tick (a gesture asked there casts on the next).
function Ask([string[]]$commands) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') @commands -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value ("> " + ($commands -join ' | ') + "`n$joined`n")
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
# `mevr cooldowns status` (and any commands after it in the same request): the header and, per learned player power, its bit,
# remaining and total (seconds).
function Cooldowns([string]$tag, [string[]]$then = @()) {
    $text = Ask (@('mevr cooldowns status') + $then)
    $text | Set-Content -LiteralPath (Join-Path $out "status-$tag.txt") -Encoding utf8
    $powers = @{}
    foreach ($m in [regex]::Matches($text, '\n\s+([^:\n]+?)(?: \(not on the HUD\))?: shared (\w+); remaining ([\d.]+|unread)(?: s)? of ([\d.]+|unread)')) {
        $powers[$m.Groups[1].Value.Trim()] = [pscustomobject]@{
            shared = $m.Groups[2].Value
            remaining = if ($m.Groups[3].Value -eq 'unread') { -1.0 } else { [double]$m.Groups[3].Value }
            total = if ($m.Groups[4].Value -eq 'unread') { -1.0 } else { [double]$m.Groups[4].Value }
        }
    }
    $shared = [regex]::Match($text, "the manager's shared timer ([\d.]+) s")
    return [pscustomobject]@{
        text = $text; powers = $powers; individual = $text -match 'cooldowns: individual'
        sharedTimer = if ($shared.Success) { [double]$shared.Groups[1].Value } else { -1.0 }
        bracket = ([regex]::Match($text, 'the bracket: [^\n]*')).Value
    }
}
# The equipped tile's assignment ("push Throw (ThrowProjectile), ...") and each gesture's "cast N, refused M".
function Gestures([string]$kind = 'biotics') {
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
function Letters([string]$text) { return ($text -replace '[^A-Za-z0-9]', '').ToLowerInvariant() }
# A status entry by the wheel's name ("Warp") or the game's ("WarpProjectile"): letters compared.
function Entry($state, [string]$power) {
    $want = Letters $power
    foreach ($key in $state.powers.Keys) {
        $k = Letters $key
        if ($k -eq $want -or $k.StartsWith($want) -or $want.StartsWith($k)) { return $state.powers[$key] }
    }
    return $null
}
function WaitReady([int]$seconds) {
    $until = (Get-Date).AddSeconds($seconds)
    do {
        $s = Cooldowns 'wait'
        $busy = @($s.powers.Values | Where-Object { $_.remaining -gt 0.05 })
        if ($busy.Count -eq 0) { return $s }
        Start-Sleep -Seconds 1
    } while ((Get-Date) -lt $until)
    return $s
}
function Shot([string]$tag) {
    $started = Get-Date
    Tool 'snapshot.ps1' @('-Count', '1', '-Tag', $tag) | Out-Null
    $json = Get-ChildItem -LiteralPath $shots -Filter '*.json' -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $started.AddSeconds(-1) } | Sort-Object LastWriteTime | Select-Object -Last 1
    $line = if ($json) { "$tag $($json.FullName)" } else { "$tag (no snapshot)" }
    Add-Content -LiteralPath (Join-Path $out 'snapshots.txt') -Value $line
    return $line
}
# A short replay of the hand held out (the lock's scan names the eyes), as biotics.ps1's. Its motion may cast the push's power:
# the caller waits for every power to be ready afterwards.
function Eyes {
    $recording = Join-Path $out 'look.mevrrec'
    & python (Join-Path $W 'tools\make-biotics-recording.py') $recording --only push --lead 3 | Out-Null
    Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
    Start-Sleep -Seconds 2
    $text = Ask 'mevr powerwheel lock'
    Tool 'replay.ps1' @('-Stop') | Out-Null
    Start-Sleep -Milliseconds 800
    $eyes = [regex]::Match($text, 'the eyes at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) looking along \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)')
    if (-not $eyes.Success) { return $null }
    return [pscustomobject]@{
        x = [double]$eyes.Groups[1].Value; y = [double]$eyes.Groups[2].Value; z = [double]$eyes.Groups[3].Value
        fx = [double]$eyes.Groups[4].Value; fy = [double]$eyes.Groups[5].Value
    }
}
# ME2's Save 4: a drone from the level's factory brought 10 m ahead (biotics.ps1's MakeDrone); ME3: a trooper spawned there.
function BringTarget {
    $e = Eyes
    if (-not $e) { Write-Output 'no view for a target (the lock scan saw no eyes): casting at a place'; return }
    $n = [Math]::Sqrt($e.fx * $e.fx + $e.fy * $e.fy)
    $tx, $ty = ($e.x + 1000 * $e.fx / $n), ($e.y + 1000 * $e.fy / $n)
    if ($Drone) {
        $factories = [regex]::Matches((Ask 'mevr instances SFXGame.SFXSeqAct_AIFactory Drone_Combat_A'), '\n\[(\d+)\] ') | ForEach-Object { $_.Groups[1].Value }
        foreach ($factory in $factories) {
            $null = Ask 'mevr instances SFXGame.SFXSeqAct_AIFactory Drone_Combat_A'
            $null = Ask "mevr activate $factory 0"
            Start-Sleep -Seconds 3
            $drones = Ask 'mevr instances SFXGame.SFXPawn_AssaultDrone'
            $far = $null
            foreach ($m in [regex]::Matches($drones, '\n\[(\d+)\] \S+ \S+ at (-?\d+) (-?\d+) (-?\d+)')) {
                $d = [Math]::Sqrt([Math]::Pow([double]$m.Groups[2].Value - $e.x, 2) + [Math]::Pow([double]$m.Groups[3].Value - $e.y, 2))
                if ($d -gt 3000 -and ($far -eq $null -or $d -gt $far.d)) { $far = [pscustomobject]@{ n = $m.Groups[1].Value; d = $d } }
            }
            if ($far) { Write-Output (Ask ('mevr setloc {0} {1:F0} {2:F0} {3:F0}' -f $far.n, $tx, $ty, ($e.z + 40))); return }
        }
        Write-Output 'no drone factory made a drone: casting at a place'
    } elseif ($Trooper) {
        $templates = @([regex]::Matches((Ask "mevr instances $TrooperTemplate"), '\n\[(\d+)\] \S+ (\S+)') |
            Where-Object { $_.Groups[2].Value -notmatch '\.TheWorld\.' })
        if ($templates.Count -eq 0) { Write-Output "no trooper archetype in memory ($TrooperTemplate): casting at a place"; return }
        $yaw = [Math]::Atan2(-$e.fy, -$e.fx) * 180 / [Math]::PI
        Write-Output (Ask ('mevr spawnarch {0} {1:F0} {2:F0} {3:F0} {4:F0}' -f $templates[0].Groups[1].Value, $tx, $ty, ($e.z - 80), $yaw))
    }
}
function EquipTile([string]$label, [string]$tile) {
    $status = Status
    if ((Letters $status.equipped) -eq (Letters $label)) { return }
    $null = Ask 'mevr powerwheel open'
    Start-Sleep -Milliseconds 1200
    $roster = @((Status).roster)
    $index = -1
    for ($i = 0; $i -lt $roster.Count; ++$i) { if ((Letters $roster[$i]) -eq (Letters $tile)) { $index = $i; break } }
    if ($index -lt 0) { $null = Ask 'mevr powerwheel close'; throw "no $tile tile on the wheel ($($roster -join ', '))" }
    $null = Ask "mevr powerwheel pick $index"
    Start-Sleep -Milliseconds 600
    $null = Ask 'mevr powerwheel equip'
    Start-Sleep -Milliseconds 1500
    $now = (Status).equipped
    if ((Letters $now) -ne (Letters $label)) { throw "$tile did not equip (equipped: $now)" }
}
$verdicts = New-Object System.Collections.Generic.List[string]
function Verdict([string]$what, [bool]$ok, [string]$detail) {
    $line = '{0} {1}: {2}' -f ($(if ($ok) { 'PASS' } else { 'FAIL' }), $what, $detail)
    $verdicts.Add($line)
    Write-Output $line
}
function Fmt($entry) {
    if (-not $entry) { return 'not listed' }
    return ('{0:F2} s of {1:F2} s, shared {2}' -f $entry.remaining, $entry.total, $entry.shared)
}

$from = (ReadLog).Count
try {
Ask 'mevr state' | Write-Output
$null = Ask @('mevr cooldowns auto', 'mevr powerwheel aimhead on', 'mevr powerwheel anyplace on')
EquipTile '__MEVR_BIOTICS__' 'Biotics'
$bio = Gestures
$bio.text | Set-Content -LiteralPath (Join-Path $out 'assignment.txt') -Encoding utf8
$powerA = $bio.assigned[$First]
$powerB = $bio.assigned[$Second]
if (-not $powerA -or -not $powerB) { throw "the Biotics tile assigns '$powerA' to ${First} and '$powerB' to ${Second}; both need a power" }
Write-Output "first: $First casts $powerA; second: $Second casts $powerB"
if ($Drone -or $Trooper) { BringTarget }

# 0. Before: every player power with its bit cleared (ME2), the bracket in (ME3), nothing cooling.
$s0 = WaitReady 20
$bits = @($s0.powers.Values | Where-Object { $_.shared -eq 'true' })
if ($Game -eq 'LE2') {
    Verdict 'the player''s powers recharge on their own (every bit cleared)' ($s0.individual -and $s0.powers.Count -gt 0 -and $bits.Count -eq 0) (($s0.text -split "`n")[1])
} else {
    Verdict 'the bracket is in (individual, the hook in)' ($s0.individual -and $s0.text -match 'the hook in') (($s0.text -split "`n")[1])
}

# 1-2. The first power cast; the status and the second cast in one request; the status after the second.
$before = Gestures
Write-Output (Ask "mevr powerwheel biotic $First")
Start-Sleep -Milliseconds ([int](1000 * $CastWaitS))
$s1 = Cooldowns 'at-second' @("mevr powerwheel biotic $Second")
Start-Sleep -Milliseconds ([int](1000 * $CastWaitS))
$s2 = Cooldowns 'after-second'
$hud = Shot 'cooldowns-hud'
$after = Gestures
$a1 = Entry $s1 $powerA
$b1 = Entry $s1 $powerB
$a2 = Entry $s2 $powerA
$b2 = Entry $s2 $powerB
$castA = $after.counts[$First][0] - $before.counts[$First][0]
$castB = $after.counts[$Second][0] - $before.counts[$Second][0]
Verdict "$powerA cast: it cools, $powerB stays ready" ($castA -eq 1 -and $a1 -and $a1.remaining -gt 0.2 -and $b1 -and $b1.remaining -le 0.01 -and
    ($Game -ne 'LE2' -or $s1.sharedTimer -le 0.01)) ("cast +$castA; $powerA $(Fmt $a1); $powerB $(Fmt $b1); manager's shared timer $($s1.sharedTimer) s $($s1.bracket)")
Verdict "$powerB cast while $powerA cools: accepted, its own timer" ($castB -eq 1 -and $b2 -and $b2.remaining -gt 0.2 -and $a2 -and
    [Math]::Abs($a2.total - $b2.total) -gt 0.05) ("cast +$castB; $powerA $(Fmt $a2); $powerB $(Fmt $b2) $($s2.bracket)")

# 3. The game's shared cooldown back with `mevr cooldowns off`.
if (-not $NoShared) {
    $null = Ask 'mevr cooldowns off'
    if ($Drone -or $Trooper) { BringTarget }  # the first one may be down by now
    $null = WaitReady 20
    $before = Gestures
    Write-Output (Ask "mevr powerwheel biotic $First")
    Start-Sleep -Milliseconds ([int](1000 * $CastWaitS))
    $s3 = Cooldowns 'shared'
    $a3 = Entry $s3 $powerA
    $b3 = Entry $s3 $powerB
    $castA = (Gestures).counts[$First][0] - $before.counts[$First][0]
    Verdict "cooldowns off: $powerA's cast makes $powerB wait too (the game's shared cooldown)" ($castA -eq 1 -and $a3 -and $b3 -and
        $a3.remaining -gt 0.2 -and $b3.remaining -gt 0.2 -and -not $s3.individual) ("cast +$castA; $powerA $(Fmt $a3); $powerB $(Fmt $b3) $($s3.bracket)")
    $null = Ask 'mevr cooldowns auto'
    Start-Sleep -Milliseconds 800
    $s4 = WaitReady 20
    $bits = @($s4.powers.Values | Where-Object { $_.shared -eq 'true' })
    if ($Game -eq 'LE2') {
        Verdict 'cooldowns auto: the bits cleared again' ($s4.individual -and $bits.Count -eq 0) (($s4.text -split "`n")[1])
    } else {
        Verdict 'cooldowns auto: individual again' $s4.individual (($s4.text -split "`n")[1])
    }
}

# 4. ME3's Tech Armor through the Tech tile's shield gesture: on, then detonated; only it cools; a grenade untouched.
if ($TechArmor) {
    $null = WaitReady 20
    EquipTile '__MEVR_TECH__' 'Tech'
    $tech = Gestures 'tech'
    $tech.text | Set-Content -LiteralPath (Join-Path $out 'assignment-tech.txt') -Encoding utf8
    Write-Output "tech: shield casts '$($tech.assigned['shield'])'"
    # The script calls behind it (the log's `call trace:` lines): the armor applied, then exploded (ExplodeTechArmor ->
    # SFXGameEffect_PowerArmor.OnShieldDestroyed -> OnShieldExplode -> SetSharedCooldown).
    Write-Output (Ask 'mevr calltrace 16 TechArmor PowerArmor SetSharedCooldown')
    Write-Output (Ask 'mevr powerwheel biotic shield')
    Start-Sleep -Seconds 5
    $t1 = Cooldowns 'techarmor-on'
    Write-Output (Ask 'mevr powerwheel biotic shield')
    Start-Sleep -Seconds 3
    $t2 = Cooldowns 'techarmor-detonated'
    $after = Gestures 'tech'
    $armor = Entry $t2 'TechArmor'
    $throw = Entry $t2 'Throw'
    $grenade = Entry $t2 'LiftGrenade'
    Verdict 'Tech Armor on, then detonated: only it cools' ($armor -and $armor.remaining -gt 0.2 -and $throw -and $throw.remaining -le 0.01 -and
        $t2.text -match 'the last caller TechArmor') ("shield cast $($after.counts['shield'][0]), refused $($after.counts['shield'][1]); Tech Armor on $(Fmt (Entry $t1 'TechArmor')), detonated $(Fmt $armor); Throw $(Fmt $throw); $($t2.bracket)")
    Verdict 'the grenade untouched (its bit false, its timer its own)' ($grenade -and $grenade.shared -eq 'false' -and $grenade.remaining -le 0.01) ("Lift Grenade $(Fmt $grenade)")
}
} finally {
    $lines = ReadLog
    $new = if ($lines.Count -gt $from) { $lines[$from..($lines.Count - 1)] } else { @() }
    @($new | Where-Object { $_ -match '\] \[\w+\] (cooldowns|power wheel|call trace):' }) | Set-Content -LiteralPath (Join-Path $out 'lines.txt') -Encoding utf8
    $verdicts | Set-Content -LiteralPath (Join-Path $out 'verdicts.txt') -Encoding utf8
    "results: $out"
}
"hud snapshot: $hud"

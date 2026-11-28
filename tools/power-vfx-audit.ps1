# SPDX-License-Identifier: MIT
# The power VFX audit (research/86 section 10, docs/trilogy-plan.md T59): every power on the hand's wheel cast in turn at a
# hostile in front of the player, the game frozen by the mod at the same moments after each cast (`mevr powerwheel freeze`,
# on the world's clock) and both eyes snapshotted at each, so the game's own effects can be judged as the headset shows them:
# where each starts (the real hand, Shepard's animated hand, the camera), whether both eyes agree, what comes near the face.
# Our own effects stay as they are (the biotic hand's glow included); biotics by gesture is switched off for the session
# (`mevr powerwheel biotics off`: every power its own tile) and put back at the end.
#
# Run it with the game the combination was set up in (tools/qa-combos/run.ps1, e.g. specs/le2-adept-biotics-audit.json):
#   ME2: tools\le2-halcyon-run\prep.ps1 -Holder <you>; launch.ps1 -Holder <you>;
#        tools\qa-combos\run.ps1 -Holder <you> -Spec tools\qa-combos\specs\le2-adept-biotics-audit.json; then
#        tools\power-vfx-audit.ps1 -Game LE2 -Holder <you> [-Powers Throw,Pull] [-Moments 0.05,0.15,...]
#   ME3: the same with -Game LE3 (a stretch prepared with -RendererPreview); ME1: -Game LE1 inside a fake-headset session.
# The hostile: ME2's Save 4 has none near, so the level's own drone factory makes one, brought 10 m ahead before each cast
# (-Drone, the default on ME2); elsewhere the nearest hostile the lock's scan lists must already be in front of the player.
# Results: <out>\audit.md (power, moment, both eyes' PNGs, what the wheel said), <out>\console.txt.
param(
    [ValidateSet('LE1', 'LE2', 'LE3')][string]$Game = 'LE2',
    [Parameter(Mandatory)][string]$Holder,
    [string]$Powers = '',          # roster names, letters compared (default: every tile but "No power")
    [string]$Moments = '0.05,0.15,0.30,0.50,0.80,1.30,2.50',
    [switch]$NoDrone,
    [double]$CooldownS = 9.0,      # the wait between casts, at most (each power's own cooldown is read; ME2's is shared)
    [double]$Pitch = 0.0,          # the left hand's ray pitched (degrees, negative down) so a place lands on the floor ahead
    [string]$DroneAt = '',         # ME2: the drone put at this world spot ("x y z") before each cast instead of 10 m ahead (round
                                   # cover: a spot behind a wall from `mevr powerwheel arc find`, research/86 section 10.10)
    [double]$TraceS = 0,           # > 0: a camera trace (game/CameraProbe, the arms too) of this many seconds started before each
                                   # cast and judged by `skeleton-audit.py --still --arms` (research/76 section 14: the cast's motion
                                   # on the drawn body; both hands are replayed still)
    [switch]$Tree,                 # `mevr animtree active` at each frozen moment (the nodes the pose takes something from, to the log)
    [string]$Out = ''
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..").Path
$exe = "MassEffect" + $Game.Substring(2)
# Only into our own game: the request files reach whatever game runs, another session's included.
$others = @('MassEffect1', 'MassEffect2', 'MassEffect3') | Where-Object { $_ -ne $exe }
if (-not (Get-Process $exe -ErrorAction SilentlyContinue) -or (Get-Process $others -ErrorAction SilentlyContinue)) {
    throw "$exe is not the one game running: no requests sent"
}
$lock = Get-Content (Join-Path $env:LOCALAPPDATA 'MEVR\game-run.lock') -Raw -ErrorAction SilentlyContinue | ConvertFrom-Json
if (-not $lock -or $lock.holder -ne $Holder) { throw "the game run lock isn't '$Holder''s ($($lock.holder)): no requests sent" }
$session = $null
if ($Game -ne 'LE1') {
    $current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
    if (Test-Path -LiteralPath $current) { $session = (Get-Content -LiteralPath $current -Raw | ConvertFrom-Json).session }
}
if (-not $Out) {
    $root = if ($session) { $session } else { Join-Path $env:LOCALAPPDATA 'MEVR\vfx-audit' }
    $Out = Join-Path $root ('vfx-audit-' + (Get-Date -Format 'HHmmss'))
}
New-Item -ItemType Directory -Force $Out | Out-Null
$shots = Join-Path $env:LOCALAPPDATA 'MEVR\snapshots'
$MomentList = @($Moments -split '[,\s]+' | Where-Object { $_ } | ForEach-Object { [double]::Parse($_, [Globalization.CultureInfo]::InvariantCulture) })
$drone = $Game -eq 'LE2' -and -not $NoDrone

function Ask([string]$command, [int]$timeout = 10) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds $timeout 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $Out 'console.txt') -Value "> $command`n$joined`n"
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
function Norm([string]$name) { return ($name -replace '[^A-Za-z0-9]', '').ToLowerInvariant() }
function Shot([string]$tag) {
    $started = Get-Date
    Tool 'snapshot.ps1' @('-Count', '1', '-Tag', $tag) | Out-Null
    $json = Get-ChildItem -LiteralPath $shots -Filter '*.json' -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $started.AddSeconds(-1) } | Sort-Object LastWriteTime | Select-Object -Last 1
    return $json
}
function Equip([int]$index, [int]$count) {
    Ask 'mevr powerwheel open' | Out-Null
    Start-Sleep -Milliseconds 1200
    Ask "mevr powerwheel pick $index" | Out-Null
    Start-Sleep -Milliseconds 600
    Ask 'mevr powerwheel equip' | Out-Null
    Start-Sleep -Milliseconds 1200
    return Status
}
# The eyes' place and facing (the lock's scan, under a replay with the left arm raised).
function Eyes([string]$text) {
    $m = [regex]::Match($text, 'the eyes at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) looking along \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)')
    if (-not $m.Success) { return $null }
    return [double[]]@($m.Groups[1].Value, $m.Groups[2].Value, $m.Groups[3].Value, $m.Groups[4].Value, $m.Groups[5].Value)
}
# ME2's Save 4: an assault drone brought 10 m ahead of the eyes, 0.4 m above them, and pushed at once (the squad shoots a drone
# down within a couple of seconds, and the lock lets go of it): a drone the level already has, else one the level's own drone
# factory makes at its spawn point (a factory runs out after a use or two). Returns the status once the push cast.
$script:factory = 0
function DroneCast([double[]]$e, $before) {
    $n = [Math]::Sqrt($e[3] * $e[3] + $e[4] * $e[4])
    $spot = '{0:F0} {1:F0} {2:F0}' -f ($e[0] + 1000 * $e[3] / $n), ($e[1] + 1000 * $e[4] / $n), ($e[2] + 40)
    if ($DroneAt) { $spot = $DroneAt }
    for ($try = 0; $try -lt 10; ++$try) {
        $drones = @([regex]::Matches((Ask 'mevr instances SFXGame.SFXPawn SFXPawn_AssaultDrone'), '\n\[(\d+)\] \S+ \S+ at '))
        if ($drones.Count -gt 0) {
            $k = $drones[$try % $drones.Count].Groups[1].Value
            Ask "mevr setloc $k $spot" | Out-Null
            for ($p = 0; $p -lt 3; ++$p) {
                Start-Sleep -Milliseconds 300
                Ask 'mevr powerwheel push' | Out-Null
                Start-Sleep -Milliseconds 200
                $s = Status
                if ($s.lock.casts -gt $before.lock.casts -or $s.castFreeze.freezes -gt $before.castFreeze.freezes) { return $s }
            }
        }
        if ($drones.Count -eq 0 -or $try % 2 -eq 1) {
            $factories = @([regex]::Matches((Ask 'mevr instances SFXGame.SFXSeqAct_AIFactory Drone_Combat_A'), '\n\[(\d+)\] ') | ForEach-Object { $_.Groups[1].Value })
            if ($factories.Count -gt 0) {
                $null = Ask "mevr activate $($factories[$script:factory % $factories.Count]) 0"
                ++$script:factory
                Start-Sleep -Seconds 3
            } else { Start-Sleep -Seconds 2 }
        }
    }
    return Status
}
# Elsewhere (ME3's fight, ME1's arena): Shepard turned to face the nearest pawn the lock's scan lists beyond 2.5 m that isn't
# the squad (`mevr qa place`), so the head's ray finds it.
function FaceNearest {
    $text = Ask 'mevr powerwheel lock'
    $e = Eyes $text
    if (-not $e) { return 'no eyes in the lock''s scan' }
    $best = $null
    foreach ($m in [regex]::Matches($text, '\n\s+(\S+) at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\): ([\d.]+) m')) {
        $who = $m.Groups[1].Value
        $d = [double]$m.Groups[5].Value
        if ($d -lt 2.5 -or $who -match 'Hench|Garrus|Liara|Ashley|Kaidan|Vega|Tali|EDI|Javik|Jacob|Miranda|Wrex|Player') { continue }
        if ($best -eq $null -or $d -lt $best.d) { $best = [pscustomobject]@{ who = $who; d = $d; x = [double]$m.Groups[2].Value; y = [double]$m.Groups[3].Value } }
    }
    if (-not $best) { return 'nobody in the scan to face' }
    $line = (Ask 'mevr qa status') -split "`n" | Where-Object { $_ -match '^\s*\{' } | Select-Object -First 1
    if (-not $line) { return 'no mevr qa status' }
    $at = ($line | ConvertFrom-Json).place
    $yaw = [Math]::Atan2($best.y - $e[1], $best.x - $e[0]) * 180 / [Math]::PI
    Ask ('mevr qa place {0:F0} {1:F0} {2:F0} {3:F1}' -f $at.x, $at.y, ($at.z + 5), $yaw) | Out-Null
    return "turned to $($best.who), $($best.d) m"
}
function Rel([string]$path) { if ($path) { return $path.Replace('\', '/') } else { return '(none)' } }

$report = New-Object System.Collections.Generic.List[string]
$report.Add("# Power VFX audit, $Game, $(Get-Date -Format 'yyyy-MM-dd HH:mm')")
$report.Add('')
$report.Add("Moments after each cast (game seconds): $($MomentList -join ', '). Each row: both eyes at that moment.")
$report.Add('')

Ask 'mevr powerwheel biotics off' | Write-Output
Start-Sleep -Seconds 2
Ask 'mevr powerwheel aimhead on' | Write-Output
$freeze = ($MomentList | ForEach-Object { $_.ToString('0.###', [Globalization.CultureInfo]::InvariantCulture) }) -join ' '
Ask "mevr powerwheel freeze $freeze" | Write-Output

# The roster, read while the wheel is held open.
Ask 'mevr powerwheel open' | Out-Null
Start-Sleep -Milliseconds 1500
$roster = @((Status).roster)
Ask 'mevr powerwheel close' | Out-Null
Start-Sleep -Milliseconds 800
"roster ($($roster.Count)): $($roster -join ', ')"
$wanted = @($Powers -split '[,\s]+' | Where-Object { $_ } | ForEach-Object { Norm $_ })

try {
    for ($i = 0; $i -lt $roster.Count; ++$i) {
        $power = [string]$roster[$i]
        if ($power -eq 'No power' -or $power -eq 'Biotics') { continue }
        if ($wanted.Count -gt 0 -and -not ($wanted | Where-Object { (Norm $power).Contains($_) -or $_.Contains((Norm $power)) })) { continue }
        "== $power"
        $s = Equip $i $roster.Count
        $self = $s.gesture -ne 'none'
        "equipped '$($s.equipped)' (gesture $($s.gesture))"
        # The arm raised and held through every frozen moment (the lock takes and is kept), let down at the end.
        $seconds = [int](30 + 12 * $MomentList.Count)   # (each frozen moment's snapshot takes about 10 s of real time)
        $recording = Join-Path $Out ("cast-{0:00}.mevrrec" -f $i)
        $events = @('lhand:0.5:1.0:-0.20,-0.10,-0.45', ("lrest:{0}:{1}" -f ($seconds - 2), ($seconds - 1)))
        if ($Pitch -ne 0) { $events += ('lpitch:0.5:1.0:{0}' -f $Pitch.ToString([Globalization.CultureInfo]::InvariantCulture)) }
        & python (Join-Path $W 'tools\make-power-recording.py') $recording --seconds $seconds --yaw 0 @events | Out-Null
        if ($LASTEXITCODE) { throw 'the recording failed' }
        Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
        Start-Sleep -Seconds 2
        $before = Status
        # The body before the cast (the base pose learned and applied, arm IK's state), and the cast's trace.
        $bodyLine = ((Ask 'mevr body base status') -split "`n" | Where-Object { $_ -match 'body base:' } | Select-Object -First 1)
        "body: $bodyLine"
        $traceFile = $null
        if ($TraceS -gt 0) {
            # Ended before the replay lowers the left arm (its last 2 s): the hands stay still through the whole trace.
            $traceFor = [Math]::Min($TraceS, $seconds - 8)
            $traceAsk = Ask ('mevr camera trace {0:F0} cast-{1}' -f $traceFor, (Norm $power))
            $m = [regex]::Match($traceAsk, 'tracing \d+ s to (.+\.csv)')
            if ($m.Success) { $traceFile = $m.Groups[1].Value.Trim() }
            $traceEnds = (Get-Date).AddSeconds($traceFor + 1)
        }
        if ($drone -and -not $self) {
            $e = Eyes (Ask 'mevr powerwheel lock')
            if (-not $e) { "no eyes in the lock's scan: skipped"; Tool 'replay.ps1' @('-Stop') | Out-Null; continue }
            $null = DroneCast $e $before
        } else {
            # The lock (not for a power aimed at nothing); nothing ahead: Shepard turned to the nearest pawn, once.
            $deadline = (Get-Date).AddSeconds(3)
            do { Start-Sleep -Milliseconds 400; $s = Status } while (-not $self -and $s.lock.target -eq 'nothing' -and (Get-Date) -lt $deadline)
            if (-not $self -and $s.lock.target -eq 'nothing') {
                FaceNearest | Write-Output
                $deadline = (Get-Date).AddSeconds(5)
                do { Start-Sleep -Milliseconds 400; $s = Status } while ($s.lock.target -eq 'nothing' -and (Get-Date) -lt $deadline)
            }
            "lock: $($s.lock.why); target $($s.lock.target)"
            $before = $s
            Ask $(if ($self) { 'mevr powerwheel selfcast' } else { 'mevr powerwheel push' }) | Out-Null
        }
        $deadline = (Get-Date).AddSeconds(4)
        do { Start-Sleep -Milliseconds 200; $s = Status } while ($s.castFreeze.freezes -le $before.castFreeze.freezes -and (Get-Date) -lt $deadline)
        $cast = $s.lock.lastCast
        $rows = @()
        if ($s.castFreeze.freezes -le $before.castFreeze.freezes) {
            "not cast: $cast"
            $report.Add("## ${power}: not cast ($cast)")
            $report.Add('')
        } else {
            "cast: $cast"
            $report.Add("## $power")
            $report.Add('')
            $report.Add("Cast: $cast.")
            $report.Add('')
            $report.Add('| moment | left eye | right eye |')
            $report.Add('|---|---|---|')
            $seen = $before.castFreeze.freezes
            for ($k = 0; $k -lt $MomentList.Count; ++$k) {
                if ($k -gt 0) {
                    $deadline = (Get-Date).AddSeconds(8)
                    do { Start-Sleep -Milliseconds 200; $s = Status } while ($s.castFreeze.freezes -le $seen -and (Get-Date) -lt $deadline)
                    if ($s.castFreeze.freezes -le $seen) { "no freeze at $($MomentList[$k]) s"; break }
                }
                $seen = $s.castFreeze.freezes
                Start-Sleep -Milliseconds 300
                $json = Shot ('vfxaudit-{0}-{1:00}' -f (Norm $power), $k)
                $at = '{0:0.00}' -f [double]$s.castFreeze.last
                $left = if ($json) { $json.FullName -replace '\.json$', '-left.png' } else { $null }
                $right = if ($json) { $json.FullName -replace '\.json$', '-right.png' } else { $null }
                $report.Add("| $at s | $(Rel $left) | $(Rel $right) |")
                "  $at s: $(if ($json) { $json.Name } else { 'no snapshot' })"
                if ($Tree) { $null = Ask 'mevr animtree active' }
                $null = Ask 'pause'
            }
            $report.Add('')
        }
        if ($traceFile) {
            # The trace closes itself after TraceS (the game's pauses included): judged once it has.
            $wait = ($traceEnds - (Get-Date)).TotalSeconds
            if ($wait -gt 0) { Start-Sleep -Seconds ([Math]::Ceiling($wait)) }
            $judged = & python (Join-Path $W 'tools\skeleton-audit.py') --still --arms $traceFile 2>&1
            $judged | Write-Output
            $report.Add("Body: $bodyLine")
            $report.Add('')
            $report.Add("Trace ``$(Rel $traceFile)``, ``skeleton-audit.py --still --arms``:")
            $report.Add('')
            $report.Add('```')
            foreach ($line in $judged) { $report.Add([string]$line) }
            $report.Add('```')
            $report.Add('')
        }
        Start-Sleep -Seconds 1
        Tool 'replay.ps1' @('-Stop') | Out-Null
        # The cooldown: until every power of the roster is ready again (ME2's is shared), at most CooldownS.
        $deadline = (Get-Date).AddSeconds($CooldownS)
        do {
            Start-Sleep -Seconds 1
            $r = Ask 'mevr powerwheel roster'
            $busy = [regex]::Matches($r, '(\d+)% of its cooldown to go') | Where-Object { [int]$_.Groups[1].Value -gt 0 }
        } while (@($busy).Count -gt 0 -and (Get-Date) -lt $deadline)
    }
} finally {
    Ask 'mevr powerwheel freeze off' | Out-Null
    Ask 'mevr powerwheel aimhead off' | Out-Null
    Ask 'mevr powerwheel biotics auto' | Out-Null
    Tool 'replay.ps1' @('-Stop') | Out-Null
    $report | Set-Content -LiteralPath (Join-Path $Out 'audit.md') -Encoding utf8
}
"results: $Out"

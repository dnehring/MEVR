# SPDX-License-Identifier: MIT
# The power VFX's dash on ME2 (research/86 sections 9.7-9.8, T59), with a stretch open (prep.ps1, launch.ps1, load.ps1; Save 4):
#   test  the console's test dash (`mevr vfx dash`): drawn, paused mid-flight for a snapshot, the pawn moved to B at the game's
#         TeleportDelay (the log's `the pawn moved to B`);
#   real  the game's own Biotic Charge on this Soldier: given through the game's own AddPower (`mevr vfx givecharge`),
#         equipped on the hand's power wheel by a replayed hand, cast by the lock and the push (powers.ps1's way) at a drone the
#         level's own factory makes and brings 10 m ahead; paused mid-dash for a snapshot, once with the feed off (the game's
#         own effect alone) and once with it on (the game's and ours). The log says whether our feed saw the cast, where it
#         landed and the clock against the game's TeleportDelay.
#   strip the same cast twice, the feed off (the game's own effect alone) then on (the game's and ours), the game frozen by the
#         mod at each of -Moments on the charge's own clock (`mevr vfx freeze`): a snapshot per moment, the same moments in both.
# Results in the stretch's session folder, vfx-dash-<time>\ (console.txt, snapshots.txt, lines.txt).
#
#   tools\le2-halcyon-run\vfx-dash.ps1 -Holder <you> [-Only test,real,strip] [-PauseAfterMs 450] [-Moments 0.15,0.4,...]
param(
    [Parameter(Mandatory)][string]$Holder,
    [string[]]$Only = @('test', 'real'),
    [int]$PauseAfterMs = 450,
    [string]$Moments = '0.15,0.40,0.60,0.80,0.95,1.10,1.25,1.40,1.70,2.20',   # (one string: `powershell -File` passes a list so)
    [string[]]$StripFeeds = @('off', 'on')
)
$ErrorActionPreference = 'Stop'
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$StripFeeds = @($StripFeeds | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$MomentList = @($Moments -split '[,\s]+' | Where-Object { $_ } | ForEach-Object { [double]::Parse($_, [Globalization.CultureInfo]::InvariantCulture) })
. "$PSScriptRoot\..\common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le2-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME2 stretch is open: prep.ps1, launch.ps1, load.ps1 first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME2 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process 'MassEffect2' -ErrorAction SilentlyContinue)) { throw 'ME2 is not running' }
$out = Join-Path $open.session ('vfx-dash-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$log = Join-Path (Get-MELEBinDir (Find-MELEInstall).Root 'LE2') 'Logs\LE2MEVR.log'
$shots = Join-Path $env:LOCALAPPDATA 'MEVR\snapshots'

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value "> $command`n$joined`n"
    return $joined
}
function Tool([string]$tool, [string[]]$arguments) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W "tools\$tool") @arguments
}
function Shot([string]$tag) {
    $started = Get-Date
    Tool 'snapshot.ps1' @('-Count', '1', '-Tag', $tag) | Out-Null
    $json = Get-ChildItem -LiteralPath $shots -Filter '*.json' -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $started.AddSeconds(-1) } | Sort-Object LastWriteTime | Select-Object -Last 1
    $line = if ($json) { "$tag $($json.FullName)" } else { "$tag (no snapshot)" }
    Add-Content -LiteralPath (Join-Path $out 'snapshots.txt') -Value $line
    Write-Output $line
}
# The game paused a moment after the cast, a snapshot of the frozen dash, the game going on.
function PausedShot([string]$tag) {
    Start-Sleep -Milliseconds $PauseAfterMs
    $null = Ask 'pause'
    Start-Sleep -Milliseconds 300
    Shot $tag
    $null = Ask 'pause'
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
# A replayed recording (tools/make-power-recording.py events), waited out.
$script:midStatus = $null
function Play([string]$tag, [string[]]$events, [double]$seconds, [double]$statusAt = 0, [double]$yaw = 0) {
    $recording = Join-Path $out ($tag + '.mevrrec')
    & python (Join-Path $W 'tools\make-power-recording.py') @($recording, '--seconds', "$seconds", '--yaw', "$yaw") @events | Out-Null
    if ($LASTEXITCODE) { throw "the $tag recording failed" }
    $started = Get-Date
    Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
    if ($statusAt -gt 0) {
        Start-Sleep -Milliseconds ([int](1000 * $statusAt))
        $script:midStatus = Status
    }
    $left = $seconds + 0.5 - ((Get-Date) - $started).TotalSeconds
    if ($left -gt 0) { Start-Sleep -Milliseconds ([int](1000 * $left)) }
    Tool 'replay.ps1' @('-Stop') | Out-Null
    Start-Sleep -Milliseconds 800
}
# The eyes' place and facing from the lock's scan (a standing replay with the left arm raised).
function Eyes {
    $recording = Join-Path $out 'scan.mevrrec'
    & python (Join-Path $W 'tools\make-power-recording.py') $recording --seconds 8 --yaw 0 'lhand:0.5:1.0:-0.20,-0.10,-0.45' | Out-Null
    Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
    Start-Sleep -Seconds 2
    $text = Ask 'mevr powerwheel lock'
    Tool 'replay.ps1' @('-Stop') | Out-Null
    Start-Sleep -Milliseconds 800
    $m = [regex]::Match($text, 'the eyes at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) looking along \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)')
    if (-not $m.Success) { throw "no eyes in the lock's scan:`n$text" }
    return [double[]]@($m.Groups[1].Value, $m.Groups[2].Value, $m.Groups[3].Value, $m.Groups[4].Value, $m.Groups[5].Value)
}
# The level's own drone factory makes a drone at its spawn point; the line that brings it 10 m ahead (powers.ps1's MakeDrone).
function MakeDrone([double[]]$e) {
    $n = [Math]::Sqrt($e[3] * $e[3] + $e[4] * $e[4])
    # The drones' area streams in a while after a load: its factories are waited for (up to 40 s).
    $deadline = (Get-Date).AddSeconds(40)
    do {
        $factories = @([regex]::Matches((Ask 'mevr instances SFXGame.SFXSeqAct_AIFactory Drone_Combat_A'), '\n\[(\d+)\] ') | ForEach-Object { $_.Groups[1].Value })
        if ($factories.Count -eq 0) { Start-Sleep -Seconds 2 }
    } while ($factories.Count -eq 0 -and (Get-Date) -lt $deadline)
    foreach ($factory in $factories) {
        $null = Ask 'mevr instances SFXGame.SFXSeqAct_AIFactory Drone_Combat_A'
        $null = Ask "mevr activate $factory 0"
        Start-Sleep -Seconds 3
        # (by the base class: a lookup of the drone's own class before its area streamed in is remembered as a miss)
        $drones = Ask 'mevr instances SFXGame.SFXPawn SFXPawn_AssaultDrone'
        $far = $null
        foreach ($m in [regex]::Matches($drones, '\n\[(\d+)\] \S+ \S+ at (-?\d+) (-?\d+) (-?\d+)')) {
            $d = [Math]::Sqrt([Math]::Pow([double]$m.Groups[2].Value - $e[0], 2) + [Math]::Pow([double]$m.Groups[3].Value - $e[1], 2))
            if ($d -gt 3000 -and ($far -eq $null -or $d -gt $far.d)) { $far = [pscustomobject]@{ n = $m.Groups[1].Value; d = $d } }
        }
        if ($far) { return ('mevr setloc {0} {1:F0} {2:F0} {3:F0}' -f $far.n, ($e[0] + 1000 * $e[3] / $n), ($e[1] + 1000 * $e[4] / $n), ($e[2] + 40)) }
    }
    throw 'no drone factory made a drone (load the save again)'
}

$from = (ReadLog).Count

if ($Only -contains 'test') {
    Ask 'mevr vfx dash 8' | Write-Output
    PausedShot 'test-mid'
    Start-Sleep -Seconds 3
}

function VfxStatus {
    $line = (Ask 'mevr vfx status') -split "`n" | Where-Object { $_ -match '^power vfx: \{' } | Select-Object -First 1
    if (-not $line) { return $null }
    return ($line -replace '^power vfx: ', '') | ConvertFrom-Json
}

if ($Only -contains 'real' -or $Only -contains 'strip') {
    # The Charge for this Soldier, through the game's own SFXPowerManager.AddPower (its cheat GivePower's way; the shipped build
    # has no cheat manager).
    Ask 'mevr vfx givecharge' | Write-Output
    # The wheel's roster (read while it's held open), then the Charge equipped by the hand.
    Play 'look' @('x:1.0:5.0') 6.0 2.0
    $roster = @($script:midStatus.roster)
    $index = [Array]::FindIndex([string[]]$roster, [Predicate[string]] { param($r) $r -match 'Charge' })
    "roster ($($roster.Count)): $($roster -join ', '); Charge at $index"
    if ($index -lt 0) { throw 'the Charge is not on the wheel (the cheat did not give it)' }
    Play 'equip' @("wheel:1.0:2.4:${index}:$($roster.Count)") 4.0
    $s = Status
    "equipped: $($s.equipped) (last '$($s.last)')"
    Ask 'mevr powerwheel aimhead on' | Write-Output
    $eyes = Eyes
    $feeds = if ($Only -contains 'real') { @('off', 'on') } else { @() }
    foreach ($feed in $feeds) {
        Ask "mevr vfx feed $feed" | Write-Output
        $bring = MakeDrone $eyes
        # The arm raised and held (the lock takes), pushed along its ray 3.5 s in; the drone brought as the replay starts.
        $recording = Join-Path $out "push-$feed.mevrrec"
        & python (Join-Path $W 'tools\make-power-recording.py') $recording --seconds 9 --yaw 0 'lhand:0.5:1.0:-0.20,-0.10,-0.45' 'push:3.5' 'lrest:7.0:7.5' | Out-Null
        $started = Get-Date
        Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
        Ask $bring | Write-Output
        $wait = 3.5 - ((Get-Date) - $started).TotalSeconds
        if ($wait -gt 0) { Start-Sleep -Milliseconds ([int](1000 * $wait)) }
        PausedShot "real-feed-$feed"
        $left = 9.5 - ((Get-Date) - $started).TotalSeconds
        if ($left -gt 0) { Start-Sleep -Milliseconds ([int](1000 * $left)) }
        Tool 'replay.ps1' @('-Stop') | Out-Null
        Start-Sleep -Seconds 4   # the Charge's cooldown (6 s) runs out meanwhile
        (Status).lock | ConvertTo-Json -Compress | Write-Output
    }
    if ($Only -contains 'strip') {
        $freezeList = ($MomentList | ForEach-Object { $_.ToString('0.###', [Globalization.CultureInfo]::InvariantCulture) }) -join ' '
        Ask "mevr vfx freeze $freezeList" | Write-Output
        # Save 4's level spawns only drones, which ME2 never lets the Charge take (test only: their refusal answered yes).
        Ask 'mevr vfx chargedrones on' | Write-Output
        foreach ($feed in $StripFeeds) {
            Ask "mevr vfx feed $feed" | Write-Output
            $eyes = Eyes   # (the last charge moved Shepard to its target)
            $bring = MakeDrone $eyes
            # The arm raised and held through every frozen moment, the push 3.5 s in; the drone brought a second before it (the
            # squad's Overload kills it about 3 s after it comes).
            $recording = Join-Path $out "strip-$feed.mevrrec"
            & python (Join-Path $W 'tools\make-power-recording.py') $recording --seconds 120 --yaw 0 'lhand:0.5:1.0:-0.20,-0.10,-0.45' 'push:3.5' 'lrest:118:119' | Out-Null
            $before = (VfxStatus).freezes
            $started = Get-Date
            Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
            $wait = 2.3 - ((Get-Date) - $started).TotalSeconds
            if ($wait -gt 0) { Start-Sleep -Milliseconds ([int](1000 * $wait)) }
            Ask $bring | Write-Output
            $k = 0
            foreach ($m in $MomentList) {
                $k++
                $deadline = (Get-Date).AddSeconds($(if ($k -eq 1) { 20 } else { 10 }))
                $s = $null
                do { Start-Sleep -Milliseconds 250; $s = VfxStatus } while ((-not $s -or $s.freezes -le $before) -and (Get-Date) -lt $deadline)
                if (-not $s -or $s.freezes -le $before) { "strip ${feed}: no freeze at $m s (the cast or the dash didn't come)"; break }
                $before = $s.freezes
                Start-Sleep -Milliseconds 300
                Shot ('strip-{0}-{1:00}-{2:0.00}s' -f $feed, $k, $s.lastFreeze.at) | Write-Output
                $null = Ask 'pause'
            }
            Start-Sleep -Seconds 4
            Tool 'replay.ps1' @('-Stop') | Out-Null
            Start-Sleep -Seconds 4   # the Charge's cooldown (6 s) runs out meanwhile
        }
        Ask 'mevr vfx freeze off' | Out-Null
        Ask 'mevr vfx chargedrones off' | Out-Null
        Ask 'mevr vfx feed off' | Out-Null
    }
    Ask 'mevr powerwheel aimhead off' | Out-Null
}

$lines = ReadLog
$new = if ($lines.Count -gt $from) { $lines[$from..($lines.Count - 1)] } else { @() }
$kept = @($new | Where-Object { $_ -match '\] \[\w+\] (power vfx:|vfx:|power wheel: (cast|push|lock))' })
$kept | Set-Content -LiteralPath (Join-Path $out 'lines.txt') -Encoding utf8
$kept | Write-Output
"results: $out"

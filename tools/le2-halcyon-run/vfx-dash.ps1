# SPDX-License-Identifier: MIT
# The power VFX's dash on ME2 (research/86 sections 9.7-9.8, T59), with a stretch open (prep.ps1, launch.ps1, load.ps1; Save 4):
#   test  the console's test dash (`mevr vfx dash`): drawn, paused mid-flight for a snapshot, the pawn moved to B at the game's
#         TeleportDelay (the log's `the pawn moved to B`);
#   real  the game's own Biotic Charge on this Soldier: given by the game's cheat (`givepower <pawn> SFXPower_BioticCharge`),
#         equipped on the hand's power wheel by a replayed hand, cast by the lock and the push (powers.ps1's way) at a drone the
#         level's own factory makes and brings 10 m ahead; paused mid-dash for a snapshot, once with the feed off (the game's
#         own effect alone) and once with it on (the game's and ours). The log says whether our feed saw the cast, where it
#         landed and the clock against the game's TeleportDelay.
# Results in the stretch's session folder, vfx-dash-<time>\ (console.txt, snapshots.txt, lines.txt).
#
#   tools\le2-halcyon-run\vfx-dash.ps1 -Holder <you> [-Only test,real] [-PauseAfterMs 450]
param(
    [Parameter(Mandatory)][string]$Holder,
    [string[]]$Only = @('test', 'real'),
    [int]$PauseAfterMs = 450
)
$ErrorActionPreference = 'Stop'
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
    $factories = [regex]::Matches((Ask 'mevr instances SFXGame.SFXSeqAct_AIFactory Drone_Combat_A'), '\n\[(\d+)\] ') | ForEach-Object { $_.Groups[1].Value }
    foreach ($factory in $factories) {
        $null = Ask 'mevr instances SFXGame.SFXSeqAct_AIFactory Drone_Combat_A'
        $null = Ask "mevr activate $factory 0"
        Start-Sleep -Seconds 3
        $drones = Ask 'mevr instances SFXGame.SFXPawn_AssaultDrone'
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

if ($Only -contains 'real') {
    # The Charge for this Soldier, through the game's own cheat on the player's pawn.
    $pawns = Ask 'mevr instances SFXGame.SFXPawn_Player'
    $name = [regex]::Match($pawns, 'SFXPawn_Player_\d+').Value
    if (-not $name) { throw "no player pawn in:`n$pawns" }
    Ask "givepower $name SFXPower_BioticCharge" | Write-Output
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
    foreach ($feed in @('off', 'on')) {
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
    Ask 'mevr powerwheel aimhead off' | Out-Null
}

$lines = ReadLog
$new = if ($lines.Count -gt $from) { $lines[$from..($lines.Count - 1)] } else { @() }
$kept = @($new | Where-Object { $_ -match '\] \[\w+\] (power vfx:|vfx:|power wheel: (cast|push|lock))' })
$kept | Set-Content -LiteralPath (Join-Path $out 'lines.txt') -Encoding utf8
$kept | Write-Output
"results: $out"

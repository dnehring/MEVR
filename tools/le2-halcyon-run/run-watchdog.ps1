# SPDX-License-Identifier: MIT
# The run lock's watchdog: run-lock.ps1 -Take starts it hidden, one per lock (the owner, 2026-11-29: "a reasonable cap for how
# long a session can drive so we're not wasting time/hanging on failure"). It watches %LOCALAPPDATA%\MEVR\game-run.lock and
# ends the holder's run when
#   - the lock's deadline passes (-MaxMinutes from the take, pushed by run-lock.ps1 -Extend, never past its hard deadline), or
#   - the holder's game (a process started after the take) shows no world for -StuckMinutes on end: no-world, blocked or
#     no-frames in tools/common.ps1 Get-MevrWorldVerdict (a load that never finishes, a hung game thread, no frames).
# Ending it: stop the holder's game (only when the lock names a restore or the fake headset is on: a game started under a
# by-hand take with the fake headset off may be the owner's, and it is left alone), then run the lock's restore command (which
# releases the lock), or else turn the fake headset off if it stopped a game, release the lock, and say the holder's own
# restore was not run. It exits when the lock is released or taken by someone else. Its state: %LOCALAPPDATA%\MEVR\
# run-watchdog.json (watching, ended, tripped: why, at, what it did); every step also in run-watchdog.log.
#
#   run-watchdog.ps1 -Holder <name> [-IntervalS 20] [-StuckMinutes 10] [-Simulate]
#   -Simulate (tests): decides and logs as usual, but stops no process, runs no restore and leaves the fake headset alone; it
#   still releases the lock (the test's own, in a test's LOCALAPPDATA).
param(
    [Parameter(Mandatory)][string]$Holder,
    [double]$IntervalS = 20,
    [double]$StuckMinutes = 10,
    [switch]$Simulate
)
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\..\common.ps1"
$dir = Join-Path $env:LOCALAPPDATA 'MEVR'
$lock = Join-Path $dir 'game-run.lock'
$statePath = Join-Path $dir 'run-watchdog.json'
$logPath = Join-Path $dir 'run-watchdog.log'
$games = 'MassEffect1', 'MassEffect2', 'MassEffect3', 'MassEffectLauncher'

function Read-Lock {
    if (-not (Test-Path -LiteralPath $lock)) { return $null }
    try { return Get-Content -LiteralPath $lock -Raw | ConvertFrom-Json } catch { return $null }
}
function Log([string]$s) {
    $line = "[{0}] watchdog '{1}': {2}" -f (Get-Date -Format 's'), $Holder, $s
    try { [IO.File]::AppendAllText($logPath, $line + "`r`n", (New-Object Text.UTF8Encoding($false))) } catch {}
}
function Write-State([string]$state, [hashtable]$extra = @{}) {
    $o = [ordered]@{ state = $state; holder = $Holder; since = $script:since; pid = $PID; at = (Get-Date -Format 's') }
    foreach ($k in $extra.Keys) { $o[$k] = $extra[$k] }
    $temp = "$statePath.writing"
    try {
        [IO.File]::WriteAllText($temp, ([pscustomobject]$o | ConvertTo-Json -Depth 4), (New-Object Text.UTF8Encoding($false)))
        Move-Item -LiteralPath $temp -Destination $statePath -Force
    } catch {}
}
function Fake-HeadsetOn {
    $vrs = 'C:\Program Files (x86)\Steam\config\steamvr.vrsettings'
    try { $j = Get-Content -Raw $vrs | ConvertFrom-Json; return [bool]($j.steamvr.PSObject.Properties['forcedDriver'] -and $j.steamvr.forcedDriver -eq 'null') } catch { return $false }
}
function Holders-Games([datetime]$since) {
    # The games started after the take: the holder's (a game already running at the take was refused by the take).
    @(Get-Process -Name $games -ErrorAction SilentlyContinue | Where-Object {
        try { $_.StartTime -ge $since.AddSeconds(-5) } catch { $false }
    })
}
function Still-Ours($h) { return $h -and $h.holder -eq $Holder -and $h.since -eq $script:since }

function Trip($h, [string]$why) {
    $actions = New-Object System.Collections.Generic.List[string]
    Log "ending the run: $why"
    $since = [datetime]$h.since
    $hasRestore = [bool]($h.PSObject.Properties['restore'] -and "$($h.restore)".Trim())
    $fake = Fake-HeadsetOn
    $procs = Holders-Games $since
    $stopped = $false
    if ($procs -and ($hasRestore -or $fake)) {
        $names = ($procs | ForEach-Object { "$($_.ProcessName) ($($_.Id))" }) -join ', '
        if ($Simulate) { $actions.Add("would stop $names (simulated)") }
        else {
            $procs | Stop-Process -Force -ErrorAction SilentlyContinue
            $end = (Get-Date).AddSeconds(30)
            while ((Get-Date) -lt $end -and (Holders-Games $since)) { Start-Sleep -Seconds 1 }
            $actions.Add("stopped $names")
        }
        $stopped = $true
    } elseif ($procs) {
        $actions.Add('left the game running: no restore was given and the fake headset is off, so it may be the owner''s')
    }
    if ($hasRestore -and -not $Simulate) {
        Log "running the restore: $($h.restore)"
        $out = & powershell -NoProfile -ExecutionPolicy Bypass -Command $h.restore 2>&1 | Out-String
        $code = $LASTEXITCODE
        Log "restore exit $code`r`n$out"
        $actions.Add("ran the restore (exit $code; its output in run-watchdog.log)")
    } elseif ($hasRestore) {
        $actions.Add("would run the restore: $($h.restore) (simulated)")
    } else {
        if ($stopped -and $fake -and -not $Simulate) {
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot '..\fake-headset.ps1') -Off 2>&1 | Out-Null
            $actions.Add('turned the fake headset off')
        }
        $actions.Add('the holder''s own restore was NOT run (the take named none): its backups wait for it')
    }
    if (Still-Ours (Read-Lock)) {
        if ($hasRestore -and -not $Simulate) {
            $actions.Add('the lock is STILL held: the restore failed (see run-watchdog.log); the machine needs a look')
        } else {
            Remove-Item -LiteralPath $lock -Force -ErrorAction SilentlyContinue
            $actions.Add('released the lock')
        }
    }
    Write-State 'tripped' @{ why = $why; actions = @($actions) }
    Log ("done: " + ($actions -join '; '))
}

$first = Read-Lock
if (-not $first -or $first.holder -ne $Holder) { exit 0 }
$script:since = $first.since
# One watchdog per take: two takes a moment apart (prep.ps1's, then the runner's own) each start one before either has
# written its state (seen 2026-11-30: two "released" lines for one take). A named mutex decides; the second leaves at once.
$mutexName = 'Local\MEVR-run-watchdog-' + (("$Holder-$($first.since)") -replace '[^A-Za-z0-9-]', '_')
$script:mutex = New-Object System.Threading.Mutex($false, $mutexName)
$owned = $false
try { $owned = $script:mutex.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $owned = $true }
if (-not $owned) { exit 0 }
Write-State 'watching'
Log "watching (deadline $($first.deadline), hard $($first.hardDeadline), stuck after $StuckMinutes min with no world)"
$notDrawnSince = $null
while ($true) {
    Start-Sleep -Milliseconds ([int]($IntervalS * 1000))
    $h = Read-Lock
    if (-not (Still-Ours $h)) {
        Write-State 'ended' @{ why = 'the lock was released (or taken by someone else)' }
        Log 'the lock was released: done'
        exit 0
    }
    $now = Get-Date
    $why = $null
    if ($h.PSObject.Properties['deadline'] -and $now -gt [datetime]$h.deadline) {
        $why = "over the cap: held $([int]($now - [datetime]$h.since).TotalMinutes) min, the deadline $($h.deadline) passed (run-lock.ps1 -Extend pushes it while a run makes progress)"
    } else {
        $v = Get-MevrWorldVerdict
        $ours = $false
        if ($v.State -ne 'no-game') { $ours = @(Holders-Games ([datetime]$h.since) | Where-Object { $_.Id -eq $v.Pid }).Count -gt 0 }
        if ($ours -and $v.State -in 'no-world', 'blocked', 'no-frames') {
            if (-not $notDrawnSince) { $notDrawnSince = $now; Log "no world: $($v.State): $($v.Detail)" }
            elseif (($now - $notDrawnSince).TotalMinutes -ge $StuckMinutes) {
                $why = "stuck: no world for $([int]($now - $notDrawnSince).TotalMinutes) min ($($v.State): $($v.Detail))"
            }
        } else {
            if ($notDrawnSince) { Log "the world again after $([int]($now - $notDrawnSince).TotalSeconds) s ($($v.State))" }
            $notDrawnSince = $null
        }
    }
    if ($why) {
        Trip $h $why
        exit 0
    }
}

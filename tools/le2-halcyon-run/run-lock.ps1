# SPDX-License-Identifier: MIT
# One game run at a time on this machine, across parallel sessions and other agents: a lock file that names who runs
# the game. prep.ps1 takes it for a stretch of ME2/ME3 runs and restore.ps1 gives it back; take it by hand around any other
# game run (an LE1 run with tools/fake-headset-session.ps1, a measurement), so two runners never start the game, deploy
# into its folder or restore its saves under each other.
# It is %LOCALAPPDATA%\MEVR\game-run.lock, the convention tools/qa-le2 and tools/qa-cafeteria already follow: their runners
# refuse while any *.lock is in that folder (they hold qa-cafeteria.lock while they run), and this one refuses while any
# lock of theirs, or the game slot (tools/game-slot.ps1), is held.
#   run-lock.ps1 -Status
#   run-lock.ps1 -Take -Holder <session name> [-Note <what for>]    (fails while anyone else holds a lock)
#   run-lock.ps1 -Release -Holder <session name>
#   run-lock.ps1 -Take -Wait -Holder <session name> [-TimeoutS 7200]   (waits for the release, then takes it: run it with
#                 run_in_background and carry on until its notification, never a loop of -Status; research/93: 375 polls,
#                 10.5 h, and 1,305 -Status calls in seven weeks)
#   run-lock.ps1 -Extend -Holder <session name> [-Minutes 30]   (pushes the cap's deadline: see below)
#
# The cap (the owner, 2026-11-29: "a reasonable cap for how long a session can drive so we're not wasting time/hanging on
# failure"): a take has a deadline, -MaxMinutes (45) from the take; a holder still making progress pushes it with -Extend
# (-Minutes, 30 by default), never past -HardMinutes (120) from the take. A hidden watchdog (run-watchdog.ps1, one per lock)
# ends the run when the deadline passes, or when the holder's game shows no world for 10 minutes on end (a load that never
# finishes, a blocked game thread, no frames): it stops the game, runs the holder's -Restore command (prep.ps1 gives its
# restore.ps1 line; a take by hand may give its own), or else releases the lock and says the holder's restore was not run.
# What it did is in %LOCALAPPDATA%\MEVR\run-watchdog.json (and .log); -Status and tools\mevr-status.ps1 show it.
param(
    [switch]$Take,
    [switch]$Release,
    [switch]$Status,
    [switch]$Extend,
    [string]$Holder,
    [string]$Note = '',
    [switch]$Wait,
    [int]$TimeoutS = 7200,
    [int]$MaxMinutes = 45,
    [int]$HardMinutes = 120,
    [int]$Minutes = 30,
    [string]$Restore = '',     # a PowerShell command line the watchdog runs to put the machine back (it must release the lock)
    [switch]$NoWatchdog        # tests only: take without starting the watchdog
)
$ErrorActionPreference = 'Stop'
$dir = Join-Path $env:LOCALAPPDATA 'MEVR'
$lock = Join-Path $dir 'game-run.lock'
$slot = Join-Path $dir 'game-slot\lock.json'
$watchState = Join-Path $dir 'run-watchdog.json'

function Read-Lock {
    if (-not (Test-Path -LiteralPath $lock)) { return $null }
    return Get-Content -LiteralPath $lock -Raw | ConvertFrom-Json
}
function Other-Locks {
    @(Get-ChildItem -LiteralPath $dir -Filter '*.lock' -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -ne 'game-run.lock' })
}
function Write-LockJson($o) {
    # Replaces the lock's text through a temporary file (an -Extend: the holder already owns it).
    $temp = "$lock.writing"
    [IO.File]::WriteAllText($temp, ($o | ConvertTo-Json), (New-Object Text.UTF8Encoding($false)))
    Move-Item -LiteralPath $temp -Destination $lock -Force
}
function Read-Watch {
    if (-not (Test-Path -LiteralPath $watchState)) { return $null }
    try { return Get-Content -LiteralPath $watchState -Raw | ConvertFrom-Json } catch { return $null }
}
function Watchdog-Alive($h) {
    $w = Read-Watch
    if (-not $w -or $w.state -ne 'watching' -or $w.holder -ne $h.holder -or $w.since -ne $h.since) { return $false }
    return [bool](Get-Process -Id ([int]$w.pid) -ErrorAction SilentlyContinue)
}
function Start-Watchdog($h) {
    if ($NoWatchdog -or (Watchdog-Alive $h)) { return }
    $script = Join-Path $PSScriptRoot 'run-watchdog.ps1'
    $quotedHolder = $h.holder -replace '"', ''
    $p = Start-Process powershell -WindowStyle Hidden -PassThru -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$script`" -Holder `"$quotedHolder`""
    "watchdog started (pid $($p.Id)): the run ends at $($h.deadline) unless -Extend pushes it, or after 10 min with no world"
}
function Deadline-Text($h) {
    if (-not $h.deadline) { return 'no cap (a lock from before the cap)' }
    $left = [int](([datetime]$h.deadline) - (Get-Date)).TotalMinutes
    return "cap: the deadline $($h.deadline) ($left min left; -Extend pushes it, never past $($h.hardDeadline))"
}

$held = Read-Lock
if ($Status -or -not ($Take -or $Release -or $Extend)) {
    if ($held) {
        $age = try { [int]((Get-Date) - [datetime]$held.since).TotalMinutes } catch { '?' }
        "held by '$($held.holder)' since $($held.since) ($age min): $($held.note)"
        $dog = if (-not $held.PSObject.Properties['deadline']) { 'none (an older take)' } elseif (Watchdog-Alive $held) { 'running' }
               elseif (((Get-Date) - [datetime]$held.since).TotalSeconds -lt 10) { 'starting' } else { 'NOT running (a re-take or -Extend starts it again)' }
        "  $(Deadline-Text $held); watchdog $dog"
    } else { 'game-run.lock: free' }
    $w = Read-Watch
    if ($w -and $w.state -eq 'tripped') { "the watchdog's last stop: $($w.at): '$($w.holder)': $($w.why); $(@($w.actions) -join '; ')" }
    foreach ($o in Other-Locks) { "also held: $($o.Name) since $($o.LastWriteTime.ToString('s')) ($((Get-Content -LiteralPath $o.FullName -Raw -ErrorAction SilentlyContinue)))" }
    if (Test-Path -LiteralPath $slot) { 'also held: the game slot (tools/game-slot.ps1 status)' }
    $running = Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue
    if ($running) { 'running now: ' + (($running | ForEach-Object { "$($_.ProcessName) ($($_.Id))" }) -join ', ') }
    exit 0
}
if (-not $Holder) { throw '-Holder is required' }

# -Wait: until nobody else holds a lock, the slot or a running game, checked every 15 s; then the take below decides.
if ($Take -and $Wait) {
    $began = Get-Date; $lastSaid = [datetime]::MinValue
    while ($true) {
        $h = Read-Lock
        $busy = if ($h -and $h.holder -ne $Holder) { "held by '$($h.holder)' since $($h.since) ($($h.note))" }
                elseif (-not $h -and (Other-Locks)) { "another runner holds $((Other-Locks)[0].Name)" }
                elseif (-not $h -and (Test-Path -LiteralPath $slot)) { 'the game slot is held' }
                elseif (-not $h -and (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue)) { 'a game runs with no lock (the owner?)' }
                else { $null }
        if (-not $busy) { break }
        $waited = ((Get-Date) - $began).TotalSeconds
        if ($waited -ge $TimeoutS) { throw "still busy after $([int]$waited) s: $busy" }
        if (((Get-Date) - $lastSaid).TotalMinutes -ge 5) { "waiting ($([int]($waited / 60)) min): $busy"; $lastSaid = Get-Date }
        Start-Sleep -Seconds 15
    }
    $held = Read-Lock
}

if ($Take) {
    if ($held -and $held.holder -ne $Holder) {
        throw "the game is held by '$($held.holder)' since $($held.since) ($($held.note)): wait for its release"
    }
    if (-not $held) {
        $others = Other-Locks
        if ($others) { throw "another runner holds $($others[0].Name) (tools/qa-le2 or qa-cafeteria): wait for its release" }
        if (Test-Path -LiteralPath $slot) { throw 'the game slot is held (tools/game-slot.ps1 status): not ours to take' }
        if (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue) {
            throw 'a game or its launcher runs and nobody holds a lock: someone else (the owner, another agent) is using it'
        }
    }
    New-Item -ItemType Directory -Force $dir | Out-Null
    if (-not $held) {
        # The existence check above is advisory. CreateNew is the atomic ownership decision.
        $stream = [IO.File]::Open($lock, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::Read)
        try {
            $now = Get-Date
            $hard = [Math]::Max($MaxMinutes, $HardMinutes)
            $json = [pscustomobject]@{ holder = $Holder; since = $now.ToString('s'); note = $Note
                deadline = $now.AddMinutes($MaxMinutes).ToString('s'); hardDeadline = $now.AddMinutes($hard).ToString('s')
                extensions = 0; restore = $Restore } | ConvertTo-Json
            $bytes = [Text.Encoding]::UTF8.GetBytes($json)
            $stream.Write($bytes, 0, $bytes.Length)
            $stream.Flush()
        } finally { $stream.Dispose() }
    } else {
        # Do not replace a lock which changed while we checked it, or reset its original timestamp.
        $again = Read-Lock
        if (-not $again -or $again.holder -ne $Holder -or $again.since -ne $held.since) { throw 'Run lock changed during acquisition' }
        # A later take of the same stretch (prep.ps1 runs once per launch) keeps the stretch's deadline; it may name the restore.
        if ($Restore -and $again.PSObject.Properties['deadline'] -and $again.restore -ne $Restore) {
            $again.restore = $Restore
            Write-LockJson $again
        }
    }
    "taken by '$Holder'"
    $mine = Read-Lock
    if ($mine.PSObject.Properties['deadline']) {
        "  $(Deadline-Text $mine)"
        Start-Watchdog $mine
    }
    exit 0
}

if ($Extend) {
    if (-not $held -or $held.holder -ne $Holder) { throw "the run lock isn't held by '$Holder': nothing to extend" }
    if (-not $held.PSObject.Properties['deadline']) { 'this lock has no cap (taken before the cap): nothing to extend'; exit 0 }
    $hardAt = [datetime]$held.hardDeadline
    $want = (Get-Date).AddMinutes($Minutes)
    $new = if ($want -gt $hardAt) { $hardAt } else { $want }
    if ($new -lt [datetime]$held.deadline) { $new = [datetime]$held.deadline }   # an extension never shortens the cap
    $held.deadline = $new.ToString('s')
    $held.extensions = [int]$held.extensions + 1
    Write-LockJson $held
    "extended by '$Holder' ($($held.extensions) so far): $(Deadline-Text $held)"
    if ($want -gt $hardAt) { "  at the hard cap: restore and take a new stretch to go on" }
    Start-Watchdog $held
    exit 0
}

if ($Release) {
    if (-not $held) { 'already free'; exit 0 }
    if ($held.holder -ne $Holder) { throw "held by '$($held.holder)', not '$Holder': not released" }
    Remove-Item -LiteralPath $lock -Confirm:$false
    "released by '$Holder'"
}

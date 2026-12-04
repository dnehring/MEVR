# SPDX-License-Identifier: MIT
# The run lock's time, for runners that play many scenes in one stretch (the scene sweep, -Plays N; 2026-12-03). Dot-source it:
#
#   . tools\le2-halcyon-run\lock-budget.ps1
#   Lock-MinutesLeft -Holder <you>       minutes to the hard cap (an hour from the take; $null: the lock isn't yours or has no cap)
#   Lock-Progress -Holder <you>          a step just answered: push the deadline (run-lock.ps1 -Extend, 15 min, never past the hard
#                                        cap); quiet unless it fails
#   Lock-Room -Holder <you> -Minutes 6   $true while a step of that length still fits before the hard cap (no cap: $true)
#
# The rule (the owner, 2026-11-29; the skill sequel-run): a stretch drives the game 30 minutes from its take, -Extend while a run
# makes progress, never past an hour; the watchdog ends the run at the deadline. A runner that checks Lock-Room before each scene and
# calls Lock-Progress after each scene that played ends its stretch cleanly instead of being stopped mid-scene.
function Read-RunLock {
    $file = Join-Path $env:LOCALAPPDATA 'MEVR\game-run.lock'
    if (-not (Test-Path -LiteralPath $file)) { return $null }
    try { return (Get-Content -LiteralPath $file -Raw | ConvertFrom-Json) } catch { return $null }
}

function Lock-MinutesLeft([string]$Holder) {
    $held = Read-RunLock
    if (-not $held -or $held.holder -ne $Holder -or -not $held.PSObject.Properties['hardDeadline']) { return $null }
    return ([datetime]$held.hardDeadline - (Get-Date)).TotalMinutes
}

function Lock-Progress([string]$Holder) {
    $held = Read-RunLock
    if (-not $held -or $held.holder -ne $Holder -or -not $held.PSObject.Properties['deadline']) { return }
    $said = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'run-lock.ps1') -Extend -Holder $Holder 2>&1
    if ($LASTEXITCODE -ne 0) { Write-Host ("lock: the extension failed: " + (($said | Out-String).Trim())) }
}

function Lock-Room([string]$Holder, [double]$Minutes = 6) {
    $left = Lock-MinutesLeft $Holder
    if ($null -eq $left) { return $true }
    return $left -ge $Minutes
}

# SPDX-License-Identifier: MIT
# Ends a stretch from a finally: launch.ps1 -Stop (asked again once if it fails), then restore.ps1 whatever the stop said,
# and every failure reported at the end (2026-11-27, lane BETA5). Before, a stretch's finally ran -Stop and restore as two
# lines; when -Stop threw ("Owned game did not exit within 15 seconds") the restore never ran and the machine stayed on the
# fake headset with the run's files in place. Restore still refuses while a game runs (it never restores beneath one) and
# leaves the session and the lock open then: the report says so, and the next step is this script again once the game is gone.
#
#   try { prep.ps1 ...; launch.ps1 ...; load.ps1 ...; <checks> } finally { tools\le2-halcyon-run\finish.ps1 -Holder $h }
#   (ME3: the same mode switches as the other commands, e.g. -Game LE3 -RendererPreview)
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [switch]$DesktopDump,
    [switch]$EngineProbe,
    [switch]$EngineRequests,
    [switch]$RendererPreview,
    [switch]$RealHeadset,   # the headset tour's stretch (prep.ps1 -RealHeadset, research/113)
    [ValidateRange(1, 5)][int]$StopTries = 2
)
$ErrorActionPreference = 'Stop'
$mode = @{ Holder = $Holder; Game = $Game }
foreach ($name in 'DesktopDump', 'EngineProbe', 'EngineRequests', 'RendererPreview', 'RealHeadset') {
    if ((Get-Variable $name -ValueOnly).IsPresent) { $mode[$name] = $true }
}
$failures = New-Object Collections.Generic.List[string]
$stopped = $false
for ($try = 1; $try -le $StopTries -and -not $stopped; $try++) {
    try {
        & "$PSScriptRoot\launch.ps1" @mode -Stop
        $stopped = $true
    } catch {
        $failures.Add("stop, try ${try}: $($_.Exception.Message)")
        "finish: the stop failed (try $try of $StopTries): $($_.Exception.Message)"
        if ($try -lt $StopTries) { Start-Sleep -Seconds 5 }
    }
}
$restored = $false
try {
    & "$PSScriptRoot\restore.ps1" @mode
    $restored = $true
} catch {
    $failures.Add("restore: $($_.Exception.Message)")
    "finish: the restore failed: $($_.Exception.Message)"
}
# The session ledger (tools/session-ledger.py, research/119): every stretch's end is a tick while a ledger is open. Never fails
# the finish.
function Invoke-LedgerTick {
    $ledgerHome = if ($env:MEVR_SESSION_LEDGER) { $env:MEVR_SESSION_LEDGER } else { Join-Path $env:LOCALAPPDATA 'MEVR\session-ledger' }  # (session-ledger.py home())
    if (-not (Test-Path -LiteralPath (Join-Path $ledgerHome 'current.txt'))) { return }
    try {
        & python -I (Join-Path $PSScriptRoot '..\session-ledger.py') tick --note "finish $Game" 2>&1 | Select-Object -Last 3 | ForEach-Object { "ledger: $_" }
    } catch { "ledger: the tick failed: $($_.Exception.Message)" }
}
if ($failures.Count) {
    Invoke-LedgerTick
    $still = @(Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue | ForEach-Object { "$($_.ProcessName) $($_.Id)" })
    $text = "finish: stopped=$stopped restored=$restored; " + ($failures -join ' | ')
    if ($still.Count) { $text += " | still running: $($still -join ', ')" }
    if (-not $restored) { $text += ' | the session and the lock stay open: run finish.ps1 again once the game is gone' }
    throw $text
}
Invoke-LedgerTick
'finish: stopped and restored'

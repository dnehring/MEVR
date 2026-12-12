# SPDX-License-Identifier: MIT
# Exercise the scene runner's interlocks without a game or request files.
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\tools\le2-halcyon-run\load-common.ps1"
. "$PSScriptRoot\..\tools\le2-halcyon-run\plot-start.ps1"
function Assert-RunLock($Holder) { if ($Holder -ne 'owned' -or $case -eq 'lock') { throw 'refused' } }
function Start-Sleep { param($Seconds) }
function Steer-Note($line) {}
function Get-MevrWorldVerdict { @{State = $(if ($case -eq 'loading') {'no-world'} else {'drawn'})} }
function Get-LoadFixture { @{career='test'; file='Save_0999.pcsav'} }
function Steer-Ask($line) {
    $requests.Add($line)
    $out = switch ($line) {
        'mevr state' {
            $mode = if ($case -eq 'wheel' -or ($case -eq 'automatic' -and $requests.Contains('mevr plot set-int 4 0 2'))) {7} else {0}
            "mevr state: world World TestMap.TheWorld; pawn Pawn P; game mode $mode"
        }
        'mevr savedesc' { "mevr savedesc: career 'test' save 'Save_0999' index 999 type 0" }
        'mevr stream chunks TestScene' {
            if ($case -eq 'visible') { 'TestScene loaded=1 visible=1 shouldLoad=1 shouldShow=1' }
            else { 'TestScene loaded=0 visible=0 shouldLoad=0 shouldShow=0' }
        }
        'mevr plot int 4' { if ($case -eq 'stale') {'mevr plot: int 4 = 7'} else {'mevr plot: int 4 = 0'} }
        'mevr plot set-int 4 0 2' { if ($case -eq 'failed') {'unverified'} else {'mevr plot: verified int 4 = 2 (was 0)'} }
        'mevr stream show TestScene on' { 'TestScene: bShouldBeVisible 0 -> 1' }
        default { throw "unexpected $line" }
    }
    return "> $line`n$out"
}
foreach ($case in 'ok','automatic','lock','loading','wheel','visible','stale','failed') {
    $requests = New-Object 'Collections.Generic.List[string]'
    $failed = $false
    try { Start-PlotScene owned fixture TestMap TestScene 4 0 2 } catch { $failed = $true; $reason = $_.Exception.Message }
    if ($failed -ne ($case -notin 'ok','automatic') -or
        $requests.Contains('mevr plot set-int 4 0 2') -ne ($case -in 'ok','automatic','failed') -or
        $requests.Contains('mevr stream show TestScene on') -ne ($case -eq 'ok')) {
        throw "case $case failed ($reason), requests $requests"
    }
}
'Plot start checks passed'

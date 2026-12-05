# SPDX-License-Identifier: MIT
[CmdletBinding(DefaultParameterSetName = 'Aim')]
param(
    [Parameter(Mandatory)][string]$Holder,
    [Parameter(Mandatory, ParameterSetName = 'Aim')][ValidatePattern('^[A-Za-z0-9_]+(?:\.[A-Za-z0-9_]+)+$')][string]$Actor,
    [Parameter(Mandatory, ParameterSetName = 'Aim')][double[]]$Location,
    [Parameter(Mandatory, ParameterSetName = 'Release')][switch]$Release
)
$ErrorActionPreference = 'Stop'
$tools = Split-Path $PSScriptRoot
. "$tools/le2-halcyon-run/session-common.ps1"
. "$tools/steer-common.ps1"
$run = Read-RunSession $Holder LE2 $false $false $false $false $true
$bin = Get-MELEBinDir $run.install LE2
Assert-RunProcess (Get-Process -Name MassEffect2) $run.gameProcess (Join-Path $bin 'MassEffect2.exe')
Assert-RunLock $Holder

if ($Release) {
    $result = Steer-Ask 'mevr convo portrait-gaze off'
    if ($result -notmatch '(?m)^portrait gaze: released$') { throw $result }
    return
}

if ($Location.Count -ne 3 -or @($Location | Where-Object { [double]::IsNaN($_) -or [double]::IsInfinity($_) }).Count) {
    throw 'Give three finite world coordinates for the gaze target'
}
$state = Steer-Ask 'mevr state'
if ($state -notmatch 'game mode 0\b') { throw 'The gaze fixture requires ordinary gameplay' }
$culture = [Globalization.CultureInfo]::InvariantCulture
$coordinates = ($Location | ForEach-Object { $_.ToString('R', $culture) }) -join ' '
$pattern = '(?m)^portrait gaze: \S+ ' + [regex]::Escape($Actor) + ' target=BioLookAtTarget '
$result = Steer-Ask "mevr convo portrait-gaze $Actor $coordinates"
if ($result -notmatch $pattern) { throw $result }
Start-Sleep -Milliseconds 1200
$settled = Steer-Ask 'mevr convo portrait-gaze status'
if ($settled -notmatch $pattern) { throw $settled }
$settled

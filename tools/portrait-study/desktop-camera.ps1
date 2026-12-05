# SPDX-License-Identifier: MIT
[CmdletBinding(DefaultParameterSetName = 'Apply')]
param(
    [Parameter(Mandatory)][string]$Holder,
    [Parameter(Mandatory, ParameterSetName = 'Apply')][double[]]$Location,
    [Parameter(Mandatory, ParameterSetName = 'Apply')][ValidateRange(-360, 360)][double]$Yaw,
    [Parameter(ParameterSetName = 'Apply')][ValidateRange(-89, 89)][double]$Pitch = 0,
    [Parameter(ParameterSetName = 'Apply')][ValidateRange(10, 100)][double]$Fov = 40,
    [Parameter(Mandatory, ParameterSetName = 'Off')][switch]$Off
)
$ErrorActionPreference = 'Stop'
$tools = Split-Path $PSScriptRoot
. "$tools/le2-halcyon-run/session-common.ps1"
. "$tools/common.ps1"
$run = Read-RunSession $Holder LE2 $false $false $false $false $true
$bin = Get-MELEBinDir $run.install LE2
$game = Get-Process -Name MassEffect2
Assert-RunProcess $game $run.gameProcess (Join-Path $bin 'MassEffect2.exe')
Assert-RunLock $Holder
$requestName = 'desktop-portrait.request'
$requestPath = Join-Path $MevrDataDir $requestName

if ($Off) {
    if (Test-Path -LiteralPath $requestPath) {
        $activePid = ((Get-Content -LiteralPath $requestPath -Raw).Trim() -split '\s+')[0]
        if ($activePid -ne [string]$game.Id) { throw 'The desktop portrait request belongs to another process' }
        Remove-Item -LiteralPath $requestPath
    }
    return
}

if ($Location.Count -ne 3 -or @($Location | Where-Object { [double]::IsNaN($_) -or [double]::IsInfinity($_) }).Count) {
    throw 'Give three finite world coordinates'
}
$revision = Get-Random -Minimum 1 -Maximum ([int]::MaxValue)
$yawUnits = [int][Math]::Round($Yaw * 65536 / 360)
$pitchUnits = [int][Math]::Round($Pitch * 65536 / 360)
$culture = [Globalization.CultureInfo]::InvariantCulture
$line = [string]::Format($culture, '{0} {1} {2:R} {3:R} {4:R} {5} {6} {7:R}',
    @([object]$game.Id, $revision, $Location[0], $Location[1], $Location[2], $yawUnits, $pitchUnits, $Fov))
$null = Write-MevrRequest $requestName $line
$log = Get-RunRendererLog LE2
$number = '([-+]?[0-9]+(?:\.[0-9]+)?)'
$pattern = "\[DesktopPortrait\] revision=$revision loc=\($number $number $number\) yaw=$number pitch=$number fov=$number aspect=$number"
$deadline = [DateTime]::UtcNow.AddSeconds(12)
try {
    do {
        if (Test-Path -LiteralPath $log) {
            $render = [regex]::Match((Read-RunLog $log), $pattern)
            if ($render.Success) { break }
        }
        Start-Sleep -Milliseconds 200
    } while ([DateTime]::UtcNow -lt $deadline -and !$game.HasExited)
    if (!$render -or !$render.Success) { throw 'LE2 did not report a rendered desktop portrait camera' }
    $measured = @(1..7 | ForEach-Object { [double]::Parse($render.Groups[$_].Value, $culture) })
    $yawError = [Math]::Abs((($measured[3] - $Yaw + 900) % 360) - 180)
    if ([Math]::Abs($measured[0] - $Location[0]) -gt 0.025 -or [Math]::Abs($measured[1] - $Location[1]) -gt 0.025 -or
        [Math]::Abs($measured[2] - $Location[2]) -gt 0.025 -or $yawError -gt 0.02 -or
        [Math]::Abs($measured[4] - $Pitch) -gt 0.02 -or [Math]::Abs($measured[5] - $Fov) -gt 0.05) {
        throw "Rendered camera did not match the request. $($render.Value)"
    }
    [pscustomobject]@{ game = 'LE2'; pid = $game.Id; revision = $revision; location = $measured[0..2];
        yaw = $measured[3]; pitch = $measured[4]; horizontalFov = $measured[5]; aspect = $measured[6];
        renderer = $render.Value }
} catch {
    if (Test-Path -LiteralPath $requestPath) { Remove-Item -LiteralPath $requestPath }
    throw
}

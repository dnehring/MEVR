# SPDX-License-Identifier: MIT
# Run inside an existing protected, on-foot Ilos session with full-eye SR and
# [Stereo.LE1] dlssSrWalkCapture=1. Use one fresh game process per resolution.
param([Parameter(Mandatory)][string]$Holder, [Parameter(Mandatory)][string]$OutputDirectory,
      [string]$Python='python')
$ErrorActionPreference='Stop'
$toolsDir=Split-Path -Parent $PSScriptRoot
$data=Join-Path $env:LOCALAPPDATA 'MEVR'
function Assert-Owner {
    $lock=Get-Content -Raw -LiteralPath (Join-Path $data 'game-run.lock') | ConvertFrom-Json
    if ($lock.holder -ne $Holder) { throw 'The active game slot has a different owner.' }
}
function Get-LocationSample {
    $answer=(& "$toolsDir/console.ps1" 'mevr loc') -join ' '
    if ($answer -notmatch 'loc ([-\d.]+) ([-\d.]+) ([-\d.]+) rot') { throw 'Missing pawn location.' }
    [pscustomobject]@{seconds=$timer.Elapsed.TotalSeconds; x=[double]$Matches[1]; y=[double]$Matches[2]; z=[double]$Matches[3]}
}
Assert-Owner
$game=Get-Process MassEffect1
$status=Get-Content -Raw -LiteralPath "$data/testloop.status" | ConvertFrom-Json
if ($status.world.pid -ne $game.Id -or $status.firstPerson.semanticMode -ne 'onFoot' -or $status.replaying) {
    throw 'Expected an idle on-foot LE1 session.'
}
$capture=Join-Path "$data/sr-walk" $game.Id
if ((Test-Path -LiteralPath $capture) -or (Test-Path -LiteralPath $OutputDirectory)) {
    throw 'A fresh process and new output directory are required for one independent walk.'
}
$out=New-Item -ItemType Directory -Path $OutputDirectory
$route=Join-Path $out.FullName 'route.mevrrec'
& $Python "$toolsDir/make-walk-recording.py" $route 2 90 --plan 'stand:2,forward:3,strafe right:2,back+sweep:3,strafe left+sweep:2,stand:3' --hands view --stick 0.65 --sweep '0.55:0.14' --eye-height 0 --stand-eye 1.65
if ($LASTEXITCODE) {throw 'Could not generate the walk.'}
$timer=[Diagnostics.Stopwatch]::new()
$positions=@(Get-LocationSample)
try {
    $timer.Start()
    & "$toolsDir/replay.ps1" -Path $route -Inputs
    foreach ($phase in 4,6,9,12,15) {
        while ($timer.Elapsed.TotalSeconds -lt $phase) { Start-Sleep -Milliseconds 50 }
        Assert-Owner
        $positions+=Get-LocationSample
    }
} finally {
    Assert-Owner
    & "$toolsDir/replay.ps1" -Stop
}
$positions | Export-Csv -LiteralPath (Join-Path $out.FullName 'positions.csv') -NoTypeInformation
$deadline=(Get-Date).AddSeconds(12)
do {
    Start-Sleep -Milliseconds 250
    $status=Get-Content -Raw -LiteralPath "$data/testloop.status" | ConvertFrom-Json
    $samples=@(Import-Csv -LiteralPath "$capture/frames.csv" -ErrorAction SilentlyContinue)
} while (($status.replaying -or !$samples -or [int]$samples[-1].elapsedMs -lt 14000) -and (Get-Date) -lt $deadline)
if (!$samples -or [int]$samples[-1].elapsedMs -lt 14000) { throw 'Missing a full stereo walk.' }
foreach ($file in 'eyes.csv','frames.csv','eyes.raw') {
    Copy-Item -LiteralPath (Join-Path $capture $file) -Destination $out.FullName
}
$eyes=@(Import-Csv -LiteralPath (Join-Path $out.FullName 'eyes.csv'))
[long]$stride=0
foreach ($eye in $eyes) { $stride+=[long]$eye.width*[long]$eye.height*[long]$eye.bytesPerPixel }
if ($eyes.Count -ne 2 -or (Get-Item (Join-Path $out.FullName 'eyes.raw')).Length -ne $stride*$samples.Count) {
    throw 'The recorded eye pair is incomplete.'
}
$moved=$positions | Where-Object { [Math]::Pow($_.x-$positions[0].x,2)+[Math]::Pow($_.y-$positions[0].y,2) -gt 10000 }
if (!$moved) { throw 'The recorded input did not move the pawn at least 100 world units.' }
Write-Output "$($samples.Count) stereo samples in $($out.FullName)"

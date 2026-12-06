# SPDX-License-Identifier: MIT
# Capture one stereo/AFW run of the same Freedom's Progress save and tracked pistol sweep.
param(
    [Parameter(Mandatory)][string]$BuildDir,
    [Parameter(Mandatory)][string]$Output,
    [ValidateSet(0, 1, 2, 3, 4)][int]$Mode = 0,
    [string]$Python = 'python',
    [string]$Recording,
    [ValidatePattern('^\d{3,4}x\d{3,4}$')][string]$RenderSize,
    [ValidateRange(0, 256)][int]$GuardPixels = 0,
    [ValidateRange(0, 7200)][int]$WaitSeconds = 0
)

$ErrorActionPreference = 'Stop'
if ($GuardPixels -and (-not $RenderSize -or $Mode -lt 3)) { throw '-GuardPixels requires -RenderSize and hybrid mode 3 or 4' }
$tools = Split-Path $PSScriptRoot -Parent
. (Join-Path $tools 'common.ps1')
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path
$cache = Join-Path $BuildDir 'CMakeCache.txt'
if ($Mode -ne 0 -and (!(Test-Path -LiteralPath $cache) -or
    !(Select-String -LiteralPath $cache -Pattern '^MEVR_EXPERIMENTAL_AFW:BOOL=ON$' -Quiet))) {
    throw 'AFW modes 1 through 4 require a build configured with -DMEVR_EXPERIMENTAL_AFW=ON.'
}
$Output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $Output) { throw "Pick a new capture directory. It already exists: $Output" }
New-Item -ItemType Directory -Path $Output | Out-Null
$holder = "afw-$Mode-$(Get-Date -Format 'HHmmss')"
$snapshotDir = Join-Path $MevrDataDir 'snapshots'
$perfDir = Join-Path $MevrDataDir 'perf'

function Invoke-Step([string]$File, [string[]]$Arguments) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File $File @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$(Split-Path $File -Leaf) failed with exit $LASTEXITCODE" }
}

& $Python (Join-Path $tools 'motion-probe\make-poses.py') $Output
if ($LASTEXITCODE -ne 0) { throw 'Could not create the control and sweep recordings' }
if ($Recording) {
    Copy-Item -LiteralPath (Resolve-Path -LiteralPath $Recording).Path -Destination (Join-Path $Output 'input.mevrrec')
    $Recording = Join-Path $Output 'input.mevrrec'
} else {
    $Recording = Join-Path $Output 'sweep-hand.mevrrec'
}
$before = Get-Date
$bin = $null
try {
    if ($WaitSeconds) {
        $restore = (Join-Path $PSScriptRoot 'restore.ps1') -replace "'", "''"
        Invoke-Step (Join-Path $PSScriptRoot 'run-lock.ps1') @('-Take', '-Wait', '-Holder', $holder, '-TimeoutS',
            "$WaitSeconds", '-Note', 'ME2 AFW gun sweep', '-Restore', "& '$restore' -Holder '$holder' -Game LE2")
    }
    Invoke-Step (Join-Path $PSScriptRoot 'prep.ps1') @('-Holder', $holder, '-BuildDir', $BuildDir, '-Tag', $holder, '-KeepRunData')
    $bin = Get-MELEBinDir (Find-MELEInstall).Root LE2
    $ini = Join-Path $bin 'ASI\LE2MEVR.ini'
    $settings = [IO.File]::ReadAllText($ini) -replace '(?m)^\[Debug\]\r?$', "[Debug]`r`nrequests = 1`r"
    [IO.File]::WriteAllText($ini, $settings + "`r`n[Stereo]`r`nalternateFrameWarp = $Mode`r`nalternateFrameWarpGuard = $GuardPixels`r`n")
    $rendererIni = Join-Path $bin 'MELE2VR.ini'
    if ($RenderSize) {
        $width, $height = $RenderSize -split 'x'
        if ($GuardPixels) { $width = ([int]$width + 2 * $GuardPixels).ToString() }
        $renderer = [IO.File]::ReadAllText($rendererIni) -replace '(?m)^RenderW=\d+', "RenderW=$width" `
            -replace '(?m)^RenderH=\d+', "RenderH=$height"
        [IO.File]::WriteAllText($rendererIni, $renderer)
        Invoke-Step (Join-Path $tools 'vr-game-settings.ps1') @('-Game', 'LE2', '-ResX', $width, '-ResY', $height)
    }
    Copy-Item -LiteralPath $ini -Destination (Join-Path $Output 'host-settings.ini')
    Copy-Item -LiteralPath $rendererIni -Destination (Join-Path $Output 'renderer-settings.ini')
    Invoke-Step (Join-Path $PSScriptRoot 'launch.ps1') @('-Holder', $holder)
    Invoke-Step (Join-Path $PSScriptRoot 'load.ps1') @('-Holder', $holder)
    Invoke-Step (Join-Path $tools 'replay.ps1') @('-Path', $Recording, '-Loop', '-Inputs', '-Fovs')
    Start-Sleep -Seconds 2
    Invoke-Step (Join-Path $tools 'console.ps1') @('mevr weapon pistol', '-TimeoutSeconds', '12')
    Start-Sleep -Seconds 4
    Invoke-Step (Join-Path $tools 'perf-probe.ps1') @('-Seconds', '12', '-Tag', $holder) |
        Tee-Object -FilePath (Join-Path $Output 'perf.txt')
    Invoke-Step (Join-Path $tools 'snapshot.ps1') @('-FirstPerson', 'status', '-Count', '12', '-Interval', '0.17', '-Tag', $holder) |
        Tee-Object -FilePath (Join-Path $Output 'snapshots.txt')
    Invoke-Step (Join-Path $tools 'replay.ps1') @('-Stop')
} finally {
    try {
        if ($bin) {
            $gameLog = Join-Path $bin 'Logs\LE2MEVR.log'
            if (Test-Path -LiteralPath $gameLog) { Copy-Item -LiteralPath $gameLog -Destination $Output }
            $rendererLog = Join-Path $env:LOCALAPPDATA 'MELE2VR\MELE2VR_Log.txt'
            if (Test-Path -LiteralPath $rendererLog) { Copy-Item -LiteralPath $rendererLog -Destination $Output }
        }
        Get-ChildItem -LiteralPath $perfDir -File -ErrorAction SilentlyContinue |
            Where-Object { $_.LastWriteTime -ge $before -and $_.Name -like "*$holder*" } |
            Copy-Item -Destination $Output
        foreach ($receipt in (Get-ChildItem -LiteralPath $snapshotDir -File -Filter '*.json' -ErrorAction SilentlyContinue |
                Where-Object LastWriteTime -ge $before)) {
            if ((Get-Content -LiteralPath $receipt.FullName -Raw | ConvertFrom-Json).tag -ne $holder) { continue }
            Get-ChildItem -LiteralPath $snapshotDir -File -Filter "$($receipt.BaseName)*" |
                Copy-Item -Destination $Output
        }
    } finally {
        $lock = Join-Path $MevrDataDir 'game-run.lock'
        if ((Test-Path -LiteralPath $lock) -and (Get-Content -LiteralPath $lock -Raw | ConvertFrom-Json).holder -eq $holder) {
            $session = Join-Path $MevrDataDir 'sessions\le2-current.json'
            if ((Test-Path -LiteralPath $session) -and (Get-Content -LiteralPath $session -Raw | ConvertFrom-Json).holder -eq $holder) {
                Invoke-Step (Join-Path $PSScriptRoot 'finish.ps1') @('-Holder', $holder)
            } else {
                Invoke-Step (Join-Path $PSScriptRoot 'run-lock.ps1') @('-Release', '-Holder', $holder)
            }
        }
    }
}

# SPDX-License-Identifier: MIT
# Protected physical-headset follow-up to afw-sweep.ps1. No null driver or input replay.
[CmdletBinding(DefaultParameterSetName = 'Capture')]
param(
    [Parameter(ParameterSetName = 'Capture')][string]$BuildDir,
    [Parameter(ParameterSetName = 'Capture')][string]$Save,
    [Parameter(ParameterSetName = 'Capture')][ValidateRange(5, 120)][int]$WarmupSeconds = 15,
    [Parameter(ParameterSetName = 'Capture')][ValidateRange(10, 180)][int]$Seconds = 45,
    [Parameter(ParameterSetName = 'Analyze', Mandatory)][string]$AnalyzeLog,
    [string]$Output
)

$ErrorActionPreference = 'Stop'

function Get-AfwWindows([string]$Log, [datetime]$After = [datetime]::MinValue, [datetime]$Before = [datetime]::MaxValue) {
    $pattern = '^(?<time>\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{3}).*\[AFW-HEADSET\] stillHybrid=(?<sh>\d+) stillStereo=(?<ss>\d+) stillOther=(?<so>\d+) movingHybrid=(?<mh>\d+) movingStereo=(?<ms>\d+) movingOther=(?<mo>\d+)$'
    foreach ($line in $Log -split '\r?\n') {
        if ($line -notmatch $pattern) { continue }
        $stamp = [datetime]::ParseExact($Matches.time, 'yyyy-MM-dd HH:mm:ss.fff', [Globalization.CultureInfo]::InvariantCulture)
        if ($stamp -le $After -or $stamp -gt $Before) { continue }
        [pscustomobject]@{ time = $stamp.ToString('yyyy-MM-dd HH:mm:ss.fff'); stillHybrid = [int]$Matches.sh;
            stillStereo = [int]$Matches.ss; stillOther = [int]$Matches.so; movingHybrid = [int]$Matches.mh;
            movingStereo = [int]$Matches.ms; movingOther = [int]$Matches.mo }
    }
}

function Write-AfwReport([object[]]$Windows, [string]$Directory) {
    if (-not $Windows.Count) { throw 'No complete AFW gameplay windows. Check the renderer log for the headset session and render mode.' }
    $Windows | Export-Csv -LiteralPath (Join-Path $Directory 'windows.csv') -NoTypeInformation
    $metrics = @{}
    foreach ($motion in 'still', 'moving') {
        $hybrid = ($Windows | Measure-Object "${motion}Hybrid" -Sum).Sum
        $stereo = ($Windows | Measure-Object "${motion}Stereo" -Sum).Sum
        $other = ($Windows | Measure-Object "${motion}Other" -Sum).Sum
        $total = $hybrid + $stereo + $other
        $metrics[$motion] = [ordered]@{ frames = $total; hybrid = $hybrid; renderedStereo = $stereo; other = $other;
            stereoPercent = if ($total) { [math]::Round(100.0 * $stereo / $total, 2) } }
    }
    $report = [ordered]@{ windows = $Windows.Count; firstWindowEnd = $Windows[0].time; lastWindowEnd = $Windows[-1].time;
        headMotion = 'At least 0.4 mm translation or 0.1 degrees rotation between submits';
        denominator = 'Successful, eligible on-foot world submits. Other includes recovery or held frames.';
        moving = $metrics.moving; belowMotionThreshold = $metrics.still }
    $report | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $Directory 'summary.json') -Encoding UTF8
    if (-not $metrics.moving.frames) { Write-Warning 'No eligible frames crossed the head-motion threshold.' }
    $report | ConvertTo-Json -Depth 4
}

if (-not $Output) { $Output = Join-Path $PSScriptRoot ("..\..\scratch\afw\headset-" + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
$Output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $Output) { throw "Pick a new output directory: $Output already exists" }
if ($PSCmdlet.ParameterSetName -eq 'Analyze') {
    $windows = @(Get-AfwWindows ([IO.File]::ReadAllText((Resolve-Path -LiteralPath $AnalyzeLog).Path)))
    New-Item -ItemType Directory -Path $Output | Out-Null
    Write-AfwReport $windows $Output
    return
}

. "$PSScriptRoot\session-common.ps1"
. "$PSScriptRoot\..\common.ps1"
$holder = 'afw-headset-' + (Get-Date -Format 'HHmmss')
if (-not $BuildDir) { $BuildDir = Join-Path $PSScriptRoot '..\..\build-afw-live' }
$cache = Join-Path $BuildDir 'CMakeCache.txt'
if (!(Test-Path -LiteralPath $cache) -or
    !(Select-String -LiteralPath $cache -Pattern '^MEVR_EXPERIMENTAL_AFW:BOOL=ON$' -Quiet)) {
    throw 'Configure the ME2 test build with -DMEVR_EXPERIMENTAL_AFW=ON.'
}
$plugin = Get-Item -LiteralPath (Join-Path $BuildDir 'Release\LE2MEVR.asi')
$data = Join-Path $env:LOCALAPPDATA 'MEVR'
$sharedIni = Join-Path $data 'settings.ini'
$rendererLog = Get-RunRendererLog LE2
$lock = Join-Path $data 'game-run.lock'
$current = (Get-RunNames LE2).current
$install = (Find-MELEInstall).Root
$bin = Get-MELEBinDir $install LE2
$hostIni = Join-Path $bin 'ASI\LE2MEVR.ini'
$rendererIni = Join-Path $bin 'MELE2VR.ini'
$gamerIni = Join-Path $install 'Game\ME2\BioGame\Config\GamerSettings.ini'
if (Test-Path -LiteralPath (Join-Path $data 'fake-headset\undo.json')) { throw 'The null headset is active. End that session before using the physical headset.' }
if (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue) { throw 'Close the existing game before starting the protected headset test.' }
New-Item -ItemType Directory -Path $Output | Out-Null

function Invoke-AfwStep([string]$Path, [string[]]$Arguments) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File $Path @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$(Split-Path $Path -Leaf) exited $LASTEXITCODE" }
}

Add-Type -Namespace MevrAfwHeadset -Name Ini -MemberDefinition @'
[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
[return: MarshalAs(UnmanagedType.Bool)]
public static extern bool WritePrivateProfileStringW(string section, string key, string value, string file);
[DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
public static extern uint GetPrivateProfileIntW(string section, string key, int fallback, string file);
'@
function Set-AfwIni([string]$File, [string]$Section, [string]$Key, [string]$Value) {
    if (-not [MevrAfwHeadset.Ini]::WritePrivateProfileStringW($Section, $Key, $Value, $File)) {
        throw "Could not write [$Section] $Key in $File"
    }
}

$restore = $false
try {
    Invoke-AfwStep "$PSScriptRoot\prep.ps1" @('-Holder', $holder, '-RealHeadset', '-KeepRunData', '-Tag', $holder)
    $restore = $true
    $usesShared = [MevrAfwHeadset.Ini]::GetPrivateProfileIntW('Debug', 'shared', 1, $hostIni) -ne 0
    if ($usesShared -and (Test-Path -LiteralPath $sharedIni)) {
        Copy-Item -LiteralPath $sharedIni -Destination $hostIni -Force
    }
    Set-AfwIni $hostIni 'Debug' 'shared' '0'
    Set-AfwIni $hostIni 'Debug.LE2' 'requests' '1'
    Set-AfwIni $hostIni 'Display.LE2' 'eyeSizeSet' '1'
    Set-AfwIni $hostIni 'Stereo.LE2' 'alternateFrameWarp' '4'
    Set-AfwIni $hostIni 'Stereo.LE2' 'dlssSr' '0'
    Set-AfwIni $hostIni 'Stereo.LE2' 'submitDepth' '0'
    Set-AfwIni $hostIni 'Stereo.LE2' 'temporalJitter' '0'
    Set-AfwIni $hostIni 'Upscale.LE2' 'method' 'off'
    Set-AfwIni $rendererIni 'VR' 'Mode' '4'
    Set-AfwIni $rendererIni 'VR' 'RenderW' '2500'
    Set-AfwIni $rendererIni 'VR' 'RenderH' '2500'
    Set-AfwIni $gamerIni 'SystemSettings' 'ResX' '2500'
    Set-AfwIni $gamerIni 'SystemSettings' 'ResY' '2500'
    Copy-Item -LiteralPath $plugin.FullName -Destination (Join-Path $bin 'ASI\LE2MEVR.asi') -Force

    $activeRuntime = Get-ItemPropertyValue 'HKCU:\SOFTWARE\Khronos\OpenXR\1' -Name ActiveRuntime -ErrorAction SilentlyContinue
    if (-not $activeRuntime) {
        $activeRuntime = Get-ItemPropertyValue 'HKLM:\SOFTWARE\Khronos\OpenXR\1' -Name ActiveRuntime -ErrorAction SilentlyContinue
    }
    if (($activeRuntime -like '*\steamxr_win64.json') -and -not (Get-Process vrserver -ErrorAction SilentlyContinue)) {
        Start-Process 'steam://rungameid/250820' -WindowStyle Hidden
        $deadline = (Get-Date).AddSeconds(45)
        do {
            Start-Sleep -Seconds 1
            $vr = Get-Process vrserver -ErrorAction SilentlyContinue
        } until ($vr -or (Get-Date) -ge $deadline)
        if (-not $vr) { throw 'SteamVR did not start for the physical headset.' }
    }
    $previousLog = if (Test-Path -LiteralPath $rendererLog) { Read-RunLog $rendererLog } else { '' }
    $lastLaunch = Get-Date
    Invoke-AfwStep "$PSScriptRoot\launch.ps1" @('-Holder', $holder, '-RealHeadset')
    $load = @('-Holder', $holder, '-RealHeadset')
    if ($Save) { $load += @('-Save', $Save) }
    Invoke-AfwStep "$PSScriptRoot\load.ps1" $load
    Invoke-AfwStep "$PSScriptRoot\..\console.ps1" @('mevr weapon pistol', '-TimeoutSeconds', '12')

    $marker = '[AFW-HEADSET] mode=4 render=2500x2500 submit=2500x2500'
    if (-not (Test-RunFreshMarker $rendererLog $previousLog $lastLaunch $marker)) {
        throw 'The physical session did not confirm AFW mode 4 with 2500x2500 render and submit sizes.'
    }
    Write-Host "ME2 is ready. In $WarmupSeconds seconds, move your pistol with your head still for a few seconds, then turn or lean while you keep moving the pistol. Capture duration is $Seconds seconds."
    Start-Sleep -Seconds $WarmupSeconds
    $start = Get-Date
    $end = $start.AddSeconds($Seconds)
    Write-Host "Recording AFW fallback at $($start.ToString('HH:mm:ss'))"
    Start-Sleep -Seconds $Seconds
    $captured = Read-RunLog $rendererLog
    [IO.File]::WriteAllText((Join-Path $Output 'MELE2VR_Log.txt'), $captured)
    # Exclude the first sample that can contain frames from before the cue.
    $windows = @(Get-AfwWindows $captured $start $end | Select-Object -Skip 1)
    Write-AfwReport $windows $Output
    "AFW report saved in $Output"
} finally {
    if ($restore -or ((Test-Path -LiteralPath $current) -and (Get-Content -LiteralPath $current -Raw | ConvertFrom-Json).holder -eq $holder)) {
        Invoke-AfwStep "$PSScriptRoot\finish.ps1" @('-Holder', $holder, '-RealHeadset')
    } elseif ((Test-Path -LiteralPath $lock) -and (Get-Content -LiteralPath $lock -Raw | ConvertFrom-Json).holder -eq $holder) {
        Invoke-AfwStep "$PSScriptRoot\run-lock.ps1" @('-Release', '-Holder', $holder)
    }
}

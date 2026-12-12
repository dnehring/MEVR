# SPDX-License-Identifier: MIT
# The fake headset: SteamVR's null driver standing in for the real one, so the game runs its full VR path (two
# Stereo 2 renders a frame, 90 Hz pacing, every probe) with nobody in the headset (research/35, "Setup for measuring
# without the headset").
#
#   tools/fake-headset.ps1 -On        null driver on, the real driver off, standby disabled; SteamVR restarted
#   tools/fake-headset.ps1 -Off       the keys -On set put back as they were (undo.json), nothing else touched; SteamVR stopped
#                                     (until 2026-11-10 it copied the first -On's backup of the whole file back: weeks old
#                                     by then, without the owner's new headset driver's section)
#   tools/fake-headset.ps1 -Status    what the files say now
#
# Edits (JSON, backed up next to this script's data in %LOCALAPPDATA%\MEVR\fake-headset\ before the first change):
#   SteamVR\drivers\null\resources\settings\default.vrsettings: driver_null.enable, renderWidth/Height (the PS VR2's eye
#     size 2824x2880), displayFrequency 90, windowWidth/Height 1920x1080
#   Steam\config\steamvr.vrsettings: steamvr.forcedDriver = "null", steamvr.activateMultipleDrivers = false,
#     driver_playstation_vr2.enable = false, power.pauseCompositorOnStandby = false, power.turnOffScreensTimeout = 36000
#     (without the power keys the null headset goes to standby 5 s after each wake and the session never leaves READY).
#   Steam\config\chaperone_info.vrchap: universe "2", with the tracked head 1.7526 m (5'9") above the floor.
#     Without it the chaperone's calibration state is 201 (universe uninitialised) and vrmonitor launches room setup the
#     first time the universe appears after a SteamVR start; room setup is a scene app, so vrserver sends the running
#     scene app (the game) a Quit event and KILLS it 5 s later ("Kill process MassEffect1 because it didn't quit in
#     time"; the game died at the title with no crash record, 2026-10-27 19:45, 22:35 and 22:36). A second launch
#     survived because the game then evicted room setup (which exits at once with no real headset).
# The game must not be running while the driver changes.
#
# -Driver mevrfake (research/125): our own SteamVR driver (tools/fake-headset-driver) instead of the null driver. It runs in
# driver direct mode with a clock for a vsync, so a session holds 90 Hz with nobody at the machine, where the null driver
# presents through a desktop window and falls to 31 fps (gotchas/fake-headset-thirty-fps-gpu-idle-clock).
# -HeadsetProfile (alias -Profile) names a headset: psvr2, quest3-steamvr, beyond (the driver folder's resources\profiles).
# The built folder (<build>\mevrfake, CMake
# target mevr-fake-headset) is copied to %LOCALAPPDATA%\MEVR\fake-headset\driver\mevrfake and registered with
# vrpathreg; -Off unregisters it and puts driver_mevrfake's keys back. -Width/-Height are the null driver's only.
# -VsyncEvents: the driver also sends SteamVR a vsync event at each vsync (driver_mevrfake.vsyncEvents; README "Settings").
# -GpuLoadMs: extra GPU work at each present, standing in for a wired headset's runtime holding the GPU (driver_mevrfake.gpuLoadMs);
# -SetGpuLoadMs <ms> alone changes the running driver's load live (gpuload.request), so one launch alternates loads.
# -LatePolicy hold|adaptive|free, -ReportAsync, -AppThrottling: tried to let a late app run at its own rate as SteamVR's own
# direct mode does; none changes anything (SteamVR 2.19.6 holds a late frame itself in driver direct mode; research/125
# "Late frames"). Kept as the record of what was tried.
param([switch]$On, [switch]$Off, [switch]$Status, [int]$Width = 2824, [int]$Height = 2880,
      [ValidateRange(0.5, 2.5)][double]$HeadHeightM = 1.7526,
      [string]$SteamRoot = 'C:\Program Files (x86)\Steam', [string]$SteamVRRoot = '',
      [string]$BackupDirectory = '', [int]$AppResolutionScale = 0, [switch]$FixedRenderScale,
      [ValidateSet('null', 'mevrfake')][string]$Driver = 'null', [Alias('Profile')][string]$HeadsetProfile = 'psvr2', [string]$DriverBuild = '',
      [switch]$VsyncEvents, [ValidateSet('hold', 'adaptive', 'free')][string]$LatePolicy = 'hold',
      [ValidateRange(0, 20)][double]$GpuLoadMs = 0, [switch]$ReportAsync, [switch]$AppThrottling,
      [ValidateRange(-1, 20)][double]$SetGpuLoadMs = -1)
$ErrorActionPreference = 'Stop'
if ($SetGpuLoadMs -ge 0) {
    $dir = Join-Path $env:LOCALAPPDATA 'MEVR\fake-headset'
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $tmp = Join-Path $dir 'gpuload.request.tmp'   # written aside and moved in: the driver never reads half a file
    [IO.File]::WriteAllText($tmp, $SetGpuLoadMs.ToString([Globalization.CultureInfo]::InvariantCulture))
    Move-Item -LiteralPath $tmp -Destination (Join-Path $dir 'gpuload.request') -Force
    "Requested: gpu load $SetGpuLoadMs ms a present"
    exit 0
}

$steam = $SteamRoot
if (-not $SteamVRRoot) { $SteamVRRoot = Join-Path $steam 'steamapps\common\SteamVR' }
$nullSettings = Join-Path $SteamVRRoot 'drivers\null\resources\settings\default.vrsettings'
$vrSettings = Join-Path $steam 'config\steamvr.vrsettings'
$chaperone = Join-Path $steam 'config\chaperone_info.vrchap'
$vrStartup = Join-Path $SteamVRRoot 'bin\win64\vrstartup.exe'
$backupDir = if ($BackupDirectory) { $BackupDirectory } else { Join-Path $env:LOCALAPPDATA 'MEVR\fake-headset' }
$nullUniverse = '2'   # the null driver's chaperone universe ("Update ZeroPose for the chaperone universe 2" in vrserver.txt)
$modIni = Join-Path $steam 'steamapps\common\Mass Effect Legendary Edition\Game\ME1\Binaries\Win64\ASI\LE1MEVR.ini'
$vrpathreg = Join-Path $SteamVRRoot 'bin\win64\vrpathreg.exe'
# Our driver's installed copy: one fixed place, so a rebuild never meets a DLL SteamVR holds and -Off knows what to unregister.
$fakeDriverDir = Join-Path $env:LOCALAPPDATA 'MEVR\fake-headset\driver\mevrfake'
function Find-DriverBuild {
    if ($DriverBuild) { return $DriverBuild }
    $repo = Split-Path $PSScriptRoot -Parent
    foreach ($tree in 'build', 'build-trilogy', 'build-mono') {
        $d = Join-Path $repo "$tree\mevrfake"
        if (Test-Path -LiteralPath (Join-Path $d 'bin\win64\driver_mevrfake.dll')) { return $d }
    }
    throw "no built mevrfake driver under $repo\build*\mevrfake: build the CMake target mevr-fake-headset"
}
function Test-DriverRegistered {
    $paths = Join-Path $env:LOCALAPPDATA 'openvr\openvrpaths.vrpath'
    if (-not (Test-Path -LiteralPath $paths)) { return $false }
    $p = Get-Content -LiteralPath $paths -Raw | ConvertFrom-Json
    return [bool]($p.external_drivers | Where-Object { $_ -and ((Resolve-Path -LiteralPath $_ -ErrorAction SilentlyContinue).Path -eq $fakeDriverDir -or $_ -eq $fakeDriverDir) })
}
Add-Type -Namespace MevrFake -Name Ini -MemberDefinition @'
[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
public static extern bool WritePrivateProfileStringW(string section, string key, string value, string file);
'@
# One key's value in the shared settings.ini's first [$Section] ($null when it has none).
function Get-SharedKey([string]$Path, [string]$Section, [string]$Key) {
    $in = $false
    foreach ($line in [IO.File]::ReadAllLines($Path, (New-Object System.Text.UTF8Encoding($false)))) {
        $t = $line.Trim()
        if ($t.StartsWith('[')) { if ($in) { return $null }; $in = ($t -ieq "[$Section]"); continue }
        if ($in -and $line -match "^\s*$([regex]::Escape($Key))\s*=\s*(.*?)\s*$") { return $Matches[1] }
    }
    return $null
}

# One key of the shared settings.ini set ('' removes it), every other line kept byte for byte (UTF-8 without a BOM, as the
# mod writes it; never WritePrivateProfileString, which rewrites the whole file through the ANSI code page).
function Set-SharedKey([string]$Path, [string]$Section, [string]$Key, [string]$Value) {
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    $text = [IO.File]::ReadAllText($Path, $utf8)
    $nl = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
    $lines = New-Object System.Collections.Generic.List[string]
    $lines.AddRange([string[]]($text -split "`r?`n"))
    $start = -1
    for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i].Trim() -ieq "[$Section]") { $start = $i; break } }
    if ($start -lt 0) {
        if (-not $Value) { return }
        while ($lines.Count -gt 0 -and $lines[$lines.Count - 1] -eq '') { $lines.RemoveAt($lines.Count - 1) }
        $lines.Add(''); $lines.Add("[$Section]"); $lines.Add("$Key = $Value"); $lines.Add('')
    } else {
        $end = $lines.Count
        for ($i = $start + 1; $i -lt $lines.Count; $i++) { if ($lines[$i].TrimStart().StartsWith('[')) { $end = $i; break } }
        $at = -1
        for ($i = $start + 1; $i -lt $end; $i++) { if ($lines[$i] -match "^\s*$([regex]::Escape($Key))\s*=") { $at = $i; break } }
        if ($at -ge 0 -and $Value) { $lines[$at] = "$Key = $Value" }
        elseif ($at -ge 0) { $lines.RemoveAt($at) }
        elseif ($Value) { $lines.Insert($start + 1, "$Key = $Value") }
        else { return }
    }
    [IO.File]::WriteAllText($Path, ($lines -join $nl), $utf8)
}

# [Debug] openxrRuntime: the runtime manifest the game's process uses; '' removes the key. Written to the deployed LE1MEVR.ini
# and to the shared settings.ini's [Debug.LE1], which is what the host reads (plugin/HalcyonBridge). The old file alone reached
# the host only as a change against its taken copy (settings-taken\LE1MEVR.ini, core/vr/SettingsFile Sync): once a taken copy
# held the pin, a run's pin was no change, and the game came up on the machine's Virtual Desktop runtime (xrGetSystem -35,
# no VR, 2026-12-11; gotchas/openxr-runtime-pin-taken-copy).
#
# Only for the game this run's -SteamRoot holds (its LE1MEVR.ini there): a run against a scratch Steam root (the self-tests)
# never touches the owner's settings.ini. -On keeps what [Debug.LE1] openxrRuntime held before (shared-pin-undo.json in the
# backup folder, written once); -Off puts that back. Without a record -Off removes only a pin equal to SteamVR's manifest.
function Set-ModRuntime([string]$Manifest) {
    if (-not (Test-Path -LiteralPath $modIni)) { "no deployed LE1MEVR.ini at ${modIni}: the game's OpenXR runtime is not pinned"; return }
    # A PowerShell $null becomes "" for a .NET string parameter (the key is then written empty); NullString is the real null,
    # which makes WritePrivateProfileString delete the key.
    $value = if ($Manifest) { $Manifest } else { [NullString]::Value }
    [MevrFake.Ini]::WritePrivateProfileStringW('Debug', 'openxrRuntime', $value, $modIni) | Out-Null
    $shared = Join-Path $env:LOCALAPPDATA 'MEVR\settings.ini'
    if (-not (Test-Path -LiteralPath $shared)) { return }
    $undo = Join-Path $backupDir 'shared-pin-undo.json'
    if ($Manifest) {
        if (-not (Test-Path -LiteralPath $undo)) {
            $before = Get-SharedKey $shared 'Debug.LE1' 'openxrRuntime'
            New-Item -ItemType Directory -Force -Path $backupDir | Out-Null
            Write-Json $undo ([pscustomobject]@{ had = ($null -ne $before); value = $before })
        }
        Set-SharedKey $shared 'Debug.LE1' 'openxrRuntime' $Manifest
    } elseif (Test-Path -LiteralPath $undo) {
        $u = Read-Json $undo
        Set-SharedKey $shared 'Debug.LE1' 'openxrRuntime' $(if ($u.had) { [string]$u.value } else { '' })
        Remove-Item -LiteralPath $undo -Force
    } elseif ((Get-SharedKey $shared 'Debug.LE1' 'openxrRuntime') -eq (Join-Path $SteamVRRoot 'steamxr_win64.json')) {
        Set-SharedKey $shared 'Debug.LE1' 'openxrRuntime' ''
    }
}

function Read-Json($path) { Get-Content -LiteralPath $path -Raw | ConvertFrom-Json }
function Write-Json($path, $obj) {
    # UTF-8 without a BOM: SteamVR's own reader writes none
    [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 10), (New-Object Text.UTF8Encoding $false))
}
function Has-NullUniverse($chap) { [bool]($chap.universes | Where-Object { "$($_.universeID)" -eq $nullUniverse }) }
function New-NullUniverse {
    # The null driver reports its head at raw zero. Use SteamVR's raw-to-standing translation to place
    # the raw head +HeadHeightM above the STAGE floor. LOCAL/seated stays
    # head-relative, so existing head-relative controller recordings remain valid.
    # Collision bounds are in setup-standing coordinates, not raw tracking space.
    $w = 0.5; $h = 2.43
    $corners = @(@(-$w, -$w), @(-$w, $w), @($w, $w), @($w, -$w))
    $walls = @()
    for ($i = 0; $i -lt 4; $i++) {
        $a = $corners[$i]; $b = $corners[($i + 1) % 4]
        $walls += , @(@($a[0], 0, $a[1]), @($a[0], $h, $a[1]), @($b[0], $h, $b[1]), @($b[0], 0, $b[1]))
    }
    [pscustomobject]@{
        collision_bounds = $walls
        play_area        = @(1, 1)
        seated           = [pscustomobject]@{ translation = @(0, 0, 0); yaw = 0 }
        standing         = [pscustomobject]@{ translation = @(0, $HeadHeightM, 0); yaw = 0 }
        time             = (Get-Date).ToString('ddd MMM dd HH:mm:ss yyyy', [Globalization.CultureInfo]::InvariantCulture)
        universeID       = $nullUniverse
    }
}
function Set-Member($obj, $name, $value) {
    if ($null -eq $obj.PSObject.Properties[$name]) { $obj | Add-Member -NotePropertyName $name -NotePropertyValue $value }
    else { $obj.$name = $value }
}
function Section($root, $name) {
    if ($null -eq $root.PSObject.Properties[$name]) { $root | Add-Member -NotePropertyName $name -NotePropertyValue ([pscustomobject]@{}) }
    return $root.$name
}
function Stop-SteamVR {
    foreach ($n in 'vrmonitor', 'vrserver', 'vrcompositor', 'vrdashboard', 'vrwebhelper', 'vrstartup') {
        Get-Process $n -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    }
    Start-Sleep -Seconds 2
}

if ($Status -or -not ($On -or $Off)) {
    $n = Read-Json $nullSettings; $s = Read-Json $vrSettings
    $forced = if ($s.steamvr.PSObject.Properties['forcedDriver']) { $s.steamvr.forcedDriver } else { '(none)' }
    $psvr = if ($s.PSObject.Properties['driver_playstation_vr2'] -and $s.driver_playstation_vr2.PSObject.Properties['enable']) { $s.driver_playstation_vr2.enable } else { '(default)' }
    "null driver enable: $($n.driver_null.enable) ($($n.driver_null.renderWidth)x$($n.driver_null.renderHeight) @ $($n.driver_null.displayFrequency) Hz)"
    "steamvr.forcedDriver: $forced; driver_playstation_vr2.enable: $psvr"
    $mf = if ($s.PSObject.Properties['driver_mevrfake']) { "enable $($s.driver_mevrfake.enable), profile $($s.driver_mevrfake.profile)" } else { '(no section)' }
    "mevrfake driver: registered $(Test-DriverRegistered) ($fakeDriverDir); driver_mevrfake: $mf"
    "chaperone universe $nullUniverse (the null driver's) registered: $(if (Test-Path -LiteralPath $chaperone) { Has-NullUniverse (Read-Json $chaperone) } else { 'no chaperone file' })"
    "SteamVR running: $([bool](Get-Process vrserver -ErrorAction SilentlyContinue)); game running: $([bool](Get-Process MassEffect1,MassEffect2,MassEffect3 -ErrorAction SilentlyContinue))"
    return
}
if (Get-Process MassEffect1,MassEffect2,MassEffect3 -ErrorAction SilentlyContinue) { throw 'a trilogy game is running: close it first' }

New-Item -ItemType Directory -Force -Path $backupDir | Out-Null
$nullBackup = Join-Path $backupDir 'null-default.vrsettings'
$vrBackup = Join-Path $backupDir 'steamvr.vrsettings'   # the first -On's copy: kept as a record, no longer restored
$undoFile = Join-Path $backupDir 'undo.json'
$universeUndo = Join-Path $backupDir 'null-universe-before.json'
$undoKeys = @(@('steamvr', 'forcedDriver'), @('steamvr', 'activateMultipleDrivers'), @('steamvr', 'supersampleManualOverride'),
              @('steamvr', 'supersampleScale'), @('steam.app.1328670', 'resolutionScale'), @('driver_playstation_vr2', 'enable'),
              @('power', 'pauseCompositorOnStandby'), @('power', 'turnOffScreensTimeout'),
              @('driver_mevrfake', 'enable'), @('driver_mevrfake', 'profile'), @('driver_mevrfake', 'vsyncEvents'),
              @('driver_mevrfake', 'latePolicy'), @('driver_mevrfake', 'gpuLoadMs'),
              @('driver_mevrfake', 'reportAsync'), @('driver_mevrfake', 'appThrottling'))

if ($On) {
    if (-not (Test-Path -LiteralPath $nullBackup)) { Copy-Item -LiteralPath $nullSettings $nullBackup }
    if (-not (Test-Path -LiteralPath $vrBackup)) { Copy-Item -LiteralPath $vrSettings $vrBackup }
    Stop-SteamVR
    # What -Off puts back: each key this sets, as it is now (or absent). Taken only while the fake headset is not already on,
    # so a second -On never records the fake values as the user's.
    $before = Read-Json $vrSettings
    $alreadyOn = $before.PSObject.Properties['steamvr'] -and $before.steamvr.PSObject.Properties['forcedDriver'] -and $before.steamvr.forcedDriver -in 'null', 'mevrfake'
    if (-not $alreadyOn -or -not (Test-Path -LiteralPath $undoFile)) {
        $undo = @()
        foreach ($pair in $undoKeys) {
            $sec = $before.PSObject.Properties[$pair[0]]
            $has = $sec -and $sec.Value.PSObject.Properties[$pair[1]]
            $undo += [pscustomobject]@{ section = $pair[0]; key = $pair[1]; had = [bool]$has; value = $(if ($has) { $sec.Value.($pair[1]) } else { $null }) }
        }
        if ($alreadyOn) { foreach ($u in $undo) { $u.had = $false; $u.value = $null } }  # no record of before: the keys go
        Write-Json $undoFile $undo
    }
    $n = Read-Json $nullSettings
    Set-Member $n.driver_null 'enable' $true
    Set-Member $n.driver_null 'renderWidth' $Width
    Set-Member $n.driver_null 'renderHeight' $Height
    Set-Member $n.driver_null 'displayFrequency' 90.0
    Set-Member $n.driver_null 'windowWidth' 1920
    Set-Member $n.driver_null 'windowHeight' 1080
    Write-Json $nullSettings $n
    if ($Driver -eq 'mevrfake') {
        $source = Find-DriverBuild
        if (-not (Test-Path -LiteralPath (Join-Path $source "resources\profiles\$HeadsetProfile.json"))) { throw "no profile '$HeadsetProfile' in $source\resources\profiles" }
        if (Test-Path -LiteralPath $fakeDriverDir) { Remove-Item -LiteralPath $fakeDriverDir -Recurse -Force -Confirm:$false }
        New-Item -ItemType Directory -Force -Path (Split-Path $fakeDriverDir -Parent) | Out-Null
        Copy-Item -LiteralPath $source -Destination $fakeDriverDir -Recurse
        if (-not (Test-DriverRegistered)) {
            & $vrpathreg adddriver $fakeDriverDir | Out-Null
            if (-not (Test-DriverRegistered)) { throw "vrpathreg adddriver did not register $fakeDriverDir" }
        }
    }
    $s = Read-Json $vrSettings
    $sv = Section $s 'steamvr'
    Set-Member $sv 'forcedDriver' $Driver
    if ($Driver -eq 'mevrfake') {
        $mf = Section $s 'driver_mevrfake'
        Set-Member $mf 'enable' $true
        Set-Member $mf 'profile' $HeadsetProfile
        Set-Member $mf 'vsyncEvents' ([bool]$VsyncEvents)
        Set-Member $mf 'latePolicy' $LatePolicy
        Set-Member $mf 'gpuLoadMs' $GpuLoadMs
        Set-Member $mf 'reportAsync' ([bool]$ReportAsync)
        Set-Member $mf 'appThrottling' ([bool]$AppThrottling)
    }
    Set-Member $sv 'activateMultipleDrivers' $false
    if ($FixedRenderScale) {
        # Hardware/automatic global supersampling otherwise multiplies the per-app percentage.
        # The entire original settings file is already backed up and restored by -Off.
        Set-Member $sv 'supersampleManualOverride' $true
        Set-Member $sv 'supersampleScale' 1.0
    }
    if ($AppResolutionScale -gt 0) { Set-Member (Section $s 'steam.app.1328670') 'resolutionScale' $AppResolutionScale }
    Set-Member (Section $s 'driver_playstation_vr2') 'enable' $false
    $pw = Section $s 'power'
    Set-Member $pw 'pauseCompositorOnStandby' $false
    Set-Member $pw 'turnOffScreensTimeout' 36000
    Write-Json $vrSettings $s
    # the null driver's universe, so vrmonitor never launches room setup over the game (see the header)
    $chapBackup = Join-Path $backupDir 'chaperone_info.vrchap'
    if (Test-Path -LiteralPath $chaperone) {
        if (-not (Test-Path -LiteralPath $chapBackup)) { Copy-Item -LiteralPath $chaperone $chapBackup }
        $c = Read-Json $chaperone
    } else {
        $c = [pscustomobject]@{ jsonid = 'chaperone_info'; universes = @(); version = 5 }
    }
    if (-not $alreadyOn -or -not (Test-Path -LiteralPath $universeUndo)) {
        # Preserve a pre-existing null calibration too; repeated -On must not
        # replace this receipt with our temporary height.
        Write-Json $universeUndo ([pscustomobject]@{ universes = @($c.universes | Where-Object { "$($_.universeID)" -eq $nullUniverse }) })
    }
    $c.universes = @($c.universes | Where-Object { "$($_.universeID)" -ne $nullUniverse }) + @(New-NullUniverse)
    Write-Json $chaperone $c
    Start-Process -FilePath $vrStartup -WindowStyle Hidden | Out-Null
    # The host's statically linked OpenXR loader takes the machine's active runtime (HKLM), which is Virtual Desktop's or
    # Meta's when the owner tests a Quest; the null driver lives in SteamVR, so the game must use SteamVR's manifest for this
    # process: [Debug] openxrRuntime in the deployed LE1MEVR.ini (plugin/HalcyonBridge sets XR_RUNTIME_JSON; 2026-11-09).
    Set-ModRuntime (Join-Path $SteamVRRoot 'steamxr_win64.json')
    $what = if ($Driver -eq 'mevrfake') { "our mevrfake driver (profile $HeadsetProfile, late frames $LatePolicy, gpu load $GpuLoadMs ms, $fakeDriverDir)" } else { "null driver ${Width}x${Height} @ 90 Hz" }
    "fake headset ON: $what, head height $HeadHeightM m, the PS VR2 driver off, standby off, chaperone universe $nullUniverse registered; SteamVR starting (backups in $backupDir); the game's OpenXR runtime pinned to SteamVR's manifest"
}
if ($Off) {
    Set-ModRuntime ''
    Stop-SteamVR
    if (Test-Path -LiteralPath $nullBackup) { Copy-Item -LiteralPath $nullBackup $nullSettings -Force } else {
        $n = Read-Json $nullSettings; Set-Member $n.driver_null 'enable' $false; Write-Json $nullSettings $n
    }
    # The user's settings file as it is now, with only the keys -On set put back (undo.json; without one, those keys are
    # removed): never the first -On's copy of the whole file, which is as old as that day.
    $s = Read-Json $vrSettings
    $undo = if (Test-Path -LiteralPath $undoFile) { @(Read-Json $undoFile) } else { @($undoKeys | Where-Object { $_[1] -notin 'supersampleManualOverride', 'supersampleScale', 'resolutionScale' } | ForEach-Object { [pscustomobject]@{ section = $_[0]; key = $_[1]; had = $false; value = $null } }) }
    foreach ($u in $undo) {
        $sec = $s.PSObject.Properties[$u.section]
        if (-not $sec) { continue }
        if ($u.had) { Set-Member $sec.Value $u.key $u.value } else { $sec.Value.PSObject.Properties.Remove($u.key) }
    }
    Write-Json $vrSettings $s
    if (Test-Path -LiteralPath $undoFile) { Remove-Item -LiteralPath $undoFile -Confirm:$false }
    if (Test-Path -LiteralPath $chaperone) {
        $c = Read-Json $chaperone
        $c.universes = @($c.universes | Where-Object { "$($_.universeID)" -ne $nullUniverse })
        if (Test-Path -LiteralPath $universeUndo) {
            $c.universes += @((Read-Json $universeUndo).universes)
        }
        Write-Json $chaperone $c
    }
    if (Test-Path -LiteralPath $universeUndo) { Remove-Item -LiteralPath $universeUndo -Confirm:$false }
    # Our driver is never left registered: the owner's own headset must find SteamVR as it was.
    if (Test-DriverRegistered) { & $vrpathreg removedriver $fakeDriverDir | Out-Null }
    if (Test-DriverRegistered) { "WARNING: $fakeDriverDir is still registered with SteamVR (vrpathreg removedriver failed)" }
    "fake headset OFF: the user's SteamVR settings and chaperone restored; SteamVR stopped (start it with the headset on)"
}

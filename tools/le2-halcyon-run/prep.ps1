# SPDX-License-Identifier: MIT
# One protected stretch: complete verified backups precede the loader and deployment.
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [switch]$DesktopDump,
    [switch]$EngineProbe,
    [switch]$EngineRequests,
    [switch]$RendererPreview,
    [ValidateSet(0, 2, 4)][int]$PreviewRendererMode = 4,
    [ValidateSet(1, 2, 4, 8)][int]$PreviewMirrorEvery = 8,
    [switch]$PreviewEyeFrustum,                              # MELE3VR.ini MetricEyeFrustum=1: each eye's own frustum (mode 2, the default)
    [switch]$PreviewSharedWindow,                            # MetricEyeFrustum=0: both eyes through the shared symmetric window (mode 1)
    [ValidatePattern('^\d{4}x\d{4}$')][string]$PreviewRenderSize = '3072x2216',   # RenderW x RenderH and ResX/ResY (ME3's default)
    [ValidatePattern('^[A-Za-z0-9_-]+$')][string]$Tag = 'halcyon',
    [string]$BuildDir,
    [switch]$Diagnostics,
    [switch]$FirstVrStart,                                   # LE2: let the host's first-VR-start rule size the render target
    [switch]$SubmitDepth,                                    # LE2 VR, LE3 -RendererPreview: [Stereo] submitDepth = 1, per-eye depth on the world layer (research/80)
    [switch]$HammerheadCockpit,                              # LE2: [Experimental] HammerheadFirstPerson = 1, the Hammerhead driven from its cockpit (docs/systems/mako.md)
    [ValidateRange(0, 5)][int]$PreviewAlternateFrameWarp = 0,     # LE3 -RendererPreview: [Stereo] alternateFrameWarp, the hybrid stereo's mode (research/78 section 8.1)
    [ValidateRange(0, 2)][int]$PreviewDlssSr = 0,                 # LE3 -RendererPreview, an NGX -BuildDir: [Stereo] dlssSr (1 full eye, 2 fixed foveated; research/78-afw 10.2)
    [ValidateSet('', '-1', '0')][string]$PreviewHdrDisplay = '',   # LE3 -RendererPreview: [Colour] hdrDisplay from the first frame ('0': the display's own HDR answer, the float frame on an HDR desktop)
    [string]$CalibrationKey = '',                            # LE2: [Debug] calibrationKey (a controller type, or 'owner':
                                                             # calibration.ini's [Calibration] last, read only; tools/owner-calibration.ps1)
    # The headset tour (research/113, tools/headset-tour.ps1): the owner in the real headset on the build the game has installed.
    # The stretch backs up the profile (the saves), the game's Config and Win64 as any other, and restore.ps1 -RealHeadset puts
    # them back hash for hash; nothing is deployed, no loader copied, no settings written, no fake headset turned on. Either game.
    [switch]$RealHeadset,
    [switch]$KeepRunData,
    # The fake headset (research/125): SteamVR's null driver (falls to 31 fps with nobody at the machine) or our own
    # mevrfake driver (driver direct mode, a clock for a vsync: holds the headset's rate) with a headset profile.
    [ValidateSet('null', 'mevrfake')][string]$FakeDriver = 'null',
    [ValidatePattern('^[A-Za-z0-9_-]+$')][string]$HeadsetProfile = 'psvr2',
    # mevrfake only: extra GPU work at each present, standing in for a wired headset's runtime holding the GPU (research/125 "Late
    # frames"; fake-headset.ps1 -GpuLoadMs, changed live with -SetGpuLoadMs).
    [ValidateRange(0, 20)][double]$FakeGpuLoadMs = 0
)
$ErrorActionPreference = 'Stop'
if ($RealHeadset) {
    if ($DesktopDump -or $EngineProbe -or $EngineRequests -or $RendererPreview -or $Diagnostics -or $FirstVrStart -or $SubmitDepth -or $HammerheadCockpit -or $CalibrationKey -or $BuildDir) {
        throw '-RealHeadset takes no other mode, build or setting: the installed build runs as the owner has it'
    }
    . "$PSScriptRoot\session-common.ps1"
    Assert-RunMode $Game $false $false $false $false $true
    . "$PSScriptRoot\..\common.ps1"
    $names = Get-RunNames $Game
    $install = (Find-MELEInstall).Root
    $G = Join-Path $install 'Game'
    $b = Get-MELEBinDir $install $Game
    $docs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'BioWare\Mass Effect Legendary Edition'
    $current = $names.current
    if (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue) { throw 'A game or launcher runs: close it first' }
    if (-not (Test-Path -LiteralPath "$b\ASI\${Game}MEVR.asi")) { throw "MEVR isn't installed for $Game (no ASI\${Game}MEVR.asi): the tour plays the installed build" }
    if (Test-Path -LiteralPath $current) {
        $open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
        Assert-RunSession $open $Holder $Game $false $false $false $false $true
        Assert-RunLock $Holder
        "The real-headset stretch in $($open.session) is open: nothing to prepare"
        exit 0
    }
    $other = Get-RunNames $(if ($Game -eq 'LE2') { 'LE3' } else { 'LE2' })
    if (Test-Path -LiteralPath $other.current) { throw 'Another game stretch remains open; restore it first' }
    $restoreLine = "& '$PSScriptRoot\restore.ps1' -Holder '$($Holder -replace "'", "''")' -Game $Game -RealHeadset"
    & powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\run-lock.ps1" -Take -Holder $Holder -Note "$Game in the real headset ($Tag)" -Restore $restoreLine
    if ($LASTEXITCODE -ne 0) { throw 'The run lock is not ours' }
    if (-not $KeepRunData) {
        try { & python (Join-Path (Split-Path $PSScriptRoot) 'prune-run-data.py') --apply 2>&1 | ForEach-Object { "$_" } } catch { "prune: skipped ($($_.Exception.Message))" }
    }
    $S = Resolve-RunChild (Join-Path $env:LOCALAPPDATA 'MEVR\sessions') ((Get-Date -Format 'yyyyMMdd-HHmmss-fff') + "-$Game-$Tag")
    if (Test-Path -LiteralPath $S) { throw 'Session directory already exists' }
    New-Item -ItemType Directory "$S\backup" | Out-Null
    foreach ($r in @(@($docs, 'profile'), @("$G\$($names.folder)\BioGame\Config", "$($names.folder)Config"), @($b, "$($names.folder)Win64"))) {
        Backup-RunRoot $r[0] "$S\backup\$($r[1])" "$S\before-$($r[1]).json"
    }
    $open = [pscustomobject]@{ holder = $Holder; game = $Game; desktopDump = $false; engineProbe = $false; engineRequests = $false;
        rendererPreview = $false; realHeadset = $true; session = $S; since = (Get-Date -Format 's'); install = $install; profile = $docs }
    Assert-RunLock $Holder
    if (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue) { throw 'A game started during backup; the stretch is not opened' }
    Write-RunSession $open $current
    "Verified backups in $S (real headset: nothing deployed, no fake headset, the installed build as it is)"
    exit 0
}
if ($PreviewEyeFrustum -and $PreviewSharedWindow) { throw 'Give -PreviewEyeFrustum (the default) or -PreviewSharedWindow, not both' }
if ($FirstVrStart -and $Game -ne 'LE2') { throw '-FirstVrStart is for LE2 runs (the LE3 preview fixes its size with -PreviewRenderSize)' }
if ($SubmitDepth -and ($DesktopDump -or ($Game -eq 'LE3' -and -not $RendererPreview))) { throw '-SubmitDepth is for LE2 VR runs and LE3 -RendererPreview runs (research/80)' }
if ($HammerheadCockpit -and $Game -ne 'LE2') { throw '-HammerheadCockpit is for LE2 runs (the Hammerhead is ME2''s)' }
if ($PreviewAlternateFrameWarp -and -not ($Game -eq 'LE3' -and $RendererPreview)) { throw '-PreviewAlternateFrameWarp is for LE3 -RendererPreview runs (LE2: tools/le2-halcyon-run/afw-sweep.ps1)' }
if ($PreviewDlssSr -and -not ($Game -eq 'LE3' -and $RendererPreview)) { throw '-PreviewDlssSr is for LE3 -RendererPreview runs' }
if ($CalibrationKey -and ($Game -ne 'LE2' -or $DesktopDump)) { throw '-CalibrationKey is for LE2 VR runs' }
if ($CalibrationKey -eq 'owner') {
    . "$PSScriptRoot\..\owner-calibration.ps1"
    $CalibrationKey = (Get-OwnerCalibration).Key
}
if ($CalibrationKey -notmatch '^[A-Za-z0-9_]*$') { throw "-CalibrationKey '$CalibrationKey' is not a controller type's key" }
$eyeFrustum = -not $PreviewSharedWindow   # ME3's default since 2026-11-17: mode 2 (research/le3-flares-and-window.md)
. "$PSScriptRoot\session-common.ps1"
Assert-RunMode $Game ([bool]$DesktopDump) ([bool]$EngineProbe) ([bool]$EngineRequests) ([bool]$RendererPreview)
if ($DesktopDump -and $Diagnostics) { throw '-Diagnostics requires a renderer session' }
if (-not $RendererPreview -and $PSBoundParameters.ContainsKey('PreviewRendererMode')) { throw '-PreviewRendererMode requires RendererPreview' }
if (-not $RendererPreview -and $PSBoundParameters.ContainsKey('PreviewMirrorEvery')) { throw '-PreviewMirrorEvery requires RendererPreview' }
if (-not $RendererPreview -and $PreviewHdrDisplay) { throw '-PreviewHdrDisplay requires RendererPreview' }
if (-not $RendererPreview -and ($PreviewEyeFrustum -or $PreviewSharedWindow -or $PSBoundParameters.ContainsKey('PreviewRenderSize'))) { throw '-PreviewEyeFrustum, -PreviewSharedWindow and -PreviewRenderSize require RendererPreview' }
. "$PSScriptRoot\..\common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
if (-not $BuildDir) { $BuildDir = Join-Path $W 'build-trilogy' }
if ($DesktopDump -and -not (Select-String -LiteralPath (Join-Path $BuildDir 'CMakeCache.txt') -Pattern '^MEVR_HOT_RELOAD:BOOL=ON' -Quiet)) {
    throw 'DesktopDump requires a development hot-reload build; players builds do not have the dump-only gate'
}
if (-not (Test-Path -LiteralPath (Join-Path $BuildDir "Release\${Game}MEVR.asi"))) { throw 'Selected game host has not been built' }
if ($DesktopDump) { Assert-RunDumpHost (Join-Path $BuildDir "Release\${Game}MEVR.asi") ([bool]$EngineProbe) }
$names = Get-RunNames $Game
$install = (Find-MELEInstall).Root
$G = Join-Path $install 'Game'
$b = Get-MELEBinDir $install $Game
$docs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'BioWare\Mass Effect Legendary Edition'
$current = $names.current
if (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue) { throw 'A game or launcher runs: close only your owned session first' }
$open = $null
if (Test-Path -LiteralPath $current) {
    $open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
    Assert-RunSession $open $Holder $Game ([bool]$DesktopDump) ([bool]$EngineProbe) ([bool]$EngineRequests) ([bool]$RendererPreview)
}
$previewPaths = if ($RendererPreview) { Get-PreviewPaths } else { $null }
$globalUndo = Join-Path $env:LOCALAPPDATA 'MEVR\fake-headset\undo.json'
if ($RendererPreview -and -not $open) { Assert-PreviewIdle $previewPaths $globalUndo }
if ($RendererPreview -and $open) {
    Assert-PreviewEnvironment $open $previewPaths
    if (Test-Path -LiteralPath $globalUndo) { throw 'Another fake-headset session appeared before redeploy' }
    $null = @(Get-PreviewVrProcesses $open $true)
}
# A second game stretch by the same holder must not create overlapping profile backups.
$other = Get-RunNames $(if ($Game -eq 'LE2') { 'LE3' } else { 'LE2' })
if (Test-Path -LiteralPath $other.current) { throw 'Another game stretch remains open; restore it first' }
# The run lock's watchdog runs this stretch's restore if the run overruns its cap or sits with no world (run-lock.ps1's header).
$restoreLine = "& '$PSScriptRoot\restore.ps1' -Holder '$($Holder -replace "'", "''")' -Game $Game" +
    $(if ($DesktopDump) { ' -DesktopDump' } else { '' }) + $(if ($EngineProbe) { ' -EngineProbe' } else { '' }) +
    $(if ($EngineRequests) { ' -EngineRequests' } else { '' }) + $(if ($RendererPreview) { ' -RendererPreview' } else { '' })
& powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\run-lock.ps1" -Take -Holder $Holder -Note "$Game runs ($Tag), desktopDump=$([bool]$DesktopDump)" -Restore $restoreLine
if ($LASTEXITCODE -ne 0) { throw 'The run lock is not ours' }
if (-not $open) {
    # An accepted ASI loader: ME3Tweaks' LEBinkProxy or MEVR's own (src/loader, ProductName "MEVR"; the owner's games since
    # 2026-12-05).
    function Test-AcceptedLoader([string]$path) {
        $name = (Get-Item -LiteralPath $path).VersionInfo.ProductName
        return ($name -match 'LEBinkProxy' -or $name -eq 'MEVR')
    }
    $proxy = Get-Item -LiteralPath "$G\ME1\Binaries\Win64\bink2w64.dll"
    # The player's own install may carry a loader in the selected game already (the owner plays ME2 with one since
    # 2026-11-18): then the backup below holds both DLLs, nothing is renamed or copied, and restore.ps1 checks them hash for hash.
    $loaderThere = Test-Path -LiteralPath "$b\bink2w64_original.dll"
    if ($loaderThere) {
        if (-not (Test-AcceptedLoader "$b\bink2w64.dll") -or
            (Get-Item -LiteralPath "$b\bink2w64_original.dll").VersionInfo.ProductName -ne 'Bink and Smacker') {
            throw 'An existing loader that is not LEBinkProxy or MEVR''s over the stock Bink DLL has no open stretch: not ours to replace'
        }
    } elseif ((Get-Item -LiteralPath "$b\bink2w64.dll").VersionInfo.ProductName -ne 'Bink and Smacker') {
        throw 'Selected game does not have its stock Bink DLL'
    } elseif (-not (Test-AcceptedLoader $proxy.FullName)) { throw "ME1's loader is neither LEBinkProxy nor MEVR's" }
    $sessions = Join-Path $env:LOCALAPPDATA 'MEVR\sessions'
    # Old runs' folders, snapshots and perf captures go first (an open stretch's is kept; 156 GB in a week, 2026-11-23).
    if (-not $KeepRunData) {
        try { & python (Join-Path (Split-Path $PSScriptRoot) 'prune-run-data.py') --apply 2>&1 | ForEach-Object { "$_" } } catch { "prune: skipped ($($_.Exception.Message))" }
    }
    $S = Resolve-RunChild $sessions ((Get-Date -Format 'yyyyMMdd-HHmmss-fff') + "-$Game-$Tag")
    if (Test-Path -LiteralPath $S) { throw 'Session directory already exists' }
    New-Item -ItemType Directory "$S\backup" | Out-Null
    foreach ($r in @(@($docs, 'profile'), @("$G\$($names.folder)\BioGame\Config", "$($names.folder)Config"), @($b, "$($names.folder)Win64"))) {
        Backup-RunRoot $r[0] "$S\backup\$($r[1])" "$S\before-$($r[1]).json"
    }
    New-Item -ItemType Directory "$S\backup\ME1ASI" | Out-Null
    Copy-Item "$G\ME1\Binaries\Win64\ASI\*.ini" "$S\backup\ME1ASI\" -ErrorAction SilentlyContinue
    $open = [pscustomobject]@{ holder = $Holder; game = $Game; desktopDump = [bool]$DesktopDump; engineProbe = [bool]$EngineProbe; engineRequests = [bool]$EngineRequests; rendererPreview = [bool]$RendererPreview; session = $S;
        since = (Get-Date -Format 's'); install = $install; profile = $docs }
    if ($RendererPreview) {
        $open | Add-Member -NotePropertyName previewRendererMode -NotePropertyValue $PreviewRendererMode
        $open | Add-Member -NotePropertyName previewMirrorEvery -NotePropertyValue $PreviewMirrorEvery
        $open | Add-Member -NotePropertyName previewDiagnostics -NotePropertyValue ([bool]$Diagnostics)
        $open | Add-Member -NotePropertyName previewEyeFrustum -NotePropertyValue ([bool]$eyeFrustum)
        $open | Add-Member -NotePropertyName previewRenderSize -NotePropertyValue $PreviewRenderSize
        $open | Add-Member -NotePropertyName previewSubmitDepth -NotePropertyValue ([bool]$SubmitDepth)   # research/80 section 13
        $open | Add-Member -NotePropertyName previewHdrDisplay -NotePropertyValue $PreviewHdrDisplay   # [Colour] hdrDisplay (lane STEREO2)
        $open | Add-Member -NotePropertyName previewAlternateFrameWarp -NotePropertyValue $PreviewAlternateFrameWarp   # research/78 8.1
        $open | Add-Member -NotePropertyName previewDlssSr -NotePropertyValue $PreviewDlssSr   # research/78-afw 10.2
        $environment = @(Backup-PreviewEnvironment $S $previewPaths)
        $open | Add-Member -NotePropertyName previewEnvironment -NotePropertyValue $environment
    }
    Assert-RunLock $Holder
    if (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue) { throw 'A game started during backup; deployment refused' }
    Write-RunSession $open $current
    "Verified backups in $S"
    if ($loaderThere) {
        "The selected game already has a loader (the player's install, $((Get-Item -LiteralPath "$b\bink2w64.dll").VersionInfo.ProductName)): kept as it is"
    } else {
        Rename-Item -LiteralPath "$b\bink2w64.dll" -NewName 'bink2w64_original.dll'
        Copy-Item -LiteralPath $proxy.FullName -Destination "$b\bink2w64.dll"
    }
} else {
    $open = Read-RunSession $Holder $Game ([bool]$DesktopDump) ([bool]$EngineProbe) ([bool]$EngineRequests) ([bool]$RendererPreview)
    if (($open.install -and $open.install -ne $install) -or ($open.profile -and $open.profile -ne $docs)) { throw 'Install/profile changed since backup' }
    if ($RendererPreview) {
        $options = Get-PreviewOptions $open
        if ($options.mode -ne $PreviewRendererMode -or $options.diagnostics -ne [bool]$Diagnostics -or
            $options.mirrorEvery -ne $PreviewMirrorEvery -or $options.eyeFrustum -ne [bool]$eyeFrustum -or
            $options.renderSize -ne $PreviewRenderSize -or $options.submitDepth -ne [bool]$SubmitDepth -or
            $options.hdrDisplay -ne $PreviewHdrDisplay -or $options.alternateFrameWarp -ne $PreviewAlternateFrameWarp -or
            $options.dlssSr -ne $PreviewDlssSr) {
            throw 'Preview options changed; restore before starting a different experiment'
        }
    }
    "The stretch in $($open.session) is open: redeploying only"
}
Assert-RunLock $Holder
if (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue) { throw 'A game started before deployment; deployment refused' }
& powershell -NoProfile -ExecutionPolicy Bypass -File "$W\tools\deploy-asi.ps1" -Game $Game -BuildDir $BuildDir -GameRoot $install
if ($LASTEXITCODE -ne 0) { throw 'Deploy failed; restore the open stretch before releasing its lock' }
if ($DesktopDump) {
    $modeKey = if ($EngineProbe) { 'engineProbe' } else { 'dumpOnly' }
    $requestLine = if ($EngineRequests) { "engineProbeRequests = 1`r`n" } else { '' }
    if ($EngineRequests) { Backup-RunConsole $open $current (Join-Path $env:LOCALAPPDATA 'MEVR') }
    [IO.File]::WriteAllText("$b\ASI\${Game}MEVR.ini", "[Debug]`r`nshared = 0`r`n$modeKey = 1`r`n$requestLine")
    "Desktop $modeKey prepared: no fake headset or VR settings were invoked"
    exit 0
}
if ($RendererPreview) {
    Assert-PreviewEnvironment $open $previewPaths
    $channel = Join-Path $env:LOCALAPPDATA 'MEVR'
    Backup-RunConsole $open $current $channel
    Backup-RunConsole $open $current $channel -Names (Get-PreviewChannels) -Metadata 'previewChannelsBefore' -Directory 'preview-channels-before'
    [IO.File]::WriteAllText("$b\ASI\LE3MEVR.ini", (Get-PreviewModConfig ([bool]$SubmitDepth) $PreviewHdrDisplay $PreviewAlternateFrameWarp $PreviewDlssSr))
    [IO.File]::WriteAllText((Join-Path $b 'MELE3VR.ini'), (Get-PreviewRendererConfig $PreviewRendererMode ([bool]$Diagnostics) $PreviewMirrorEvery ([bool]$eyeFrustum) $PreviewRenderSize))
    $previewSize = Get-PreviewRenderSize $PreviewRenderSize
    & powershell -NoProfile -ExecutionPolicy Bypass -File "$W\tools\vr-game-settings.ps1" -Game LE3 -GameRoot $install -ResX $previewSize.width -ResY $previewSize.height -Sdr
    if ($LASTEXITCODE -ne 0) { throw 'Preview graphics setup failed; restore the owned session' }
    if (-not $open.PSObject.Properties['previewStartedUtc']) {
        Assert-RunLock $Holder
        Assert-PreviewIdle $previewPaths $globalUndo
        if (Get-Process MassEffect1, MassEffect2, MassEffect3, MassEffectLauncher -ErrorAction SilentlyContinue) { throw 'A game started before fake setup' }
        $open | Add-Member -NotePropertyName previewStartedUtc -NotePropertyValue ([DateTime]::UtcNow.ToString('o'))
        Write-RunSession $open $current # recovery metadata exists even if the helper fails halfway
        & powershell -NoProfile -ExecutionPolicy Bypass -File "$W\tools\fake-headset.ps1" -On -Driver $FakeDriver -HeadsetProfile $HeadsetProfile -GpuLoadMs $FakeGpuLoadMs -BackupDirectory (Join-Path $open.session 'fake-headset') *> (Join-Path $open.session 'fake-on.log')
        if ($LASTEXITCODE -ne 0) { throw 'Preview fake headset setup failed; session remains owned for restore' }
        for ($wait = 0; $wait -lt 30 -and -not (Get-Process vrserver -ErrorAction SilentlyContinue); $wait++) { Start-Sleep -Seconds 1 }
        if (-not (Get-Process vrserver -ErrorAction SilentlyContinue)) { throw 'Owned fake headset server did not start' }
    }
    $open | Add-Member -NotePropertyName previewProcesses -NotePropertyValue @(Get-PreviewVrProcesses $open $true) -Force
    $open | Add-Member -NotePropertyName previewArtifacts -NotePropertyValue @(Get-PreviewArtifacts $b) -Force
    Write-RunSession $open $current
    'LE3 renderer candidate prepared; game not launched and stereo acceptance not established'
    exit 0
}
& powershell -NoProfile -ExecutionPolicy Bypass -File "$W\tools\vr-game-settings.ps1" -Game $Game | Select-String 'Borderless|Fullscreen|Applied'
if ($LASTEXITCODE -ne 0) { throw 'VR game settings failed' }
$steamvr = 'C:\Program Files (x86)\Steam\steamapps\common\SteamVR\steamxr_win64.json'
# [Display] eyeSizeSet = 1: the host's first-VR-start rule (the render target from the headset's eye size, written for the
# next launch: plugin/MainMenuSettings FirstStartEyeSize) stands down, so every launch of a stretch renders at MELE2VR.ini's
# RenderW/RenderH; -FirstVrStart leaves it out to run the rule.
$firstStart = if ($FirstVrStart) { '' } else { "[Display]`r`neyeSizeSet = 1`r`n" }
# [Debug] shared = 0: the run reads this file alone, as before the three games' settings.ini (research/25 section 20): the
# code's defaults and these keys, and nothing the run writes reaches the player's shared file.
# -CalibrationKey: [Debug] calibrationKey stands in for the controller type the null driver doesn't name (read at the host's
# first frame), so the run applies that calibration from calibration.ini (read only; the posture checks use the owner's).
$calibrationLine = if ($CalibrationKey) { "calibrationKey = $CalibrationKey`r`n" } else { '' }
# [Menu] controlsShown = 1: our menu's first-run controller guide never opens by itself in a run (it would hold the input).
# -SubmitDepth: [Stereo] submitDepth = 1 (read at the host's attach by the render levers' depth taps and at the XR instance by
# the depth layer; research/80 section 6.3), in this file because the run reads it alone.
$depthLines = if ($SubmitDepth) { "[Stereo]`r`nsubmitDepth = 1`r`n" } else { '' }
# -HammerheadCockpit: the Hammerhead drives from the chase camera unless this is on (the owner, 2026-11-28); the player's
# settings.ini says so for the owner, but a run reads this file alone, so without it the cockpit never attaches in a run.
$cockpitLines = if ($HammerheadCockpit) { "[Experimental]`r`nHammerheadFirstPerson = 1`r`n" } else { '' }
[IO.File]::WriteAllText("$b\ASI\${Game}MEVR.ini", "[Debug]`r`nshared = 0`r`nopenxrRuntime = $steamvr`r`n$calibrationLine$firstStart[Menu]`r`ncontrolsShown = 1`r`n$depthLines$cockpitLines")
$ini = Join-Path $b 'MELE2VR.ini'
if ($Diagnostics -and (Test-Path -LiteralPath $ini)) {
    $t = [IO.File]::ReadAllText($ini) -replace '(?m)^Diagnostics=0', 'Diagnostics=1'
    [IO.File]::WriteAllText($ini, $t)
}
& powershell -NoProfile -ExecutionPolicy Bypass -File "$W\tools\fake-headset.ps1" -On -Driver $FakeDriver -HeadsetProfile $HeadsetProfile -GpuLoadMs $FakeGpuLoadMs | Select-Object -Last 1
if ($LASTEXITCODE -ne 0) { throw 'Fake-headset setup failed' }

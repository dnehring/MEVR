# SPDX-License-Identifier: MIT
# The existing protected normal-load flow for LE2/LE3. No launch, deployment or save editing.
# LE2 keeps its default Freedom's Progress Save 4. LE3 requires an explicit existing Save.
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [string]$Save,
    # A runner fixture by id (tools/scene-reach-arrivals.json, e.g. ME3's citadel-gameplay): copied into its runner slot
    # (990-999) of its career, then loaded as -Save; restore.ps1 moves the copy aside with the run's other files.
    [string]$Fixture,
    [switch]$RendererPreview,
    # The headset tour's stretch (prep.ps1 -RealHeadset, research/113): the owner's installed build in the real headset.
    [switch]$RealHeadset,
    [ValidateRange(5, 1800)][int]$TimeoutSeconds = 180,
    # A save that lands on a conversation wheel (game mode 7: ME3's Save_0090, the docking officer's ride) gets this reply
    # (`mevr convo pick <n>`; the first one the wheel has when it hasn't this one) once the wheel has stood -WheelAfterSeconds,
    # then the load waits for gameplay and the drawn world. -WheelPick -1: never pick (the load then fails at a wheel).
    [ValidateRange(-1, 5)][int]$WheelPick = 0,
    [ValidateRange(0, 120)][double]$WheelAfterSeconds = 6,
    # The save writes the game's own save as it loads (load-common Test-LoadDescriptorAccepted): its descriptor, the same
    # career's unnamed save, is accepted after the transition; the receipt's descriptorAccepted says which was taken.
    [switch]$AutosaveAtLoad,
    # The save lands in a conversation the caller answers itself (an audit's or an arrival's route picks the ride's reply): the
    # conversation standing two polls after the transition is the arrival, and no reply is picked here (-WheelPick -1).
    [switch]$ArriveAtWheel
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\session-common.ps1"
. "$PSScriptRoot\load-common.ps1"
. "$PSScriptRoot\..\common.ps1"
if ($Save -and $Fixture) { throw 'Give -Save or -Fixture, not both' }
if ($Game -eq 'LE3' -and -not $Save -and -not $Fixture) { throw 'LE3 loading requires explicit -Save or -Fixture; no default or newest-save inference' }
$names = Get-RunNames $Game
$desktop = $Game -eq 'LE3' -and -not $RendererPreview -and -not $RealHeadset
$open = Read-RunSession $Holder $Game $desktop $desktop $desktop ([bool]$RendererPreview) ([bool]$RealHeadset)
Assert-LoadMode $open $Game ([bool]$RendererPreview) ([bool]$RealHeadset)
$install = (Find-MELEInstall).Root
if (-not $open.install -or $open.install -ne $install) { throw 'Install identity differs from the protected session' }
$bin = Get-MELEBinDir $install $Game
$exe = Join-Path $bin "$($names.process).exe"
$sessionHash = (Get-FileHash -LiteralPath $names.current).Hash
$sessionPath = $open.session
$processIdentity = $open.gameProcess
function Assert-LoadOwner {
    $current = Read-RunSession $Holder $Game $desktop $desktop $desktop ([bool]$RendererPreview) ([bool]$RealHeadset)
    Assert-LoadMode $current $Game ([bool]$RendererPreview) ([bool]$RealHeadset)
    if ($current.session -ne $sessionPath -or (Get-FileHash -LiteralPath $names.current).Hash -ne $sessionHash) {
        throw 'Session identity changed during load; no further requests allowed'
    }
    $processes = @(Get-Process MassEffect1, MassEffect2, MassEffect3 -ErrorAction SilentlyContinue)
    Assert-LoadProcessSet $processes $processIdentity $exe
    $still = Get-Process -Id $processIdentity.pid -ErrorAction SilentlyContinue
    if (-not $still) { throw 'Owned game process exited' }
    Assert-RunProcess $still $processIdentity $exe
}
Assert-LoadOwner
$profile = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'BioWare\Mass Effect Legendary Edition'
if (-not $open.profile -or [IO.Path]::GetFullPath($open.profile) -ine [IO.Path]::GetFullPath($profile)) { throw 'Save profile differs from the protected backup' }
$saves = Join-Path $profile "Save\$($names.folder)"
if ($Fixture) {
    $fx = Get-LoadFixture $Fixture $Game (Join-Path $PSScriptRoot '..\scene-reach-arrivals.json')
    if (-not (Test-Path -LiteralPath $fx.from -PathType Leaf)) { throw "Fixture '$Fixture' isn't on this machine: $($fx.from)" }
    $careerDir = Join-Path $saves $fx.career
    if (-not (Test-Path -LiteralPath $careerDir -PathType Container)) { throw "Fixture '$Fixture' needs the career folder $($fx.career)" }
    $target = Join-Path $careerDir $fx.file
    if (-not (Test-Path -LiteralPath $target) -or (Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $fx.from).Hash) {
        Copy-Item -LiteralPath $fx.from -Destination $target -Force   # the runner's own slot (990-999), never a player's
    }
    $Save = Join-Path $fx.career $fx.file
}
if (-not $Save) {
    $found = @(Get-ChildItem -LiteralPath $saves -Directory -Filter 'VR_*' | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'Save_0004.pcsav') })
    if ($found.Count -ne 1) { throw 'Expected one LE2 VR career with Save_0004.pcsav; supply -Save explicitly' }
    $Save = Join-Path $found[0].FullName 'Save_0004.pcsav'
} elseif (-not [IO.Path]::IsPathRooted($Save)) { $Save = Join-Path $saves $Save }
$Save = Resolve-RunChild $saves $Save
$file = Get-Item -LiteralPath $Save
if ($file.PSIsContainer -or $file.Directory.Parent.FullName -ine [IO.Path]::GetFullPath($saves)) { throw 'Save must be a file immediately under a career in the selected game save root' }
foreach ($path in @($saves, $file.Directory.FullName, $Save)) {
    if ((Get-Item -LiteralPath $path).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Linked save paths are refused' }
}
$expected = Get-LoadDescriptor $file.Directory.Name $file.Name $Game
$hash = (Get-FileHash -LiteralPath $Save).Hash
$receiptDir = Resolve-RunChild $sessionPath ('load-' + [DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff') + '-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $receiptDir | Out-Null
$requests = New-Object Collections.Generic.List[object]
$artifacts = @($exe, (Join-Path $bin "ASI\${Game}MEVR.asi"), (Join-Path $bin "ASI\${Game}MEVR.ini"))
$modpath = Join-Path $bin "ASI\${Game}MEVR.modpath"
if (Test-Path -LiteralPath $modpath) {
    $artifacts += $modpath
    $module = [IO.File]::ReadAllText($modpath).Trim()
    if (-not [IO.Path]::IsPathRooted($module) -or -not (Test-Path -LiteralPath $module -PathType Leaf)) { throw 'Deployed modpath does not identify an existing module' }
    $artifacts += $module
}
if ($RendererPreview) { $artifacts += Join-Path $bin 'MELE3VR.ini' }
$artifactIdentity = @(Get-LoadArtifactIdentity $artifacts)
$receipt = [ordered]@{ schemaVersion = 1; operation = 'normal-save-load'; game = $Game; holder = $Holder;
    rendererPreview = [bool]$RendererPreview; realHeadset = [bool]$RealHeadset; startedUtc = [DateTime]::UtcNow.ToString('o'); session = $sessionPath; sessionMetadataSha256 = $sessionHash;
    process = $processIdentity; artifacts = $artifactIdentity; save = $Save; saveSha256Before = $hash; expected = $expected;
    passed = $false; transitionObserved = $false; gameplayObserved = $false; descriptorMatched = $false;
    descriptorAccepted = $null; autosaveAtLoad = [bool]$AutosaveAtLoad; arriveAtWheel = [bool]$ArriveAtWheel; arrivedAtWheel = $false;
    saveUnchanged = $false; artifactsUnchanged = $false; error = $null }
$console = Join-Path $PSScriptRoot '..\console.ps1'
if ($ArriveAtWheel) { $WheelPick = -1 }   # the caller answers the wheel
$wheel = New-LoadWheel $WheelPick   # a wheel the save lands on and the replies picked there
function Read-LoadDescriptor {
    # The save the game would resume, judged: exact, or (with -AutosaveAtLoad) the game's own save written as this one loaded.
    $observed = ConvertFrom-LoadDescriptor (Ask 'mevr savedesc')
    $receipt.descriptorAfter = $observed
    $receipt.descriptorAccepted = Test-LoadDescriptorAccepted $expected $observed ([bool]$AutosaveAtLoad)
    $receipt.descriptorMatched = $receipt.descriptorAccepted -eq 'exact'
}
function Ask([string]$Command) {
    Assert-LoadOwner  # immediately before every request, including polling
    if (Test-Path -LiteralPath (Join-Path $MevrDataDir 'console.request')) { throw 'A console request is already pending; refusing overlap' }
    $sent = [DateTime]::UtcNow
    $raw = (& powershell -NoProfile -ExecutionPolicy Bypass -File $console $Command -TimeoutSeconds 10 2>&1 | Out-String)
    $code = $LASTEXITCODE
    Assert-LoadOwner
    $requests.Add([pscustomobject]@{ sentUtc = $sent.ToString('o'); command = $Command; exitCode = $code; raw = $raw })
    if ($code -ne 0) { return $null }
    $result = Get-Item -LiteralPath (Join-Path $MevrDataDir 'console.result')
    if ($result.LastWriteTimeUtc -lt $sent) { throw 'Stale console reply timestamp' }
    return ConvertFrom-LoadReply $raw $Command
}
try {
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
    $before = $null
    while ([DateTime]::UtcNow -lt $deadline -and -not $before) {
        $before = ConvertFrom-LoadState (Ask 'mevr state') $Game
        if (-not $before) { Start-Sleep -Seconds 1 }
    }
    if (-not $before) { throw 'No valid state response before load' }
    $receipt.before = $before
    $receipt.descriptorBefore = ConvertFrom-LoadDescriptor (Ask 'mevr savedesc')
    if ((Get-FileHash -LiteralPath $Save).Hash -ne $hash) { throw 'Save changed before queuing' }
    $command = "mevr load $($expected.career) $($expected.name) $($expected.index) $($expected.type)"
    $queued = Ask $command
    $receipt.queued = $queued
    if ($queued -notmatch '^mevr load: queued ') { throw 'Native load request was not acknowledged' }
    $transition = $false; $done = $false
    while ([DateTime]::UtcNow -lt $deadline -and -not $done) {
        Start-Sleep -Seconds 1
        $state = ConvertFrom-LoadState (Ask 'mevr state') $Game
        if (-not $state) { continue }
        $transition = $transition -or (Test-LoadTransition $before $state $Game)
        $receipt.after = $state
        $receipt.transitionObserved = $transition
        $receipt.gameplayObserved = Test-LoadGameplay $state
        if ($ArriveAtWheel -and $transition -and (Test-LoadWheel $state)) {
            # -ArriveAtWheel: the conversation the save lands in is the arrival once its descriptor is accepted and it still
            # stands at the next poll with the same identities (no reply picked here: the caller's route answers it).
            if (-not $receipt.descriptorAccepted) { Read-LoadDescriptor }
            if (-not $receipt.descriptorAccepted) { continue }
            $stable = ConvertFrom-LoadState (Ask 'mevr state') $Game
            if ($stable) { $receipt.after = $stable }
            $done = (Test-LoadWheel $stable) -and -not (Test-LoadTransition $state $stable $Game)
            $receipt.arrivedAtWheel = $done
            continue
        }
        # The save landed on a wheel (load-common Get-LoadWheelAction): the loaded save's descriptor, then a reply.
        $action = Get-LoadWheelAction $wheel $state $transition ([DateTime]::UtcNow) $WheelAfterSeconds ([bool]$receipt.descriptorAccepted)
        if ($action -eq 'descriptor') {
            Read-LoadDescriptor
        } elseif ($action -eq 'pick') {
            Update-LoadWheel $wheel ("" + (Ask "mevr convo pick $($wheel.position)")) ([DateTime]::UtcNow) $WheelAfterSeconds | Out-Null
        }
        if ($action -ne 'none') { continue }
        if (-not $transition -or -not $receipt.gameplayObserved) { continue }
        if (-not (Test-LoadWheelAnswered $wheel) -or -not $receipt.descriptorAccepted) {
            # After a reply the descriptor was matched at the wheel, before the ride could autosave or travel.
            Read-LoadDescriptor
        }
        if (-not $receipt.descriptorAccepted) { continue }
        # Recheck gameplay after the descriptor request, not an earlier title/loading sample.
        $stable = ConvertFrom-LoadState (Ask 'mevr state') $Game
        $done = (Test-LoadGameplay $stable) -and -not (Test-LoadTransition $state $stable $Game)
        if ($stable) { $receipt.after = $stable }
    }
    if (-not $done) {
        $why = if ($receipt.after -and (Test-LoadWheel $receipt.after)) { ' (still at a conversation wheel, game mode 7)' } else { '' }
        throw "No observed identity transition plus matching descriptor and stable gameplay within timeout$why"
    }
    if (Test-LoadWheelAnswered $wheel) {
        # A reply loads (a ride): the console answers on a loading screen, so the drawn world decides (CLAUDE.md "The test loop").
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot '..\game-watch.ps1') -UntilWorld -TimeoutS 120 -Quiet | Out-Null
        $receipt.worldDrawnAfterPick = $LASTEXITCODE -eq 0
        if (-not $receipt.worldDrawnAfterPick) { throw "The world was not drawn after the wheel's reply (game-watch exit $LASTEXITCODE)" }
    }
    Assert-LoadOwner
    $receipt.passed = $true
} catch {
    $receipt.error = $_.Exception.Message
} finally {
    $receipt.finishedUtc = [DateTime]::UtcNow.ToString('o')
    try {
        $receipt.saveSha256After = (Get-FileHash -LiteralPath $Save).Hash
        $receipt.saveUnchanged = $receipt.saveSha256After -eq $hash
        $changes = @(Get-LoadArtifactChanges $artifactIdentity)
        $receipt.artifactsChanged = $changes
        $receipt.artifactsUnchanged = $changes.Count -eq 0
    } catch { $receipt.error = "Final hash verification failed: $($_.Exception.Message)" }
    if (-not $receipt.saveUnchanged -or -not $receipt.artifactsUnchanged) {
        $receipt.passed = $false
        if (-not $receipt.error) {
            $what = @()
            if (-not $receipt.saveUnchanged -and $receipt.saveSha256After) {
                $what += Format-LoadArtifactChange ([pscustomobject]@{ path = $Save; before = $hash; after = $receipt.saveSha256After })
            }
            $what += @($receipt.artifactsChanged | ForEach-Object { Format-LoadArtifactChange $_ })
            $receipt.error = 'Save or runtime artifact changed during load: ' + ($what -join '; ')
        }
    }
    $receipt.requests = @($requests.ToArray())
    $receipt.wheelPicks = @($wheel.picks.ToArray())
    $receipt | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $receiptDir 'receipt.json') -Encoding utf8
}
"Private load receipt: $receiptDir\receipt.json"
if (-not $receipt.passed) { throw $receipt.error }
$pickNote = if (@($receipt.wheelPicks | Where-Object { $_.picked }).Count) { "; the save's wheel answered ($(@($receipt.wheelPicks | Where-Object { $_.picked } | ForEach-Object { $_.command }) -join ', ')), the world drawn after" } else { '' }
$descriptorNote = if ($receipt.descriptorAccepted -eq 'exact') { 'exact descriptor' } else { 'the game''s own save written at the load (-AutosaveAtLoad)' }
$arrivalNote = if ($receipt.arrivedAtWheel) { 'its conversation standing (-ArriveAtWheel, unanswered)' } else { 'gameplay' }
"$Game normal save loaded: $($file.Name); observed transition, $descriptorNote, $arrivalNote and unchanged source hash$pickNote"

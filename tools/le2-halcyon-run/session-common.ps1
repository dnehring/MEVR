# SPDX-License-Identifier: MIT
# Shared validation for this existing runner. No action is performed when dot-sourced.
function Read-RunLog([string]$Path) {
    # The live host keeps a writer open (_SH_DENYWR). Readers must share that writer;
    # File.ReadAllText's default sharing conflicts even though the host permits reads.
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
    try {
        $reader = New-Object IO.StreamReader($stream)
        try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
    } finally { $stream.Dispose() }
}
function Get-RunNames([string]$Game) {
    if ($Game -notin @('LE2', 'LE3')) { throw 'Game must be LE2 or LE3' }
    $n = $Game.Substring(2)
    [pscustomobject]@{ game = $Game; number = $n; folder = "ME$n"; process = "MassEffect$n";
        current = (Join-Path $env:LOCALAPPDATA "MEVR\sessions\$($Game.ToLower())-current.json") }
}
function Assert-RunMode([string]$Game, [bool]$DesktopDump, [bool]$EngineProbe = $false, [bool]$EngineRequests = $false, [bool]$RendererPreview = $false, [bool]$RealHeadset = $false) {
    if ($Game -notin @('LE2', 'LE3')) { throw 'Unsupported game mode' }
    # -RealHeadset (the headset tour, research/113): the owner in the real headset on the installed build; the stretch backs
    # up and restores as any other, but deploys nothing and turns no fake headset on. Either game, no other mode.
    if ($RealHeadset) {
        if ($DesktopDump -or $EngineProbe -or $EngineRequests -or $RendererPreview) { throw 'RealHeadset cannot be combined with desktop/probe/request/preview modes' }
        return
    }
    if ($RendererPreview -and ($Game -ne 'LE3' -or $DesktopDump -or $EngineProbe -or $EngineRequests)) {
        throw 'RendererPreview is LE3 only and cannot be combined with desktop/probe/request modes'
    }
    if ($Game -eq 'LE3' -and -not ($DesktopDump -or $RendererPreview)) { throw 'LE3 requires explicit DesktopDump or RendererPreview mode' }
    if ($Game -eq 'LE2' -and ($DesktopDump -or $RendererPreview)) { throw 'LE2 supports the existing VR mode only' }
    if ($EngineRequests -and -not $EngineProbe) { throw 'EngineRequests requires EngineProbe' }
    if ($EngineProbe -and ($Game -ne 'LE3' -or -not $DesktopDump)) { throw 'EngineProbe requires LE3 DesktopDump protection' }
}
function Assert-RunSession($Open, [string]$Holder, [string]$Game, [bool]$DesktopDump, [bool]$EngineProbe = $false, [bool]$EngineRequests = $false, [bool]$RendererPreview = $false, [bool]$RealHeadset = $false) {
    Assert-RunMode $Game $DesktopDump $EngineProbe $EngineRequests $RendererPreview $RealHeadset
    if (-not $Holder -or $Open.holder -ne $Holder) { throw 'Session holder does not match -Holder' }
    $recordedReal = if ($Open.PSObject.Properties['realHeadset']) { $Open.realHeadset } else { $false }
    if ($recordedReal -isnot [bool] -or $recordedReal -ne $RealHeadset) { throw 'Session real-headset mode differs from request' }
    $recordedGame = if ($Open.PSObject.Properties['game']) { $Open.game } else { 'LE2' }
    $recordedDump = if ($Open.PSObject.Properties['desktopDump']) { $Open.desktopDump } else { $false }
    if ($recordedDump -isnot [bool]) { throw 'desktopDump metadata must be a JSON boolean' }
    if ($recordedGame -ne $Game -or $recordedDump -ne $DesktopDump) { throw 'Session game/mode differs from the requested game/mode' }
    $recordedProbe = if ($Open.PSObject.Properties['engineProbe']) { $Open.engineProbe } else { $false }
    if ($recordedProbe -isnot [bool] -or $recordedProbe -ne $EngineProbe) { throw 'Session engine-probe mode differs from request' }
    $recordedRequests = if ($Open.PSObject.Properties['engineRequests']) { $Open.engineRequests } else { $false }
    if ($recordedRequests -isnot [bool] -or $recordedRequests -ne $EngineRequests) { throw 'Session request mode differs from request' }
    $recordedPreview = if ($Open.PSObject.Properties['rendererPreview']) { $Open.rendererPreview } else { $false }
    if ($recordedPreview -isnot [bool] -or $recordedPreview -ne $RendererPreview) { throw 'Session renderer-preview mode differs from request' }
    if ($RendererPreview -and (-not $Open.PSObject.Properties['desktopDump'] -or -not $Open.PSObject.Properties['engineProbe'] -or
        -not $Open.PSObject.Properties['engineRequests'])) { throw 'Preview requires explicit false desktop/probe/request metadata' }
}
function Assert-RunLock([string]$Holder) {
    $path = Join-Path $env:LOCALAPPDATA 'MEVR\game-run.lock'
    if (-not (Test-Path -LiteralPath $path)) { throw 'No owned game-run lock' }
    $held = Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
    if ($held.holder -ne $Holder) { throw 'Game-run lock belongs to another holder' }
}
function Resolve-RunChild([string]$Root, [string]$Relative) {
    $base = [IO.Path]::GetFullPath($Root).TrimEnd('\')
    # Manifest relatives historically begin with a slash; fully qualified session paths also occur.
    $path = if ([IO.Path]::IsPathRooted($Relative) -and $Relative -match '^[A-Za-z]:|^\\\\') {
        [IO.Path]::GetFullPath($Relative)
    } else { [IO.Path]::GetFullPath((Join-Path $base $Relative.TrimStart('\', '/'))) }
    if (-not $path.StartsWith($base + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Run path escapes its intended root' }
    return $path
}
function Read-RunSession([string]$Holder, [string]$Game, [bool]$DesktopDump, [bool]$EngineProbe = $false, [bool]$EngineRequests = $false, [bool]$RendererPreview = $false, [bool]$RealHeadset = $false) {
    $names = Get-RunNames $Game
    if (-not (Test-Path -LiteralPath $names.current)) { throw "No $Game stretch is open" }
    $open = Get-Content -LiteralPath $names.current -Raw | ConvertFrom-Json
    Assert-RunSession $open $Holder $Game $DesktopDump $EngineProbe $EngineRequests $RendererPreview $RealHeadset
    Assert-RunLock $Holder
    $sessions = Join-Path $env:LOCALAPPDATA 'MEVR\sessions'
    $safe = Resolve-RunChild $sessions $open.session
    if ($safe -ne [IO.Path]::GetFullPath($open.session) -or -not (Test-Path -LiteralPath $safe)) { throw 'Invalid session directory' }
    Assert-RunUnlinkedPath $safe
    return $open
}
function Write-RunSession($Open, [string]$Current) {
    $temporary = "$Current.tmp"
    $Open | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $temporary -Encoding utf8
    Move-Item -LiteralPath $temporary -Destination $Current -Force
}
function Backup-RunConsole($Open, [string]$Current, [string]$ChannelRoot,
    [string[]]$Names = @('console.request', 'console.result'), [string]$Metadata = 'consoleBefore', [string]$Directory = 'console-before') {
    Assert-RunUnlinkedPath $ChannelRoot
    foreach ($name in $Names) { Assert-RunUnlinkedPath (Join-Path $ChannelRoot $name); if ($name -notmatch '^[A-Za-z0-9_-]+\.(request|result|json)$') { throw 'Invalid channel name' } }
    $backup = Resolve-RunChild $Open.session $Directory
    if (-not $Open.PSObject.Properties[$Metadata]) {
        New-Item -ItemType Directory -Force -Path $backup | Out-Null
        $before = @{}
        foreach ($name in $Names) {
            $path = Join-Path $ChannelRoot $name
            $before[$name] = $null
            if (Test-Path -LiteralPath $path) {
                $hash = (Get-FileHash -LiteralPath $path).Hash
                Copy-Item -LiteralPath $path -Destination (Join-Path $backup $name)
                if ((Get-FileHash -LiteralPath (Join-Path $backup $name)).Hash -ne $hash) { throw 'Console backup mismatch' }
                $before[$name] = $hash
            }
        }
        $Open | Add-Member -NotePropertyName $Metadata -NotePropertyValue ([pscustomobject]$before)
        Write-RunSession $Open $Current
    }
    foreach ($name in $Names) {
        $property = $Open.$Metadata.PSObject.Properties[$name]
        if ($null -eq $property) { throw 'Incomplete channel metadata' }
        if ($null -ne $property.Value -and (Get-FileHash -LiteralPath (Join-Path $backup $name)).Hash -ne $property.Value) { throw 'Channel backup changed' }
    }
    # Clear stale requests before the diagnostic consumer starts. Preserve every generation.
    foreach ($name in $Names) {
        $path = Join-Path $ChannelRoot $name
        if (Test-Path -LiteralPath $path) {
            Move-Item -LiteralPath $path -Destination (Join-Path $backup ([Guid]::NewGuid().ToString('N') + '-' + $name))
        }
    }
}
function Restore-RunConsole($Open, [string]$ChannelRoot,
    [string[]]$Names = @('console.request', 'console.result'), [string]$Metadata = 'consoleBefore', [string]$Directory = 'console-before') {
    if (-not $Open.PSObject.Properties[$Metadata]) { throw 'Missing console channel backup metadata' }
    Assert-RunUnlinkedPath $ChannelRoot
    foreach ($name in $Names) { Assert-RunUnlinkedPath (Join-Path $ChannelRoot $name); if ($name -notmatch '^[A-Za-z0-9_-]+\.(request|result|json)$') { throw 'Invalid channel name' } }
    $backup = Resolve-RunChild $Open.session $Directory
    foreach ($name in $Names) {
        $property = $Open.$Metadata.PSObject.Properties[$name]
        if ($null -eq $property) { throw 'Incomplete console channel backup metadata' }
        $hash = $property.Value
        if ($null -ne $hash -and ($hash -notmatch '^[0-9A-Fa-f]{64}$' -or
            (Get-FileHash -LiteralPath (Join-Path $backup $name)).Hash -ne $hash)) { throw 'Console backup changed' }
    }
    foreach ($name in $Names) {
        $path = Join-Path $ChannelRoot $name
        if (Test-Path -LiteralPath $path) {
            Move-Item -LiteralPath $path -Destination (Join-Path $backup ([Guid]::NewGuid().ToString('N') + '-after-' + $name))
        }
        $hash = $Open.$Metadata.PSObject.Properties[$name].Value
        if ($null -ne $hash) {
            Copy-Item -LiteralPath (Join-Path $backup $name) -Destination $path
            if ((Get-FileHash -LiteralPath $path).Hash -ne $hash) { throw 'Console restoration mismatch' }
        }
    }
}
function Get-RunManifest([string]$Root) {
    @(Get-ChildItem -LiteralPath $Root -Recurse -File -Force | ForEach-Object {
        [pscustomobject]@{ rel = $_.FullName.Substring($Root.TrimEnd('\').Length); hash = (Get-FileHash -LiteralPath $_.FullName).Hash }
    })
}
function Assert-RunTree([string]$Root) {
    if (-not (Test-Path -LiteralPath $Root -PathType Container)) { throw 'Expected a directory for backup/restore' }
    if (((Get-Item -LiteralPath $Root).Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        @(Get-ChildItem -LiteralPath $Root -Recurse -Force | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }).Count) {
        throw 'Backup/restore tree contains a reparse point'
    }
}
function Backup-RunRoot([string]$Live, [string]$Backup, [string]$Manifest) {
    # Reparse traversal could escape the selected profile/install; refuse before copying.
    Assert-RunTree $Live
    $before = @(Get-RunManifest $Live)
    & robocopy $Live $Backup /E /COPY:DAT /DCOPY:T /R:2 /W:1 /NFL /NDL /NJH /NJS /NP /XJ | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Backup robocopy failed: exit $LASTEXITCODE" }
    $after = @(Get-RunManifest $Live)
    $copied = @(Get-RunManifest $Backup)
    if ($before.Count -ne $after.Count -or $before.Count -ne $copied.Count) { throw 'Backup file count mismatch' }
    foreach ($entry in $before) {
        $source = Resolve-RunChild $Live $entry.rel
        $dest = Resolve-RunChild $Backup $entry.rel
        if ((Get-FileHash -LiteralPath $source).Hash -ne $entry.hash -or (Get-FileHash -LiteralPath $dest).Hash -ne $entry.hash) {
            throw 'Backup checksum mismatch or source changed while backing up'
        }
    }
    ConvertTo-Json -InputObject $before -Depth 3 | Set-Content -LiteralPath $Manifest -Encoding utf8
}
function Assert-RunBackup([string]$Live, [string]$Backup, [string]$Manifest) {
    Assert-RunTree $Live
    Assert-RunTree $Backup
    $raw = Get-Content -LiteralPath $Manifest -Raw
    $parsed = $raw | ConvertFrom-Json
    $entries = @($parsed)
    if (-not $entries.Count -and $raw -notmatch '^\s*\[\s*\]\s*$') { throw 'Missing backup manifest entries' }
    $seen = @{}
    foreach ($e in $entries) {
        if (-not $e.rel -or $e.hash -notmatch '^[0-9a-fA-F]{64}$' -or $seen.ContainsKey($e.rel)) { throw 'Invalid backup manifest entry' }
        $seen[$e.rel] = $true
        $null = Resolve-RunChild $Live $e.rel
        $source = Resolve-RunChild $Backup $e.rel
        if ((Get-FileHash -LiteralPath $source).Hash -ne $e.hash) { throw 'Backup changed; restore refused' }
    }
    if (@(Get-RunManifest $Backup).Count -ne $entries.Count) { throw 'Incomplete backup manifest; restore refused' }
}
function ConvertTo-RunUtc($Value) {
    # A session file's time, read back. PowerShell 7.5+ ConvertFrom-Json returns an ISO string as a DateTime of Kind Utc;
    # [DateTime]::Parse of that object stringifies it without its kind and ToUniversalTime then shifts it by the zone's
    # offset again (2026-12-20: SteamVR's helpers refused as started 7 hours before the launch). 5.1 returns the string.
    if ($Value -is [DateTime]) { return $Value.ToUniversalTime() }
    [DateTime]::Parse([string]$Value, [Globalization.CultureInfo]::InvariantCulture, [Globalization.DateTimeStyles]::RoundtripKind).ToUniversalTime()
}
function ConvertTo-RunUtcText($Value) {
    # A recorded start time as the text Get-RunProcessIdentity writes, whichever PowerShell read the session file (7.5+ gives
    # a DateTime, and comparing that with the text always differed: SteamVR's own server was refused as replaced, 2026-12-21).
    # Anything else is returned as it is, so a missing or malformed time still matches nothing.
    if ($Value -is [DateTime]) { return $Value.ToUniversalTime().ToString('o') }
    return [string]$Value
}
function Get-RunProcessIdentity($Process) {
    [pscustomobject]@{ pid = $Process.Id; path = $Process.Path; startedUtc = $Process.StartTime.ToUniversalTime().ToString('o') }
}
function Get-RunLaunchIdentity([int]$ProcessId, [string]$ExpectedPath, [DateTime]$RequestedUtc) {
    # Name enumeration may outlive a short-lived launcher. Resolve its ID again before reading identity.
    $process = Get-Process -Id $ProcessId -ErrorAction SilentlyContinue
    if (-not $process) { return $null }
    $path = $null; $started = $null
    try { $path = $process.Path; $started = $process.StartTime.ToUniversalTime() } catch { }
    # Null Path / unavailable StartTime is common after exit, but is not permission to adopt a live process.
    $still = Get-Process -Id $ProcessId -ErrorAction SilentlyContinue
    if (-not $still -or $still.HasExited) { return $null }
    $stillPath = $null; $stillStarted = $null
    try { $stillPath = $still.Path; $stillStarted = $still.StartTime.ToUniversalTime() } catch { }
    if ($still.HasExited) { return $null }
    $observed = "pid=$ProcessId path='$stillPath' startedUtc='$(if ($stillStarted) { $stillStarted.ToString('o') } else { 'unavailable' })'"
    # A newly created Steam launcher can expose its identity only on the second
    # observation. Do not adopt from that single sample or abort before its game
    # is discovered: leave it pending for the bounded launch loop. Fully observed
    # wrong identities and persistent unreadability still fail closed below.
    if ((-not $path -or -not $started) -and (-not $path -or $path -eq $stillPath) -and
        (-not $started -or $started -eq $stillStarted) -and $stillPath -eq $ExpectedPath -and
        $stillStarted -and $stillStarted -ge $RequestedUtc) { return $null }
    if (-not $path -or -not $started -or -not $stillPath -or -not $stillStarted -or
        $path -ne $stillPath -or $started -ne $stillStarted) {
        throw "Live process identity unavailable or changed; not adopted ($observed)"
    }
    if ($stillPath -ne $ExpectedPath -or $stillStarted -lt $RequestedUtc) {
        throw "Unexpected live process; not adopted ($observed; expectedPath='$ExpectedPath' requestedUtc='$($RequestedUtc.ToString('o'))')"
    }
    [pscustomobject]@{ pid = $ProcessId; path = $stillPath; startedUtc = $stillStarted.ToString('o') }
}
function Assert-RunProcess($Process, $Recorded, [string]$ExpectedPath) {
    if (-not $Recorded -or $Process.Id -ne $Recorded.pid -or
        $Process.Path -ne $ExpectedPath -or $Process.Path -ne $Recorded.path -or
        $Process.StartTime.ToUniversalTime().ToString('o') -ne (ConvertTo-RunUtcText $Recorded.startedUtc)) { throw 'Unowned or changed process: refusing to stop it' }
}
# Stopping an owned process (2026-11-27, lane BETA5; BETA3's trap): ME2's teardown after Stop-Process -Force can outlast one
# 15 s wait, so launch.ps1 -Stop threw "Owned game did not exit within 15 seconds" and a stretch's finally never reached
# restore.ps1. The stop now asks again after each wait the process outlived (15, 20 and 25 s: a minute in all), and a second
# -Stop accepts the process the first one already asked to end: an exiting process reports no Path and may report no
# StartTime, so its recorded PID and whatever of its identity still reads are compared (a mismatch of either is refused).
function Assert-RunProcessForStop($Process, $Recorded, [string]$ExpectedPath) {
    if (-not $Recorded -or $Process.Id -ne $Recorded.pid) { throw 'Unowned or changed process: refusing to stop it' }
    $path = $null; $started = $null
    try { $path = $Process.Path } catch { }
    try { $started = $Process.StartTime.ToUniversalTime().ToString('o') } catch { }
    if (($path -and ($path -ne $ExpectedPath -or $path -ne $Recorded.path)) -or ($started -and $started -ne (ConvertTo-RunUtcText $Recorded.startedUtc))) {
        throw 'Unowned or changed process: refusing to stop it'
    }
}
function Test-RunGone($Process) {
    if (Test-RunExited $Process) { return $true }
    return -not (Get-Process -Id $Process.Id -ErrorAction SilentlyContinue)
}
function Stop-RunProcess($Process, [scriptblock]$Ask, [int[]]$WaitsMs = @(15000, 20000, 25000)) {
    # $Ask is the caller's Stop-Process, given the attempt's index (0 first); true once the process is gone.
    for ($i = 0; $i -lt $WaitsMs.Count; $i++) {
        if (Test-RunGone $Process) { return $true }
        try { & $Ask $i } catch { }   # an exiting process can refuse another ask (access denied, already exiting)
        $exited = $false
        try { $exited = [bool]$Process.WaitForExit($WaitsMs[$i]) } catch { Start-Sleep -Milliseconds $WaitsMs[$i] }
        if ($exited -or (Test-RunGone $Process)) { return $true }
    }
    return $false
}
# Launch adoption over time (2026-11-16, gotcha launcher-suspended-by-ea). Steam starts EA's EASteamLauncher, which
# creates MassEffectLauncher.exe SUSPENDED and resumes it 0.2-14 s later; a suspended (or exiting) process reports no
# Path while its StartTime reads, so one double read (Get-RunLaunchIdentity) cannot judge it. launch.ps1 instead
# tracks every candidate of a name across polls: a live candidate whose identity is not readable yet is waited for
# (bounded), one that exits is dropped, and only a single live candidate whose identity has stayed readable and
# unchanged for the settle time is adopted. Wrong path, a start before the request, a PID whose identity changes,
# another runner's recorded process and two live candidates at once are refused, as before.
function Test-RunExited($Process) {
    # HasExited needs a process handle; when it cannot be read the process counts as alive (and unreadable).
    try { return [bool]$Process.HasExited } catch { return $false }
}
function Read-RunCandidate([int]$ProcessId) {
    # One observation: the PID resolved twice. Never throws for an unreadable identity; reports what was read.
    $gone = [pscustomobject]@{ pid = $ProcessId; alive = $false; readable = $false; changed = $false; path = $null; startedUtc = $null }
    $process = Get-Process -Id $ProcessId -ErrorAction SilentlyContinue
    if (-not $process) { return $gone }
    $path = $null; $started = $null
    try { $path = $process.Path } catch { }
    try { $started = $process.StartTime.ToUniversalTime() } catch { }
    $still = Get-Process -Id $ProcessId -ErrorAction SilentlyContinue
    if (-not $still -or (Test-RunExited $still)) { return $gone }
    $stillPath = $null; $stillStarted = $null
    try { $stillPath = $still.Path } catch { }
    try { $stillStarted = $still.StartTime.ToUniversalTime() } catch { }
    if (Test-RunExited $still) { return $gone }
    # A field read on both samples that differs is a replaced PID, never a slow start.
    $changed = [bool](($path -and $stillPath -and $path -ne $stillPath) -or
        ($null -ne $started -and $null -ne $stillStarted -and $started -ne $stillStarted))
    $readable = [bool]($path -and $stillPath -and $null -ne $started -and $null -ne $stillStarted -and -not $changed)
    [pscustomobject]@{ pid = $ProcessId; alive = $true; readable = $readable; changed = $changed
        path = $(if ($stillPath) { $stillPath } else { $path })
        startedUtc = $(if ($null -ne $stillStarted) { $stillStarted } else { $started }) }
}
function Get-RunParentText([int]$ProcessId) {
    # Diagnostics only (who started a candidate); never used for ownership.
    try {
        $row = Get-CimInstance Win32_Process -Filter "ProcessId = $ProcessId" -ErrorAction Stop
        if (-not $row) { return 'parent unknown (process gone)' }
        $parent = Get-Process -Id $row.ParentProcessId -ErrorAction SilentlyContinue
        $name = if (-not $parent) { 'exited' } elseif ($row.CreationDate -and $parent.StartTime -gt $row.CreationDate) { 'exited (PID reused)' } else { $parent.ProcessName }
        return "parent $name pid $($row.ParentProcessId)"
    } catch { return "parent unknown ($($_.Exception.Message))" }
}
function Get-RunForeignProcesses([string]$Current) {
    # Processes another runner's open session (another *-current.json) records. Unparseable files are skipped:
    # the global run lock already keeps two runners apart; this only refuses a recorded match.
    $sessions = Join-Path $env:LOCALAPPDATA 'MEVR\sessions'
    $rows = @()
    foreach ($file in @(Get-ChildItem -LiteralPath $sessions -Filter '*-current.json' -File -ErrorAction SilentlyContinue)) {
        if ([IO.Path]::GetFullPath($file.FullName) -ieq [IO.Path]::GetFullPath($Current)) { continue }
        $other = $null
        try { $other = Get-Content -LiteralPath $file.FullName -Raw | ConvertFrom-Json } catch { continue }
        foreach ($name in @('gameProcess', 'launcherProcess')) {
            $property = $other.PSObject.Properties[$name]
            if ($property -and $property.Value -and $property.Value.pid) {
                $rows += [pscustomobject]@{ pid = [int]$property.Value.pid; startedUtc = ConvertTo-RunUtcText $property.Value.startedUtc; source = $file.Name }
            }
        }
    }
    return $rows
}
function New-RunAdoption([string]$Label, [string]$ExpectedPath, [DateTime]$RequestedUtc,
    [double]$SettleSeconds = 0, [double]$UnreadableSeconds = 60) {
    [pscustomobject]@{ label = $Label; expectedPath = $ExpectedPath; requestedUtc = $RequestedUtc; settleSeconds = $SettleSeconds
        unreadableSeconds = $UnreadableSeconds; candidates = @{}; adopted = $null; printed = 0
        log = (New-Object Collections.Generic.List[string]) }
}
function Add-RunAdoptionLog($Adoption, [DateTime]$Now, [string]$Text) {
    $Adoption.log.Add("[$($Now.ToLocalTime().ToString('HH:mm:ss.fff'))] $($Adoption.label) $Text")
}
function Format-RunCandidate($Observation) {
    $started = if ($null -ne $Observation.startedUtc) { $Observation.startedUtc.ToString('o') } else { 'unavailable' }
    "pid=$($Observation.pid) path='$($Observation.path)' startedUtc='$started'"
}
function Step-RunAdoption($Adoption, [object[]]$Observations, [DateTime]$Now, [object[]]$Foreign = @()) {
    # $Observations: Read-RunCandidate for every PID of the name enumerated this poll (a PID absent has exited).
    # Returns the adopted identity (pid, path, startedUtc as now recorded) or $null; throws on every refusal.
    $A = $Adoption
    $seen = @{}
    $live = @()
    foreach ($o in @($Observations)) {
        if ($null -eq $o) { continue }
        $key = [string]$o.pid
        $seen[$key] = $true
        $c = $A.candidates[$key]
        $text = Format-RunCandidate $o
        $parent = if ($o.PSObject.Properties['parent'] -and $o.parent) { "; $($o.parent)" } else { '' }
        if (-not $o.alive) {
            if (-not $c) {
                $A.candidates[$key] = [pscustomobject]@{ pid = $o.pid; firstSeen = $Now; readableSince = $null; unreadableSince = $null; identity = $null; exited = $true }
                Add-RunAdoptionLog $A $Now "pid=$($o.pid) seen as it exited; not adopted"
            } elseif (-not $c.exited) {
                $c.exited = $true
                Add-RunAdoptionLog $A $Now "pid=$($o.pid) exited $([int]($Now - $c.firstSeen).TotalSeconds) s after it was seen; not adopted"
            }
            continue
        }
        if ($c -and $c.exited) {
            throw "$($A.label) PID $($o.pid) is alive again after it exited (PID reused); not adopted ($text)"
        }
        if (-not $c) {
            $c = [pscustomobject]@{ pid = $o.pid; firstSeen = $Now; readableSince = $null; unreadableSince = $null; identity = $null; exited = $false }
            $A.candidates[$key] = $c
            Add-RunAdoptionLog $A $Now "candidate seen: $text$parent"
        }
        # Refusals that waiting never cures.
        foreach ($row in @($Foreign)) {
            if ($row.pid -eq $o.pid -and ($null -eq $o.startedUtc -or $row.startedUtc -eq $o.startedUtc.ToString('o'))) {
                throw "$($A.label) $text is recorded by another runner's session ($($row.source)); not adopted"
            }
        }
        if ($o.changed) { throw "Live process identity changed between reads; not adopted ($text)" }
        if (($o.path -and $o.path -ne $A.expectedPath) -or ($null -ne $o.startedUtc -and $o.startedUtc -lt $A.requestedUtc)) {
            throw "Unexpected live process; not adopted ($text; expectedPath='$($A.expectedPath)' requestedUtc='$($A.requestedUtc.ToString('o'))')"
        }
        if ($o.readable) {
            $identity = [pscustomobject]@{ pid = $o.pid; path = $o.path; startedUtc = $o.startedUtc.ToString('o') }
            if ($c.identity -and ($c.identity.path -ne $identity.path -or $c.identity.startedUtc -ne $identity.startedUtc)) {
                throw "Live process identity changed since it was first read (PID replaced); not adopted ($text)"
            }
            $c.identity = $identity
            if ($c.unreadableSince) {
                Add-RunAdoptionLog $A $Now "pid=$($o.pid) readable after $([math]::Round(($Now - $c.unreadableSince).TotalSeconds, 1)) s unreadable"
                $c.unreadableSince = $null
            }
            if (-not $c.readableSince) {
                $c.readableSince = $Now
                Add-RunAdoptionLog $A $Now "pid=$($o.pid) identity readable ($text); settling $($A.settleSeconds) s"
            }
        } else {
            if ($c.readableSince) {
                $c.readableSince = $null
                Add-RunAdoptionLog $A $Now "pid=$($o.pid) identity no longer readable while alive; settle restarts"
            }
            if (-not $c.unreadableSince) {
                $c.unreadableSince = $Now
                Add-RunAdoptionLog $A $Now "pid=$($o.pid) identity not readable yet (suspended, starting or exiting): $text; waiting up to $($A.unreadableSeconds) s"
            } elseif (($Now - $c.unreadableSince).TotalSeconds -gt $A.unreadableSeconds) {
                throw "Live process identity unavailable for over $($A.unreadableSeconds) seconds; not adopted ($text)"
            }
        }
        $live += $c
    }
    foreach ($key in @($A.candidates.Keys)) {
        $c = $A.candidates[$key]
        if (-not $seen.ContainsKey($key) -and -not $c.exited) {
            $c.exited = $true
            $what = if ($A.adopted -and $A.adopted.pid -eq $c.pid) { 'recorded earlier' } else { 'not adopted' }
            Add-RunAdoptionLog $A $Now "pid=$($c.pid) exited $([int]($Now - $c.firstSeen).TotalSeconds) s after it was seen; $what"
        }
    }
    if ($live.Count -gt 1) {
        throw "Multiple live $($A.label) processes ($((@($live | ForEach-Object { $_.pid })) -join ', ')); refusing to adopt them"
    }
    if ($live.Count -eq 1 -and $live[0].readableSince -and ($Now - $live[0].readableSince).TotalSeconds -ge $A.settleSeconds) {
        $c = $live[0]
        if (-not $A.adopted -or $A.adopted.pid -ne $c.identity.pid -or $A.adopted.startedUtc -ne $c.identity.startedUtc) {
            $A.adopted = $c.identity
            Add-RunAdoptionLog $A $Now "adopted pid=$($c.pid): alive, readable and unchanged for $([math]::Round(($Now - $c.readableSince).TotalSeconds, 1)) s"
        }
        return $c.identity
    }
    return $null
}
function Get-RunAdoptionLines($Adoption) {
    # The log lines not yet handed out, for printing and the session's launch-candidates.txt.
    $lines = @()
    for (; $Adoption.printed -lt $Adoption.log.Count; $Adoption.printed++) { $lines += $Adoption.log[$Adoption.printed] }
    return $lines
}
function Assert-RunDumpHost([string]$HostPath, [bool]$EngineProbe = $false) {
    $marker = if ($EngineProbe) { 'engine-probe: host renderer disabled' } else { 'dump-only: code dump attempted; renderer and hooks disabled' }
    if (-not [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($HostPath)).Contains($marker)) {
        throw 'Selected host lacks the requested development desktop gate; refusing a possible VR launch'
    }
}
function Assert-RunDesktopConfig([string]$Config, [bool]$EngineProbe, [bool]$EngineRequests = $false) {
    $key = if ($EngineProbe) { 'engineProbe' } else { 'dumpOnly' }
    $suffix = if ($EngineRequests -and $EngineProbe) { '\s+engineProbeRequests\s*=\s*1' } else { '' }
    if (($EngineRequests -and -not $EngineProbe) -or $Config.Trim() -notmatch ('^\[Debug\]\s+(shared\s*=\s*0\s+)?' + $key + '\s*=\s*1' + $suffix + '$')) {
        throw 'Desktop diagnostic configuration changed since prep'
    }
}
function Confirm-RunReflection([string]$Path, [DateTime]$Started) {
    if ((Get-Item -LiteralPath $Path).LastWriteTimeUtc -lt $Started) { throw 'Stale reflection report' }
    $report = Read-RunLog $Path | ConvertFrom-Json
    foreach ($key in @('checks', 'agree', 'mismatches', 'notReflected')) {
        if ($null -eq $report.$key -or $report.$key -is [string] -or $report.$key -is [bool] -or
            $report.$key -lt 0 -or [math]::Floor($report.$key) -ne $report.$key) { throw 'Invalid reflection counts' }
    }
    $rows = @($report.rows)
    if ($report.checks -lt 1 -or $report.agree -lt 1 -or $rows.Count -ne $report.checks -or
        $report.agree + $report.mismatches + $report.notReflected -ne $report.checks) { throw 'Incomplete reflection report' }
    foreach ($row in $rows) {
        if ($row.agree -isnot [bool] -or $row.notReflected -isnot [bool]) { throw 'Invalid reflection row' }
    }
    if (@($rows | Where-Object { $_.agree }).Count -ne $report.agree -or
        @($rows | Where-Object { -not $_.agree -and $_.notReflected }).Count -ne $report.notReflected -or
        @($rows | Where-Object { -not $_.agree -and -not $_.notReflected }).Count -ne $report.mismatches) {
        throw 'Reflection rows disagree with totals'
    }
    if ($report.mismatches -ne 0) { throw "Reflection probe found $($report.mismatches) mismatches; inspect the report" }
    [pscustomobject]@{ path = $Path; sha256 = (Get-FileHash -LiteralPath $Path).Hash;
        checks = $report.checks; agree = $report.agree; notReflected = $report.notReflected;
        note = 'Reflection cross-check only; not gameplay or VR acceptance' }
}
function Get-RunTextIdentity([string]$Exe) {
    # Only the bounded PE header fields that CodeDump writes; no code disassembly.
    $bytes = [IO.File]::ReadAllBytes($Exe)
    if ($bytes.Length -lt 64 -or [BitConverter]::ToUInt16($bytes, 0) -ne 0x5A4D) { throw 'Invalid executable DOS header' }
    $nt = [BitConverter]::ToInt32($bytes, 60)
    if ($nt -lt 64 -or $nt -gt $bytes.Length - 24 -or [BitConverter]::ToUInt32($bytes, $nt) -ne 0x4550) { throw 'Invalid PE header' }
    $sections = [BitConverter]::ToUInt16($bytes, $nt + 6)
    $table = $nt + 24 + [BitConverter]::ToUInt16($bytes, $nt + 20)
    if ($sections -lt 1 -or $sections -gt 96 -or $table + 40 * $sections -gt $bytes.Length) { throw 'Invalid PE section table' }
    $matches = @()
    for ($i = 0; $i -lt $sections; $i++) {
        $at = $table + 40 * $i
        if ([Text.Encoding]::ASCII.GetString($bytes, $at, 8).TrimEnd([char]0) -eq '.text') {
            $matches += [pscustomobject]@{ timestamp = [BitConverter]::ToUInt32($bytes, $nt + 8);
                text_rva = [BitConverter]::ToUInt32($bytes, $at + 12); text_size = [BitConverter]::ToUInt32($bytes, $at + 8) }
        }
    }
    if ($matches.Count -ne 1 -or $matches[0].text_size -eq 0) { throw 'Expected one nonempty PE .text section' }
    return $matches[0]
}
function Confirm-RunDump([string]$Exe, [string]$DumpRoot) {
    $identity = Get-RunTextIdentity $Exe
    $stem = 'MassEffect-{0:X8}' -f $identity.timestamp
    $binary = Join-Path $DumpRoot "$stem.text.bin"
    $meta = Join-Path $DumpRoot "$stem.txt"
    $fields = @{}
    foreach ($line in Get-Content -LiteralPath $meta) {
        if ($line -match '^([^=]+)=(.*)$') {
            if ($fields.ContainsKey($Matches[1])) { throw 'Duplicate dump metadata key' }
            $fields[$Matches[1]] = $Matches[2]
        }
    }
    foreach ($key in @('timestamp', 'text_rva', 'text_size')) {
        if ($fields[$key] -notmatch '^0x[0-9a-fA-F]+$' -or [Convert]::ToUInt32($fields[$key].Substring(2), 16) -ne $identity.$key) {
            throw "Dump metadata differs from executable: $key"
        }
    }
    if ($fields['patched_starts'] -notmatch '^\d+$' -or (Get-Item -LiteralPath $binary).Length -ne $identity.text_size) { throw 'Invalid dump size or patch metadata' }
    $patchCount = [int]$fields['patched_starts']
    if (-not $fields.ContainsKey('patched')) { throw 'Missing patch list' }
    $patches = if ($fields['patched']) { @($fields['patched'].Split(',')) } else { @() }
    if ($patches.Count -ne $patchCount) { throw 'Dump patch count/list disagree' }
    foreach ($patch in $patches) {
        if ($patch -notmatch '^0x[0-9a-fA-F]+$') { throw 'Invalid patch RVA' }
        $rva = [Convert]::ToUInt32($patch.Substring(2), 16)
        if ($rva -lt $identity.text_rva -or [long]$rva -ge [long]$identity.text_rva + $identity.text_size) { throw 'Patch outside .text' }
    }
    [pscustomobject]@{ exeSha256 = (Get-FileHash -LiteralPath $Exe).Hash; binary = $binary; metadata = $meta;
        binarySha256 = (Get-FileHash -LiteralPath $binary).Hash; metadataSha256 = (Get-FileHash -LiteralPath $meta).Hash;
        writtenUtc = (Get-Item -LiteralPath $binary).LastWriteTimeUtc.ToString('o'); patchedStarts = $patchCount;
        note = 'Header/size/hash match only; dump may predate this launch and is not reflection or runtime acceptance' }
}
# Preview-only additions below. Existing desktop paths never invoke VR/environment helpers.
function Get-PreviewChannels {
    @('snapshot.request', 'record.request', 'replay.request', 'perf.request', 'eyediff.request',
      'mainmenu.request', 'voice.request', 'setup.request')
}
function Get-PreviewPaths {
    $steam = 'C:\Program Files (x86)\Steam'
    $vr = Join-Path $steam 'steamapps\common\SteamVR'
    [ordered]@{
        null = (Join-Path $vr 'drivers\null\resources\settings\default.vrsettings')
        steam = (Join-Path $steam 'config\steamvr.vrsettings')
        chaperone = (Join-Path $steam 'config\chaperone_info.vrchap')
        le1 = (Join-Path $steam 'steamapps\common\Mass Effect Legendary Edition\Game\ME1\Binaries\Win64\ASI\LE1MEVR.ini')
    }
}
function Assert-PreviewIdle($Paths, [string]$GlobalUndo) {
    if (Test-Path -LiteralPath $GlobalUndo) { throw 'Another fake-headset undo record exists; preview cannot take ownership' }
    if (Get-Process vrserver, vrmonitor, vrcompositor, vrdashboard, vrwebhelper, vrstartup -ErrorAction SilentlyContinue) {
        throw 'SteamVR is already running; preview cannot replace another VR session'
    }
    $steam = Get-Content -LiteralPath $Paths.steam -Raw | ConvertFrom-Json
    $nullDriver = Get-Content -LiteralPath $Paths.null -Raw | ConvertFrom-Json
    if ($nullDriver.driver_null.enable -isnot [bool]) { throw 'Cannot establish the null driver is disabled' }
    if (($steam.PSObject.Properties['steamvr'] -and $steam.steamvr.PSObject.Properties['forcedDriver'] -and $steam.steamvr.forcedDriver -eq 'null') -or
        $nullDriver.driver_null.enable -eq $true) { throw 'Null driver is already enabled; not this session to undo' }
}
function Assert-RunUnlinkedPath([string]$Path) {
    $probe = [IO.Path]::GetFullPath($Path)
    while ($probe) {
        if ((Test-Path -LiteralPath $probe) -and ((Get-Item -LiteralPath $probe -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw 'Linked path refused for protected file backup/restore'
        }
        $parent = [IO.Path]::GetDirectoryName($probe)
        if ($parent -eq $probe) { break }
        $probe = $parent
    }
}
function Backup-PreviewEnvironment([string]$Session, $Paths) {
    Assert-RunUnlinkedPath $Session
    foreach ($path in $Paths.Values) { Assert-RunUnlinkedPath $path }
    $backup = Resolve-RunChild $Session 'preview-environment'
    New-Item -ItemType Directory -Path $backup | Out-Null
    $rows = @()
    foreach ($key in $Paths.Keys) {
        $path = [IO.Path]::GetFullPath($Paths[$key]); $hash = $null
        if (Test-Path -LiteralPath $path) {
            $item = Get-Item -LiteralPath $path
            if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe environment file' }
            $hash = (Get-FileHash -LiteralPath $path).Hash
            Copy-Item -LiteralPath $path -Destination (Join-Path $backup $key)
            if ((Get-FileHash -LiteralPath (Join-Path $backup $key)).Hash -ne $hash -or (Get-FileHash -LiteralPath $path).Hash -ne $hash) {
                throw 'Environment backup mismatch'
            }
        }
        $rows += [pscustomobject]@{ key = $key; path = $path; hash = $hash }
    }
    return $rows
}
function Assert-PreviewEnvironment($Open, $Paths) {
    if (-not $Open.PSObject.Properties['previewEnvironment'] -or @($Open.previewEnvironment).Count -ne $Paths.Count) { throw 'Incomplete preview environment backup' }
    $backup = Resolve-RunChild $Open.session 'preview-environment'
    Assert-RunUnlinkedPath $backup
    Assert-RunTree $backup
    foreach ($path in $Paths.Values) { Assert-RunUnlinkedPath $path }
    $seen = @{}
    foreach ($row in $Open.previewEnvironment) {
        if (-not $Paths.Contains($row.key) -or $seen.ContainsKey($row.key) -or
            $row.path -ine [IO.Path]::GetFullPath($Paths[$row.key])) { throw 'Preview environment path differs from fixed source' }
        $seen[$row.key] = $true
        if ($null -ne $row.hash -and ($row.hash -notmatch '^[A-Fa-f0-9]{64}$' -or
            (Get-FileHash -LiteralPath (Resolve-RunChild $backup $row.key)).Hash -ne $row.hash)) { throw 'Preview environment backup changed' }
    }
}
function Restore-PreviewEnvironment($Open, $Paths) {
    Assert-PreviewEnvironment $Open $Paths
    $backup = Resolve-RunChild $Open.session 'preview-environment'
    $after = Resolve-RunChild $Open.session ('preview-after-' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $after | Out-Null
    foreach ($row in $Open.previewEnvironment) {
        if (Test-Path -LiteralPath $row.path) { Move-Item -LiteralPath $row.path -Destination (Join-Path $after $row.key) }
        if ($null -ne $row.hash) { Copy-Item -LiteralPath (Resolve-RunChild $backup $row.key) -Destination $row.path }
    }
    foreach ($row in $Open.previewEnvironment) {
        if ($null -eq $row.hash) {
            if (Test-Path -LiteralPath $row.path) { throw 'Preview environment absence was not restored' }
        } elseif ((Get-FileHash -LiteralPath $row.path).Hash -ne $row.hash) { throw 'Preview environment restoration hash mismatch' }
    }
    [pscustomobject]@{ exactFilesRestored = $true; differences = 0; files = $Open.previewEnvironment;
        restoredUtc = [DateTime]::UtcNow.ToString('o') } | ConvertTo-Json -Depth 6 |
        Set-Content -LiteralPath (Join-Path $Open.session 'preview-environment-restored.json') -Encoding utf8
}
function Get-PreviewVrProcesses($Open, [bool]$AllowNewHelpers = $false) {
    $processes = @(Get-Process vrserver, vrmonitor, vrcompositor, vrdashboard, vrwebhelper, vrstartup -ErrorAction SilentlyContinue)
    if (@($processes | Where-Object { $_.ProcessName -eq 'vrserver' }).Count -gt 1) { throw 'Multiple VR servers appeared' }
    $recorded = @(if ($Open.PSObject.Properties['previewProcesses']) { $Open.previewProcesses })
    if (-not $Open.previewStartedUtc -and $processes.Count) { throw 'VR processes appeared before the owned preview start' }
    $vrRoot = 'C:\Program Files (x86)\Steam\steamapps\common\SteamVR\'
    $seen = @()
    foreach ($p in $processes) {
        # SteamVR's startup helpers may exit between name enumeration and Path.
        # Only a confirmed exit/absence may be skipped; a live unreadable process
        # is still refused. Resolve again as the launcher identity reader does.
        if ($p.HasExited) { continue }
        $path = $p.Path
        if (-not $path) {
            $again = Get-Process -Id $p.Id -ErrorAction SilentlyContinue
            if (-not $again -or $again.HasExited -or $p.HasExited) { continue }
            if ($again.ProcessName -ne $p.ProcessName) { throw 'VR process identity changed during discovery' }
            $path = $again.Path
        }
        if (-not $path -or -not $path.StartsWith($vrRoot, [StringComparison]::OrdinalIgnoreCase)) {
            throw "Unexpected VR process executable path: $($p.ProcessName) pid=$($p.Id) path='$path'"
        }
        $old = @($recorded | Where-Object { $_.pid -eq $p.Id })
        if ($old.Count -eq 1) { Assert-RunProcess $p $old[0] $path }
        elseif (-not $AllowNewHelpers -or ($p.ProcessName -eq 'vrserver' -and @($recorded | Where-Object { $_.name -eq 'vrserver' }).Count)) {
            throw 'Unrecorded/replaced VR process; refusing to adopt or stop it'
        }
        $identity = Get-RunLaunchIdentity $p.Id $path (ConvertTo-RunUtc $Open.previewStartedUtc)
        if ($identity) { $identity | Add-Member -NotePropertyName name -NotePropertyValue $p.ProcessName; $seen += $identity }
    }
    # Newly appearing helpers are only admissible while the original vrserver still owns this runtime.
    $recordedIds = @($recorded | ForEach-Object { $_.pid })
    if ($recorded.Count -and $AllowNewHelpers -and @($seen | Where-Object { $_.name -eq 'vrserver' }).Count -ne 1 -and
        @($seen | Where-Object { $recordedIds -notcontains $_.pid }).Count) {
        throw 'New VR helpers without the original owned server'
    }
    return $seen
}
function Get-PreviewRenderSize([string]$RenderSize = '3072x2216') {
    # The render target (RenderW x RenderH, GamerSettings ResX/ResY): 1280..8192, multiples of 8. ME3's
    # FSceneRenderTargets::Allocate (0x36CDC0) rounds its buffers up to a multiple of 8, and the renderer's pass-0
    # capture needs the scene's depth target to be the backbuffer's size: 4054x1728 rendered flat (research/
    # le3-flares-and-window.md section 3).
    if ($RenderSize -notmatch '^(\d{4})x(\d{4})$') { throw 'Invalid preview render size' }
    $w = [int]$Matches[1]; $h = [int]$Matches[2]
    if ($w -lt 1280 -or $w -gt 8192 -or $h -lt 1280 -or $h -gt 8192 -or ($w % 8) -or ($h % 8)) { throw 'Invalid preview render size' }
    [pscustomobject]@{ width = $w; height = $h }
}
function Get-PreviewRendererConfig([ValidateSet(0, 2, 4)][int]$Mode = 4, [bool]$Diagnostics = $false,
    [ValidateSet(1, 2, 4, 8)][int]$MirrorEvery = 8, [bool]$EyeFrustum = $true, [string]$RenderSize = '3072x2216') {
    # me2_menu.cpp LoadValues; d3d_capture.cpp reads RenderW/H beside MassEffect3.exe before rendering. The defaults are ME3's
    # shipped ones (the owner, 2026-11-17, docs/trilogy-plan.md question 17): 3072x2216 and MetricEyeFrustum=1 (each eye's own
    # frustum, mode 2, with the host's [Stereo] flareWindow); -PreviewSharedWindow writes 0 (mode 1). Written either way: the
    # renderer's default is 1. src/halcyon/le3/runtime/MELE3VR.ini (what tools/deploy-asi.ps1 and MEVR Setup install) is
    # this text with the defaults and without the Diagnostics line (test-session.ps1 checks it).
    $size = Get-PreviewRenderSize $RenderSize
    $frustum = "MetricEyeFrustum=$([int]$EyeFrustum)`r`n"
    "[VR]`r`nEnabled=1`r`nMode=$Mode`r`nMirrorPresentEvery=$MirrorEvery`r`nRenderW=$($size.width)`r`nRenderH=$($size.height)`r`nHeadAim=0`r`nHeadLook=1`r`nMoveFollowsHead=1`r`nDecoupledPitch=1`r`nPosEnabled=1`r`nPosScale=2.0`r`nDiagnostics=$([int]$Diagnostics)`r`n$($frustum)CineVrConvo=0`r`nCineVrCutscene=0`r`n[FirstPerson]`r`nConvoFirstPerson=0`r`n"
}
function Get-PreviewOptions($Open) {
    $mode = if ($Open.PSObject.Properties['previewRendererMode']) { $Open.previewRendererMode } else { 4 }
    $diagnostics = if ($Open.PSObject.Properties['previewDiagnostics']) { $Open.previewDiagnostics } else { $false }
    $mirror = if ($Open.PSObject.Properties['previewMirrorEvery']) { $Open.previewMirrorEvery } else { 8 }
    $eyeFrustum = if ($Open.PSObject.Properties['previewEyeFrustum']) { $Open.previewEyeFrustum } else { $false }
    # A stretch recorded before these options existed rendered mode 1 at 3072x1728 (and wrote no MetricEyeFrustum key: such
    # an open stretch now fails Assert-PreviewConfig and must be restored, since the renderer's default became mode 2).
    $renderSize = if ($Open.PSObject.Properties['previewRenderSize']) { $Open.previewRenderSize } else { '3072x1728' }
    # research/80 section 13: prep.ps1 -SubmitDepth (a stretch recorded before it existed had none)
    $submitDepth = if ($Open.PSObject.Properties['previewSubmitDepth']) { $Open.previewSubmitDepth } else { $false }
    # prep.ps1 -PreviewHdrDisplay (lane STEREO2): '' (none written: the mod's default, -1), '-1' or '0' (the display's answer)
    $hdrDisplay = if ($Open.PSObject.Properties['previewHdrDisplay']) { $Open.previewHdrDisplay } else { '' }
    # research/78 section 8.1: prep.ps1 -PreviewAlternateFrameWarp (a stretch recorded before it existed had none: 0)
    $afw = if ($Open.PSObject.Properties['previewAlternateFrameWarp']) { $Open.previewAlternateFrameWarp } else { 0 }
    $dlss = if ($Open.PSObject.Properties['previewDlssSr']) { $Open.previewDlssSr } else { 0 }
    if (($mode -isnot [int] -and $mode -isnot [long]) -or $mode -notin @(0, 2, 4) -or $diagnostics -isnot [bool] -or
        ($mirror -isnot [int] -and $mirror -isnot [long]) -or $mirror -notin @(1, 2, 4, 8) -or $eyeFrustum -isnot [bool] -or
        $renderSize -isnot [string] -or $submitDepth -isnot [bool] -or $hdrDisplay -isnot [string] -or $hdrDisplay -notin @('', '-1', '0') -or
        ($afw -isnot [int] -and $afw -isnot [long]) -or $afw -lt 0 -or $afw -gt 5 -or
        ($dlss -isnot [int] -and $dlss -isnot [long]) -or $dlss -lt 0 -or $dlss -gt 2) {
        throw 'Invalid preview renderer options'
    }
    $null = Get-PreviewRenderSize $renderSize
    [pscustomobject]@{ mode = $mode; diagnostics = $diagnostics; mirrorEvery = $mirror; eyeFrustum = $eyeFrustum; renderSize = $renderSize;
        submitDepth = $submitDepth; hdrDisplay = $hdrDisplay; alternateFrameWarp = [int]$afw; dlssSr = [int]$dlss }
}
function Get-PreviewColourBlock([string]$HdrDisplay = '') {
    # -PreviewHdrDisplay: the [Colour] block in the protected text, with the keys plugin/Colour writes on its first tick (so it
    # writes none) and hdrDisplay, which the game's first HDR question (GetDesc1, at startup) reads: a key appended after the
    # launch comes too late (ME3 decided its 8-bit swap chain by then; lane STEREO2, 2026-11-29).
    if (-not $HdrDisplay) { return '' }
    if ($HdrDisplay -notin @('-1', '0')) { throw 'hdrDisplay must be -1 or 0' }
    "[Colour]`r`nhdrDisplay = $HdrDisplay`r`nprofile=auto`r`ncompare=0`r`ndither=0.5`r`n"
}
function Get-PreviewModConfig([bool]$SubmitDepth = $false, [string]$HdrDisplay = '', [int]$AlternateFrameWarp = 0, [int]$DlssSr = 0) {
    # Reuse the existing local-only native symbol dumper for this explicit LE3
    # research route. Keep it in the exact prep/launch contract, not an ini edit
    # after preparation. It writes once and makes no engine mutations.
    # [Display] eyeSizeSet = 1: the host's first-VR-start rule (the render target from the headset, written into MELE3VR.ini
    # for the next launch) stands down, so the renderer file stays the exact preview text and -PreviewRenderSize decides.
    # [Debug] shared = 0: this file alone, never the three games' settings.ini (research/25 section 20).
    # [Menu] controlsShown = 1: our menu's first-run controller guide (plugin/MainMenu) never opens by itself in a run, so it never
    # holds the input a scripted run sends (lane FPC4, 2026-11-20).
    # -SubmitDepth (prep.ps1): [Stereo] submitDepth = 1, per-eye depth on the world layer (research/80 section 13), read at the
    # host's attach by the render levers' depth taps and at the XR instance by the depth layer; part of the protected text.
    # -PreviewAlternateFrameWarp N (prep.ps1): [Stereo] alternateFrameWarp = N, the hybrid stereo's mode (research/78 section 8.1),
    # read once at the host's attach: in the protected text for the same reason.
    if ($AlternateFrameWarp -lt 0 -or $AlternateFrameWarp -gt 5) { throw 'alternateFrameWarp must be 0..5' }
    $depth = if ($SubmitDepth) { "submitDepth = 1`r`n" } else { '' }
    if ($AlternateFrameWarp) { $depth += "alternateFrameWarp = $AlternateFrameWarp`r`n" }
    # -PreviewDlssSr N (prep.ps1, an NGX build): [Stereo] dlssSr = N (1 full eye, 2 fixed foveated), the player's DLSS
    # (research/78-afw section 10.2: Hybrid with DLSS), read at the host's attach like the two above.
    if ($DlssSr -lt 0 -or $DlssSr -gt 2) { throw 'dlssSr must be 0..2' }
    if ($DlssSr -and $HdrDisplay) { throw 'dlssSr with hdrDisplay: DLSS records its base into [Stereo], which must end the protected text' }
    if ($DlssSr) { $depth += "dlssSr = $DlssSr`r`n" }
    if ($depth) { $depth = "[Stereo]`r`n$depth" }
    "[Debug]`r`nshared = 0`r`nrequests = 1`r`ndumpNatives = 1`r`nopenxrRuntime = C:\Program Files (x86)\Steam\steamapps\common\SteamVR\steamxr_win64.json`r`n[Pointer]`r`nsetCursor = 0`r`n[Display]`r`neyeSizeSet = 1`r`n[Menu]`r`ncontrolsShown = 1`r`n$depth$(Get-PreviewColourBlock $HdrDisplay)"
}
function Assert-PreviewConfig([string]$Bin, [ValidateSet(0, 2, 4)][int]$Mode = 4, [bool]$Diagnostics = $false,
    [ValidateSet(1, 2, 4, 8)][int]$MirrorEvery = 8, [bool]$EyeFrustum = $true, [string]$RenderSize = '3072x2216',
    [bool]$SubmitDepth = $false, [string]$HdrDisplay = '', [int]$AlternateFrameWarp = 0, [int]$DlssSr = 0) {
    if ([IO.File]::ReadAllText((Join-Path $Bin 'ASI\LE3MEVR.ini')) -cne (Get-PreviewModConfig $SubmitDepth $HdrDisplay $AlternateFrameWarp $DlssSr) -or
        [IO.File]::ReadAllText((Join-Path $Bin 'MELE3VR.ini')) -cne (Get-PreviewRendererConfig $Mode $Diagnostics $MirrorEvery $EyeFrustum $RenderSize)) { throw 'Preview configuration changed since prep' }
}
function Read-RunStartupText([string]$Path, [ValidateRange(1,50)][int]$Attempts = 50) {
    # The mod can still be appending defaults when XR becomes ready. Keep normal
    # read sharing: wait for the writer, rather than accepting a partial write.
    for ($attempt = 0; $attempt -lt $Attempts; $attempt++) {
        try { return [IO.File]::ReadAllText($Path) }
        catch [IO.IOException] {
            $fault = $_.Exception
            while ($fault.InnerException) { $fault = $fault.InnerException }
            $code = $fault.HResult -band 0xffff
            if ($code -notin @(32,33) -or $attempt + 1 -eq $Attempts) { throw }
            Start-Sleep -Milliseconds 100
        }
    }
}
function Confirm-PreviewInitializedConfig([string]$Bin, $Artifacts, [ValidateSet(0, 2, 4)][int]$Mode = 4, [bool]$Diagnostics = $false,
    [ValidateSet(1, 2, 4, 8)][int]$MirrorEvery = 8, [switch]$DeferDefaults, [bool]$EyeFrustum = $true, [string]$RenderSize = '3072x2216',
    [bool]$SubmitDepth = $false, [string]$HdrDisplay = '', [int]$AlternateFrameWarp = 0, [int]$DlssSr = 0) {
    # HandCalibration and Colour append their compiled defaults on the first tick.
    # Only that append is permitted; protected keys, renderer mode and all binaries
    # retain their exact prep identity. Preserve the effective settings in the receipt.
    $mod = Join-Path $Bin 'ASI\LE3MEVR.ini'
    $text = Read-RunStartupText $mod
    $prefix = Get-PreviewModConfig $SubmitDepth $HdrDisplay $AlternateFrameWarp $DlssSr
    if (-not $text.StartsWith($prefix, [StringComparison]::Ordinal) -or
        [IO.File]::ReadAllText((Join-Path $Bin 'MELE3VR.ini')) -cne (Get-PreviewRendererConfig $Mode $Diagnostics $MirrorEvery $EyeFrustum $RenderSize)) {
        throw 'Protected preview configuration changed during startup'
    }
    Assert-RunArtifacts @($Artifacts | Where-Object { $_.path -ine $mod })
    $missing = @()
    if (-not $DeferDefaults) { $missing = @(Get-PreviewMissingDefaultSections $text $SubmitDepth $HdrDisplay $AlternateFrameWarp $DlssSr) }
    [pscustomobject]@{ defaultsAppended = ($text.Length -ne $prefix.Length); text = $text; missingSections = @($missing) }
}
function Get-PreviewMissingDefaultSections([string]$Text, [bool]$SubmitDepth = $false, [string]$HdrDisplay = '', [int]$AlternateFrameWarp = 0, [int]$DlssSr = 0) {
    $prefix = Get-PreviewModConfig $SubmitDepth $HdrDisplay $AlternateFrameWarp $DlssSr
    if (-not $Text.StartsWith($prefix, [StringComparison]::Ordinal)) { throw 'Protected preview configuration changed during startup' }
    # With -PreviewHdrDisplay the [Colour] block is in the protected text (Get-PreviewColourBlock): never appended, not awaited.
    $allowed = @(@('Colour','Controls','Holsters','Squad','Throwables','Comfort','Sights','Interact','Vent','Hud',
        'Mako','Cockpit','Galaxy','WorldUi','Game','SquadContext','SquadOrders','Voice','PowerWheel','Cover','Reload','Hair') |
        Where-Object { -not ($HdrDisplay -and $_ -eq 'Colour') })
    $seen = @{}; $section = ''
    # -PreviewDlssSr: the menu's DLSS sizing records its base (plugin/MainMenuSettings SetDlssResolution) into [Stereo], the
    # protected text's last block: those two keys only, straight after it (research/78-afw 10.2).
    if ($DlssSr) { $section = 'Stereo (DLSS base)'; $seen[$section] = @{} }
    foreach ($line in ($text.Substring($prefix.Length) -split '\r?\n')) {
        $value = $line.Trim()
        if (-not $value -or $value.StartsWith(';') -or $value.StartsWith('#')) { continue }
        if ($value -match '^\[([^\]]+)\]$') {
            $section = $Matches[1]
            if ($section -notin $allowed -or $seen.ContainsKey($section)) { throw 'Unexpected appended preview section' }
            $seen[$section] = @{}
        } else {
            if (-not $section -or $value -notmatch '^([^=]+)=(.*)$') { throw 'Malformed appended preview setting' }
            $key = $Matches[1].Trim()
            if (-not $key -or $seen[$section].ContainsKey($key)) { throw 'Duplicate appended preview setting' }
            if ($section -eq 'Stereo (DLSS base)' -and $key -notin @('dlssBaseWidth', 'dlssBaseHeight')) { throw 'Unexpected appended DLSS setting' }
            $seen[$section][$key] = $true
        }
    }
    @($allowed | Where-Object { -not $seen.ContainsKey($_) -or $seen[$_].Count -eq 0 })
}
function Wait-PreviewInitializedConfig([string]$Bin, $Artifacts, [string[]]$StartupLogs, [hashtable]$Before,
    [DateTime]$Started, [scriptblock]$Guard, [ValidateSet(0, 2, 4)][int]$Mode = 4, [bool]$Diagnostics = $false,
    [ValidateSet(1, 2, 4, 8)][int]$MirrorEvery = 8, [ValidateRange(1, 300)][int]$TimeoutSeconds = 30,
    [bool]$EyeFrustum = $true, [string]$RenderSize = '3072x2216', [bool]$SubmitDepth = $false, [string]$HdrDisplay = '',
    [int]$AlternateFrameWarp = 0, [int]$DlssSr = 0) {
    # XR readiness precedes the mod's first tick. HandCalibration's marker follows
    # its default blocks AND key migrations; Colour's follows its own writes.
    # PowerWheel/Cover each append one closed block. Require every populated block
    # and quiet text across a full one-second Refresh interval before load hashes
    # are frozen. Never grant this startup exception to load.ps1's hash checks.
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $stableSince = $null; $previous = $null
    while ($timer.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
        & $Guard | Out-Null
        # Appends can be readable halfway through a line. Validate protected
        # state now, but parse the default suffix only after writer completion
        # and quiet text; never mistake a partially written line for corruption.
        $config = Confirm-PreviewInitializedConfig $Bin $Artifacts $Mode $Diagnostics $MirrorEvery -DeferDefaults -EyeFrustum $EyeFrustum -RenderSize $RenderSize -SubmitDepth $SubmitDepth -HdrDisplay $HdrDisplay -AlternateFrameWarp $AlternateFrameWarp -DlssSr $DlssSr
        $completedLog = $null
        foreach ($path in $StartupLogs) {
            if ((Test-RunFreshMarker $path $Before[$path] $Started 'hands: calibration pitch ') -and
                (Test-RunFreshMarker $path $Before[$path] $Started 'colour: profile ')) { $completedLog = $path; break }
        }
        if ($completedLog) {
            if ($null -eq $stableSince -or $config.text -cne $previous) { $stableSince = $timer.Elapsed.TotalMilliseconds }
            if ($timer.Elapsed.TotalMilliseconds - $stableSince -ge 1250) {
                $config.missingSections = @(Get-PreviewMissingDefaultSections $config.text $SubmitDepth $HdrDisplay $AlternateFrameWarp $DlssSr)
                if ($config.missingSections.Count -eq 0) {
                    $config | Add-Member -NotePropertyName initializationMarkersFresh -NotePropertyValue $true
                    $config | Add-Member -NotePropertyName initializationLog -NotePropertyValue $completedLog
                    $config | Add-Member -NotePropertyName stableMilliseconds -NotePropertyValue ($timer.Elapsed.TotalMilliseconds - $stableSince)
                    return $config
                }
            }
        } else { $stableSince = $null }
        $previous = $config.text
        Start-Sleep -Milliseconds 250
    }
    throw 'Preview settings initialization did not finish before the deadline; refusing to freeze load artifacts'
}
function Get-PreviewArtifacts([string]$Bin) {
    $paths = @((Join-Path $Bin 'MassEffect3.exe'), (Join-Path $Bin 'ASI\LE3MEVR.asi'),
        (Join-Path $Bin 'ASI\LE3MEVR.ini'), (Join-Path $Bin 'MELE3VR.ini'))
    $modulePath = Join-Path $Bin 'ASI\LE3MEVR.modpath'
    if (Test-Path -LiteralPath $modulePath) {
        $module = [IO.File]::ReadAllText($modulePath).Trim()
        if (-not [IO.Path]::IsPathRooted($module) -or -not (Test-Path -LiteralPath $module -PathType Leaf)) { throw 'Preview modpath does not identify a real module' }
        $paths += $modulePath; $paths += $module
    }
    @($paths | ForEach-Object { [pscustomobject]@{ path = $_; sha256 = (Get-FileHash -LiteralPath $_).Hash } })
}
function Assert-RunArtifacts($Artifacts) {
    if (-not @($Artifacts).Count) { throw 'Missing runtime artifact identities' }
    foreach ($artifact in $Artifacts) {
        if ((Get-FileHash -LiteralPath $artifact.path).Hash -ne $artifact.sha256) { throw 'Runtime artifact changed since prep' }
    }
}
function Get-RunRendererLog([string]$Game) {
    if ($Game -eq 'LE3') { return Join-Path $env:LOCALAPPDATA 'MELEVR\ME3PassiveDxgiProbe.log' }
    return Join-Path $env:LOCALAPPDATA 'MELE2VR\MELE2VR_Log.txt'
}
function Test-RunFreshMarker([string]$Path, [string]$Before, [DateTime]$Started, [string]$Marker) {
    if (-not (Test-Path -LiteralPath $Path) -or (Get-Item -LiteralPath $Path).LastWriteTimeUtc -lt $Started) { return $false }
    $text = Read-RunLog $Path
    $fresh = if ($Before -and $text.StartsWith($Before, [StringComparison]::Ordinal)) { $text.Substring($Before.Length) } else { $text }
    return $fresh.Contains($Marker)
}
function Get-RunCrashFiles {
    # The crash reports (research/36): the unhandled one, the first-chance one and the quit-time one, each with its .prev.
    $mevr = Join-Path $env:LOCALAPPDATA 'MEVR'
    foreach ($name in 'crash-breadcrumbs', 'crash-firstchance', 'crash-exit') {
        Join-Path $mevr "$name.txt"; Join-Path $mevr "$name.prev.txt"
    }
}
function Save-RunLaunchLogs($Open, [string[]]$Paths) {
    # Each launch's logs (lane BETA4; docs/le2-skycar-research.md "Two crashes of 2026-11-26": the game truncates its logs at
    # every start, so a stretch kept only its last launch's): every file of $Paths written since the stretch's last launch
    # request is copied to <session>\logs\launch-<that request, UTC yyyyMMdd-HHmmss>\<its folder>-<its name>. launch.ps1 calls
    # it before each start (the launch before it), restore.ps1 at the end (the last launch). Returns the copies.
    if (-not $Open.PSObject.Properties['launchRequestedUtc'] -or -not $Open.launchRequestedUtc) { return @() }
    $when = $Open.launchRequestedUtc
    $since = if ($when -is [DateTime]) { $when.ToUniversalTime() } else {
        [DateTime]::Parse([string]$when, [Globalization.CultureInfo]::InvariantCulture, [Globalization.DateTimeStyles]::RoundtripKind).ToUniversalTime() }
    $folder = Resolve-RunChild $Open.session ('logs\launch-' + $since.ToString('yyyyMMdd-HHmmss', [Globalization.CultureInfo]::InvariantCulture))
    $kept = @()
    foreach ($path in $Paths) {
        if (-not $path -or -not (Test-Path -LiteralPath $path -PathType Leaf)) { continue }
        $item = Get-Item -LiteralPath $path
        if ($item.LastWriteTimeUtc -lt $since) { continue }
        if (-not (Test-Path -LiteralPath $folder)) { New-Item -ItemType Directory -Force -Path $folder | Out-Null }
        $copy = Join-Path $folder ($item.Directory.Name + '-' + $item.Name)
        Copy-Item -LiteralPath $path -Destination $copy -Force
        $kept += $copy
    }
    $kept
}
function Get-RunModLogs([string]$Bin, [string]$Game) {
    # The mod's log: the game's Logs folder, or its %LOCALAPPDATA% fallback when that isn't writable.
    @((Join-Path $Bin "Logs\${Game}MEVR.log"), (Join-Path $env:LOCALAPPDATA "MEVR\${Game}MEVR.log"))
}
function Get-RunFileStamp([string]$Path) {
    # Attributes only: the settings file's data is never opened here, so a poll can't make the mod's append fail.
    $info = New-Object IO.FileInfo($Path)
    $info.Refresh()
    if (-not $info.Exists) { throw "Mod settings file missing: $Path" }
    [pscustomobject]@{ length = $info.Length; writtenUtc = $info.LastWriteTimeUtc }
}
function Wait-RunModSettings([string]$Path, [string[]]$Logs, [hashtable]$Before, [DateTime]$Started, [scriptblock]$Guard,
    [ValidateRange(1, 600)][int]$TimeoutSeconds = 90, [ValidateRange(100, 60000)][int]$QuietMilliseconds = 3000,
    [ValidateRange(10, 5000)][int]$PollMilliseconds = 250) {
    # The mod's first tick comes once its engine access is ready, about 2 s after ME2's XR session at the title, and
    # appends its default blocks to <GAME>MEVR.ini; a block the busy file refused goes in about a second later. Wait for
    # this launch's settings markers (HandCalibration logs its pitch after its appends and key migrations, Colour its
    # profile after its own write), then for QuietMilliseconds without a write, before load.ps1 freezes its artifact
    # hashes. This is no exception for load.ps1: any change during a load still refuses it. Not settled within the
    # bound: the result says so and the caller warns. Gotcha mod-settings-appended-after-xr-ready.
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $markers = @('hands: calibration pitch ', 'colour: profile ', 'power wheel: settings: ')
    $markerLog = $null; $markersAtMs = $null; $previous = $null
    $first = Get-RunFileStamp $Path
    $stamp = $first
    while ($true) {
        & $Guard | Out-Null
        if (-not $markerLog) {
            foreach ($log in $Logs) {
                if (@($markers | Where-Object { -not (Test-RunFreshMarker $log $Before[$log] $Started $_) }).Count -eq 0) {
                    $markerLog = $log; $markersAtMs = $timer.Elapsed.TotalMilliseconds; break
                }
            }
        }
        $stamp = Get-RunFileStamp $Path
        $quiet = ([DateTime]::UtcNow - $stamp.writtenUtc).TotalMilliseconds
        # Two equal looks a poll apart, and the last write QuietMilliseconds old, after the markers.
        if ($markerLog -and $previous -and $stamp.length -eq $previous.length -and $stamp.writtenUtc -eq $previous.writtenUtc -and
            $quiet -ge $QuietMilliseconds) {
            return [pscustomobject]@{ settled = $true; markerLog = $markerLog; markersAtMilliseconds = $markersAtMs
                waitedMilliseconds = $timer.Elapsed.TotalMilliseconds; quietMilliseconds = $quiet
                lengthBefore = $first.length; length = $stamp.length; writtenUtc = $stamp.writtenUtc.ToString('o') }
        }
        if ($timer.Elapsed.TotalSeconds -ge $TimeoutSeconds) { break }
        $previous = $stamp
        Start-Sleep -Milliseconds $PollMilliseconds
    }
    [pscustomobject]@{ settled = $false; markerLog = $markerLog; markersAtMilliseconds = $markersAtMs
        waitedMilliseconds = $timer.Elapsed.TotalMilliseconds; quietMilliseconds = ([DateTime]::UtcNow - $stamp.writtenUtc).TotalMilliseconds
        lengthBefore = $first.length; length = $stamp.length; writtenUtc = $stamp.writtenUtc.ToString('o') }
}
function Format-RunModSettings($Result, [string]$Path) {
    $name = Split-Path -Leaf $Path
    $grew = $Result.length - $Result.lengthBefore
    if ($Result.settled) {
        return ('mod settings settled: {0} unchanged for {1:0.0} s after this launch''s settings markers ({2}), {3:0.0} s after ' +
            'the XR marker; {4} bytes, {5} added during the wait') -f $name, ($Result.quietMilliseconds / 1000),
            (Split-Path -Leaf $Result.markerLog), ($Result.waitedMilliseconds / 1000), $Result.length, $grew
    }
    $seen = if ($Result.markerLog) { "seen in $(Split-Path -Leaf $Result.markerLog)" } else { 'not seen' }
    return ('mod settings did not settle within {0:0} s (this launch''s settings markers {1}; {2} last written {3:0.0} s ago, ' +
        '{4} bytes added during the wait): a load now may be refused as ''Save or runtime artifact changed during load''') -f
        ($Result.waitedMilliseconds / 1000), $seen, $name, ($Result.quietMilliseconds / 1000), $grew
}

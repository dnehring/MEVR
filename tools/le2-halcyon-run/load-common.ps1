# SPDX-License-Identifier: MIT
# Pure parsing/acceptance helpers for the existing protected load runner.
function ConvertFrom-LoadState([string]$Text, [string]$Game) {
    $pattern = '^mevr state: world (?<world>[^;]+); pawn (?<pawn>[^;]+); game mode (?<mode>none|[0-9]+)(?:; worldId (?<worldId>0x[0-9a-fA-F]+); pawnId (?<pawnId>0x[0-9a-fA-F]+))?$'
    if ($Text.Trim() -notmatch $pattern) { return $null }
    $m = $Matches.Clone()
    if ($Game -eq 'LE3' -and -not $m.worldId) { return $null }
    [pscustomobject]@{ world = $m.world; pawn = ($m.pawn -replace ' at \([^)]*\)$', ''); mode = $m.mode;
        worldId = $m.worldId; pawnId = $m.pawnId; raw = $Text.Trim() }
}
function ConvertFrom-LoadDescriptor([string]$Text) {
    if ($Text.Trim() -notmatch "^mevr savedesc: career '(?<career>[^']*)' save '(?<name>[^']*)' index (?<index>-?[0-9]+) type (?<type>[0-9]+)$") { return $null }
    [pscustomobject]@{ career = $Matches.career; name = $Matches.name; index = [int]$Matches.index; type = [int]$Matches.type }
}
function Get-LoadDescriptor([string]$Career, [string]$FileName, [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2') {
    # ConsoleRequest reads whitespace-delimited tokens. Never permit command injection or a path as a token.
    if ($Career -notmatch '^[\p{L}\p{N}_-]+$' -or [IO.Path]::GetExtension($FileName) -ine '.pcsav' -or
        [IO.Path]::GetFileName($FileName) -cne $FileName) { throw 'Invalid career token or save filename' }
    $name = [IO.Path]::GetFileNameWithoutExtension($FileName)
    $index = -1; $type = -1
    switch -Regex ($name) {
        '^Save_([0-9]+)$' { $index = [int]$Matches[1]; $type = 0; break }
        '^QuickSave$' { $type = 1; break }
        '^AutoSave$' { $type = 2; break }
        '^ChapterSave$' { $type = 3; break }
        '^LegendSave$' {
            if ($Game -ne 'LE3') { throw 'LegendSave loading is audited for LE3 only' }
            $name = 'LegendSave'
            $type = 5; break
        }
        default { throw 'Only manual, quick, auto, chapter and LE3 Legend saves may be loaded; import/export/NG+ are refused' }
    }
    [pscustomobject]@{ career = $Career; name = $name; index = $index; type = $type }
}
function Get-LoadFixture([string]$Id, [ValidateSet('LE2', 'LE3')][string]$Game, [string]$ArrivalsPath) {
    # A runner fixture by its id in tools/scene-reach-arrivals.json: a save kept outside every career (%LOCALAPPDATA%\MEVR\
    # beta-fixtures\<ME2|ME3>\, game data, never committed) and copied as it is into the runner's own slot (990-999) of a career.
    # ME3's "citadel-gameplay" (lane STEREO2, 2026-11-29): Shepard on foot in BioP_CitHub after the docking ride, game mode 0.
    $all = Get-Content -Raw -LiteralPath $ArrivalsPath | ConvertFrom-Json
    $entry = @($all.$Game | Where-Object { $_.id -ceq $Id })
    if ($entry.Count -ne 1 -or -not $entry[0].fixture) { throw "No $Game fixture '$Id' in $ArrivalsPath" }
    $f = $entry[0].fixture
    if ($null -ne $f.state) { throw "Fixture '$Id' is written by lazarus-fixture.py (a state), not copied: scene-reach.ps1 loads it" }
    $slot = [int]$f.slot
    if ($slot -lt 990 -or $slot -gt 999) { throw "Fixture '$Id' needs a runner slot 990-999" }
    $null = Get-LoadDescriptor $f.career ('Save_{0:0000}.pcsav' -f $slot) $Game   # the career token's own checks
    [pscustomobject]@{ id = $Id; from = [Environment]::ExpandEnvironmentVariables($f.from); career = $f.career;
        file = ('Save_{0:0000}.pcsav' -f $slot) }
}
function Test-LoadDescriptor($Expected, $Observed) {
    return $null -ne $Observed -and $Expected.career -ceq $Observed.career -and $Expected.name -ceq $Observed.name -and
        $Expected.index -eq $Observed.index -and $Expected.type -eq $Observed.type
}
function Test-LoadDescriptorAccepted($Expected, $Observed, [bool]$AutosaveAtLoad) {
    # 'exact', 'autosave at load' or $null. A save that writes the game's own save as it loads (ME3's Save_0090 on the docking
    # ride, ME2's Lazarus fixture in slot 991) leaves that one as the save the game would resume: the same career, no name,
    # index -1. The exact descriptor never comes for it, and each such load waited out its whole timeout (38 loads of 180 s in
    # the week to 2026-12-03, research/114 section 8). Only the caller that knows its save does that says -AutosaveAtLoad, and
    # the descriptor is only read after the identity transition this load caused.
    if (Test-LoadDescriptor $Expected $Observed) { return 'exact' }
    if ($AutosaveAtLoad -and $null -ne $Observed -and $Expected.career -ceq $Observed.career -and $Observed.name -eq '' -and
        $Observed.index -eq -1) { return 'autosave at load' }
    return $null
}
function Test-LoadGameplay($State) {
    if (-not $State -or $State.mode -ne '0' -or $State.world -eq 'None' -or $State.pawn -eq 'None') { return $false }
    if ($State.worldId -and ([Convert]::ToUInt64($State.worldId.Substring(2), 16) -eq 0 -or
        [Convert]::ToUInt64($State.pawnId.Substring(2), 16) -eq 0)) { return $false }
    return $true
}
function Test-LoadWheel($State) {
    # A save that lands in a conversation (game mode 7): ME3's Save_0090 opens on the docking officer's ride wheel, and the
    # load never reached gameplay until a reply was picked (the owner watched it wait, 2026-11-29; lane STEREO1's two loads).
    return $null -ne $State -and $State.mode -eq '7' -and $State.world -ne 'None' -and $State.pawn -ne 'None'
}
function ConvertFrom-LoadPickReply([string]$Text, [int]$Position) {
    # The answers of `mevr convo pick <n>` (game/SequelConversationWorld): picked; no wheel up (a line still playing: wait);
    # the position not on this wheel (then the first one it has: the locations hold the positions, -1 an empty location).
    $t = $Text.Trim()
    if ($t -match '^conversation world: picked position (?<p>[0-9]+) at wheel location [0-9]+: called$') {
        return [pscustomobject]@{ picked = $true; wheel = $true; next = $null }
    }
    if ($t -match '^conversation world: no wheel location holds position -?[0-9]+ \(the locations hold:(?<slots>[ 0-9-]*)\)$') {
        $held = @($Matches.slots.Trim() -split ' +' | Where-Object { $_ -match '^[0-9]+$' } | ForEach-Object { [int]$_ } | Sort-Object)
        $next = if ($held.Count) { $held[0] } else { $null }
        return [pscustomobject]@{ picked = $false; wheel = $true; next = $next }
    }
    return [pscustomobject]@{ picked = $false; wheel = $false; next = $null }
}
function New-LoadWheel([int]$Position) {
    # load.ps1's answer to a wheel the save lands on: the reply to pick (-1 never), since when the wheel stands, the picks.
    [pscustomobject]@{ position = $Position; since = $null; picks = (New-Object Collections.Generic.List[object]) }
}
function Get-LoadWheelAction($Wheel, $State, [bool]$Transition, [DateTime]$Now, [double]$AfterSeconds, [bool]$DescriptorMatched) {
    # One poll of the load at a wheel: 'none' (no wheel: the normal gameplay checks), 'descriptor' (ask the loaded save's
    # descriptor first: a ride can autosave or travel), 'wait', or 'pick' (the wheel has stood AfterSeconds).
    if ($Wheel.position -lt 0 -or -not $Transition -or -not (Test-LoadWheel $State)) { $Wheel.since = $null; return 'none' }
    if ($null -eq $Wheel.since) { $Wheel.since = $Now }
    if (-not $DescriptorMatched) { return 'descriptor' }
    if ($Wheel.picks.Count -ge 12 -or ($Now - [DateTime]$Wheel.since).TotalSeconds -lt $AfterSeconds) { return 'wait' }
    return 'pick'
}
function Update-LoadWheel($Wheel, [string]$Reply, [DateTime]$Now, [double]$AfterSeconds) {
    # After `mevr convo pick <position>`: picked (the wheel's wait starts again if another comes up); the position not on this
    # wheel (its first one, picked at the next poll); no wheel up yet (a line still playing: the whole wait again).
    $parsed = ConvertFrom-LoadPickReply $Reply $Wheel.position
    $Wheel.picks.Add([pscustomobject]@{ utc = $Now.ToString('o'); command = "mevr convo pick $($Wheel.position)"; reply = $Reply.Trim(); picked = $parsed.picked })
    if ($parsed.picked) { $Wheel.since = $null }
    elseif ($null -ne $parsed.next) { $Wheel.position = $parsed.next; $Wheel.since = $Now.AddSeconds(-$AfterSeconds) }
    else { $Wheel.since = $Now }
    return $parsed
}
function Test-LoadWheelAnswered($Wheel) { return @($Wheel.picks | Where-Object { $_.picked }).Count -gt 0 }
function Test-LoadTransition($Before, $Current, [string]$Game) {
    if (-not $Before -or -not $Current) { return $false }
    if ($Before.worldId -and $Current.worldId) {
        return [Convert]::ToUInt64($Before.worldId.Substring(2), 16) -ne [Convert]::ToUInt64($Current.worldId.Substring(2), 16) -or
            [Convert]::ToUInt64($Before.pawnId.Substring(2), 16) -ne [Convert]::ToUInt64($Current.pawnId.Substring(2), 16)
    }
    # LE2's state has no identities: another world, or the same map loaded again with a new player pawn object (the load of an
    # autosave in the level it was written in names the pawn SFXPawn_PlayerSoldier_1 where it was _0; lane SMOKE, 2026-11-19).
    return $Game -eq 'LE2' -and ($Before.world -ne $Current.world -or $Before.pawn -ne $Current.pawn)
}
function Assert-LoadMode($Session, [string]$Game, [bool]$RendererPreview = $false, [bool]$RealHeadset = $false) {
    # The headset tour's stretch (prep.ps1 -RealHeadset, research/113): either game, recorded so, every other mode false.
    $recordedReal = $Session.PSObject.Properties['realHeadset'] -and $Session.realHeadset -is [bool] -and $Session.realHeadset
    if ($RealHeadset) {
        if ($RendererPreview) { throw 'RealHeadset loading cannot be combined with RendererPreview' }
        if (-not $recordedReal) { throw 'RealHeadset loading requires explicit true realHeadset session metadata' }
        foreach ($flag in @('desktopDump', 'engineProbe', 'engineRequests', 'rendererPreview')) {
            if ($Session.PSObject.Properties[$flag] -and ($Session.$flag -isnot [bool] -or $Session.$flag)) { throw 'RealHeadset load mode metadata mismatch' }
        }
        return
    }
    if ($Session.PSObject.Properties['realHeadset'] -and ($Session.realHeadset -isnot [bool] -or $Session.realHeadset)) {
        throw 'Real-headset session requires explicit RealHeadset load flag'
    }
    if ($RendererPreview) {
        if ($Game -ne 'LE3') { throw 'RendererPreview loading is LE3 only' }
        foreach ($flag in @('desktopDump', 'engineProbe', 'engineRequests', 'rendererPreview')) {
            if (-not $Session.PSObject.Properties[$flag] -or $Session.$flag -isnot [bool] -or
                $Session.$flag -ne ($flag -eq 'rendererPreview')) { throw 'Preview load mode metadata mismatch' }
        }
        return
    }
    if ($Session.PSObject.Properties['rendererPreview'] -and
        ($Session.rendererPreview -isnot [bool] -or $Session.rendererPreview)) { throw 'Preview session requires explicit RendererPreview load flag' }
    if ($Game -eq 'LE3') {
        foreach ($flag in @('desktopDump', 'engineProbe', 'engineRequests')) {
            if (-not $Session.PSObject.Properties[$flag] -or $Session.$flag -isnot [bool] -or -not $Session.$flag) {
                throw "LE3 loading requires explicit true $flag session metadata"
            }
        }
    }
}
function Get-LoadArtifactIdentity([string[]]$Paths) {
    @($Paths | ForEach-Object { [pscustomobject]@{ path = $_; sha256 = (Get-FileHash -LiteralPath $_).Hash } })
}
function Get-LoadArtifactChanges($Identity) {
    # Every recorded artifact whose bytes changed since the identity was taken: @({path, before, after}). The refusal names
    # them (the 2026-12-04 sweep's refused load said only "Save or runtime artifact changed during load", research/114 s. 11).
    if (-not @($Identity).Count) { throw 'Missing runtime artifact identities' }
    @($Identity | ForEach-Object {
        $now = if (Test-Path -LiteralPath $_.path) { (Get-FileHash -LiteralPath $_.path).Hash } else { 'missing' }
        if ($now -ne $_.sha256) { [pscustomobject]@{ path = $_.path; before = $_.sha256; after = $now } }
    })
}
function Test-LoadArtifactsUnchanged($Identity) {
    # Every recorded artifact byte for byte, the mod's settings file included: an appended block during the load
    # refuses it as any other change does. launch.ps1 waits out the mod's first-run appends before a load can start
    # (Wait-RunModSettings; gotcha mod-settings-appended-after-xr-ready).
    return @(Get-LoadArtifactChanges $Identity).Count -eq 0
}
function Format-LoadArtifactChange($Change) {
    $short = { param($h) if ($h.Length -ge 8) { $h.Substring(0, 8) } else { $h } }
    '{0} {1} -> {2}' -f (Split-Path $Change.path -Leaf), (& $short $Change.before), (& $short $Change.after)
}
function Assert-LoadProcessSet([object[]]$Processes, $Recorded, [string]$ExpectedPath) {
    if ($Processes.Count -ne 1) { throw 'Loading requires exactly the owned game process, with no other game running' }
    Assert-RunProcess $Processes[0] $Recorded $ExpectedPath
}
function ConvertFrom-LoadReply([string]$Raw, [string]$Command) {
    $lines = @($Raw.Trim() -split '\r?\n')
    if ($lines.Count -lt 2 -or $lines[0] -cne "> $Command" -or @($lines | Select-Object -Skip 1 | Where-Object { $_ -match '^> ' }).Count) {
        throw 'Console reply does not match this single request'
    }
    return (($lines | Select-Object -Skip 1) -join "`n").Trim()
}

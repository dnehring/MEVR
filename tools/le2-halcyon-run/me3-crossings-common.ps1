# SPDX-License-Identifier: MIT
# ME3's crossings of its first hours (lane BETA7, research/81 sections 9.3 and 9.5): the pure parts of me3-crossings.ps1, dot-sourced
# by it and by test-session.ps1 (no game, no console). The places come from tools/conversation-scan's --nav-graph records of the
# player's own installed game, read at run time and never committed (game data): a place is one pair of regions a required move
# joins (need bridge or unpathed), specs both ways counted once, as research/81 section 9.3 counts them (vault 6, climb up 12).

# The crossing records of one or more --nav-graph files (JSON lines), each with the level it came from.
function Read-Me3Crossings([string[]]$Paths) {
    foreach ($path in $Paths) {
        $level = [IO.Path]::GetFileNameWithoutExtension($path) -replace '^nav-', ''
        foreach ($line in [IO.File]::ReadLines($path)) {
            if ($line -notmatch '"kind"\s*:\s*"crossing"') { continue }
            $r = $line | ConvertFrom-Json
            $r | Add-Member -NotePropertyName level -NotePropertyValue $level -Force
            $r
        }
    }
}

# The places to cross: the required moves of the given kinds, grouped by (level, move, the two regions), each with its specs ordered
# middle first (the spec whose start is nearest the place's centre of starts: a long ledge's middle slot before its ends).
function Get-Me3Places([object[]]$Crossings, [string[]]$Moves = @('vault', 'climbUp'), [string[]]$Needs = @('bridge', 'unpathed')) {
    $groups = [ordered]@{}
    foreach ($c in $Crossings) {
        if ($Moves -notcontains $c.move -or $Needs -notcontains $c.need -or -not $c.fromAt -or -not $c.toAt) { continue }
        $a = [Math]::Min([int]$c.fromRegion, [int]$c.toRegion)
        $b = [Math]::Max([int]$c.fromRegion, [int]$c.toRegion)
        $key = '{0}|{1}|{2}-{3}' -f $c.level, $c.move, $a, $b
        if (-not $groups.Contains($key)) { $groups[$key] = New-Object Collections.ArrayList }
        [void]$groups[$key].Add($c)
    }
    $n = 0
    foreach ($key in $groups.Keys) {
        $specs = @($groups[$key])
        $cx = ($specs | ForEach-Object { [double]$_.fromAt[0] } | Measure-Object -Average).Average
        $cy = ($specs | ForEach-Object { [double]$_.fromAt[1] } | Measure-Object -Average).Average
        # A climb up is tried upward first: its specs both ways are one place, and from the top it is a drop, never a climb
        # (Menae's first two tries went down from the MantleMarker: lane BETA8).
        $ordered = @($specs | Sort-Object @{ Expression = { if ($_.move -eq 'climbUp' -and [double]$_.toAt[2] -le [double]$_.fromAt[2]) { 1 } else { 0 } } },
            @{ Expression = { [Math]::Pow([double]$_.fromAt[0] - $cx, 2) + [Math]::Pow([double]$_.fromAt[1] - $cy, 2) } },
            @{ Expression = { $_.spec } })
        $first = $ordered[0]
        [pscustomobject]@{
            index = $n++; level = $first.level; move = $first.move; package = $first.package; need = $first.need
            regions = ($key -split '\|')[2]; specs = $ordered
        }
    }
}

# Where Shepard stands for a try: `BackM` metres back from the spec's start, away from its end (flat), facing the end; z a little
# over the start (the pawn falls onto the floor). Unreal units and degrees (UE yaw: 0 along +X, 90 along +Y).
function Get-Me3Stand($Spec, [double]$BackM = 0.6, [double]$Raise = 30.0) {
    $fx = [double]$Spec.fromAt[0]; $fy = [double]$Spec.fromAt[1]; $fz = [double]$Spec.fromAt[2]
    $dx = [double]$Spec.toAt[0] - $fx; $dy = [double]$Spec.toAt[1] - $fy
    $flat = [Math]::Sqrt($dx * $dx + $dy * $dy)
    if ($flat -lt 1.0) { $dx = 1.0; $dy = 0.0; $flat = 1.0 }
    [pscustomobject]@{
        x = $fx - $dx / $flat * $BackM * 100.0; y = $fy - $dy / $flat * $BackM * 100.0; z = $fz + $Raise
        yaw = [Math]::Atan2($dy, $dx) * 180.0 / [Math]::PI
    }
}

# The game's custom actions a move of this kind starts (research/81 section 9.5: ME3's vault 31 (32 the sprint's), climb up 33).
function Get-Me3ActionIds([string]$Move) {
    if ($Move -eq 'climbUp') { return @(33) }
    return @(31, 32)
}

# The verdict of one try: the game's action began (the status's actionId among the move's, or a `traversal LE3:` line naming it)
# and Shepard ended on the far side (nearer the spec's end than its start, flat; for a climb up also at least half its rise up).
function Test-Me3Crossed($Spec, $Before, $After, [int[]]$ActionsSeen, [string[]]$Lines) {
    $ids = Get-Me3ActionIds $Spec.move
    $began = @($ActionsSeen | Where-Object { $ids -contains $_ }).Count -gt 0
    if (-not $began) {
        foreach ($l in $Lines) {
            foreach ($id in $ids) { if ($l -match "custom action $id\b") { $began = $true } }
        }
    }
    $why = @()
    if (-not $began) { $why += 'no vault or climb action began' }
    $far = $false
    if ($After) {
        $toFlat = [Math]::Sqrt([Math]::Pow([double]$After.x - [double]$Spec.toAt[0], 2) + [Math]::Pow([double]$After.y - [double]$Spec.toAt[1], 2))
        $fromFlat = [Math]::Sqrt([Math]::Pow([double]$After.x - [double]$Spec.fromAt[0], 2) + [Math]::Pow([double]$After.y - [double]$Spec.fromAt[1], 2))
        $far = $toFlat -lt $fromFlat
        if ($Spec.move -eq 'climbUp' -and $Before) {
            $rise = [double]$Spec.toAt[2] - [double]$Spec.fromAt[2]
            $rose = [double]$After.z - [double]$Before.z
            # The climb's own measure where the log has it: Before can be read while Shepard is still held over the place (Menae's
            # south camp, 2026-12-24: "rose -109" for a climb of 1.13 m).
            foreach ($l in $Lines) { if ($l -match 'climb up .*the pawn went [\d.]+ m flat and rose (-?[\d.]+) m') { $rose = 100.0 * [double]$matches[1] } }
            if ($rose -lt 0.5 * $rise) { $far = $false; $why += ('rose {0:0} of {1:0} units' -f $rose, $rise) }
        }
        if (-not $far -and $why.Count -eq 0) { $why += ('ended {0:0} units from the far end, {1:0} from the start' -f $toFlat, $fromFlat) }
    } else {
        $why += "Shepard's place after it unknown"
    }
    [pscustomobject]@{ crossed = ($began -and $far); began = $began; farSide = $far; why = ($why -join '; ') }
}

# The `traversal LE3:` and `traversal climb:` lines among a log's.
function Select-Me3TraversalLines([string[]]$Lines) {
    @($Lines | Where-Object { $_ -match 'traversal (LE3|climb):' })
}

# A streaming level's state from `mevr stream chunks <package>`: loaded and visible, or $null when not listed.
function Get-Me3ChunkState([string]$ChunksText, [string]$Package) {
    foreach ($l in ($ChunksText -split "`r?`n")) {
        if ($l -match ('^{0} loaded=(\d) visible=(\d)' -f [regex]::Escape($Package))) {
            return [pscustomobject]@{ loaded = $Matches[1] -eq '1'; visible = $Matches[2] -eq '1' }
        }
    }
    return $null
}

# A ladder node's index in `mevr traversal climb ladders` (`  <n> <class> <package>.TheWorld.PersistentLevel.<node>: ...`), or -1.
function Find-Me3LadderIndex([string]$ListText, [string]$Node) {
    $m = [regex]::Match($ListText, ('(?m)^\s+(\d+) \S+ \S*\b{0}\b' -f [regex]::Escape($Node)))
    if ($m.Success) { return [int]$m.Groups[1].Value }
    return -1
}

# The persistent level's streaming makes a package visible, or the package is the persistent level's own (always there). The
# place's art level too when there is one (BioA_ beside BioD_: on Menae the design level stood visible while its art level was
# still out, and Shepard put there fell to his death: lane BETA8).
function Get-Me3ArtPackage([string]$Package) {
    if ($Package -match '^BioD_(.+)$') { return "BioA_$($Matches[1])" }
    return $null
}
function Test-Me3ChunkReady([string]$ChunksText, [string]$Package, [string]$Level) {
    if ($Package -ieq "BioP_$Level") { return $true }
    $s = Get-Me3ChunkState $ChunksText $Package
    if ($null -eq $s -or -not ($s.loaded -and $s.visible)) { return $false }
    $art = Get-Me3ArtPackage $Package
    $a = if ($art) { Get-Me3ChunkState $ChunksText $art } else { $null }
    return $null -eq $a -or ($a.loaded -and $a.visible)
}

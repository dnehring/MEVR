# SPDX-License-Identifier: MIT
# The hitbox A/B's pure parts (lane BETA8, research/23 section 10.8.5), dot-sourced by hitbox-ab.ps1 and test-session.ps1 (no game,
# no console). The A/B replays a standing player, then the same player stepped sideways in the room (the drawn body slid off the
# pawn, the pawn still), and counts from the call trace's log lines (game/CallTrace: `call trace: <script|event> <function> on
# <class> <object> <- <caller>`) how many shots the enemies fired and how many reached the player's TakeDamage in each half.

# The log line's clock, seconds since midnight (`[HH:mm:ss.fff] [info] ...`), or $null.
function Get-HitboxLogTime([string]$Line) {
    if ($Line -match '^\[(\d\d):(\d\d):(\d\d)\.(\d\d\d)\]') {
        return [int]$Matches[1] * 3600.0 + [int]$Matches[2] * 60.0 + [int]$Matches[3] + [int]$Matches[4] / 1000.0
    }
    return $null
}

# One traced call: its time, kind, function (full path), the object's class and name, the caller (a function path or "native code").
function Read-HitboxCall([string]$Line) {
    $t = Get-HitboxLogTime $Line
    if ($null -eq $t -or $Line -notmatch 'call trace: (script|event)\s+(\S+) on (.+?) <- (.+?)\s*$') { return $null }
    $kind = $Matches[1]; $function = $Matches[2]; $on = $Matches[3]; $from = $Matches[4]
    $class = ''; $name = $on
    if ($on -match '^(\S+) (\S+)$') { $class = $Matches[1]; $name = $Matches[2] }
    [pscustomobject]@{ t = $t; kind = $kind; function = $function; short = ($function -split '\.')[-1]; class = $class; name = $name
        from = $from; fromShort = ($from -split '\.')[-1] }
}

# The halves of one round: the replay begins at $Start (seconds of the log's clock); the first half is 'stand' or 'step' by
# $First, each $HalfS long; the half after the change leaves out the step's $EaseS (the head still moving).
function Get-HitboxHalves([double]$Start, [double]$HalfS, [double]$EaseS, [ValidateSet('stand', 'step')][string]$First = 'stand') {
    $second = if ($First -eq 'stand') { 'step' } else { 'stand' }
    @(
        [pscustomobject]@{ half = $First; from = $Start; to = $Start + $HalfS }
        [pscustomobject]@{ half = $second; from = $Start + $HalfS + $EaseS; to = $Start + 2 * $HalfS }
    )
}

# What one half saw: the calls an enemy's shot starts (the fire functions entered from anything but themselves: a super call is
# the same shot), the player's hits (TakeDamage on the player's pawn entered from anything but a TakeDamage: the most derived
# one, once a hit), the instant hits processed (any target), and the busiest functions for the record.
function Measure-HitboxHalf([object[]]$Calls, [double]$From, [double]$To, [string]$Player,
    [string[]]$FireFunctions = @('InstantFire', 'FireAmmunition'), [string]$HitFunction = 'TakeDamage') {
    $in = @($Calls | Where-Object { $_ -and $_.t -ge $From -and $_.t -lt $To })
    # The shots: the first of $FireFunctions that was entered at all (ME3's FireAmmunition is entered twice a shot, its
    # InstantFire once: ProcessInstantHit_Internal, 2026-11-27).
    $fire = [ordered]@{}
    $shots = 0
    foreach ($f in $FireFunctions) {
        $fire[$f] = @($in | Where-Object { $_.short -ieq $f -and $_.fromShort -ine $f }).Count
        if ($shots -eq 0) { $shots = $fire[$f] }
    }
    $hits = @($in | Where-Object { $_.short -ieq $HitFunction -and $_.name -ieq $Player -and $_.fromShort -ine $HitFunction }).Count
    $other = @($in | Where-Object { $_.short -ieq $HitFunction -and $_.name -ine $Player -and $_.fromShort -ine $HitFunction }).Count
    $impacts = @($in | Where-Object { $_.short -ieq 'ProcessInstantHit' -and $_.fromShort -ine 'ProcessInstantHit' }).Count
    $busiest = @($in | Group-Object short | Sort-Object Count -Descending | Select-Object -First 6 | ForEach-Object { '{0} {1}' -f $_.Name, $_.Count })
    [pscustomobject]@{ seconds = [Math]::Max(0.0, $To - $From); calls = $in.Count; shots = [int]$shots; fire = $fire; hits = $hits
        otherHits = $other; impacts = $impacts; busiest = $busiest }
}

# The verdict over every round's halves (research/23 section 10.8.5): the stepped half's hits per shot against the standing half's.
# 'drawn body' (both halves hit alike: the bullets test the drawn body and the enemies aim at it), 'pawn' (the stepped half takes
# almost none: the enemies aim at the pawn), 'cylinder' would need every shot to land in both, which the hit-rate can't tell from
# 'drawn body': the snapshots' slide says the body stood beside the pawn. Too few hits standing: 'undecided'.
function Get-HitboxVerdict([int]$StandShots, [int]$StandHits, [int]$StepShots, [int]$StepHits, [int]$MinHits = 5) {
    $rate = { param($h, $s) if ($s -gt 0) { [double]$h / $s } else { $null } }
    $standRate = & $rate $StandHits $StandShots
    $stepRate = & $rate $StepHits $StepShots
    if ($StandHits -lt $MinHits -or $null -eq $standRate -or $null -eq $stepRate -or $StepShots -lt $MinHits) {
        $why = 'too few hits or shots to judge (standing {0} hits of {1} shots, stepped {2} of {3}; {4} hits and shots wanted)' -f
            $StandHits, $StandShots, $StepHits, $StepShots, $MinHits
        return [pscustomobject]@{ verdict = 'undecided'; standRate = $standRate; stepRate = $stepRate; ratio = $null; why = $why }
    }
    $ratio = if ($standRate -gt 0) { $stepRate / $standRate } else { $null }
    $verdict = if ($null -eq $ratio) { 'undecided' } elseif ($ratio -ge 0.5) { 'drawn body' } elseif ($ratio -lt 0.2) { 'pawn' } else { 'undecided' }
    $why = 'stepped {0:0.00} hits a shot against standing {1:0.00} ({2:0.00} of it)' -f $stepRate, $standRate, $ratio
    [pscustomobject]@{ verdict = $verdict; standRate = $standRate; stepRate = $stepRate; ratio = $ratio; why = $why }
}

# The slide the snapshot's JSON names: the first `bodySlideM` anywhere in it (game/BodyFollow's torso.result: mod.torso on the
# sequels, torso on ME1), or $null.
function Find-HitboxSlide($Json, [string]$Key = 'bodySlideM') {
    if ($null -eq $Json) { return $null }
    if ($Json -is [string] -or $Json -is [ValueType]) { return $null }
    if ($Json -is [System.Collections.IEnumerable] -and -not ($Json -is [System.Management.Automation.PSCustomObject])) {
        foreach ($e in $Json) { $s = Find-HitboxSlide $e $Key; if ($null -ne $s) { return $s } }
        return $null
    }
    foreach ($p in $Json.PSObject.Properties) {
        if ($p.Name -eq $Key -and $p.Value -is [ValueType]) { return [double]$p.Value }
    }
    foreach ($p in $Json.PSObject.Properties) {
        if ($p.Value -and -not ($p.Value -is [string]) -and -not ($p.Value -is [ValueType])) {
            $s = Find-HitboxSlide $p.Value $Key
            if ($null -ne $s) { return $s }
        }
    }
    return $null
}

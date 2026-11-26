# SPDX-License-Identifier: MIT
<#
The dance stage in the running game (tools/dance-stage/README.md): the companions' romance-scene characters streamed into
the Normandy, each in front of the player looping one of the clubs' exotic dances, wearing game/Hair's rigged body (so the
jiggle applies). Run it with Shepard in the cabin (or anywhere on the Normandy: they come to the player). Needs the
development build (the console request file) and MEVR_Dances_<GAME> installed (build.ps1).

  tools/dance-stage/stage.ps1                         every companion this game has, each its own dance
  tools/dance-stage/stage.ps1 -Who liara,traynor      some of them
  tools/dance-stage/stage.ps1 -Dance pod_01           the same dance for all
  tools/dance-stage/stage.ps1 -Underwear              Ashley in the underwear body (NKDc) instead of her romance outfit
  tools/dance-stage/stage.ps1 -Who liara -OnBed      on the bed about 1.1 m in front of you (stand at its side, facing it), a kneeling dance
  tools/dance-stage/stage.ps1 -Next                   every dancer to her next dance
  tools/dance-stage/stage.ps1 -Stop                   everyone put back (animation, gestures, hidden)
#>
param(
    [ValidateSet('LE3')][string]$Game = 'LE3',
    [string[]]$Who = @(),
    [string]$Dance = 'any',
    [double]$Rate = 1.0,
    [switch]$Underwear,
    [switch]$OnBed,
    [switch]$Next,
    [switch]$Stop,
    [int]$StreamWaitS = 8
)
$ErrorActionPreference = 'Stop'
$console = Join-Path (Split-Path $PSScriptRoot) 'console.ps1'
function Run([string[]]$lines, [int]$timeout = 20) {
    $global:LASTEXITCODE = 0   # a stale code from an earlier command isn't the console's
    $out = & $console @lines -TimeoutSeconds $timeout
    if ($LASTEXITCODE -ne 0 -or -not $out) { throw "the console didn't answer: is the game running with the development build?" }
    $out
}

if ($Stop) { Run 'mevr dance stop'; return }
if ($Next) { Run 'mevr dance next'; return }

# Each companion: the streaming level her character lives in, and a word only her body's mesh path holds.
$cast = @{
    LE3 = [ordered]@{
        liara   = @{ level = 'BioD_Nor_130RomLiara';  key = 'liad';  note = 'nude (LIAd, her romance scene)' }
        ashley  = @{ level = 'BioD_Nor_131RomAshley'; key = 'ashc';  note = 'her romance outfit (ASHc)'; underwear = 'BIOG_HMF_ARM_NKD_R.NKDc.HMF_ARM_NKDc_MDL' }
        traynor = @{ level = 'BioD_Nor_135RomTraynor'; key = 'nkdc'; note = 'underwear (NKDc, her romance scene)' }
    }
}[$Game]
$names = if ($Who.Count) { $Who | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim().ToLower() } | Where-Object { $_ } } else { @($cast.Keys) }
foreach ($n in $names) { if (-not $cast.Contains($n)) { throw "no '$n' on $Game (have: $($cast.Keys -join ', '))" } }

foreach ($n in $names) {
    Run "mevr hair stream $($cast[$n].level) on" | Out-Null
    # The stream matches by name part: RomLiara also brought RomLiara2's Liara, standing on the player.
    Run "mevr hair stream $($cast[$n].level)2 off" | Out-Null
}
"waiting $StreamWaitS s for the levels to stream in"
Start-Sleep -Seconds $StreamWaitS
Run 'mevr hair bodies' | Out-Null   # the rigged stand-ins asked again for the new characters
# Streaming a romance level in starts its scene (its level-loaded event): every matinee there stopped (input 2, Stop).
foreach ($n in $names) {
    $found = Run "mevr instances SeqAct_Interp $($cast[$n].level.ToLower())"
    $count = ([regex]::Matches(($found -join "`n"), '(?m)^\[\d+\]')).Count
    if ($count -gt 0) {
        Run (0..($count - 1) | ForEach-Object { "mevr activate $_ 2" }) 30 | Out-Null
        "$n's scene: $count matinee(s) stopped"
    }
}
# ... and its cinematic mode switched off (Disable, input 1), else the game stays on the 3D screen with the scene's music. That
# drops Shepard at the world's origin: he is put back where he stood.
$before = (Run 'mevr state') -join ' '
foreach ($n in $names) {
    $found = Run "mevr instances SeqAct_ToggleCinematicMode $($cast[$n].level.ToLower())"
    $count = ([regex]::Matches(($found -join "`n"), '(?m)^\[\d+\]')).Count
    if ($count -gt 0) { Run (0..($count - 1) | ForEach-Object { "mevr activate $_ 1" }) 30 | Out-Null }
}
Start-Sleep -Seconds 2
$after = (Run 'mevr state') -join ' '
if ($before -match 'at \((-?\d+), (-?\d+), (-?\d+)\)' -and $after -match 'at \(0, 0, 0\)') {
    if ($before -match '(SFXPawn_Player\w+_\d+) at \((-?\d+), (-?\d+), (-?\d+)\)') {
        $pawn = $Matches[1]; $x = $Matches[2]; $y = $Matches[3]; $z = $Matches[4]
        Run @("mevr instances $($pawn -replace '_\d+$','') $pawn", "mevr setloc 0 $x $y $z") | Out-Null
        "Shepard put back at ($x, $y, $z)"
    }
}

if ($OnBed) {
    Run 'mevr dance stop' | Out-Null   # whoever danced is added again, now on the bed
    if ($Dance -eq 'any') { $Dance = 'kneeling' }
}
$slot = 0
foreach ($n in $names) {
    $c = $cast[$n]
    $where = if ($OnBed -and $slot -eq 0) { 'bed' } else { "$slot" }
    $answer = Run "mevr dance add $($c.key) $Dance $where $Rate"
    $answer
    if ($answer -notmatch ' dances ') { Write-Warning "$n didn't start: $($answer -join ' ')"; continue }
    if ($Underwear -and $c.underwear) {
        # game/Hair puts her head and hair back on the other body and swaps in its rigged stand-in.
        Run "mevr hair body $($c.key) $($c.underwear)"
    }
    "$n dances ($($c.note))"
    ++$slot
}
Run 'mevr dance status'

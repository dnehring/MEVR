# SPDX-License-Identifier: MIT
<#
The dance stage in the running game (tools/dance-stage/README.md): the companions' romance-scene characters streamed into
the Normandy, each in front of the player looping one of the clubs' exotic dances, wearing game/Hair's rigged body (so the
jiggle applies). Run it with Shepard in the cabin (or anywhere on the Normandy: they come to the player). Needs the
development build (the console request file) and MEVR_Dances_<GAME> installed (build.ps1).

  tools/dance-stage/stage.ps1                         Liara (the one verified in the game; see README "Status")
  tools/dance-stage/stage.ps1 -Who miranda            Miranda (a human-female actor with her rigged body, head and hair)
  tools/dance-stage/stage.ps1 -Who liara,traynor      others: not working yet (no spawn archetype and head worked out)
  tools/dance-stage/stage.ps1 -Dance pod_01           the same dance for all
  tools/dance-stage/stage.ps1 -Underwear              Ashley in the underwear body (NKDc) instead of her romance outfit
  tools/dance-stage/stage.ps1 -Who liara -OnBed      on the bed (doesn't work yet: README "Status")
  tools/dance-stage/stage.ps1 -ClearRoom             hide the props within -RoomRadius (220) units of a dancer (not the default: the first
                                                      version hid the whole cabin, 2026-11-30; see README)
  tools/dance-stage/stage.ps1 -CycleS 0               keep one dance (default: the next one every 30 s)
  tools/dance-stage/stage.ps1 -Next                   every dancer to her next dance
  tools/dance-stage/stage.ps1 -Stop                   everyone put back, the companions' levels unloaded
#>
param(
    [ValidateSet('LE3')][string]$Game = 'LE3',
    [string[]]$Who = @('liara'),
    [string]$Dance = 'any',
    [double]$Rate = 1.0,
    [switch]$Underwear,
    [switch]$OnBed,
    [switch]$ClearRoom,           # hide the bed, the dressers and the other props near a dancer (opt-in: see README, it hid the whole cabin)
    [int]$RoomRadius = 220,       # units from a dancer within which props are hidden
    [switch]$Next,
    [switch]$Stop,
    [int]$StreamWaitS = 8,
    [int]$CycleS = 30
)
$ErrorActionPreference = 'Stop'
$console = Join-Path (Split-Path $PSScriptRoot) 'console.ps1'
function Run([string[]]$lines, [int]$timeout = 20) {
    $global:LASTEXITCODE = 0   # a stale code from an earlier command isn't the console's
    $out = & $console @lines -TimeoutSeconds $timeout
    if ($LASTEXITCODE -ne 0 -or -not $out) { throw "the console didn't answer: is the game running with the development build?" }
    $out
}

if ($Stop) {
    Run 'mevr dance stop'
    # The companions' levels out again (their spawned characters stay until a load: harmless, never saved).
    foreach ($level in 'biod_nor_130romliara', 'biod_nor_131romashley', 'biod_nor_135romtraynor') { Run "mevr hair stream $level off" | Out-Null }
    return
}
if ($Next) { Run 'mevr dance next'; return }

# Each companion: the streaming level her character lives in, and a word only her body's mesh path holds.
$cast = @{
    LE3 = [ordered]@{
        liara   = @{ level = 'BioD_Nor_130RomLiara';  key = 'liad';  note = 'nude (LIAd, her romance scene)'
                     spawn = 'LiaraN_NC_Conv'; head = 'PROLiara_R.Liara.ASA_HED_PROBASE_MDL'; headMat = 'ASA_HED_PROLiara_Mat_1a' }
        # Miranda has no level in the Normandy's world to stream, and Liara's actor has an asari skeleton her human rigged body, head
        # and hair don't fit (2026-11-30: blue body, a hair spike): a human-female conversation actor (already in memory), with
        # Miranda's rigged body (the mod's MEVR_Miranda), head and hair put on by the mod, loaded from their packages.
        miranda = @{ level = ''; key = 'mira'; note = 'Miranda (her rigged underwear body, head and hair)'
                     spawn = 'HumanFemale_ARC_MTR_Conversation'; body = 'MEVR_Miranda.HMF_ARM_NKDc_MEVR'
                     head = 'BIOG_HMF_HED_PROMorph_R.PROMiranda.HMF_HED_PROMiranda_MDL'; headMat = ''
                     hair = 'BIOG_HMF_HIR_PRO.Hair_PROMiranda.HMF_HIR_PROMiranda_MDL' }
        ashley  = @{ level = 'BioD_Nor_131RomAshley'; key = 'ashc';  note = 'her romance outfit (ASHc)'; underwear = 'BIOG_HMF_ARM_NKD_R.NKDc.HMF_ARM_NKDc_MDL' }
        traynor = @{ level = 'BioD_Nor_135RomTraynor'; key = 'nkdc'; note = 'underwear (NKDc, her romance scene)' }
    }
}[$Game]
$names = if ($Who.Count) { $Who | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim().ToLower() } | Where-Object { $_ } } else { @($cast.Keys) }
foreach ($n in $names) { if (-not $cast.Contains($n)) { throw "no '$n' on $Game (have: $($cast.Keys -join ', '))" } }

# Each companion's level loaded hidden, its Kismet events switched off by the mod, then shown: her romance scene never starts
# (streamed in plainly, it took the game into its cinematic, with its music, and moved her away).
foreach ($n in $names) { if ($cast[$n].level) { Run "mevr dance stream $($cast[$n].level)" } }
$deadline = (Get-Date).AddSeconds($StreamWaitS + 30)
do {
    Start-Sleep -Seconds 1
    $left = (Run 'mevr dance pending') -join ' '
} while ($left -notmatch '0 level' -and (Get-Date) -lt $deadline)
Start-Sleep -Seconds 2   # shown: her actors join the world
Run 'mevr hair bodies' | Out-Null   # the rigged stand-ins asked again for the new characters

if ($OnBed) {
    Run 'mevr dance stop' | Out-Null   # whoever danced is added again, now on the bed
    if ($Dance -eq 'any') { $Dance = 'kneeling' }
}
# A companion with a `spawn` archetype is a fresh actor spawned from it next to Shepard (the level's own character is only
# assembled by her scene: no head, hidden), her head put on by the mod.
$spawned = @{}
foreach ($n in $names) {
    $c = $cast[$n]
    if (-not $c.spawn) { continue }
    $state = (Run 'mevr state') -join ' '
    if ($state -notmatch ' at \((-?\d+), (-?\d+), (-?\d+)\)') { Write-Warning "no player place: $state"; continue }
    $out = (Run @("mevr instances SFXStuntActor $($c.spawn)", "mevr spawnarch 0 $([int]$Matches[1] + 100) $($Matches[2]) $($Matches[3]) 0 noai")) -join "`n"
    if ($out -match 'spawnarch: SFXStuntActor (\S+) from') { $spawned[$n] = $Matches[1]; "spawned $n as $($spawned[$n])" }
    else { Write-Warning "$n wasn't spawned: $out" }
}
$slot = 0
foreach ($n in $names) {
    $c = $cast[$n]
    if ($spawned[$n]) { $c = $c.Clone(); $c.key = $spawned[$n] }
    if ($c.body) {
        # her own rigged body in place of the archetype's (game/Hair puts the archetype's on a moment after the spawn)
        Start-Sleep -Seconds 3
        Run "mevr hair body $($c.key) $($c.body)" | Out-Null
        Start-Sleep -Seconds 1
    }
    $where = if ($OnBed -and $slot -eq 0) { 'bed' } else { "$slot" }
    $answer = Run "mevr dance add $($c.key) $Dance $where $Rate"
    $answer
    if ($answer -notmatch ' dances ') { Write-Warning "$n didn't start: $($answer -join ' ')"; continue }
    if ($c.head) { Run "mevr dance head $($c.key) $($c.head) $($c.headMat)" }
    if ($c.hair) { Run "mevr dance hair $($c.key) $($c.hair)" }
    if ($Underwear -and $c.underwear) {
        # game/Hair puts her head and hair back on the other body and swaps in its rigged stand-in.
        Run "mevr hair body $($c.key) $($c.underwear)"
    }
    "$n dances ($($c.note))"
    ++$slot
}
# The room's props around the dancers (the bed, the dressers) hidden: the dances are loops that ignore them. -Stop puts them back.
if ($ClearRoom) { Run "mevr dance room clear $RoomRadius" }
Run ("mevr dance cycle " + $(if ($CycleS -gt 0) { $CycleS } else { 'off' }))
Run 'mevr dance status'

# SPDX-License-Identifier: MIT
# tools/rig/README.md "Contact shapes" (research/104 step 0): `mevr-rig contact census` at Idle priority, every skeletal mesh (its bones)
# and every physics asset (its bodies' bones) of a game and its DLC, into %LOCALAPPDATA%\MEVR\rig\contact\<GAME>\meshes.csv and
# physics.csv (the player's game data: local, never committed). Reads the game; writes nothing there.
param(
    [Parameter(Mandatory)][ValidateSet('LE1', 'LE2', 'LE3')][string]$Game,
    [int]$Threads = 4,
    [switch]$ActorsOnly,
    [string]$Rig = '',
    [string]$GameRoot = $(if ($env:MEVR_GAME_ROOT) { $env:MEVR_GAME_ROOT } else { 'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition' })
)
if (-not $Rig) { $Rig = Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) 'bin\out\mevr-rig.exe' }
$folder = @{ LE1 = 'ME1'; LE2 = 'ME2'; LE3 = 'ME3' }[$Game]
$bioGame = Join-Path $GameRoot "Game\$folder\BioGame"
$out = Join-Path $env:LOCALAPPDATA "MEVR\rig\contact\$Game"
New-Item -ItemType Directory -Force $out | Out-Null
if (-not $ActorsOnly) {
$p = Start-Process -FilePath $Rig -ArgumentList @('contact', 'census', "`"$bioGame`"", "`"$out`"", '--threads', $Threads, '--game', $Game, '--game-root', "`"$GameRoot`"") `
    -NoNewWindow -PassThru -RedirectStandardOutput "$out\census.log" -RedirectStandardError "$out\census.err"
$null = $p.Handle
$p.PriorityClass = 'Idle'
$p.WaitForExit()
Get-Content "$out\census.log" -Tail 2
Get-Content "$out\census.err" -Tail 3
"exit $($p.ExitCode): $out"
}
# Steps 0.3 and 0.4 (research/104): the level packages' placed characters that are not pawns, and the drawn static meshes the
# line trace cannot stop on (actors.csv; propnames.csv: which meshes by name, step 0.4b). -ActorsOnly skips the census above.
$actorsCsv = Join-Path $out 'actors.csv'
$q = Start-Process -FilePath $Rig -ArgumentList @('contact', 'actors', "`"$bioGame`"", "`"$actorsCsv`"", '--threads', $Threads, '--game', $Game, '--game-root', "`"$GameRoot`"") `
    -NoNewWindow -PassThru -RedirectStandardOutput "$out\actors.log" -RedirectStandardError "$out\actors.err"
$null = $q.Handle
$q.PriorityClass = 'Idle'
$q.WaitForExit()
Get-Content "$out\actors.log" -Tail 2
"exit $($q.ExitCode): $actorsCsv"

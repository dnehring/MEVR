# SPDX-License-Identifier: MIT
# Opens ME2's Lair of the Shadow Broker skycab chase (BioP_Exp1Lvl2) in the running game, with no save, and stops once
# Shepard drives the taxi (`mevr state`: pawn SFXVehicleHover_TaxiCab). The route the skycar lane typed by hand
# (docs/le2-skycar-research.md), with the drawn world awaited instead of fixed sleeps:
#   1. `open BioP_Exp1Lvl2` through the console (from the main menu or any level), then tools/game-watch.ps1 -UntilWorld;
#   2. a map the console opens starts on the squad selection (game mode 7): the squad set on the handler
#      (m_nPartyMember1/2, -Squad1/-Squad2), then the screen's own confirmation (`mevr omni party`);
#   3. the weapon loadout after it, left with B (`mevr omni close`) until the taxi is the pawn;
#   4. the drawn world awaited once more, then `mevr state`, `mevr skycarliara status`.
# Liara rides along because the mission seats her, whatever the squad. No story state: the map opened bare skips the plot
# flags a playthrough sets (for those, the chapter save local-tools\lair-skycar-source\le2-game-v002\skycar-test-chapter.pcsav
# staged in a protected runner slot and loaded with -ChaseSave). The first-person cabin is experimental: [Experimental] SkycarFirstPerson=1 in %LOCALAPPDATA%\MEVR\settings.ini, and the
# lane's fitted chase package (its Set-SkycarPackage.ps1) for the modified cabin; the script only says whether the flag is on.
# Then skycar-liara.ps1 replays Liara's warnings in the loaded taxi.
#
#   tools\le2-halcyon-run\skycar-chase.ps1 [-Holder <you>] [-Squad1 5] [-Squad2 -1] [-NoOpen | -ChaseSave career/file.pcsav] [-CheckExit] [-TimeoutS 150]
#
# -Holder: needed when game-run.lock is held (it must be yours: a request file reaches whatever game runs); the owner playing
#   without a lock leaves it out. -NoOpen: the map is already open (on the squad screen or later).
# -CheckExit skips driving via the map's endcarchase event and requires on-foot play after the cinematic.
# The transcript goes to %LOCALAPPDATA%\MEVR\skycar-chase\<time>.txt. Exit 0 at the requested destination, 1 otherwise.
param(
    [string]$Holder = '',
    [int]$Squad1 = 5,
    [int]$Squad2 = -1,
    [switch]$NoOpen,
    [string]$ChaseSave,
    [switch]$CheckExit,
    [int]$TimeoutS = 150
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$Map = 'BioP_Exp1Lvl2'

if (-not (Get-Process MassEffect2 -ErrorAction SilentlyContinue)) { throw 'ME2 is not running (launch it, or launch.ps1 in a stretch)' }
$lockFile = Join-Path $MevrDataDir 'game-run.lock'
if (Test-Path -LiteralPath $lockFile) {
    $lock = Get-Content -LiteralPath $lockFile -Raw | ConvertFrom-Json
    if ($lock.holder -ne $Holder) {
        throw "game-run.lock is held by '$($lock.holder)' ($($lock.note)): the game running is theirs; pass -Holder if it is yours"
    }
}

$outDir = Join-Path $MevrDataDir 'skycar-chase'
New-Item -ItemType Directory -Force $outDir | Out-Null
$out = Join-Path $outDir ((Get-Date -Format 'yyyyMMdd-HHmmss') + '.txt')

function Ask([string]$command, [int]$timeout = 10) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds $timeout 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath $out -Value "> $command`n$joined`n"
    return $joined
}
function Say([string]$line) {
    $stamped = '[{0}] {1}' -f (Get-Date -Format 'HH:mm:ss'), $line
    Add-Content -LiteralPath $out -Value $stamped
    Write-Output $stamped
}
function WaitWorld([string]$after) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\game-watch.ps1') -UntilWorld -TimeoutS $TimeoutS -Quiet | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "the world was not drawn after $after (game-watch exit $LASTEXITCODE; its evidence is under %LOCALAPPDATA%\MEVR\game-watch)"
    }
}
function OnMap([string]$s) { return $s -match ('world World {0}\.' -f $Map) }
function Mode([string]$s) { if ($s -match 'game mode (-?\d+)') { return [int]$Matches[1] }; return -99 }
function InTaxi([string]$s) { return $s -match 'pawn SFXVehicleHover_TaxiCab ' }

# The flag the first-person cabin needs (src/plugin/HalcyonLe2.cpp reads it at attach from the shared settings file,
# [Experimental] or its [Experimental.LE2] override): said, not changed.
$settings = Join-Path $MevrDataDir 'settings.ini'
$flag = $null
if (Test-Path -LiteralPath $settings) {
    $section = ''
    foreach ($line in Get-Content -LiteralPath $settings) {
        if ($line -match '^\s*\[([^\]]+)\]') { $section = $Matches[1].Trim(); continue }
        if ($section -in 'Experimental', 'Experimental.LE2' -and $line -match '^\s*SkycarFirstPerson\s*=\s*(-?\d+)') {
            if ($section -eq 'Experimental.LE2' -or $null -eq $flag) { $flag = [int]$Matches[1] }
        }
    }
}
Say ('first-person cabin: ' + $(if ($flag -eq 1) { 'on (SkycarFirstPerson=1)' } else {
    "off (SkycarFirstPerson=1 under [Experimental] in $settings turns it on; read when the game starts)" }))

$before = Ask 'mevr state'
Say ('before: ' + $before)
if ($ChaseSave) {
    if ($NoOpen -or $before -notmatch 'world World entrymenu\.TheWorld;') { throw 'Load a chase save from the title screen only, without -NoOpen' }
    . "$PSScriptRoot\load-common.ps1"
    $parts = $ChaseSave -split '[\\/]'
    if ($parts.Count -ne 2) { throw 'Expected career/filename.pcsav' }
    $save = Get-LoadDescriptor $parts[0] $parts[1] LE2
    $root = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'BioWare\Mass Effect Legendary Edition\Save\ME2'
    if (-not (Test-Path -LiteralPath (Join-Path $root $ChaseSave) -PathType Leaf)) { throw 'Chase save missing' }
    $load = Ask "mevr load $($save.career) $($save.name) $($save.index) $($save.type)"
    if ($load -notmatch 'mevr load: queued ') { throw "Load refused: $load" }
    $until = (Get-Date).AddSeconds($TimeoutS)
    do {
        Start-Sleep -Seconds 1
        $arrival = Ask 'mevr state'
        if ((OnMap $arrival) -and (Mode $arrival) -in 4,7) { break }
        if ((Get-Date) -ge $until) { throw "No chase arrival: $arrival" }
    } while ($true)
    $desc = (Ask 'mevr savedesc') -split '\r?\n' | Where-Object { $_ -match '^mevr savedesc:' }
    if (-not $desc -or -not (Test-LoadDescriptor $save (ConvertFrom-LoadDescriptor $desc))) { throw "Wrong save: $desc" }
} elseif (-not $NoOpen) {
    Say "open $Map"
    $null = Ask "open $Map" 20
    WaitWorld "open $Map"
}

# Squad screen, loadout, taxi. The console answers on a loading screen too, so every step past a load waits on the world.
$deadline = (Get-Date).AddSeconds($TimeoutS)
$partyDone = $false
$closes = 0
$state = ''
while ((Get-Date) -lt $deadline) {
    $state = Ask 'mevr state' 5
    if (InTaxi $state) { break }
    $mode = Mode $state
    if ((OnMap $state) -and $mode -eq 7 -and -not $partyDone) {
        Start-Sleep -Seconds 2  # the screen's movie up before its handler is written
        Say ('squad: ' + (Ask "set BioSFHandler_PCPartySelection m_nPartyMember1 $Squad1"))
        Say ('squad: ' + (Ask "set BioSFHandler_PCPartySelection m_nPartyMember2 $Squad2"))
        $reply = Ask 'mevr omni party'
        Say ('party: ' + $reply)
        $partyDone = $reply -match 'FinalizeParty\(true, 0\) called'
        Start-Sleep -Seconds 4
        continue
    }
    if ((OnMap $state) -and $partyDone -and $mode -notin 0, 4 -and $closes -lt 4) {
        # The weapon loadout (a ChoiceGUI) after the squad: left with B, as the player would.
        Say ('close: ' + (Ask 'mevr omni close'))
        $closes++
        Start-Sleep -Seconds 4
        if ($closes -ge 2) { $partyDone = $false }  # B on the loadout may have gone back to the squad screen
        continue
    }
    Start-Sleep -Seconds 2
}
if (OnMap $state) { WaitWorld 'the squad selection' }
$state = Ask 'mevr state'
Say "after: $state"
if (InTaxi $state) {
    Say ('liara: ' + (Ask 'mevr skycarliara status'))
    if ($CheckExit) {
        if (-not (OnMap $state) -or (Mode $state) -ne 4) { throw 'Not driving in the chase map' }
        Say ('ending: ' + (Ask 'ce endcarchase'))
        $until = (Get-Date).AddSeconds($TimeoutS)
        $seenCinema = $false
        $walking = 0
        while ((Get-Date) -lt $until) {
            Start-Sleep -Seconds 3
            $state = Ask 'mevr state'
            if ((OnMap $state) -and (Mode $state) -in 6,8) { $seenCinema = $true }
            if ($seenCinema -and (OnMap $state) -and (Mode $state) -eq 0 -and $state -match 'pawn SFXPawn_Player') {
                $walking++
                if ($walking -ge 2) {
                    Say (Ask 'mevr instances SFXGame.SFXPawn_Henchman')
                    Say "RESULT on foot after the crash: $state; transcript $out"
                    exit 0
                }
            } else { $walking = 0 }
        }
        Say (Ask 'mevr instances SFXGame.SFXPawn_Henchman')
        Say "RESULT chase exit failed: $state; transcript $out"
        exit 1
    }
    Say "RESULT in the taxi (game mode $(Mode $state)); transcript $out"
    exit 0
}
Say "RESULT not in the taxi after $TimeoutS s (game mode $(Mode $state)); transcript $out"
exit 1

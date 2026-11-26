# SPDX-License-Identifier: MIT
<#
Builds the clubs' dance animations into MEVR_Dances_<GAME>.pcc from the player's own game files (tools/rig `dances`) and
installs it where the game loads it: BioGame\CookedPCConsole plus one entry in BioGame\PCConsoleTOC.bin. Local only: the
package is game data and never leaves this machine (tools/dance-stage/README.md).

The TOC is edited in place (our one entry added or removed), so other installs' entries (MEVR Setup's bodies) stay; the TOC
as it was before our first install is kept as %LOCALAPPDATA%\MEVR\dance\<GAME>\PCConsoleTOC.bin.before.

  tools/dance-stage/build.ps1 -Game LE3              build and install (the game must be closed)
  tools/dance-stage/build.ps1 -Game LE3 -NoInstall   build only
  tools/dance-stage/build.ps1 -Game LE3 -Uninstall   remove the package and its TOC entry
#>
param(
    [ValidateSet('LE3')][string]$Game = 'LE3',
    [string]$GameRoot = $(if ($env:MEVR_GAME_ROOT) { $env:MEVR_GAME_ROOT } else { 'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition' }),
    [switch]$NoInstall,
    [switch]$Uninstall
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot)
$folder = @{ LE1 = 'ME1'; LE2 = 'ME2'; LE3 = 'ME3' }[$Game]
$bio = Join-Path $GameRoot "Game\$folder\BioGame"
$cooked = Join-Path $bio 'CookedPCConsole'
$toc = Join-Path $bio 'PCConsoleTOC.bin'
$work = Join-Path $env:LOCALAPPDATA "MEVR\dance\$Game"
$name = "MEVR_Dances_$Game.pcc"
$package = Join-Path $work $name
New-Item -ItemType Directory -Force $work | Out-Null

# Which club levels and which of their animations: the exotic dances (research: tools/dance-stage/README.md "The dances").
$sources = @{
    LE3 = @('BioD_CitHub_WardsFlux', 'BioD_CitHub_WardsFluxP2', 'BioD_CitHub_WardsFluxP3', 'BioD_CitHub_WardsFluxDECO', 'BioD_CitHub_WardsFluxDECO3')
}[$Game]
$pattern = 'DanceSexy|Dancing_Sexy'

$exe = @{ LE1 = 'MassEffect1'; LE2 = 'MassEffect2'; LE3 = 'MassEffect3' }[$Game]
if (-not $NoInstall -and (Get-Process -Name $exe -ErrorAction SilentlyContinue)) { throw "$exe is running: close it first" }

$tocTool = Join-Path $repo 'tools\cockpit\package\bin\out\cockpit-package.exe'
function Ensure-TocTool {
    if (-not (Test-Path $tocTool)) {
        dotnet build (Join-Path $repo 'tools\cockpit\package') -c Release -o (Split-Path $tocTool) -nologo -v q | Out-Null
        if ($LASTEXITCODE -ne 0) { throw 'building tools/cockpit/package failed' }
    }
}
function Remove-Entry {
    Ensure-TocTool
    $listed = & $tocTool toc --toc $toc --list $name 2>$null
    if ($listed -match [regex]::Escape($name)) {
        $next = Join-Path $work 'PCConsoleTOC.next.bin'
        & $tocTool toc --toc $toc --out $next --remove $name
        if ($LASTEXITCODE -ne 0) { throw "removing $name from the TOC failed" }
        Move-Item $next $toc -Force
        "removed $name from $toc"
    }
}

if ($Uninstall) {
    Remove-Entry
    $installed = Join-Path $cooked $name
    if (Test-Path $installed) { Remove-Item $installed; "removed $installed" }
    return
}

$rig = Join-Path $repo 'tools\rig\bin\out\mevr-rig.exe'
if (-not (Test-Path $rig)) {
    dotnet build (Join-Path $repo 'tools\rig\Rig.csproj') -c Release -o (Split-Path $rig) -nologo -v q | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'building tools/rig failed' }
}
$paths = foreach ($s in $sources) { $p = Join-Path $cooked "$s.pcc"; if (Test-Path $p) { $p } }
& $rig dances $package $pattern @paths --game $Game
if ($LASTEXITCODE -ne 0) { throw 'mevr-rig dances failed' }
if ($NoInstall) { return }

Ensure-TocTool
$before = Join-Path $work 'PCConsoleTOC.bin.before'
if (-not (Test-Path $before)) { Copy-Item $toc $before; "kept the TOC as $before" }
Remove-Entry
Copy-Item $package (Join-Path $cooked $name) -Force
$next = Join-Path $work 'PCConsoleTOC.next.bin'
& $tocTool toc --toc $toc --out $next --add (Join-Path $cooked $name) --as "BioGame\CookedPCConsole\$name"
if ($LASTEXITCODE -ne 0) { throw "the TOC entry for $name failed" }
Move-Item $next $toc -Force
"installed $name into $cooked; undo: tools/dance-stage/build.ps1 -Game $Game -Uninstall"

# SPDX-License-Identifier: MIT
# tools/cockpit/skycar/README.md "One build": the eight passes that built the installed skycab chase package, in order, from a
# stock chase package and the player's own Lair files, each pass in its own mevr-skycar process (as the lab ran them), then
# the DLC table with the new size. Reads the game; writes only into -Out (installing stays the lab's Set-*Package.ps1 for now).
#
#   tools\cockpit\skycar\build-chase.ps1 -Inputs <folder> -Out <folder> [-Source <stock chase .pcc>] [-SourceToc <its PCConsoleTOC.bin>]
#                                        [-GameRoot <Mass Effect Legendary Edition>] [-Expect <a package to compare the result with>]
#                                        [-NearField <blender/export_taxi.py's output folder>] [-Interior] [-InteriorOptions name=value,...]
#
# -NearField: the near-field cabin (taxi.glb and nearfield\ from blender/export_taxi.py) in place of -Inputs' taxi.glb, and the
#   interior pass (`interior-build`, InteriorMaterials.cs) after the others, which gives its parts their materials. -Interior:
#   the interior pass on the lab's cabin. -InteriorOptions: the interior pass's name=value options.
#
# -Inputs: the game-derived inputs (local, never committed: gather-lab-inputs.ps1 copies them from the skycar lab), laid out as
#   taxi.glb  passenger-motion.json  floor\Floor_Diffuse.png  floor\Floor_Diffuse-mask.bin  floor\Floor_Specular-mask.bin
#   CarControl_Amber.dxbc  hub\hub-triangles.json  hub\Hub_BaseColor.png  rear\rear-registration.json
# The two UnrealScript classes come from this folder. -Source defaults to the chase package the game loads (the Community
# Patch's, else the DLC's), refused unless it is a known stock one; the lab's backup of the stock file is the source while the
# game has a built package installed. -Expect: `mevr-skycar compare` against it at the end (exit 1 if different).
param(
    [string]$Inputs = '',
    [string]$PassengerRecipe = '',
    [Parameter(Mandatory)][string]$Out,
    [string]$Source = '',
    [string]$SourceToc = '',
    [string]$GameRoot = 'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition',
    [string]$Expect = '',
    [string]$Exe = '',
    [string]$NearField = '',
    [switch]$PassengersOnly,
    [switch]$Interior,
    [string[]]$InteriorOptions = @()
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
if (-not $Exe) { $Exe = Join-Path $here 'bin\out\mevr-skycar.exe' }
if (-not (Test-Path -LiteralPath $Exe)) { throw "no ${Exe}: dotnet build tools/cockpit/skycar/SkycarPackage.csproj -c Release -o tools/cockpit/skycar/bin/out" }
$name = 'BioD_Exp1Lvl2_100Carchase.pcc'
$me2 = Join-Path $GameRoot 'Game\ME2'
$dlc = Join-Path $me2 'BioGame\DLC'
$baseCooked = Join-Path $dlc 'DLC_EXP_Part01\CookedPCConsole'
# The stock chase packages the passes were written against (SHA-256): the Community Patch's (DLC_METR_Patch01) and the DLC's.
$stock = @{
    '4E0ABD0010891DC47542F08D8870D060BC5785D679EF3EBF264B34BBFE73FDDD' = 'Community Patch'
    '69F6BF6CC7B4A90AF7C02D5B043CD95AAB5CE5C7B72ED9AA85D8B0572B266E1D' = 'Lair of the Shadow Broker (no Community Patch)'
}
function Hash([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash }

if (-not $Source) {
    $community = Join-Path $dlc "DLC_METR_Patch01\CookedPCConsole\$name"
    $Source = if (Test-Path -LiteralPath $community) { $community } else { Join-Path $baseCooked $name }
}
if (-not $SourceToc) { $SourceToc = Join-Path (Split-Path (Split-Path $Source)) 'PCConsoleTOC.bin' }
$edition = $stock[(Hash $Source)]
if (-not $edition) { throw "$Source is not a stock chase package (a built one installed, or another mod's): pass -Source with the stock file" }
"source: $edition ($Source)"
$reference = Join-Path $baseCooked $name   # pass 2's export numbers are the DLC package's
if ((Hash $reference) -ne '69F6BF6CC7B4A90AF7C02D5B043CD95AAB5CE5C7B72ED9AA85D8B0572B266E1D') { throw "$reference is not the stock DLC chase package" }
if ($PassengersOnly -and ($NearField -or $Interior)) { throw 'Passenger-only builds keep the stock taxi intact.' }
$env:MEVR_GAME_ROOT = $GameRoot
if ($PassengerRecipe) {
    if (!$PassengersOnly -or $Inputs) { throw 'Use -PassengerRecipe with -PassengersOnly and omit -Inputs.' }
    $Inputs = Join-Path $Out 'decoded-passenger'
    & $Exe passenger-decode $PassengerRecipe $Inputs
    if ($LASTEXITCODE) { throw 'The passenger recipe did not match the local cinematic assets.' }
}
if (!$Inputs) { throw 'Supply -Inputs or a passenger recipe.' }
$needs = @('passenger-motion.json', 'CarControl_Amber.dxbc', 'rear\rear-registration.json')
if (!$PassengersOnly) {
    $needs += @('taxi.glb', 'floor\Floor_Diffuse.png', 'floor\Floor_Diffuse-mask.bin', 'floor\Floor_Specular-mask.bin',
                'hub\hub-triangles.json', 'hub\Hub_BaseColor.png')
}
foreach ($need in $needs) {
    if (-not (Test-Path -LiteralPath (Join-Path $Inputs $need))) { throw "missing input $need in $Inputs (gather-lab-inputs.ps1)" }
}

New-Item -ItemType Directory -Force $Out | Out-Null
$work = Join-Path $Out 'passes'
$prev = $Source
$step = 0
function Pass([string]$label, [scriptblock]$run) {
    $script:step++
    $dir = Join-Path $work ('{0}-{1}' -f $script:step, $label)
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
    New-Item -ItemType Directory -Force $dir | Out-Null
    $o = Join-Path $dir $name
    $lines = & $run $dir $o 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $o)) {
        $lines | Select-Object -Last 15 | Write-Host
        throw "pass $script:step ($label) failed (exit $LASTEXITCODE)"
    }
    "pass $($script:step) ${label}: " + ($lines | Select-Object -Last 1)
    $script:prev = $o
}
# The rear seat's assets folder holds its class and its registration together (RearSquadmate reads both from it).
$rear = Join-Path $work 'rear-assets'
New-Item -ItemType Directory -Force $rear | Out-Null
Copy-Item -LiteralPath (Join-Path $here 'MEVRSkycarRearSeat.uc'), (Join-Path $Inputs 'rear\rear-registration.json') -Destination $rear -Force

$taxi = Join-Path $Inputs 'taxi.glb'
if ($NearField) {
    $taxi = Join-Path $NearField 'taxi.glb'
    foreach ($need in 'taxi.glb', 'nearfield\finishes.json', 'nearfield\Dash_Diffuse.png', 'nearfield\Dash_Groove_Normal.png',
                      'nearfield\Floor_Weave_Diffuse.png', 'nearfield\Floor_Weave_Normal.png') {
        if (-not (Test-Path -LiteralPath (Join-Path $NearField $need))) { throw "missing $need in $NearField (blender/export_taxi.py)" }
    }
    $InteriorOptions = @($InteriorOptions) + ('nearfield=' + (Join-Path (Resolve-Path -LiteralPath $NearField).Path 'nearfield'))
    $Interior = $true
}
if (!$PassengersOnly) {
"cabin: $taxi"
$in = $prev; Pass 'taxi' { param($d, $o) & $Exe stock-material-build $in $taxi $o }
}
$in = $prev; Pass 'passenger' { param($d, $o)
    Copy-Item -LiteralPath (Join-Path $Inputs 'passenger-motion.json') -Destination $d
    & $Exe passenger-chassis-build $in (Join-Path $baseCooked 'BioD_Exp1Lvl1_710Cutscene2_LOC_INT.pcc') $d $o $reference }
if (!$PassengersOnly) {
$in = $prev; Pass 'glazing' { param($d, $o) & $Exe clear-glazing $in $o }
$in = $prev; Pass 'floor' { param($d, $o) & $Exe floor-build $in (Join-Path $Inputs 'floor') $o $me2 }
}
$in = $prev; Pass 'console' { param($d, $o) & $Exe carcontrol-build $in (Join-Path $baseCooked 'BioD_Exp1Lvl1_710Cutscene2.pcc') (Join-Path $Inputs 'passenger-motion.json') $o }
$in = $prev; Pass 'amber' { param($d, $o) & $Exe carcontrol-amber-build $in (Join-Path $Inputs 'CarControl_Amber.dxbc') $o }
if (!$PassengersOnly) {
    $in = $prev; Pass 'hub' { param($d, $o) & $Exe hub-build $in (Join-Path $Inputs 'hub') $o }
}
$in = $prev; Pass 'rear-seat' { param($d, $o) & $Exe rear-seat-build $in (Join-Path $baseCooked 'BioD_Exp1Lvl1_710Cutscene2_LOC_INT.pcc') $rear $o }
$in = $prev; Pass 'liara-cues' { param($d, $o) & $Exe liara-cue-build $in $me2 (Join-Path $here 'MEVRSkycarLiaraCues.uc') $o }
if ($Interior) {
    $opts = @($InteriorOptions | ForEach-Object { $_ -split ',(?=[a-z]+=)' } | Where-Object { $_ })
    $in = $prev; Pass 'interior' { param($d, $o) & $Exe interior-build $in $me2 $o @opts }
}

$final = Join-Path $Out $name
$toc = Join-Path $Out 'PCConsoleTOC.bin'
foreach ($f in $final, $toc) { if (Test-Path -LiteralPath $f) { Remove-Item -LiteralPath $f -Force } }
Copy-Item -LiteralPath $prev -Destination $final
$tocLine = & $Exe toc $SourceToc $final $toc 2>&1 | ForEach-Object { "$_" } | Select-Object -Last 1
if ($LASTEXITCODE -ne 0) { throw "toc: $tocLine" }
"toc: $tocLine"
"built: $final ($((Get-Item -LiteralPath $final).Length) bytes)"
if ($Expect) {
    $lines = & $Exe compare $final $Expect 2>&1 | ForEach-Object { "$_" }
    $code = $LASTEXITCODE
    $lines | Select-Object -Last 4
    if ($code -ne 0) { "RESULT different from $Expect"; exit 1 }
    "RESULT same as $Expect (GUIDs aside)"
}

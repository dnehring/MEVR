# SPDX-License-Identifier: MIT
# tools/cockpit/skycar/README.md "One build": copies the game-derived inputs build-chase.ps1 reads from the skycar lab's
# folders (local-tools\lair-skycar-source, local only) into one -Inputs folder. Game data: the folder stays local, never
# committed or shipped. Until step 2 turns these into recipes over the player's own files, this lab is their only source.
#
#   tools\cockpit\skycar\gather-lab-inputs.ps1 -Inputs <folder> [-Lab <lair-skycar-source>]
param(
    [Parameter(Mandatory)][string]$Inputs,
    [string]$Lab = (Join-Path $PSScriptRoot '..\..\..\local-tools\lair-skycar-source')
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $Lab)) {
    # From a worktree under .claude\worktrees: the main checkout's local-tools.
    $Lab = Join-Path $PSScriptRoot '..\..\..\..\..\..\local-tools\lair-skycar-source'
}
$Lab = (Resolve-Path -LiteralPath $Lab).Path
$map = [ordered]@{
    'taxi.glb'                     = 'le2-first-person-v001\Skycar_v013_TaxiPrototype.glb'
    'passenger-motion.json'        = 'le2-game-v002\chassis-aligned-passenger-v002\passenger-motion.json'
    'floor\Floor_Diffuse.png'      = 'cockpit-floor-v014\Floor_Diffuse.png'
    'floor\Floor_Diffuse-mask.bin' = 'cockpit-floor-v014\Floor_Diffuse-mask.bin'
    'floor\Floor_Specular-mask.bin' = 'cockpit-floor-v014\Floor_Specular-mask.bin'
    'CarControl_Amber.dxbc'        = 'liara-cinematic-menu\colour-debug\CarControl_Amber.dxbc'
    'hub\hub-triangles.json'       = 'steering-hub-v015\hub-triangles.json'
    'hub\Hub_BaseColor.png'        = 'steering-hub-v015\Hub_BaseColor.png'
    'rear\rear-registration.json'  = 'skycar-rear-squadmate\rear-registration.json'
}
foreach ($to in $map.Keys) {
    $from = Join-Path $Lab $map[$to]
    $dest = Join-Path $Inputs $to
    New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
    Copy-Item -LiteralPath $from -Destination $dest -Force
    '{0,-30} {1}' -f $to, (Get-FileHash -LiteralPath $dest -Algorithm SHA256).Hash.Substring(0, 12)
}
"gathered into $Inputs from $Lab"

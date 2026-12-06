# SPDX-License-Identifier: MIT
# Stage approved Miranda texture maps on stock ME3 packages for Enhanced squadmates.
param(
    [Parameter(Mandatory)][string]$GameRoot,
    [Parameter(Mandatory)][string]$Rig,
    [Parameter(Mandatory)][string]$Maps,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = 'Stop'
$bioGame = (Resolve-Path -LiteralPath (Join-Path $GameRoot 'Game/ME3/BioGame')).Path
$rigTool = (Resolve-Path -LiteralPath $Rig).Path
$mapFolder = (Resolve-Path -LiteralPath $Maps).Path
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }

$face = 'BIOG_HMF_HED_PROMorph_R.PROMiranda.Textures.HMF_HED_PROMiranda_'
$body = 'BIOG_HMF_ARM_MIR_R.MIRa.Textures.HMF_ARM_MIRa_'
$headMaps = [ordered]@{
    ($face + 'Face_Diff') = 'face-diffuse.png'
    ($face + 'Face_Norm') = 'face-normal.png'
    ($face + 'Face_Spec') = 'face-specular.png'
    ($face + 'Scalp_Diff') = 'scalp-diffuse.png'
    ($face + 'Scalp_Spec') = 'scalp-specular.png'
}
$suitMaps = [ordered]@{
    ($body + 'Diff') = 'cerberus-diffuse.png'
    ($body + 'Norm') = 'cerberus-normal.png'
    ($body + 'Spec') = 'cerberus-specular.png'
}
$dressMaps = [ordered]@{ 'BIOG_HMF_FRM_R.CTHn.HMF_ARM_CTHn_Diff' = 'dress-diffuse.png' }

$basePackages = @(
    'BioD_CitHub_Miranda', 'BioD_CitHub_MirandaT2', 'BioD_CitHub_DockP2',
    'BioD_CerMir_375Lab_vid', 'BioD_CerMir_550Miranda', 'BioD_CerMir_750Office', 'BioD_End001_436CRMiranda'
)
$paths = @($basePackages | ForEach-Object { "CookedPCConsole/$_.pcc" })
$paths += 'DLC/DLC_METR_Patch01/CookedPCConsole/BioD_CerMir_750Office.pcc'
foreach ($dlc in 'DLC_EXP_Pack003_Base', 'DLC_METR_Patch01') {
    $paths += @('BioH_Exp3_Miranda_0', 'BioH_Exp3_Miranda_1', 'BioH_Miranda_CitSim' | ForEach-Object {
        "DLC/$dlc/CookedPCConsole/$_.pcc"
    })
}

foreach ($map in ($headMaps.Values + $suitMaps.Values + $dressMaps.Values)) {
    if (-not (Test-Path -LiteralPath (Join-Path $mapFolder $map) -PathType Leaf)) { throw "Missing map $map" }
}
foreach ($path in $paths) {
    if (-not (Test-Path -LiteralPath (Join-Path $bioGame $path) -PathType Leaf)) { throw "Missing package $path" }
}

$records = for ($i = 0; $i -lt $paths.Count; $i++) {
    $path = $paths[$i]
    $stock = Join-Path $bioGame $path
    $name = Split-Path -Leaf $stock
    $entries = & $rigTool contents $stock --game LE3
    if ($LASTEXITCODE) { throw "Could not inspect $path" }
    $textures = @(foreach ($line in $entries) {
        if ($line -match '^\s+Texture2D\s+(\S+) \(') { $Matches[1] }
    })
    $stockHash = (Get-FileHash -LiteralPath $stock).Hash.ToLowerInvariant()
    $current = $stock
    $packageDir = '{0:D2}' -f $i
    $relative = ''
    foreach ($recipe in @($headMaps, $suitMaps, $dressMaps)) {
        foreach ($entry in $recipe.GetEnumerator()) {
            if ($entry.Key -notin $textures) {
                if ($recipe -eq $headMaps) { throw "$path is missing $($entry.Key)" }
                continue
            }
            $relative = "$packageDir/$([IO.Path]::GetFileNameWithoutExtension($entry.Value))"
            $next = Join-Path $out $relative
            $messages = & $rigTool portrait-texture-preview $current $entry.Key (Join-Path $mapFolder $entry.Value) `
                --out $next --game LE3 --native-format
            if ($LASTEXITCODE) { throw "Could not stage $($entry.Key) in $path" }
            $messages | Write-Host
            $current = Join-Path $next $name
        }
    }
    [ordered]@{
        package = $path
        sha256 = $stockHash
        staged_package = "$relative/$name"
        staged_sha256 = (Get-FileHash -LiteralPath $current).Hash.ToLowerInvariant()
    }
}

[ordered]@{
    game = 'LE3'
    preview_only = $true
    name = 'Miranda (ME3 face, scalp and outfit skin)'
    packages = @($records)
} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $out 'manifest.json') -Encoding UTF8

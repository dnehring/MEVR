# SPDX-License-Identifier: MIT
# Stage Miranda's reviewed textures on the stock ME2 actor and romance packages.
param(
    [Parameter(Mandatory)][string]$GameRoot,
    [Parameter(Mandatory)][string]$Rig,
    [Parameter(Mandatory)][string]$Maps,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = 'Stop'
$bioGame = (Resolve-Path -LiteralPath (Join-Path $GameRoot 'Game/ME2/BioGame')).Path
$rigTool = (Resolve-Path -LiteralPath $Rig).Path
$mapFolder = (Resolve-Path -LiteralPath $Maps).Path
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }

$head = 'BIOG_HMF_HED_PROMorph_R.PROMiranda.HMF_HED_PROMiranda_'
$white = 'BIOG_HMF_MIR_LGT_R.LGTa.Base.HMF_MIR_LGTa_'
$loyalty = 'BIOG_HMF_MIR_LGT_R.LGTb.Base.HMF_MIR_LGTb_'
$romance = 'BIOG_HMF_MIR_NKD_R.NKDa.HMF_MIR_NKDa_'
$headMaps = [ordered]@{
    ($head + 'Face_Diff') = 'face-diffuse.png'
    ($head + 'Face_Norm') = 'face-normal.png'
    ($head + 'Face_Spec') = 'face-specular.png'
    ($head + 'Scalp_Diff') = 'scalp-diffuse.png'
    ($head + 'Scalp_Spec') = 'scalp-specular.png'
    ($head + 'Lashes') = 'lashes.png'
}
$outfitMaps = [ordered]@{
    ($white + 'Diff') = 'cerberus-diffuse.png'
    ($white + 'Norm') = 'cerberus-normal.png'
    ($white + 'Spec') = 'cerberus-specular.png'
    ($loyalty + 'Diff') = 'loyalty-diffuse.png'
    ($loyalty + 'Norm') = 'loyalty-normal.png'
    ($loyalty + 'Spec') = 'loyalty-specular.png'
    ($romance + 'DIFF') = 'romance-diffuse.png'
    ($romance + 'SPEC') = 'romance-specular.png'
}
$targets = @('CookedPCConsole/BioH_Vixen_00.pcc', 'CookedPCConsole/BioH_Vixen_01.pcc',
             'DLC/DLC_METR_Patch01/CookedPCConsole/BioH_Vixen_00.pcc',
             'DLC/DLC_METR_Patch01/CookedPCConsole/BioH_Vixen_01.pcc',
             'CookedPCConsole/BioD_EndGm1_110ROMMirranda.pcc')

foreach ($file in ($headMaps.Values + $outfitMaps.Values)) {
    if (-not (Test-Path -LiteralPath (Join-Path $mapFolder $file) -PathType Leaf)) { throw "Missing map $file" }
}
$records = for ($i = 0; $i -lt $targets.Count; $i++) {
    $path = $targets[$i]
    $stock = Join-Path $bioGame $path
    $name = Split-Path -Leaf $stock
    $stockHash = (Get-FileHash -LiteralPath $stock).Hash.ToLowerInvariant()
    $contents = & $rigTool contents $stock --game LE2
    if ($LASTEXITCODE) { throw "Could not inspect $path" }
    $textures = @(foreach ($line in $contents) {
        if ($line -match '^\s+Texture2D\s+(\S+) \(') { $Matches[1] }
    })
    $replacements = [ordered]@{}
    foreach ($entry in $headMaps.GetEnumerator()) {
        if ($entry.Key -notin $textures) { throw "$path is missing $($entry.Key)" }
        $replacements.Add($entry.Key, $entry.Value)
    }
    foreach ($entry in $outfitMaps.GetEnumerator()) {
        if ($entry.Key -in $textures) { $replacements.Add($entry.Key, $entry.Value) }
    }
    $current = $stock
    $packageFolder = '{0:D2}' -f $i
    foreach ($entry in $replacements.GetEnumerator()) {
        $stage = "$packageFolder/$([IO.Path]::GetFileNameWithoutExtension($entry.Value))"
        $folder = Join-Path $out $stage
        $arguments = @('portrait-texture-preview', $current, $entry.Key, (Join-Path $mapFolder $entry.Value), '--out', $folder, '--game', 'LE2')
        # Preserve the fine skin and lash pixels from the reviewed previews.
        if ($entry.Value -notin 'face-diffuse.png', 'lashes.png') { $arguments += '--native-format' }
        & $rigTool @arguments | Write-Host
        if ($LASTEXITCODE) { throw "Could not stage $($entry.Key) in $path" }
        $current = Join-Path $folder $name
    }
    [ordered]@{
        package = $path
        sha256 = $stockHash
        staged_package = "$stage/$name"
        staged_sha256 = (Get-FileHash -LiteralPath $current).Hash.ToLowerInvariant()
    }
}
[ordered]@{
    game = 'LE2'
    preview_only = $true
    name = 'Miranda (ME2 warm face, lashes and outfit skin)'
    packages = @($records)
} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $out 'manifest.json') -Encoding UTF8

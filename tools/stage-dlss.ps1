# SPDX-License-Identifier: MIT
# Add the player-selectable SR components to an assembled release directory.
param(
    [Parameter(Mandatory)][string]$ReleaseDir,
    [Parameter(Mandatory)][string]$Build,
    # Local previews may layer a newer host on a published base with the same version number.
    [switch]$Preview,
    # Official releases keep the redistributable files in assets beside the main ZIP.
    [switch]$DownloadAssets
)
$ErrorActionPreference = 'Stop'
$stage = (Resolve-Path -LiteralPath $ReleaseDir).Path
$buildDir = (Resolve-Path -LiteralPath $Build).Path
$cache = @{}
foreach ($line in Get-Content -LiteralPath (Join-Path $buildDir 'CMakeCache.txt')) {
    if ($line -match '^([^:#/]+):[^=]+=(.*)$') { $cache[$Matches[1]] = $Matches[2] }
}
if ($cache.MEVR_HOT_RELOAD -ne 'OFF' -or $cache.MEVR_LE1_LESDK -ne 'OFF' -or
    $cache.MEVR_MAIN_MENU -ne 'ON' -or !$cache.MEVR_NGX_SDK) {
    throw 'Use a monolithic LE1 NGX Release build with the main menu enabled and LE1_LESDK off.'
}
$sdk = $cache.MEVR_NGX_SDK
$runtime = Join-Path $sdk 'lib/Windows_x86_64/rel/nvngx_dlss.dll'
if ((Get-FileHash -LiteralPath $runtime).Hash -ne 'D00B5B0AB29C3CA101B70C3A5ECB3A01B7EF33766A3383A28A18623083E6123E') {
    throw 'Expected the NVIDIA v310.9.16 production Super Resolution runtime.'
}
$payload = Join-Path $stage 'payload'
$setup = Get-Item -LiteralPath (Join-Path $buildDir 'Release/MEVR-Setup.exe')
$games = @('LE1','LE2','LE3' | Where-Object { Test-Path -LiteralPath (Join-Path $payload "${_}MEVR.asi") })
if (!$games.Count) { throw 'The release has no base game hosts.' }
if ($DownloadAssets -and $Preview) { throw 'Download assets require exact release builds.' }
foreach ($game in $games) {
    if ($cache["MEVR_${game}_LESDK"] -ne 'OFF' -or ($game -ne 'LE1' -and $cache["MEVR_BUILD_${game}"] -ne 'ON')) {
        throw "The DLSS build must include the SDK-free monolithic $game host."
    }
    $baseHost = Get-Item -LiteralPath (Join-Path $payload "${game}MEVR.asi")
    $srHost = Get-Item -LiteralPath (Join-Path $buildDir "Release/${game}MEVR.asi")
    foreach ($bin in $srHost,$setup) {
        if (!$bin.VersionInfo.ProductVersion -or
            $bin.VersionInfo.ProductVersion.Split('+')[0] -ne $baseHost.VersionInfo.ProductVersion.Split('+')[0] -or
            (!$Preview -and $bin.VersionInfo.ProductVersion -ne $baseHost.VersionInfo.ProductVersion)) {
            throw "Build version mismatch for $($bin.Name) and the base release."
        }
    }
    if ((Get-FileHash $baseHost.FullName).Hash -eq (Get-FileHash $srHost.FullName).Hash) {
        throw "The ordinary and optional $game hosts must be separate builds."
    }
}
$source = $cache.CMAKE_HOME_DIRECTORY
$menu = Join-Path $source 'assets/menu'
$licenses = Join-Path $stage 'licenses'
$redistributable = Join-Path $sdk 'LICENSE.txt'
$runtimeInputs = @($runtime, $redistributable)
$gameMenu = Join-Path $menu 'main.rml'
$inputs = [ordered]@{
    'payload/menu/setup.rml' = Join-Path $menu 'setup.rml'
    'MEVR-Setup.exe' = $setup.FullName
    'licenses/NVIDIA-RTX-SDK.txt' = $redistributable
    'DLSS.md' = Join-Path $PSScriptRoot '../docs/dlss-setup.md'
}
if ($cache.MEVR_CHEEKY_SOURCE) {
    $inputs['licenses/CheekyFoveatedDLSS-GPL-3.0.txt'] = Join-Path $cache.MEVR_CHEEKY_SOURCE 'LICENSE'
}
foreach ($file in @($inputs.Values) + @($gameMenu)) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing DLSS package input: $file" }
}
New-Item -ItemType Directory -Force $licenses | Out-Null
if ($DownloadAssets) {
    $product = $setup.VersionInfo.ProductVersion
    $version = $product.Split('+')[0]
    if ($version -notmatch '^\d+\.\d+\.\d+$' -or $product -notlike "$version+?*") {
        throw "Invalid DLSS build product version: $product"
    }
    $basePath = Join-Path (Split-Path -Parent $stage) "MEVR-$version-DLSS"
    function Write-DlssAsset([string]$Name, [string[]]$Files) {
        $zip = "$basePath-$Name.zip"
        Compress-Archive -LiteralPath $Files -DestinationPath $zip -Force
        $file = Get-Item -LiteralPath $zip
        [ordered]@{
            size = $file.Length
            sha256 = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
        }
    }
    # payload\downloads.json (install/Downloads): the release's pinned add-ons. This writes its DLSS section; the DLSS ZIPs are
    # a release of their own since 0.5.2, the pre-release dlss-v<version> (the updater never takes it for the code).
    # package-release.ps1 adds the content packs' pins (squadmates, the voice model) to the same file.
    $dlss = [ordered]@{
        tag = "dlss-v$version"
        runtime = Write-DlssAsset 'Runtime' $runtimeInputs
        games = [ordered]@{}
    }
    foreach ($game in $games) {
        $dlss.games[$game] = Write-DlssAsset $game @((Join-Path $buildDir "Release/${game}MEVR.asi"), $gameMenu)
    }
    $manifest = [ordered]@{ schema = 1; version = $version; productVersion = $product; dlss = $dlss }
    Remove-Item -LiteralPath (Join-Path $payload 'dlss-downloads.json') -ErrorAction SilentlyContinue  # 0.5.2's name
    [IO.File]::WriteAllText((Join-Path $payload 'downloads.json'), ($manifest | ConvertTo-Json -Depth 5))
} else {
    New-Item -ItemType Directory -Force (Join-Path $payload 'dlss') | Out-Null
    $inputs['payload/dlss/main.rml'] = $gameMenu
    $inputs['payload/dlss/nvngx_dlss.dll'] = $runtime
    foreach ($game in $games) {
        $inputs["payload/dlss/${game}MEVR.asi"] = Join-Path $buildDir "Release/${game}MEVR.asi"
    }
}
foreach ($entry in $inputs.GetEnumerator()) {
    Copy-Item -LiteralPath $entry.Value -Destination (Join-Path $stage $entry.Key) -Force
}

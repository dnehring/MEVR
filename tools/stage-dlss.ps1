# SPDX-License-Identifier: MIT
# Add the player-selectable SR components to an assembled release directory.
param(
    [Parameter(Mandatory)][string]$ReleaseDir,
    [Parameter(Mandatory)][string]$Build,
    # Local previews may layer a newer host on a published base with the same version number.
    [switch]$Preview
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
$component = Join-Path $payload 'dlss'
$inputs = [ordered]@{
    'payload/dlss/main.rml' = Join-Path $menu 'main.rml'
    'payload/dlss/nvngx_dlss.dll' = $runtime
    'payload/menu/setup.rml' = Join-Path $menu 'setup.rml'
    'MEVR-Setup.exe' = $setup.FullName
    'licenses/NVIDIA-RTX-SDK.txt' = Join-Path $sdk 'LICENSE.txt'
    'DLSS.md' = Join-Path $PSScriptRoot '../docs/dlss-setup.md'
}
foreach ($game in $games) {
    $inputs["payload/dlss/${game}MEVR.asi"] = Join-Path $buildDir "Release/${game}MEVR.asi"
}
if ($cache.MEVR_CHEEKY_SOURCE) {
    $inputs['licenses/CheekyFoveatedDLSS-GPL-3.0.txt'] = Join-Path $cache.MEVR_CHEEKY_SOURCE 'LICENSE'
}
foreach ($file in $inputs.Values) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing DLSS package input: $file" }
}
New-Item -ItemType Directory -Force $component,$licenses | Out-Null
foreach ($entry in $inputs.GetEnumerator()) {
    Copy-Item -LiteralPath $entry.Value -Destination (Join-Path $stage $entry.Key) -Force
}

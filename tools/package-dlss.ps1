# SPDX-License-Identifier: MIT
# Builds and assembles the DLSS plugin's own release dlss-<N> (since 0.5.5): MEVR-DLSS.zip with
#   MEVR-DLSS.dll                 the plugin (src/core/d3d11/DlssPlugin.cpp over StereoDlss.cpp and, when its source is
#                                 there, CheekyFoveatedDLSS's fixed foveation: then GPL-3.0 as a whole), built in
#                                 build-mono-ngx against NVIDIA's DLSS SDK v310.9.16 (reference/nvidia-dlss)
#   nvngx_dlss.dll                NVIDIA's DLSS Super Resolution runtime v310.9.16 (its SHA-256 checked)
#   NVIDIA-RTX-SDK.txt            NVIDIA's licence for the runtime
#   CheekyFoveatedDLSS-GPL-3.0.txt  with the fixed foveation in
#   DLSS.md                       docs/dlss-setup.md
# into dist\<Tag>\ with MEVR-DLSS-SHA256SUMS.txt and MEVR-DLSS-symbols.zip (the plugin's PDB: for the archive, never uploaded).
#
# A players' release pins the newest dlss-<N> in payload\downloads.json (tools/package-release.ps1 -DlssTag) and MEVR Setup
# downloads it only when a player selects DLSS; every game's host loads the plugin from ASI\ngx\ (plugin/DlssLoader.cpp)
# through the C interface in src/core/d3d11/DlssPluginApi.h. So a new dlss-<N> is needed only when the plugin itself, its
# interface (MEVR_DLSS_ABI), NVIDIA's runtime or the foveation changes, never for a code release. The workflow
# .github/workflows/dlss.yml runs this on a dlss-* tag and publishes the pre-release; nothing here uploads.
#
#   tools\package-dlss.ps1 -Tag dlss-1 [-NoBuild] [-AllowDirty]
param(
    [Parameter(Mandatory)][ValidatePattern('^dlss-\d{1,4}$')][string]$Tag,
    [switch]$NoBuild,
    [switch]$AllowDirty
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$build = Join-Path $repo 'build-mono-ngx'
$sdk = Join-Path $repo 'reference/nvidia-dlss'
$cheeky = Join-Path $repo 'reference/cheeky-dlss'
$runtimeHash = 'D00B5B0AB29C3CA101B70C3A5ECB3A01B7EF33766A3383A28A18623083E6123E'  # nvngx_dlss.dll v310.9.16

function Invoke-Native([scriptblock]$Command) {
    $saved = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { & $Command } finally { $ErrorActionPreference = $saved }
}

$runtime = Join-Path $sdk 'lib/Windows_x86_64/rel/nvngx_dlss.dll'
if (-not (Test-Path -LiteralPath $runtime -PathType Leaf)) { throw "NVIDIA's DLSS SDK v310.9.16 isn't in $sdk" }
if ((Get-FileHash -LiteralPath $runtime -Algorithm SHA256).Hash -ne $runtimeHash) { throw "$runtime isn't the v310.9.16 runtime" }
$foveation = Test-Path -LiteralPath (Join-Path $cheeky 'src/foveation.cpp') -PathType Leaf
if (-not $foveation) { Write-Warning "no CheekyFoveatedDLSS source in ${cheeky}: the plugin has no fixed foveation" }
$dirty = @(Invoke-Native { git -C $repo status --porcelain --untracked-files=no })
if ($dirty.Count -and -not $AllowDirty) { throw "Refusing to package from a changed tree (-AllowDirty to override):`n$($dirty -join "`n")" }

if (-not $NoBuild) {
    Invoke-Native { cmake -S $repo -B $build -G 'Visual Studio 17 2022' -A x64 -DMEVR_HOT_RELOAD=OFF -DMEVR_MAIN_MENU=ON `
        -DMEVR_LE1_LESDK=OFF -DMEVR_LE2_LESDK=OFF -DMEVR_LE3_LESDK=OFF "-DMEVR_NGX_SDK=$sdk" `
        "-DMEVR_CHEEKY_SOURCE=$(if ($foveation) { $cheeky } else { '' })" "-DMEVR_DLSS_RELEASE=$Tag" }
    if ($LASTEXITCODE -ne 0) { throw 'configure failed' }
    Invoke-Native { cmake --build $build --config Release --parallel --target MEVR-DLSS }
    if ($LASTEXITCODE -ne 0) { throw 'MEVR-DLSS build failed' }
}
$plugin = Join-Path $build 'Release/MEVR-DLSS.dll'
if (-not (Test-Path -LiteralPath $plugin -PathType Leaf)) { throw "Not built: $plugin" }
$cache = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt')
if (-not ($cache -match "^MEVR_DLSS_RELEASE:[^=]+=$([regex]::Escape($Tag))$")) {
    throw "$build was configured for another DLSS release than $Tag (package without -NoBuild)"
}

$dist = Join-Path $repo "dist\$Tag"
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
$stage = New-Item -ItemType Directory -Force (Join-Path $dist 'stage')
$inputs = [ordered]@{
    'MEVR-DLSS.dll' = $plugin
    'nvngx_dlss.dll' = $runtime
    'NVIDIA-RTX-SDK.txt' = Join-Path $sdk 'LICENSE.txt'
    'DLSS.md' = Join-Path $repo 'docs/dlss-setup.md'
}
if ($foveation) { $inputs['CheekyFoveatedDLSS-GPL-3.0.txt'] = Join-Path $cheeky 'LICENSE' }
foreach ($entry in $inputs.GetEnumerator()) {
    if (-not (Test-Path -LiteralPath $entry.Value -PathType Leaf)) { throw "Missing DLSS package input: $($entry.Value)" }
    Copy-Item -LiteralPath $entry.Value -Destination (Join-Path $stage $entry.Key)
}
$zip = Join-Path $dist 'MEVR-DLSS.zip'
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
Remove-Item -Recurse -Force $stage
$hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText((Join-Path $dist 'MEVR-DLSS-SHA256SUMS.txt'), "$hash  MEVR-DLSS.zip`n")
$symbols = Join-Path $dist 'MEVR-DLSS-symbols.zip'
Compress-Archive -LiteralPath $plugin, (Join-Path $build 'Release/MEVR-DLSS.pdb') -DestinationPath $symbols

$head = (Invoke-Native { git -C $repo rev-parse --short=12 HEAD }).Trim()
$notes = @"
# MEVR DLSS ($Tag)

The optional DLSS Super Resolution component of [MEVR](https://github.com/dnehring/MEVR) for GeForce RTX PCs. You don't
download this yourself: **MEVR Setup** fetches ``MEVR-DLSS.zip`` from here when you select DLSS Super Resolution under
*What goes in*, checks it against the SHA-256 its release pins, and installs it beside the mod (``ASI\ngx``). Every MEVR
release from 0.5.5 names the DLSS release it uses.

| File | What it is | SHA-256 |
|------|------------|---------|
| ``MEVR-DLSS.zip`` | MEVR-DLSS.dll (the plugin), NVIDIA's nvngx_dlss.dll v310.9.16 and their licences | ``$hash`` |

Built from commit ``$head`` (tag ``$Tag``). $(if ($foveation) { 'Includes CheekyFoveatedDLSS v0.7.0 (GPL-3.0) for fixed foveation.' })
NVIDIA DLSS is NVIDIA's, under the NVIDIA RTX SDK licence (``NVIDIA-RTX-SDK.txt`` in the ZIP). Fan project, not affiliated
with or endorsed by EA, BioWare or NVIDIA.
"@
[IO.File]::WriteAllText((Join-Path $dist 'release-notes.md'), $notes)
Write-Output ("DLSS release {0}: {1} ({2:N1} MB, SHA-256 {3})" -f $Tag, $zip, ((Get-Item $zip).Length / 1MB), $hash)
Write-Output "Symbols (archive only, never uploaded): $symbols"

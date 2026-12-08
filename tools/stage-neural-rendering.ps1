# SPDX-License-Identifier: MIT
param(
    [Parameter(Mandatory)][string]$ReleaseDir,
    [switch]$NoBuild
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$upstream = 'https://github.com/ClarkCheekyKent/CheekyFoveatedDLSS'
$pin = '02545c5e2c30a84e207d119e50aab09a96a102db'
$source = Join-Path $repo 'reference/cheeky-dlss'
if (-not (Test-Path -LiteralPath (Join-Path $source '.git'))) {
    if ($NoBuild) { throw 'Prepare the pinned Cheeky source build before packaging with -NoBuild.' }
    git clone --single-branch --branch v0.7.0 "${upstream}.git" $source
    if ($LASTEXITCODE -ne 0) { throw 'Could not acquire the pinned Cheeky source.' }
}
$head = git -C $source rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $head -ne $pin) { throw "Cheeky source must be at v0.7.0 ($pin)." }
$changes = git -C $source status --short
if ($LASTEXITCODE -ne 0 -or $changes) { throw 'Cheeky source must match the pinned upstream checkout.' }
$build = Join-Path $repo "build-cheeky-neural-$($pin.Substring(0, 12))"
if (-not $NoBuild) {
    if (Get-Process MassEffect1,MassEffect2,MassEffect3 -ErrorAction SilentlyContinue) {
        throw 'Close Mass Effect before building the Neural Rendering package.'
    }
    cmake -S $source -B $build -G 'Visual Studio 17 2022' -A x64 -DCHEEKY_BUILD_UEVR=OFF -DCHEEKY_BUILD_STANDALONE=ON
    if ($LASTEXITCODE -ne 0) { throw 'Cheeky CMake configuration failed.' }
    cmake --build $build --config Release --target CheekyFoveatedDLSSRuntime CheekyOpenXRLayer --parallel 3
    if ($LASTEXITCODE -ne 0) { throw 'Cheeky Neural Rendering build failed.' }
}
$bins = Join-Path $build 'bin/Release'
$runtime = Join-Path $bins 'CheekyFoveatedDLSS/CheekyFoveatedDLSSRuntime.dll'
$layer = Join-Path $bins 'CheekyOpenXRLayer.dll'
foreach ($binary in @($runtime, $layer)) {
    if (-not (Test-Path -LiteralPath $binary -PathType Leaf)) { throw "Missing source-built DLL at $binary." }
    Get-FileHash -LiteralPath $binary -Algorithm SHA256 | Write-Output
}
$stage = Join-Path $ReleaseDir 'payload/neural-rendering'
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item -LiteralPath $runtime, $layer -Destination $stage
Copy-Item -LiteralPath (Join-Path $source 'LICENSE') -Destination (Join-Path $stage 'Cheeky-LICENSE.txt')
$notice = @"
Cheeky Foveated DLSS v0.7.0, GPL-3.0, distributed as separate DLLs.
Exact corresponding source: $upstream/tree/$pin
Source archives: $upstream/archive/$pin.zip
Build: cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCHEEKY_BUILD_UEVR=OFF -DCHEEKY_BUILD_STANDALONE=ON
       cmake --build build --config Release --target CheekyFoveatedDLSSRuntime CheekyOpenXRLayer
"@
$licenses = Get-ChildItem -LiteralPath (Join-Path $source 'third_party') -Recurse -File -Include 'LICENSE*','NOTICE*','COPYING*'
foreach ($license in $licenses | Sort-Object FullName) {
    $notice += "`n`n$($license.FullName.Substring($source.Length + 1))`n`n"
    $notice += [IO.File]::ReadAllText($license.FullName)
}
[IO.File]::WriteAllText((Join-Path $stage 'Cheeky-SOURCE.txt'), $notice)

# Use the upstream module and name as an explicit layer scoped to this game's OpenXR instance.
$manifestName = 'XR_APILAYER_CHEEKY_foveated_dlss.json'
$manifest = Get-Content -LiteralPath (Join-Path $source "openxr_layer/$manifestName") -Raw | ConvertFrom-Json
$manifest.api_layer.PSObject.Properties.Remove('disable_environment')
# MEVR uses the standard stereo projection API and does not request Cheeky's quad-view extension.
$manifest.api_layer.PSObject.Properties.Remove('instance_extensions')
[IO.File]::WriteAllText((Join-Path $stage $manifestName), ($manifest | ConvertTo-Json -Depth 12))

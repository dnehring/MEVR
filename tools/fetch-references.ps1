# SPDX-License-Identifier: MIT
# Clones (or updates) third-party repos into reference/ for reading. reference/ is gitignored.
# Nothing in reference/ is built or run, and no code is copied from it unless its license allows
# (see research/06-repo-licenses.md).
#
# Deliberately NOT fetched:
#   praydog/UEVR (all rights reserved) and the TF2VR mod (closed), whose code we can't use.
#   ME3Tweaks/LegendaryExplorer (~690 MB); use the release build instead.

# git writes progress to stderr; Windows PowerShell 5.1 turns that into errors under 'Stop',
# so rely on $LASTEXITCODE instead.
$ErrorActionPreference = 'Continue'
$root = Join-Path $PSScriptRoot '..\reference'
New-Item -ItemType Directory -Force $root | Out-Null

$repos = @(
    @{ Name = 'Overlord';    Url = 'https://github.com/Aeka0/Overlord.git';       Submodules = $false }  # GPL-3.0: scoped weapon/interaction reuse; see docs/le2-port-reuse-map.md
    @{ Name = 'REFramework'; Url = 'https://github.com/praydog/REFramework.git';  Submodules = $false }  # MIT: OpenXR/D3D11 code source
    @{ Name = 'LExASIs';     Url = 'https://github.com/ME3Tweaks/LExASIs.git';    Submodules = $true  }  # no license: patterns; pulls LExSDKv2
    @{ Name = 'LEBinkProxy'; Url = 'https://github.com/ME3Tweaks/LEBinkProxy.git'; Submodules = $false }  # no license: the ASI loader
    @{ Name = 'vrframework'; Url = 'https://github.com/elliotttate/vrframework.git'; Submodules = $false }  # MIT: VR porting guides + core scaffold
    @{ Name = 'MassEffect1-VR'; Url = 'https://github.com/jrush64/MassEffect1-VR.git'; Submodules = $false }  # GPL-3.0 (Halcyon): design reference only
    @{ Name = 'MassEffect2-VR'; Url = 'https://github.com/jrush64/MassEffect2-VR.git'; Submodules = $false }  # GPL-3.0 (Halcyon): design reference only
    @{ Name = 'MassEffect3-VR'; Url = 'https://github.com/jrush64/MassEffect3-VR.git'; Submodules = $false }  # GPL-3.0 (Halcyon): design reference only
    @{ Name = 'trilogy-save-editor'; Url = 'https://github.com/KarlitosVII/trilogy-save-editor.git'; Submodules = $false }  # CeCILL-2.1: the LE1 save format (tools/le1-save.py)
    @{ Name = 'openvr';      Url = 'https://github.com/ValveSoftware/openvr.git'; Submodules = $false }  # BSD-3: the driver API and samples/drivers (research/125)
    @{ Name = 'ALVR';        Url = 'https://github.com/alvr-org/ALVR.git';        Submodules = $false }  # MIT: a driver-direct-mode SteamVR driver with a timer vsync (research/125)
)

foreach ($r in $repos) {
    $dest = Join-Path $root $r.Name
    if (Test-Path (Join-Path $dest '.git')) {
        Write-Output "== Updating $($r.Name)"
        git -C $dest pull --ff-only --depth 1
        if ($r.Submodules) { git -C $dest submodule update --init --recursive --depth 1 }
    } else {
        Write-Output "== Cloning $($r.Name)"
        $cloneArgs = @('-c', 'core.longpaths=true', 'clone', '--depth', '1')
        if ($r.Submodules) { $cloneArgs += @('--recurse-submodules', '--shallow-submodules') }
        git @cloneArgs $r.Url $dest
    }
    if ($LASTEXITCODE -ne 0) { throw "git failed for $($r.Name)" }
    $sha = git -C $dest rev-parse --short HEAD
    Write-Output "   $($r.Name) @ $sha"
}

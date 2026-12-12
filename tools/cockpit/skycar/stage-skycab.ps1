# SPDX-License-Identifier: GPL-3.0-only
# Stage only the three reviewed interior files. Never copy a donor or mission package.
param(
    [string]$Source,
    [Parameter(Mandatory)][string]$Destination
)
$ErrorActionPreference = 'Stop'
if (!$Source) { $Source = Join-Path $PSScriptRoot '..\..\..\dist\inputs\skycab' }
$expected = [ordered]@{
    'BIOG_MEVR_Skycab.pcc' = 'A0F60EED2AFE2D019B8CE6A114A98521F1AB2095CB7621CF6683507CF534366B'
    'SkycarCockpit.sky' = '92BD24E884911C6F8566E4F8253449576FF5CE2434E7CF3223A404448969CDC1'
    'SkycarPassenger.mevrclip.json' = 'C272E268A93DF53E17BB073D6195C10F34B2BB50752BBAA05D0CEBE714A8E214'
}
foreach ($leaf in $expected.Keys) {
    $path = Join-Path $Source $leaf
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Missing $path. Stage the reviewed Skycab inputs or pass -SkycabDirectory to package-release.ps1."
    }
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $expected[$leaf]) {
        throw "Unreviewed Skycab input $path"
    }
}
$dir = New-Item -ItemType Directory -Force -Path $Destination
foreach ($leaf in $expected.Keys) {
    $target = Join-Path $dir.FullName $leaf
    Copy-Item -LiteralPath (Join-Path $Source $leaf) -Destination $target -Force
    if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $expected[$leaf]) {
        throw "Skycab copy failed verification for $target"
    }
}

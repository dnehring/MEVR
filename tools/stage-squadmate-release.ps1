# SPDX-License-Identifier: MIT
# Validate and stage the extra squadmate assets without publishing them or rebuilding the mod.
param(
    [Parameter(Mandatory = $true)][string]$Archives,
    [Parameter(Mandatory = $true)][string[]]$Games,
    [ValidateSet('squadmates-v1','squadmates-v2','squadmates-v3')][string]$Tag = 'squadmates-v3'
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Get-SquadmateHash([IO.Stream]$Stream) {
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($algorithm.ComputeHash($Stream)).Replace('-', '').ToLowerInvariant() }
    finally { $algorithm.Dispose() }
}
function Get-SquadmateFileHash([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    try { Get-SquadmateHash $stream }
    finally { $stream.Dispose() }
}
$source = (Resolve-Path -LiteralPath $Archives).Path
$gamesToStage = @($Games | Select-Object -Unique)
if (-not $gamesToStage) { throw 'Provide at least one supported game' }
$stock = if ($Tag -eq 'squadmates-v3') {
    (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'portrait-study/squadmate-stock-baselines.json') -Raw | ConvertFrom-Json).games
}
if ($Tag -eq 'squadmates-v3' -and -not $stock) { throw 'Missing verified stock squadmate baselines' }
$review = foreach ($game in $gamesToStage) {
    if ($game -cnotin 'LE1','LE2','LE3') { throw "Unsupported squadmate game $game" }
    $name = "MEVR-Squadmates-$game.zip"
    $file = Get-Item -LiteralPath (Join-Path $source $name)
    if ($file.PSIsContainer -or $file.Length -le 0 -or $file.Length -gt 512MB) { throw "Invalid archive size for $name" }
    $archive = [IO.Compression.ZipFile]::OpenRead($file.FullName)
    try {
        $entries = @{}
        foreach ($entry in $archive.Entries) {
            $kind = ($entry.ExternalAttributes -shr 16) -band 0xF000
            if ($entry.FullName -cnotmatch '^(manifest\.json|shared\.bin|[0-9]{2,3}\.delta)$' -or
                $entries.ContainsKey($entry.FullName) -or ($kind -ne 0 -and $kind -ne 0x8000)) {
                throw "$name has an invalid or duplicate entry"
            }
            $entries[$entry.FullName] = $entry
        }
        if (-not $entries.ContainsKey('manifest.json') -or $entries['manifest.json'].Length -gt 1MB) {
            throw "$name has no valid manifest"
        }
        $reader = [IO.StreamReader]::new($entries['manifest.json'].Open())
        try { $profile = $reader.ReadToEnd() | ConvertFrom-Json }
        finally { $reader.Dispose() }
        $records = @($profile.packages)
        $shared = $entries.ContainsKey('shared.bin')
        if ($shared -ne ($Tag -ne 'squadmates-v1')) { throw "$name has the wrong archive format for $Tag" }
        $metadataEntries = if ($shared) { 2 } else { 1 }
        if ($profile.game -cne $game -or $profile.preview_only -ne $true -or $profile.staging_only -eq $true -or
            -not $profile.packages -or $records.Count -gt 128 -or $entries.Count -ne ($records.Count + $metadataEntries)) {
            throw "$name has an invalid gameplay manifest"
        }
        if ($shared) {
            if ($entries['shared.bin'].Length -gt 512MB -or $profile.shared_sha256 -notmatch '^[a-f0-9]{64}$') {
                throw "$name has invalid shared data metadata"
            }
            $stream = $entries['shared.bin'].Open()
            try { $hash = Get-SquadmateHash $stream }
            finally { $stream.Dispose() }
            if ($hash -ne $profile.shared_sha256) { throw "$name contains damaged shared data" }
        } elseif ($profile.shared_sha256) { throw "$name is missing its shared data" }
        $patches = @{}
        $targets = @{}
        foreach ($record in $records) {
            $patch = [string]$record.staged_package
            $target = [string]$record.package
            if ($target -notmatch '^(DLC/DLC_[a-z0-9_.-]+/)?CookedPCConsole/[a-z0-9_][a-z0-9_.-]*\.pcc$' -or
                $targets.ContainsKey($target) -or
                $patch -cnotmatch '^[0-9]{2,3}\.delta$' -or $patches.ContainsKey($patch) -or
                -not $entries.ContainsKey($patch) -or $entries[$patch].Length -le 0 -or $entries[$patch].Length -gt 512MB -or
                $record.result_size -lt 4 -or $record.result_size -gt 512MB -or
                $record.sha256 -notmatch '^[a-f0-9]{64}$' -or $record.staged_sha256 -notmatch '^[a-f0-9]{64}$' -or
                $record.delta_sha256 -notmatch '^[a-f0-9]{64}$') { throw "$name has an invalid package record" }
            if ($stock) {
                $pin = $stock.$game.PSObject.Properties[$target]
                if ($null -eq $pin -or $record.sha256 -ne $pin.Value) {
                    throw "$name does not use the verified retail baseline for $target"
                }
            }
            $stream = $entries[$patch].Open()
            try { $hash = Get-SquadmateHash $stream }
            finally { $stream.Dispose() }
            if ($hash -ne $record.delta_sha256) { throw "$name contains a damaged patch $patch" }
            $patches[$patch] = $true
            $targets[$target] = $true
        }
    } finally { $archive.Dispose() }
    [pscustomobject]@{ Name = $name; File = $file.FullName; SHA256 = Get-SquadmateFileHash $file.FullName }
}

$output = Join-Path (Split-Path $PSScriptRoot -Parent) "dist/$tag"
New-Item -ItemType Directory -Path $output -Force | Out-Null
foreach ($item in $review) {
    $target = Join-Path $output $item.Name
    if ($item.File -ne $target) { Copy-Item -LiteralPath $item.File -Destination $target -Force }
    if ((Get-SquadmateFileHash $target) -ne $item.SHA256) { throw "Could not verify the staged archive $target" }
}
$checksums = @($review | ForEach-Object { "$($_.SHA256)  $($_.Name)" })
[IO.File]::WriteAllText((Join-Path $output 'SHA256SUMS.txt'), ($checksums -join "`n") + "`n")
$assets = @($review | ForEach-Object { "- $($_.Name)" })
$notes = @(
    '# Enhanced squadmates'
    ''
    "GitHub prerelease tag $tag"
    'Mark this release as a prerelease, as with voice-model-1.'
    'Attach these ZIPs to that separate release so Setup can read their GitHub size and SHA-256 metadata.'
    ''
) + $assets
[IO.File]::WriteAllText((Join-Path $output 'RELEASE-NOTES.md'), ($notes -join "`n") + "`n")
Write-Output "Squadmate prerelease assets: $output"

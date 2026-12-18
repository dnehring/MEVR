# SPDX-License-Identifier: MIT
# Publishes a packaged release (tools/package-release.ps1 -Zip) on GitHub in the order MEVR Setup relies on: first every
# add-on the main ZIP's payload\downloads.json pins (install/Downloads), as pre-releases the updater never takes for the code,
# then v<version> as the latest release. The same script runs in CI (.github/workflows/release.yml, its publish job) and by
# hand for a local package (docs/release-checklist.md). Windows PowerShell 5.1 or PowerShell 7.
#
#   tools\publish-release.ps1 -Version 0.5.3 [-Dir dist] [-Target <full commit sha>] [-VerifyTag] [-DryRun] [-AllowMissingGames]
#
# What it checks before it changes anything:
#   - the main ZIP, its checksums file and the release notes; downloads.json in the ZIP: this version, its productVersion;
#     the ZIP carries LE1MEVR.asi, LE2MEVR.asi and LE3MEVR.asi (-AllowMissingGames to publish one without);
#   - every pinned add-on (the DLSS plugin's dlss-<N> since 0.5.5, Enhanced squadmates, the voice model): an asset already
#     published with that name must have the pin's size and SHA-256 (GitHub's digest). A different one is never replaced:
#     the script stops (a changed pack is a new tag, e.g. squadmates-v3, dlss-2). A pinned asset not yet published is
#     uploaded from <Dir>\<tag>\ (e.g. dist\dlss-1\, dist\squadmates-v2\), else the script stops;
#   - v<version> already published (by hand, or a CI run before): nothing is changed, the script says so and succeeds.
# Then it creates the missing add-on releases (--prerelease --latest=false) or uploads their missing assets, reads each one
# back against the pins, creates v<version> (--latest) with the ZIP, its checksums and the notes, and reads that back.
# It never deletes a release, a tag or an asset: every release that pinned an add-on keeps working.
#
# -Target: the commit new tags point at (an add-on not yet published, and v<version> unless -VerifyTag). Default: the commit of the local
# tag v<version>. -VerifyTag: v<version> is already on GitHub (CI: the pushed tag started the run). -DryRun: every check,
# then says what it would publish.
param(
    [Parameter(Mandatory = $true)][string]$Version,
    [string]$Dir,
    [string]$Repository = 'dnehring/MEVR',
    [string]$Target,
    [switch]$VerifyTag,
    [switch]$DryRun,
    # Publish a ZIP that lacks one of the three games' mods (refused without it).
    [switch]$AllowMissingGames
)
$ErrorActionPreference = 'Stop'
if ($Version -cnotmatch '^\d+\.\d+\.\d+$') { throw "-Version must be <major>.<minor>.<patch> (got $Version)" }
if (-not $Dir) { $Dir = Join-Path (Split-Path -Parent $PSScriptRoot) 'dist' }
$Dir = (Resolve-Path -LiteralPath $Dir).Path
$tag = "v$Version"
$stem = "MEVR-$Version"

function Hash([string]$Path) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }
function Need([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "missing $Path" }
    return $Path
}

# gh, with its stderr kept apart (Windows PowerShell 5.1 turns native stderr into errors): the exit code, stdout, stderr.
function Invoke-Gh([string[]]$Arguments) {
    $err = [IO.Path]::GetTempFileName()
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $out = & gh @Arguments 2> $err
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $previous }
    $stderr = (Get-Content -Raw -LiteralPath $err -ErrorAction SilentlyContinue)
    Remove-Item -LiteralPath $err -ErrorAction SilentlyContinue
    return [pscustomobject]@{ Code = $code; Out = (@($out) -join "`n"); Err = "$stderr".Trim() }
}
function Invoke-GhOrThrow([string[]]$Arguments) {
    $r = Invoke-Gh $Arguments
    if ($r.Code -ne 0) { throw "gh $($Arguments[0..1] -join ' ') failed (exit $($r.Code)): $($r.Err)" }
    return $r
}
# The published release with this tag, or $null when there is none.
function Get-Release([string]$ReleaseTag) {
    $r = Invoke-Gh @('api', "repos/$Repository/releases/tags/$ReleaseTag")
    if ($r.Code -eq 0) { return $r.Out | ConvertFrom-Json }
    if ($r.Err -match 'HTTP 404') { return $null }
    throw "couldn't read the release ${ReleaseTag}: $($r.Err)"
}
function Get-Digest($Asset) {
    if ("$($Asset.digest)" -match '^sha256:([0-9a-f]{64})$') { return $Matches[1] }
    return $null
}

# ---- The local package -------------------------------------------------------------------------------------------------
$main = Need (Join-Path $Dir "$stem.zip")
$sums = Need (Join-Path $Dir "$stem-SHA256SUMS.txt")
$notes = Need (Join-Path $Dir "$stem-release-notes.md")
if ((Get-Item -LiteralPath $notes).Length -eq 0) { throw 'the release notes are empty' }
if (Compare-Object -CaseSensitive @("$(Hash $main)  $stem.zip") @(Get-Content -LiteralPath $sums)) {
    throw "$stem-SHA256SUMS.txt doesn't match $stem.zip"
}

try { Add-Type -AssemblyName System.IO.Compression.FileSystem -ErrorAction Stop } catch { }  # loaded already in PowerShell 7
$zip = [IO.Compression.ZipFile]::OpenRead($main)
try {
    $entries = @($zip.Entries | Where-Object { $_.FullName.Replace('\', '/') -ceq 'payload/downloads.json' })
    if ($entries.Count -ne 1) { throw "expected one payload/downloads.json in $stem.zip (found $($entries.Count))" }
    $reader = New-Object IO.StreamReader($entries[0].Open())
    try { $downloads = $reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
    # Every players' release carries the three games (the owner, 2026-12-17: 0.5.5 went out with Mass Effect 1 alone).
    $names = @($zip.Entries | ForEach-Object { $_.FullName.Replace('\', '/') })
    $missing = @('LE1', 'LE2', 'LE3' | Where-Object { $names -cnotcontains "payload/${_}MEVR.asi" })
    if ($missing.Count -and -not $AllowMissingGames) {
        throw "$stem.zip has no mod for $($missing -join ', ') (payload/<game>MEVR.asi): package with tools/package-release.ps1 -Games LE1,LE2,LE3 (its default), or pass -AllowMissingGames to publish it anyway"
    }
} finally { $zip.Dispose() }
if ($downloads.schema -ne 1 -or $downloads.version -cne $Version -or "$($downloads.productVersion)" -cnotmatch "^$([regex]::Escape($Version))\+[0-9a-f]+$") {
    throw "downloads.json in $stem.zip is for another release (version $($downloads.version), productVersion $($downloads.productVersion))"
}

# Every pinned add-on, as one release each: its tag, its pinned assets, where a missing one would be uploaded from.
function Pin([string]$Name, $Entry) {
    if ($Entry.name -and $Entry.name -cne $Name) { throw "downloads.json pins $($Entry.name) where $Name was expected" }
    if (-not ($Entry.size -is [int] -or $Entry.size -is [long]) -or "$($Entry.sha256)" -cnotmatch '^[0-9a-f]{64}$') {
        throw "downloads.json's pin for $Name has no valid size and SHA-256"
    }
    return [pscustomobject]@{ Name = $Name; Size = [long]$Entry.size; Sha256 = "$($Entry.sha256)" }
}
$addOns = New-Object System.Collections.Generic.List[object]
if ($downloads.dlss) {
    # The DLSS plugin's own release dlss-<N> (since 0.5.5; .github/workflows/dlss.yml publishes it from tools/package-dlss.ps1).
    if ("$($downloads.dlss.tag)" -cnotmatch '^dlss-\d{1,4}$') { throw "the DLSS pin is for $($downloads.dlss.tag), not a dlss-<N> release" }
    $addOns.Add([pscustomobject]@{ Tag = $downloads.dlss.tag; Pins = @(Pin 'MEVR-DLSS.zip' $downloads.dlss)
        From = (Join-Path $Dir $downloads.dlss.tag); Extra = @()
        Title = "MEVR DLSS ($($downloads.dlss.tag))"
        Notes = "The optional NVIDIA DLSS Super Resolution component for MEVR. MEVR Setup downloads it from here when DLSS is selected; you don't need to download anything from this page." })
} else { Write-Warning 'downloads.json pins no DLSS: Setup offers none' }
if ($downloads.squadmates) {
    $pins = foreach ($p in $downloads.squadmates.games.PSObject.Properties) { Pin "MEVR-Squadmates-$($p.Name).zip" $p.Value }
    $addOns.Add([pscustomobject]@{ Tag = $downloads.squadmates.tag; Pins = @($pins); From = (Join-Path $Dir $downloads.squadmates.tag); Extra = @()
        Title = "MEVR Enhanced squadmates ($($downloads.squadmates.tag))"
        Notes = "The optional Enhanced squadmates content for MEVR. MEVR Setup downloads it from here when you choose it; you don't need to download anything from this page." })
} else { Write-Warning 'downloads.json pins no Enhanced squadmates pack: Setup looks it up as before 0.5.3' }
if ($downloads.voiceModel) {
    $addOns.Add([pscustomobject]@{ Tag = $downloads.voiceModel.tag; Pins = @(Pin $downloads.voiceModel.name $downloads.voiceModel)
        From = (Join-Path $Dir $downloads.voiceModel.tag); Extra = @()
        Title = "MEVR voice model ($($downloads.voiceModel.tag))"
        Notes = "The speech model for MEVR's voice orders. MEVR Setup downloads it from here when you turn voice orders on; you don't need to download anything from this page." })
} else { Write-Warning 'downloads.json pins no voice model: Setup looks it up as before 0.5.3' }
foreach ($a in $addOns) {
    if ("$($a.Tag)" -cnotmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,99}$' -or $a.Tag -match '^v\d') { throw "the add-on tag '$($a.Tag)' isn't an add-on's (never v<version>)" }
}
Write-Output "package ${stem}: checked (main ZIP, checksums, notes; pins for $(($addOns | ForEach-Object { $_.Tag }) -join ', '))"

# ---- What GitHub has ---------------------------------------------------------------------------------------------------
$existing = Get-Release $tag
if ($existing) {
    $names = @($existing.assets | ForEach-Object { $_.name })
    $same = $existing.assets | Where-Object { $_.name -ceq "$stem.zip" } | ForEach-Object { (Get-Digest $_) -ceq (Hash $main) }
    Write-Output "$tag is already published ($($existing.html_url); assets: $($names -join ', ')): nothing changed."
    if (-not $same) { Write-Output "  (its $stem.zip is from another build than ${main}: a local package published by hand)" }
    exit 0
}

$plan = New-Object System.Collections.Generic.List[object]
foreach ($a in $addOns) {
    $release = Get-Release $a.Tag
    $upload = New-Object System.Collections.Generic.List[string]
    foreach ($pin in $a.Pins) {
        $asset = if ($release) { $release.assets | Where-Object { $_.name -ceq $pin.Name } | Select-Object -First 1 }
        if ($asset) {
            $digest = Get-Digest $asset
            if (-not $digest) { throw "$($a.Tag)/$($pin.Name) is published without a SHA-256 digest: can't check it against the pin" }
            if ([long]$asset.size -ne $pin.Size -or $digest -cne $pin.Sha256) {
                throw "$($a.Tag)/$($pin.Name) is published with another size or SHA-256 than downloads.json pins. Published add-ons are never replaced: package against the published one, or give the new pack a new tag."
            }
            continue
        }
        $local = Join-Path $a.From $pin.Name
        if (-not (Test-Path -LiteralPath $local -PathType Leaf)) { throw "$($a.Tag)/$($pin.Name) is neither published nor in $($a.From)" }
        if ((Get-Item -LiteralPath $local).Length -ne $pin.Size -or (Hash $local) -cne $pin.Sha256) { throw "$local doesn't match its pin in downloads.json" }
        $upload.Add($local)
    }
    if ($release -and -not $release.prerelease) { throw "$($a.Tag) is published as a full release: add-ons must be pre-releases (the updater would take it for the code)" }
    if (-not $release) { foreach ($x in $a.Extra) { $upload.Add($x) } }
    $plan.Add([pscustomobject]@{ AddOn = $a; Exists = [bool]$release; Upload = $upload })
}

# The commit a new tag points at: needed for a new add-on release, and for v<version> unless its tag is pushed already.
if (-not $Target -and (-not $VerifyTag -or @($plan | Where-Object { -not $_.Exists }).Count)) {
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { $Target = "$(git rev-parse --verify --quiet "refs/tags/$tag^{commit}" 2>&1 | Where-Object { $_ -is [string] })".Trim() }
    finally { $ErrorActionPreference = $previous }
    if (-not $Target) { throw "no -Target and no local tag ${tag}: give the release commit's full SHA" }
}
if ($Target -and $Target -cnotmatch '^[0-9a-f]{40}$') { throw "-Target must be a full 40-character commit SHA (got $Target)" }

foreach ($step in $plan) {
    $a = $step.AddOn
    if (-not $step.Exists) { Write-Output "create pre-release $($a.Tag) at $Target with $(($step.Upload | ForEach-Object { Split-Path -Leaf $_ }) -join ', ')" }
    elseif ($step.Upload.Count) { Write-Output "upload to $($a.Tag): $(($step.Upload | ForEach-Object { Split-Path -Leaf $_ }) -join ', ')" }
    else { Write-Output "$($a.Tag): every pinned asset published and matching" }
}
Write-Output "then create $tag (latest) $(if ($VerifyTag) { 'on its pushed tag' } else { "at $Target" }) with $stem.zip, $stem-SHA256SUMS.txt and the notes"
if ($DryRun) { Write-Output 'dry run: nothing published'; exit 0 }

# ---- Publish: the add-ons first, so the code never names a download that isn't there ------------------------------------
foreach ($step in $plan) {
    $a = $step.AddOn
    if (-not $step.Exists) {
        # gh uploads to a draft and publishes it only once every asset is up.
        Invoke-GhOrThrow (@('release', 'create', $a.Tag) + @($step.Upload) + @('--repo', $Repository, '--target', $Target,
            '--prerelease', '--latest=false', '--title', $a.Title, '--notes', $a.Notes)) | Out-Null
    } elseif ($step.Upload.Count) {
        Invoke-GhOrThrow (@('release', 'upload', $a.Tag) + @($step.Upload) + @('--repo', $Repository)) | Out-Null  # no --clobber
    }
    $release = Get-Release $a.Tag
    foreach ($pin in $a.Pins) {
        $asset = $release.assets | Where-Object { $_.name -ceq $pin.Name } | Select-Object -First 1
        if (-not $asset -or [long]$asset.size -ne $pin.Size -or (Get-Digest $asset) -cne $pin.Sha256) { throw "$($a.Tag)/$($pin.Name) doesn't read back as pinned" }
    }
    Write-Output "$($a.Tag): every pin read back from GitHub"
}

$create = @('release', 'create', $tag, $main, $sums, '--repo', $Repository, '--title', "MEVR $Version", '--notes-file', $notes, '--latest')
$create += if ($VerifyTag) { '--verify-tag' } else { @('--target', $Target) }
Invoke-GhOrThrow $create | Out-Null
$release = Get-Release $tag
foreach ($file in $main, $sums) {
    $asset = $release.assets | Where-Object { $_.name -ceq (Split-Path -Leaf $file) } | Select-Object -First 1
    if (-not $asset -or (Get-Digest $asset) -cne (Hash $file)) { throw "$tag/$(Split-Path -Leaf $file) doesn't read back as uploaded" }
}
$latest = (Invoke-GhOrThrow @('api', "repos/$Repository/releases/latest")).Out | ConvertFrom-Json
if ($latest.tag_name -cne $tag) { throw "$tag is published, but the latest release is $($latest.tag_name)" }
Write-Output "$tag published and latest: $($release.html_url)"

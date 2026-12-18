# SPDX-License-Identifier: MIT
# tools/publish-release.ps1 against a made-up GitHub (ctest mevr-publish-release): a function named gh stands in for the CLI,
# so nothing touches the network. Checked: the add-ons go up before the code, as pre-releases, the code as latest; a pinned
# asset already published is never replaced and a different one stops everything; content packs come from dist\<tag>; a
# published v<version> leaves everything alone; a package whose checksums or pins are wrong publishes nothing.
$ErrorActionPreference = 'Stop'
# CTest started from PowerShell 7 (CI's pwsh steps) hands Windows PowerShell 5 its PSModulePath: Get-FileHash, a script
# function of the Utility module, then doesn't autoload. Import this process's own module; never change the module paths.
Import-Module "$PSHOME\Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1" -ErrorAction Stop
$repo = Split-Path -Parent $PSScriptRoot
$script = Join-Path $repo 'tools\publish-release.ps1'
$root = Join-Path $env:TEMP ("mevr-tests-$PID\publish-release")
if (Test-Path -LiteralPath $root) { Remove-Item -Recurse -Force -LiteralPath $root }
New-Item -ItemType Directory -Force $root | Out-Null
try { Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem -ErrorAction Stop } catch { }
$fail = 0
function Check([bool]$ok, [string]$what) { if ($ok) { "ok   $what" } else { "FAIL $what"; $script:fail++ } }
function Hash([string]$p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant() }
function Put([string]$p, [string]$text) { New-Item -ItemType Directory -Force (Split-Path $p) | Out-Null; [IO.File]::WriteAllText($p, $text) }
$sha = 'ab' * 20

# ---- The made-up GitHub (its state global: $script: inside gh would be publish-release.ps1's while it runs) -------------
$global:ghReleases = @{}
$global:ghCalls = New-Object System.Collections.Generic.List[string]
$global:ghLatest = 'v0.0.1'
function Asset([string]$file) { [ordered]@{ name = (Split-Path -Leaf $file); size = (Get-Item -LiteralPath $file).Length; digest = "sha256:$(Hash $file)" } }
function gh {
    $a = @($args | ForEach-Object { "$_" })
    $global:LASTEXITCODE = 0
    if ($a[0] -eq 'api') {
        if ($a[1] -match '/releases/latest$') { return (@{ tag_name = $global:ghLatest } | ConvertTo-Json) }
        $t = ($a[1] -split '/')[-1]
        if (-not $global:ghReleases.ContainsKey($t)) { $global:LASTEXITCODE = 1; Write-Error 'gh: Not Found (HTTP 404)'; return }
        $r = $global:ghReleases[$t]
        return ([ordered]@{ tag_name = $t; prerelease = $r.prerelease; html_url = "https://example.invalid/$t"; assets = @($r.assets) } | ConvertTo-Json -Depth 5)
    }
    $global:ghCalls.Add(($a -join ' '))
    $files = @($a[3..($a.Count - 1)] | Where-Object { $_ -notlike '--*' -and (Test-Path -LiteralPath $_ -PathType Leaf) })
    if ($a[0] -eq 'release' -and $a[1] -eq 'create') {
        if ($global:ghReleases.ContainsKey($a[2])) { $global:LASTEXITCODE = 1; Write-Error 'a release with the same tag name already exists'; return }
        $global:ghReleases[$a[2]] = @{ prerelease = ($a -contains '--prerelease'); assets = @($files | ForEach-Object { Asset $_ }) }
        if ($a -contains '--latest') { $global:ghLatest = $a[2] }
        return
    }
    if ($a[0] -eq 'release' -and $a[1] -eq 'upload') {
        $r = $global:ghReleases[$a[2]]
        foreach ($f in $files) {
            if (@($r.assets | Where-Object { $_.name -eq (Split-Path -Leaf $f) }).Count) { $global:LASTEXITCODE = 1; Write-Error 'asset exists'; return }
            $r.assets += Asset $f
        }
        return
    }
    $global:LASTEXITCODE = 2; Write-Error "unexpected gh call: $($a -join ' ')"
}
function Reset-GitHub {
    $global:ghReleases = @{}; $global:ghCalls.Clear(); $global:ghLatest = 'v0.0.1'
    # Published before: the content packs (squadmates-v2 for LE1, the voice model).
    $global:ghReleases['squadmates-v2'] = @{ prerelease = $true; assets = @((Asset $squadLE1)) }
    $global:ghReleases['voice-model-1'] = @{ prerelease = $true; assets = @((Asset $model)) }
}
function Publish([string]$dir, [switch]$Dry) {
    $extra = @{}; if ($Dry) { $extra.DryRun = $true }
    try { $out = & $script -Version 9.8.7 -Dir $dir -Target $sha @extra; return [pscustomobject]@{ Ok = $true; Out = (@($out) -join "`n") } }
    catch { return [pscustomobject]@{ Ok = $false; Out = "$($_.Exception.Message) [line $($_.InvocationInfo.ScriptLineNumber): $($_.InvocationInfo.Line.Trim())]" } }
}

# ---- A made-up package 9.8.7 -------------------------------------------------------------------------------------------
$stage = Join-Path $root 'content'
$squadLE1 = Join-Path $stage 'MEVR-Squadmates-LE1.zip'; Put $squadLE1 'squadmates LE1'
$squadLE2 = Join-Path $stage 'MEVR-Squadmates-LE2.zip'; Put $squadLE2 'squadmates LE2'
$model = Join-Path $stage 'model.gguf'; Put $model 'model'
$dlssZip = Join-Path $stage 'MEVR-DLSS.zip'; Put $dlssZip 'dlss plugin'
function Pin([string]$file) { [ordered]@{ name = (Split-Path -Leaf $file); size = (Get-Item -LiteralPath $file).Length; sha256 = (Hash $file) } }
function New-Package([string]$dir, [scriptblock]$Edit, [string[]]$Games = @('LE1', 'LE2', 'LE3')) {
    New-Item -ItemType Directory -Force $dir | Out-Null
    # The DLSS plugin's own release (since 0.5.5), staged in dist\dlss-3 as tools/package-dlss.ps1 leaves it.
    New-Item -ItemType Directory -Force (Join-Path $dir 'dlss-3') | Out-Null
    Copy-Item $dlssZip (Join-Path $dir 'dlss-3')
    $dlss = Pin $dlssZip
    $dlss.Insert(0, 'tag', 'dlss-3')
    $downloads = [ordered]@{ schema = 1; version = '9.8.7'; productVersion = '9.8.7+0123abc'; dlss = $dlss
        squadmates = [ordered]@{ tag = 'squadmates-v2'; games = [ordered]@{ LE1 = (Pin $squadLE1) } }
        voiceModel = [ordered]@{ tag = 'voice-model-1'; name = 'model.gguf'; size = (Get-Item $model).Length; sha256 = (Hash $model) } }
    if ($Edit) { & $Edit $downloads $dir }
    $zipPath = Join-Path $dir 'MEVR-9.8.7.zip'
    $zip = [IO.Compression.ZipFile]::Open($zipPath, 'Create')
    try {
        $w = New-Object IO.StreamWriter($zip.CreateEntry('payload/downloads.json').Open())
        try { $w.Write(($downloads | ConvertTo-Json -Depth 6)) } finally { $w.Dispose() }
        foreach ($game in $Games) {
            $w = New-Object IO.StreamWriter($zip.CreateEntry("payload/${game}MEVR.asi").Open())
            try { $w.Write("$game mod") } finally { $w.Dispose() }
        }
    } finally { $zip.Dispose() }
    [IO.File]::WriteAllLines((Join-Path $dir 'MEVR-9.8.7-SHA256SUMS.txt'), @("$(Hash $zipPath)  MEVR-9.8.7.zip"))
    Put (Join-Path $dir 'MEVR-9.8.7-release-notes.md') '# MEVR 9.8.7'
}

# 1. A new release: an unpublished DLSS release first as a pre-release, then the code as latest; the packs already up.
$good = Join-Path $root 'good'; New-Package $good
Reset-GitHub
$dry = Publish $good -Dry
Check ($dry.Ok -and $dry.Out -match 'create pre-release dlss-3' -and $global:ghCalls.Count -eq 0) "a dry run plans and publishes nothing ($($dry.Out))"
$r = Publish $good
Check $r.Ok "publishes ($($r.Out))"
Check ($global:ghCalls.Count -eq 2 -and $global:ghCalls[0] -like 'release create dlss-3 *' -and $global:ghCalls[1] -like 'release create v9.8.7 *') "the DLSS release before the code ($($global:ghCalls -join ' | '))"
Check ($global:ghCalls[0] -match '--prerelease' -and $global:ghCalls[0] -match '--latest=false' -and $global:ghCalls[0] -match "--target $sha") 'DLSS: a pre-release, never latest, at the release commit'
Check ((@($global:ghReleases['dlss-3'].assets | ForEach-Object { $_.name }) -join ',') -eq 'MEVR-DLSS.zip') 'DLSS: its one ZIP'
Check ($global:ghLatest -eq 'v9.8.7' -and -not $global:ghReleases['v9.8.7'].prerelease) 'the code is the latest release'
Check ($global:ghReleases['squadmates-v2'].assets.Count -eq 1 -and $global:ghReleases['voice-model-1'].assets.Count -eq 1) 'the published packs untouched'

# 2. Again: v9.8.7 is published, nothing changes.
$global:ghCalls.Clear()
$r = Publish $good
Check ($r.Ok -and $r.Out -match 'already published' -and $global:ghCalls.Count -eq 0) "a second run changes nothing ($($r.Out))"

# 3. A published pack differs from the pin: stop before anything is published, nothing replaced.
Reset-GitHub
$global:ghReleases['squadmates-v2'].assets[0].digest = "sha256:$('0' * 64)"
$r = Publish $good
Check (-not $r.Ok -and $r.Out -match 'never replaced' -and $global:ghCalls.Count -eq 0) "a different published pack stops it ($($r.Out))"

# 4. A pack pinned for a new game and a new pack tag: uploaded from dist\<tag>, the new tag as a pre-release.
$more = Join-Path $root 'more'
New-Package $more { param($d, $dir)
    $d.squadmates.games.LE2 = Pin $squadLE2
    New-Item -ItemType Directory -Force (Join-Path $dir 'squadmates-v2') | Out-Null
    Copy-Item $squadLE2 (Join-Path $dir 'squadmates-v2')
    $d.voiceModel.tag = 'voice-model-2'
    New-Item -ItemType Directory -Force (Join-Path $dir 'voice-model-2') | Out-Null
    Copy-Item $model (Join-Path $dir 'voice-model-2') }
Reset-GitHub
$r = Publish $more
Check $r.Ok "publishes with new packs ($($r.Out))"
Check (@($global:ghCalls | Where-Object { $_ -like 'release upload squadmates-v2 *MEVR-Squadmates-LE2.zip*' -and $_ -notmatch 'clobber' }).Count -eq 1) 'the new game''s pack uploaded to the existing tag, no --clobber'
Check ($global:ghReleases['voice-model-2'].prerelease -and $global:ghCalls[-1] -like 'release create v9.8.7 *') 'the new pack tag a pre-release, the code last'

# 5. A pinned pack neither published nor staged: stop.
$missing = Join-Path $root 'missing'
New-Package $missing { param($d, $dir) $d.squadmates.games.LE2 = Pin $squadLE2 }
Reset-GitHub
$r = Publish $missing
Check (-not $r.Ok -and $r.Out -match 'neither published nor in' -and $global:ghCalls.Count -eq 0) "an unpublished, unstaged pack stops it ($($r.Out))"

# 6. A staged DLSS ZIP that isn't the pinned one, or a pin in 0.5.4's per-version form: nothing published.
$bad = Join-Path $root 'bad'; New-Package $bad
Put (Join-Path $bad 'dlss-3\MEVR-DLSS.zip') 'another build'
Reset-GitHub
$r = Publish $bad
Check (-not $r.Ok -and $r.Out -match "doesn't match its pin" -and $global:ghCalls.Count -eq 0) "a DLSS ZIP other than the pinned one stops it ($($r.Out))"
$other = Join-Path $root 'other'; New-Package $other { param($d, $dir) $d.dlss.tag = 'dlss-v9.8.7' }
$r = Publish $other
Check (-not $r.Ok -and $r.Out -match 'dlss-v9\.8\.7' -and $global:ghCalls.Count -eq 0) "0.5.4's per-version DLSS pin stops it ($($r.Out))"
# A DLSS release published before (the usual case: the code pins the newest dlss-<N>): left as it is.
Reset-GitHub
$global:ghReleases['dlss-3'] = @{ prerelease = $true; assets = @((Asset $dlssZip)) }
$r = Publish $good
Check ($r.Ok -and $global:ghCalls.Count -eq 1 -and $global:ghCalls[0] -like 'release create v9.8.7 *') "a published DLSS release is only read ($($global:ghCalls -join ' | '))"

# 7. An add-on published as a full release would be taken for the code by the updater: stop.
Reset-GitHub
$global:ghReleases['voice-model-1'].prerelease = $false
$r = Publish $good
Check (-not $r.Ok -and $r.Out -match 'must be pre-releases' -and $global:ghCalls.Count -eq 0) "a full-release add-on stops it ($($r.Out))"

# 8. A ZIP without the sequels' mods (0.5.5 went out like that): stop, unless asked for by name.
$le1 = Join-Path $root 'le1'; New-Package $le1 -Games @('LE1')
Reset-GitHub
$r = Publish $le1
Check (-not $r.Ok -and $r.Out -match 'no mod for LE2, LE3' -and $global:ghCalls.Count -eq 0) "a ZIP with Mass Effect 1 alone stops it ($($r.Out))"
try { $out = & $script -Version 9.8.7 -Dir $le1 -Target $sha -AllowMissingGames; $ok = $true } catch { $ok = $false; $out = $_.Exception.Message }
Check ($ok -and $global:ghReleases.Contains('v9.8.7')) "-AllowMissingGames publishes it ($(@($out) -join ' '))"

# 9. Nothing in the script deletes or replaces.
$text = [IO.File]::ReadAllText($script)
Check ($text -cnotmatch "'delete'|'delete-asset'|'--clobber'|-Method\s+Delete|'DELETE'") 'the script has no delete and no --clobber'

Remove-Item -Recurse -Force -LiteralPath (Split-Path -Parent $root)
if ($fail) { "FAILED: $fail"; exit 1 }
'all passed'
exit 0

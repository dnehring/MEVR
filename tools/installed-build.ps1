# SPDX-License-Identifier: MIT
# The installed build in a game's ASI folder kept and put back around a test run that deploys its own (tools/fake-headset-session.ps1;
# 2026-11-28: lanes BETA8 and BETA10 each left their branch build in the owner's ME1 install, the session put back only the inis).
# Dot-source it, then:
#   Save-InstalledBuild -AsiDir <ASI folder> -Kept <folder>      before the deploy: the files tools/deploy-asi.ps1 writes
#   Restore-InstalledBuild -AsiDir <ASI folder> -Kept <folder> -Aside <folder>
#                                                                after the game quit: changed files back, files the deploy added
#                                                                moved aside (never deleted). Returns a line for the log.
# What deploy-asi.ps1 writes: the ASI folder's own files (the host, the mod, their PDBs, the .modpath, MEVR-Setup.exe) and
# those in fonts\, menu\, audio\ and voice\ itself. Not kept: the inis (the session keeps and restores them itself), the voice
# models (voice\models, voice\llm: gigabytes, copied by the deploy only when a size changed) and what the installer keeps
# (MEVR-backup\, cockpit\). About 450 MB for ME1's players' build, most of it the two PDBs.

function Test-InstalledBuildFile([string]$Rel) {
    if ($Rel -match '\.ini($|\.)') { return $false }
    if ($Rel -notmatch '\\') { return $true }
    return $Rel -match '^(fonts|menu|audio)\\' -or $Rel -match '^voice\\[^\\]+$'
}

#  The folder as .NET spells its files' FullName: an 8.3 name (CI's TEMP, C:\Users\RUNNER~1\...) comes back long, so a
#  Substring by the given folder's length would cut every relative path wrong (2026-12-06: CI kept 0 files).
function Get-InstalledBuildRoot([string]$AsiDir) {
    if (Test-Path -LiteralPath $AsiDir) { return (Get-Item -LiteralPath $AsiDir).FullName.TrimEnd('\') }
    return $AsiDir.TrimEnd('\')
}

function Save-InstalledBuild([string]$AsiDir, [string]$Kept) {
    New-Item -ItemType Directory -Force $Kept | Out-Null
    $list = New-Object System.Collections.Generic.List[string]
    $AsiDir = Get-InstalledBuildRoot $AsiDir
    if (Test-Path -LiteralPath $AsiDir) {
        foreach ($f in Get-ChildItem -LiteralPath $AsiDir -Recurse -File) {
            $rel = $f.FullName.Substring($AsiDir.TrimEnd('\').Length + 1)
            if (-not (Test-InstalledBuildFile $rel)) { continue }
            $to = Join-Path $Kept $rel
            New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
            Copy-Item -LiteralPath $f.FullName -Destination $to -Force
            $list.Add($rel)
        }
    }
    # The list says what was there; a file missing from it was added by the deploy.
    [IO.File]::WriteAllLines((Join-Path $Kept 'installed-build.txt'), $list, (New-Object Text.UTF8Encoding($false)))
    return $list.Count
}

function Restore-InstalledBuild([string]$AsiDir, [string]$Kept, [string]$Aside) {
    $listFile = Join-Path $Kept 'installed-build.txt'
    if (-not (Test-Path -LiteralPath $listFile)) { return 'installed build: nothing kept (no deploy)' }
    $was = @{}
    foreach ($rel in [IO.File]::ReadAllLines($listFile)) { if ($rel) { $was[$rel] = $true } }
    $back = 0; $same = 0; $moved = 0; $busy = New-Object System.Collections.Generic.List[string]
    $AsiDir = Get-InstalledBuildRoot $AsiDir
    foreach ($rel in $was.Keys) {
        $from = Join-Path $Kept $rel
        $live = Join-Path $AsiDir $rel
        if ((Test-Path -LiteralPath $live) -and (Get-FileHash -LiteralPath $live).Hash -eq (Get-FileHash -LiteralPath $from).Hash) { $same++; continue }
        New-Item -ItemType Directory -Force (Split-Path $live) | Out-Null
        $done = $false
        # A file just written can be busy for a moment (docs/knowledge/gotchas/fresh-file-busy-for-a-moment).
        for ($try = 0; $try -lt 10 -and -not $done; $try++) {
            try { Copy-Item -LiteralPath $from -Destination $live -Force -ErrorAction Stop; $done = $true }
            catch { Start-Sleep -Milliseconds 500 }
        }
        if ($done) { $back++ } else { $busy.Add($rel) }
    }
    if (Test-Path -LiteralPath $AsiDir) {
        foreach ($f in @(Get-ChildItem -LiteralPath $AsiDir -Recurse -File)) {
            $rel = $f.FullName.Substring($AsiDir.TrimEnd('\').Length + 1)
            if (-not (Test-InstalledBuildFile $rel) -or $was.ContainsKey($rel)) { continue }
            $to = Join-Path $Aside $rel
            New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
            $done = $false
            for ($try = 0; $try -lt 10 -and -not $done; $try++) {
                try { Move-Item -LiteralPath $f.FullName -Destination $to -Force -ErrorAction Stop; $done = $true }
                catch { Start-Sleep -Milliseconds 500 }
            }
            if ($done) { $moved++ } else { $busy.Add($rel) }
        }
    }
    $line = "installed build: $back files put back, $same unchanged, $moved added by the deploy moved aside to $Aside"
    if ($busy.Count -gt 0) { $line += "; STILL BUSY, not put back: $($busy -join ', ')" }
    return $line
}

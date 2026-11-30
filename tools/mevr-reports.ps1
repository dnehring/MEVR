# SPDX-License-Identifier: MIT
# The owner's bug reports from the game's menu in development mode ([Report] mode = local, research/101 "Local mode"): each
# is a folder in %LOCALAPPDATA%\MEVR\reports\inbox (REPORT.md first, logs/, settings/, snapshot/, recording/recent.mevrrec,
# scene/scene-trail.json when a first-person conversation was held on ME2 or ME3 in the 30 s before the menu: each person's place,
# yaw, pelvis and head at 10 Hz and every pose jump and facing decision, lane POSE1; report.json). One call, always exit 0. For
# every agent: look here when the owner says "I reported it" or "see my report".
#
#   powershell -NoProfile -File tools\mevr-reports.ps1                 # the newest 10: new ones marked, the owner's words
#   powershell -NoProfile -File tools\mevr-reports.ps1 -Show latest    # REPORT.md of the newest (or -Show <folder name>)
#   powershell -NoProfile -File tools\mevr-reports.ps1 -Show latest -Seen   # ... and mark it read (a .seen file in it)
#   powershell -NoProfile -File tools\mevr-reports.ps1 -New            # only the unread ones (what the session-start note counts)
#   powershell -NoProfile -File tools\mevr-reports.ps1 -Mode local|relay   # set [Report] mode in the shared settings file
#
# The folder's files are the game's logs and the player's machine: read them, quote what you need, never commit them.
param(
    [string]$Show = '',
    [switch]$Seen,
    [switch]$New,
    [int]$Count = 10,
    [ValidateSet('', 'local', 'relay')][string]$Mode = ''
)
$ErrorActionPreference = 'Continue'
$base = Join-Path $env:LOCALAPPDATA 'MEVR'
$inbox = Join-Path $base 'reports\inbox'

if ($Mode) {
    # The shared settings file's [Report] section (core/vr/SettingsFile's rules: the three games' section, no per-game key).
    $file = Join-Path $base 'settings.ini'
    $lines = if (Test-Path -LiteralPath $file) { [IO.File]::ReadAllLines($file) } else { @() }
    $out = New-Object System.Collections.Generic.List[string]
    $inReport = $false; $done = $false; $value = if ($Mode -eq 'local') { 'local' } else { 'relay' }
    foreach ($l in $lines) {
        if ($l -match '^\s*\[(.+)\]\s*$') {
            if ($inReport -and -not $done) { $out.Add("mode = $value"); $done = $true }
            $inReport = $Matches[1] -eq 'Report'
        } elseif ($inReport -and $l -match '^\s*mode\s*=') {
            if (-not $done) { $out.Add("mode = $value"); $done = $true }
            continue
        }
        $out.Add($l)
    }
    if (-not $done) {
        if (-not $inReport) { $out.Add(''); $out.Add('[Report]') }
        $out.Add("mode = $value")
    }
    New-Item -ItemType Directory -Force (Split-Path $file) | Out-Null
    [IO.File]::WriteAllLines($file, $out, (New-Object Text.UTF8Encoding($false)))
    Write-Output "[Report] mode = $value in $file ($(if ($value -eq 'local') { 'Send keeps reports here for the agents' } else { 'Send files them through the relay' }))"
    exit 0
}

$folders = @(Get-ChildItem -LiteralPath $inbox -Directory -ErrorAction SilentlyContinue |
    Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'report.json') } | Sort-Object Name -Descending)
if (-not $folders) {
    Write-Output "reports: none in $inbox (the menu's Report a bug > Send keeps them there in development mode: [Report] mode = local)"
    exit 0
}

if ($Show) {
    $f = if ($Show -eq 'latest') { $folders[0] } else { $folders | Where-Object { $_.Name -eq $Show } | Select-Object -First 1 }
    if (-not $f) { Write-Output "reports: no report '$Show' in $inbox"; exit 0 }
    Write-Output "report: $($f.FullName)"
    Get-ChildItem -LiteralPath $f.FullName -Recurse -File | ForEach-Object {
        "  {0} ({1:N0} KB)" -f $_.FullName.Substring($f.FullName.Length + 1), ($_.Length / 1KB)
    }
    Write-Output ''
    Get-Content -LiteralPath (Join-Path $f.FullName 'REPORT.md') -Raw -Encoding UTF8
    if ($Seen) { Set-Content -LiteralPath (Join-Path $f.FullName '.seen') -Value (Get-Date -Format o) }
    exit 0
}

$list = if ($New) { @($folders | Where-Object { -not (Test-Path -LiteralPath (Join-Path $_.FullName '.seen')) }) } else { $folders }
$unread = @($folders | Where-Object { -not (Test-Path -LiteralPath (Join-Path $_.FullName '.seen')) }).Count
Write-Output "reports: $($folders.Count) in $inbox, $unread new (-Show latest prints the newest's REPORT.md; -Seen marks it read)"
foreach ($f in ($list | Select-Object -First $Count)) {
    $j = $null
    try { $j = Get-Content -LiteralPath (Join-Path $f.FullName 'report.json') -Raw -Encoding UTF8 | ConvertFrom-Json } catch { }
    $mark = if (Test-Path -LiteralPath (Join-Path $f.FullName '.seen')) { ' ' } else { '*' }
    $where = @($j.game, $j.map, $(if ($j.weapon) { "weapon $($j.weapon)" })) | Where-Object { $_ }
    Write-Output ("{0} {1}  [{2}]" -f $mark, $f.Name, ($where -join ', '))
    $said = if ($j.description) { $j.description } else { '(not described)' }
    Write-Output ("    said: {0}" -f $(if ($said.Length -gt 200) { $said.Substring(0, 200) + '...' } else { $said }))
    if ($j.headline) { Write-Output ("    log:  {0}" -f $j.headline) }
}
exit 0

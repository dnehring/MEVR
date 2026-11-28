# SPDX-License-Identifier: MIT
# Makes a worktree of this repository buildable: its submodules checked out at the commits it records, cloned from the main
# checkout's own submodules (no network), and the gitignored libraries and models (voice, llama.cpp, OpenAL Soft) linked from
# the main checkout. Safe to run again: what is already right is left alone. Prints one READY or FAIL line last.
#
#   powershell -NoProfile -File tools\worktree-init.ps1                 # the worktree this copy of the script is in
#   powershell -NoProfile -File tools\worktree-init.ps1 -Worktree <dir>
#
# Why (research/93, A1): agents set their worktrees up by hand, each its own way (a GitHub clone, --reference, robocopy, a
# junction), 540 setup calls in 210 sessions; a copied or linked submodule keeps a .git file pointing at the main checkout's
# .git/modules, which a worktree doesn't have, so every git command in it failed afterwards ("not a git repository:
# external/LExSDKv2/../../.git/modules", 192 times). This repairs that state too: a submodule folder git can't read is moved
# aside (a link is unlinked, never followed) and checked out properly. tools/build.ps1 and the agents' SessionStart hook
# (tools/hooks/guard.py) run it; tools/play-latest.ps1 uses it for its warm worktree.
param([string]$Worktree = '')

$ErrorActionPreference = 'Stop'
$began = Get-Date
function Fail([string]$why) { Write-Output "FAIL worktree-init: $why"; exit 1 }
# Windows PowerShell 5.1 makes a native tool's stderr (git's progress) an error under 'Stop'.
function Invoke-Git([string[]]$a) {
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { $out = & git.exe @a 2>&1 | ForEach-Object { "$_" } } finally { $ErrorActionPreference = $old }
    return [pscustomobject]@{ Code = $LASTEXITCODE; Text = ($out -join "`n") }
}
function Is-Link([string]$path) {
    $item = Get-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
    return $item -and ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)
}

$start = if ($Worktree) { $Worktree } else { Split-Path $PSScriptRoot -Parent }
$r = Invoke-Git @('-C', $start, 'rev-parse', '--show-toplevel')
if ($r.Code -ne 0) { Fail "$start is not in a git checkout: $($r.Text)" }
$top = [IO.Path]::GetFullPath($r.Text.Trim())
$r = Invoke-Git @('-C', $top, 'rev-parse', '--path-format=absolute', '--git-common-dir')
$main = [IO.Path]::GetFullPath((Split-Path $r.Text.Trim() -Parent))
if ($top.TrimEnd('\') -ieq $main.TrimEnd('\')) {
    Write-Output "READY worktree-init: $top is the main checkout (its submodules are its own; nothing to do)"
    exit 0
}

$done = @(); $fixed = @()
$r = Invoke-Git @('-C', $top, 'config', '-f', '.gitmodules', '--get-regexp', '^submodule\..*\.path$')
foreach ($line in ($r.Text -split "`n" | Where-Object { $_ })) {
    $key, $path = $line -split ' ', 2
    $name = $key -replace '^submodule\.', '' -replace '\.path$', ''
    $want = ((Invoke-Git @('-C', $top, 'ls-tree', 'HEAD', '--', $path)).Text -split '\s+')[2]
    if (-not $want) { Fail "no commit recorded for $path at HEAD" }
    $dir = Join-Path $top $path
    # A link at a submodule's place is always wrong (git reads the main checkout's submodule through it, but the
    # superproject can't): unlinked, never followed, so the main checkout's files are untouched.
    if (Is-Link $dir) {
        cmd /c rmdir "$dir" | Out-Null
        if (Test-Path -LiteralPath $dir) { Fail "could not unlink the link at $path" }
        $fixed += "$path (a link, unlinked)"
    }
    $have = $null
    if (Test-Path -LiteralPath (Join-Path $dir '.git')) {
        $h = Invoke-Git @('-C', $dir, 'rev-parse', 'HEAD')
        if ($h.Code -eq 0) { $have = $h.Text.Trim() }
    }
    if ($have -eq $want) { $done += $path; continue }

    # A folder git can't read (a copy, a .git file pointing nowhere) goes to the worktree's gitignored scratch\, so the
    # checkout stays clean and nothing is deleted.
    if ((Test-Path -LiteralPath $dir) -and -not $have -and @(Get-ChildItem -LiteralPath $dir -Force -ErrorAction SilentlyContinue).Count -gt 0) {
        $asideDir = Join-Path $top 'scratch\worktree-init-broken'
        New-Item -ItemType Directory -Force $asideDir | Out-Null
        $aside = Join-Path $asideDir "$(Split-Path $path -Leaf)-$(Get-Date -Format 'yyyyMMdd-HHmmss')"
        Move-Item -LiteralPath $dir -Destination $aside
        $fixed += "$path (an unreadable copy, moved to scratch\worktree-init-broken)"
    }
    # Cloned from the main checkout's own submodule: no network.
    $from = Join-Path $main $path
    $gitArgs = @('-C', $top, '-c', 'protocol.file.allow=always')
    if (Test-Path -LiteralPath (Join-Path $from '.git')) { $gitArgs += @('-c', "submodule.$name.url=$($from -replace '\\', '/')") }
    $u = Invoke-Git ($gitArgs + @('submodule', 'update', '--init', '--checkout', '--', $path))
    if ($u.Code -ne 0) {
        # The main checkout's submodule lacks the commit (the worktree records a newer one): fetch it with the main
        # checkout's objects as a reference.
        $u = Invoke-Git @('-C', $top, 'submodule', 'update', '--init', '--checkout', '--reference', $from, '--', $path)
        if ($u.Code -ne 0) { Fail "$path could not be checked out at $($want.Substring(0, 10)): $($u.Text -replace '\s+', ' ')" }
    }
    $h = Invoke-Git @('-C', $dir, 'rev-parse', 'HEAD')
    if ($h.Code -ne 0 -or $h.Text.Trim() -ne $want) { Fail "$path is at '$($h.Text.Trim())' after the update, not $want" }
    $done += "$path (checked out)"
}

# The gitignored libraries and models, linked from the main checkout (tools/clean-worktrees.py removes links as links).
$linked = @()
foreach ($rel in 'external\moonshine-voice', 'external\llama-cpp', 'external\openal-soft', 'models') {
    $from = Join-Path $main $rel; $to = Join-Path $top $rel
    if (-not (Test-Path -LiteralPath $from)) { continue }
    if (Test-Path -LiteralPath $to) { continue }
    cmd /c mklink /J "$to" "$from" | Out-Null
    if (-not (Test-Path -LiteralPath $to)) { Fail "could not link $rel from the main checkout" }
    $linked += $rel
}

$s = [int]((Get-Date) - $began).TotalSeconds
$extra = @()
if ($fixed) { $extra += 'repaired ' + ($fixed -join ', ') }
if ($linked) { $extra += 'linked ' + ($linked -join ', ') }
Write-Output ("READY worktree-init: $top in $s s; submodules " + ($done -join ', ') + $(if ($extra) { '; ' + ($extra -join '; ') } else { '' }))
exit 0

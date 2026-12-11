# SPDX-License-Identifier: MIT
# The first command of a session for an agent without Claude Code's hooks (Codex and others; AGENTS.md step 1): what the
# SessionStart hook tells a Claude session (the workflow tools, the owner's unread bug reports, an open session ledger, a
# worktree's missing submodules set up), then who holds the game and the deploys. Reads only, except a fresh worktree's
# tools/worktree-init.ps1 (as the hook does). Always exits 0.
#   powershell -NoProfile -File tools\agent-start.ps1
$repo = Split-Path -Parent $PSScriptRoot
$py = $null
try { $py = (Get-Content -LiteralPath (Join-Path $env:LOCALAPPDATA 'MEVR\hook-python.txt') -ErrorAction Stop | Select-Object -First 1).Trim() } catch {}
if (-not $py -or -not (Test-Path -LiteralPath $py)) { $py = 'python' }
Push-Location $repo
try {
    & $py -I -S (Join-Path $repo 'tools\hooks\guard.py') notes
    Write-Output ''
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $repo 'tools\le2-halcyon-run\run-lock.ps1') -Status
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $repo 'tools\deploy-claim.ps1') -Status
    Write-Output 'More: tools\mevr-status.ps1 (the game, installed builds, crash files). A failed command''s known fix: <output> | python tools/hooks/guard.py hint'
} finally { Pop-Location }
exit 0

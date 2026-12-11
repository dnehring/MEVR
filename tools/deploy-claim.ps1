# SPDX-License-Identifier: MIT
# Who owns deploying into the game folders, as a file every agent can read: Claude sessions, Codex, any other (AGENTS.md).
# The rule it carries (the owner, 2026-11-06, docs/knowledge/working-rules/builds-deploys-and-the-checkout.md): when several
# agents work at once, one of them builds for and deploys into the game folder; the others commit to main and hand it
# their hashes. Agents of different makers can't message each other, so the claim is a file, like the run lock.
#
#   deploy-claim.ps1 -Status                                   (who holds it, or "free"; always exit 0)
#   deploy-claim.ps1 -Take -Holder <agent and session> [-Note <what for>]   (fails while someone else holds it)
#   deploy-claim.ps1 -Release -Holder <agent and session>
#
# It is %LOCALAPPDATA%\MEVR\deploy-owner.json (not a *.lock: the run lock refuses while any *.lock is in that folder).
# tools/deploy-asi.ps1 refuses while someone else holds it, unless its -Holder (or $env:MEVR_DEPLOY_HOLDER) is the holder,
# or the run lock (tools/le2-halcyon-run/run-lock.ps1) is held: a runner under the lock restores what it deployed.
# No claim, no change: deploys work as before. Holder names say the agent and the session, e.g. "codex: DLSS setup" or
# "claude: VR performance". A claim is for a stretch of work: release it when the stretch ends; tools/mevr-status.ps1 and
# tools/agent-start.ps1 show it.
param(
    [switch]$Take,
    [switch]$Release,
    [switch]$Status,
    [string]$Holder,
    [string]$Note = ''
)
$ErrorActionPreference = 'Stop'
$dir = Join-Path $env:LOCALAPPDATA 'MEVR'
$file = Join-Path $dir 'deploy-owner.json'

function Read-Claim {
    if (-not (Test-Path -LiteralPath $file)) { return $null }
    try { return Get-Content -LiteralPath $file -Raw | ConvertFrom-Json } catch { return $null }
}
function Describe($c) {
    $age = [int]((Get-Date) - [datetime]$c.since).TotalMinutes
    "deploys are claimed by '$($c.holder)' for $age min$(if ($c.note) { ": $($c.note)" })"
}

$c = Read-Claim
if ($Take) {
    if (-not $Holder) { throw 'Name the holder: -Holder "<agent>: <session>".' }
    if ($c -and $c.holder -ne $Holder) {
        Write-Output "REFUSED: $(Describe $c). Hand your commit hashes to its holder, or ask the owner."
        exit 1
    }
    New-Item -ItemType Directory -Force $dir | Out-Null
    $since = if ($c) { $c.since } else { (Get-Date).ToString('s') }
    [ordered]@{ holder = $Holder; since = $since; note = $Note; host = $env:COMPUTERNAME } | ConvertTo-Json |
        Set-Content -LiteralPath "$file.tmp" -Encoding utf8
    Move-Item -LiteralPath "$file.tmp" -Destination $file -Force
    Write-Output "TAKEN: deploys are '$Holder''s until -Release."
    exit 0
}
if ($Release) {
    if (-not $c) { Write-Output 'free: nothing to release'; exit 0 }
    if ($c.holder -ne $Holder) { Write-Output "REFUSED: $(Describe $c); only its holder releases it."; exit 1 }
    Remove-Item -LiteralPath $file -Force
    Write-Output 'RELEASED: deploys are free.'
    exit 0
}
if ($c) { Write-Output (Describe $c) } else { Write-Output 'deploys are free (no claim): any agent may deploy, one at a time' }
exit 0

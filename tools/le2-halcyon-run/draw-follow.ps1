# SPDX-License-Identifier: MIT
# T25's measure on the sequels (lane BETA12, 2026-11-28; research/19 section 14 "The sequels"): the time from a draw to the gun
# in hand, in a free moment and right after a power's cast (the game busy), with the draw-follow off (as before lane BETA12: the
# draw asked once) and on (asked again until the game takes it, ME1's since 2026-11-26). The draw is the holsters' own
# (`mevr weapon <family>`: the same Draw and FollowDrawWait a grab at a slot runs, with no hand needed), under standing tracked
# hands (the holsters stand down without tracked controllers). With a stretch open and a fight loaded (ME2: Save 4; ME3: the
# combat fixture, me3-combat.ps1). Each case: the gun put away (`mevr weapon away`), a pause, for `cast` the equipped power
# (`mevr powerwheel <Cast>`: push at the lock, or selfcast) and the draw right after, then a wait. Results in the stretch's
# session folder, draw-follow-<time>\: console.txt, lines.txt (the mod's holsters and power wheel lines in order) and
# summary.txt (each case: the draw's line, `in hand after`, `came out ... after the grab`, `never came out`).
#
#   tools\le2-halcyon-run\draw-follow.ps1 -Holder <you> [-Game LE3] [-Weapon pistol] [-Rounds 2] [-Cast push|selfcast]
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [ValidateSet('pistol', 'shotgun', 'assault', 'sniper', 'smg')][string]$Weapon = 'pistol',
    [ValidateRange(1, 10)][int]$Rounds = 2,
    [ValidateSet('push', 'selfcast')][string]$Cast = 'push'
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$name = if ($Game -eq 'LE3') { 'ME3' } else { 'ME2' }
$current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
if (-not (Test-Path -LiteralPath $current)) { throw "no $name stretch is open: prep.ps1, launch.ps1, load.ps1 first" }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open $name stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process ("MassEffect" + $Game.Substring(2)) -ErrorAction SilentlyContinue)) { throw "$name is not running" }
$out = Join-Path $open.session ('draw-follow-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$log = Join-Path (Get-MELEBinDir (Find-MELEInstall).Root $Game) ("Logs\{0}MEVR.log" -f $Game)

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value ("[{0}] > {1}`n{2}`n" -f (Get-Date -Format 'HH:mm:ss.fff'), $command, $joined)
    return $joined
}
function Tool([string]$tool, [string[]]$arguments) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W "tools\$tool") @arguments
}
function ReadLog {
    # Shared read: the game keeps the log open for writing.
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return ($reader.ReadToEnd() -split "`r?`n") } finally { $reader.Close() }
}
$from = (ReadLog).Count
Ask 'mevr state' | Write-Output

# Standing, tracked hands in view for the whole run (the holsters stand down without tracked controllers).
$stand = Join-Path $out 'stand.mevrrec'
& python (Join-Path $W 'tools\make-walk-recording.py') $stand --plan stand:300 --hands view | Out-Null
Tool 'replay.ps1' @('-Path', $stand, '-Inputs') | Out-Null
Start-Sleep -Seconds 3
$cases = New-Object System.Collections.Generic.List[string]
try {
    foreach ($follow in @('off', 'on')) {
        Ask "mevr weapon follow $follow" | Write-Output
        for ($round = 1; $round -le $Rounds; ++$round) {
            foreach ($kind in @('free', 'cast')) {
                $case = "follow-$follow $kind $round"
                $cases.Add($case)
                Ask 'mevr weapon away' | Out-Null
                Start-Sleep -Seconds 4
                Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value "--- $case"
                if ($kind -eq 'cast') {
                    # The cast and the draw in one request (consecutive ticks): the draw lands in the cast's first moments,
                    # where a separate request would come a console round trip (about a second) later.
                    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') "mevr powerwheel $Cast" "mevr weapon $Weapon" -TimeoutSeconds 10 2>$null
                    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value ("[{0}] > mevr powerwheel {1} + mevr weapon {2}`n{3}`n" -f (Get-Date -Format 'HH:mm:ss.fff'), $Cast, $Weapon, (($text | Where-Object { $_ }) -join "`n"))
                } else {
                    Ask "mevr weapon $Weapon" | Write-Output
                }
                Start-Sleep -Seconds 6
            }
        }
    }
} finally {
    Ask 'mevr weapon follow on' | Out-Null
    Tool 'replay.ps1' @('-Stop') | Out-Null
}

$lines = ReadLog
$new = if ($lines.Count -gt $from) { $lines[$from..($lines.Count - 1)] } else { @() }
$kept = @($new | Where-Object { $_ -match '\] \[\w+\] (holsters:|power wheel:|powers?:)' -and $_ -notmatch 'holsters: active;' })
$kept | Set-Content -LiteralPath (Join-Path $out 'lines.txt') -Encoding utf8
$summary = @($kept | Where-Object { $_ -match 'holsters: (grab at the console|the .* is in hand after|the .* came out|the .* never came out|the game didn.t take|the draw-follow)' })
$summary | Set-Content -LiteralPath (Join-Path $out 'summary.txt') -Encoding utf8
"cases: " + ($cases -join '; ')
$summary
"results: $out"

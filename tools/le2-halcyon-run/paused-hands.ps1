# SPDX-License-Identifier: MIT
# Shepard's hands follow the controllers while the game's pause menu is up on the left wrist (game/PausedBody; the owner,
# 2026-12-16: ME3's pause stops the game posing him, so the hand stood still and nothing could be touched). With a stretch open
# (prep.ps1, launch.ps1, load.ps1) and Shepard on foot: opens the Mission Computer (`mevr omni computer`), holds the replayed
# right hand at two places 0.2 m apart, and compares Shepard's drawn fingertip in the two snapshots, once with our posing off
# (`mevr pose paused off`: ME3's broken run) and once on. Then, with it on, a fingertip press on the menu's Journal button,
# aimed by the drawn fingertip (make-rail-press-recording.py --probe, --body): the Journal must open. ME2 poses him itself: its
# hand must move in both modes and ours must pose nothing. Results in the stretch's session folder, paused-hands-<time>\.
#
#   tools\le2-halcyon-run\paused-hands.ps1 -Holder <you> [-Game LE3] [-Modes off,on] [-NoPress] [-Press 0.395:0.43]
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE3',
    [string]$Modes = 'off,on',
    [string]$Press = '0.395:0.43',
    [switch]$NoPress
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
if (-not (Test-Path -LiteralPath $current)) { throw "no $Game stretch is open: prep.ps1, launch.ps1, load.ps1 first" }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open $Game stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process ("MassEffect" + $Game.Substring(2)) -ErrorAction SilentlyContinue)) { throw "$Game is not running" }
$out = Join-Path $open.session ('paused-hands-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$log = Join-Path (Get-MELEBinDir (Find-MELEInstall).Root $Game) ("Logs\{0}MEVR.log" -f $Game)

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value "> $command`n$joined`n"
    return $joined
}
function Replay([string[]]$arguments) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') @arguments | Out-Null
}
function ReadLog {
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return @($reader.ReadToEnd() -split "`r?`n" | Where-Object { $_ -ne '' }) } finally { $reader.Close() }
}
function WaitLog([int]$from, [string]$pattern, [double]$seconds) {
    $until = (Get-Date).AddSeconds($seconds)
    do {
        $hit = @(ReadLog | Select-Object -Skip $from | Where-Object { $_ -match $pattern })
        if ($hit.Count) { return $hit[0] }
        Start-Sleep -Milliseconds 400
    } while ((Get-Date) -lt $until)
    return $null
}
function Snap([string]$tag) {
    $since = Get-Date
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\snapshot.ps1') -Tag $tag | Out-Null
    $file = Get-ChildItem (Join-Path $env:LOCALAPPDATA 'MEVR\snapshots') -File -Filter '*.json' |
        Where-Object { $_.LastWriteTime -ge $since } | Sort-Object LastWriteTime | Select-Object -Last 1
    if (-not $file) { throw "no snapshot for $tag" }
    $stem = $file.FullName.Substring(0, $file.FullName.Length - 5)
    Get-ChildItem -Path ($stem + '*') -File | Copy-Item -Destination $out
    return [pscustomobject]@{ Path = $file.FullName; Json = (Get-Content -LiteralPath $file.FullName -Raw | ConvertFrom-Json) }
}
function Apart($a, $b) { [math]::Sqrt([math]::Pow($a[0] - $b[0], 2) + [math]::Pow($a[1] - $b[1], 2) + [math]::Pow($a[2] - $b[2], 2)) }
function Num([double]$v) { $v.ToString('0.####', [Globalization.CultureInfo]::InvariantCulture) }
$verdicts = New-Object System.Collections.Generic.List[string]
function Verdict([string]$what, [bool]$ok, [string]$detail) {
    $line = '{0} {1}: {2}' -f ($(if ($ok) { 'PASS' } else { 'FAIL' }), $what, $detail)
    $verdicts.Add($line)
    Write-Output $line
}
function Posed { if ((Ask 'mevr pose paused') -match '(\d+) ticks posed') { return [int]$Matches[1] } else { return -1 } }

# The right hand beside the raised left wrist, near and 0.2 m farther off.
$near = Join-Path $out 'near.mevrrec'
$far = Join-Path $out 'far.mevrrec'
$null = & python (Join-Path $W 'tools\make-wrist-recording.py') $near 30 none 0 wrist ',' ',' 0.12 --probe
if ($LASTEXITCODE) { throw 'the near recording failed' }
$null = & python (Join-Path $W 'tools\make-wrist-recording.py') $far 30 none 0 wrist ',' ',' 0.32 --probe
if ($LASTEXITCODE) { throw 'the far recording failed' }
$from = (ReadLog).Count
try {
    $null = Ask 'mevr omni holster'
    Replay @('-Path', $near, '-Loop')
    Start-Sleep -Seconds 4
    # The first tracked hands open our menu's controller guide, which pauses the game: B closes it.
    $events = @(ReadLog | Where-Object { $_ -match 'main menu: (opened|closed)' })
    if ($events.Count -and $events[-1] -match 'main menu: opened') {
        $b = Join-Path $out 'close-menu-b.mevrrec'
        $null = & python (Join-Path $W 'tools/make-walk-recording.py') $b 3 90 --plan 'stand:1,b:0.15,stand:1.5' --hands view
        if ($LASTEXITCODE) { throw 'the B recording failed' }
        Replay @('-Path', $b, '-Inputs')
        Start-Sleep -Seconds 4
        Replay @('-Path', $near, '-Loop')
        Start-Sleep -Seconds 3
    }
    foreach ($mode in ($Modes -split ',')) {
        $null = Ask "mevr pose paused $mode"
        $mark = (ReadLog).Count
        $null = Ask 'mevr omni computer'
        if (-not (WaitLog $mark 'world ui: MenuBrowser up' 15)) { throw "the pause menu didn't come up on the wrist ($mode)" }
        Start-Sleep -Seconds 4
        $posed = Posed
        Replay @('-Path', $near, '-Loop'); Start-Sleep -Seconds 6
        $a = Snap "ph-$mode-near"
        Replay @('-Path', $far, '-Loop'); Start-Sleep -Seconds 6
        $b = Snap "ph-$mode-far"
        $ours = (Posed) - $posed
        $hand = Apart $a.Json.controllers.right.aim.position $b.Json.controllers.right.aim.position
        $tip = Apart $a.Json.omniRail.target.tip $b.Json.omniRail.target.tip
        $text = 'the controller moved {0} m, the drawn fingertip {1} m; {2} ticks posed by us' -f (Num $hand), (Num $tip), $ours
        if ($hand -lt 0.1) { Verdict "$mode, replay" $false $text }
        elseif ($Game -eq 'LE3' -and $mode -eq 'off') { Verdict 'off: the fault shows (the hand stands still)' ($tip -lt 0.02 -and $ours -eq 0) $text }
        elseif ($Game -eq 'LE3') { Verdict 'on: the hand follows' ($tip -gt 0.5 * $hand -and $ours -gt 100) $text }
        else { Verdict "${mode}: ME2 poses him itself" ($tip -gt 0.5 * $hand -and $ours -eq 0) $text }
        if ($mode -eq 'on' -and -not $NoPress) {
            $quad = @($b.Json.layers | Where-Object { $_.name -eq 'hud' })[0]
            if (-not $quad) { throw 'no screen layer in the snapshot' }
            $at = @($quad.pose.position | ForEach-Object { Num $_ }) + @((@($quad.pose.orientation | ForEach-Object { Num $_ }) -join ',')) + @($quad.size | ForEach-Object { Num $_ })
            $probe = Join-Path $out 'probe.mevrrec'
            $null = & python (Join-Path $W 'tools\make-rail-press-recording.py') $probe 30 none @at --probe $Press
            if ($LASTEXITCODE) { throw 'the probe recording failed' }
            Replay @('-Path', $probe, '-Loop'); Start-Sleep -Seconds 6
            $p = Snap 'ph-probe'
            $quad = @($p.Json.layers | Where-Object { $_.name -eq 'hud' })[0]
            $at = @($quad.pose.position | ForEach-Object { Num $_ }) + @((@($quad.pose.orientation | ForEach-Object { Num $_ }) -join ',')) + @($quad.size | ForEach-Object { Num $_ })
            $pressing = Join-Path $out 'press.mevrrec'
            $said = & python (Join-Path $W 'tools\make-rail-press-recording.py') $pressing 14 "6:$Press,10:$Press" @at --body $p.Path
            if ($LASTEXITCODE) { throw 'the press recording failed' }
            Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value $said
            $mark = (ReadLog).Count
            Replay @('-Path', $pressing)
            $opened = WaitLog $mark 'Journal (takes over|up)' 15
            Verdict 'a fingertip press opens the Journal' ($null -ne $opened) $(if ($opened) { $opened.Trim() } else { 'nothing opened' })
            $null = Snap 'ph-pressed'
        }
        $mark = (ReadLog).Count
        $null = Ask 'mevr omni close'
        $closed = WaitLog $mark 'world ui: .* down' 10
        Verdict "${mode}: the menu closes" ($null -ne $closed) $(if ($closed) { $closed.Trim() } else { 'still up' })
        Replay @('-Path', $near, '-Loop')
        Start-Sleep -Seconds 4
    }
} finally {
    $null = Ask 'mevr pose paused auto'
    $null = Ask 'mevr omni close'
    Replay @('-Stop')
    Set-Content -LiteralPath (Join-Path $out 'log.txt') -Value @(ReadLog | Select-Object -Skip $from) -Encoding utf8
    Set-Content -LiteralPath (Join-Path $out 'verdicts.txt') -Value $verdicts -Encoding utf8
    Write-Output "results: $out"
}
if (@($verdicts | Where-Object { $_ -like 'FAIL*' }).Count) { exit 1 }

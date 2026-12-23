# SPDX-License-Identifier: MIT
# ME3's Atlas on the player's hands, by script (game/AtlasArms, research/135 section 4): with Shepard already in the cockpit
# (atlas-use.ps1 -BoardOnly), replayed controllers hold the hands out, aim aside, up and down, close the claw, fire, fire the rocket and swing the
# left hand. Each step asks `mevr atlas status`; the steps in -Look take an eye snapshot, kept beside the results. Judged from the answers: the arms drawn, each barrel
# within a degree of what the hand's ray hits, the wrists where the hands are, shots aimed by the hand, the swing's smash, a slow
# push no smash. What the eyes see is read off the snapshots. Results: atlas-arms-<tag>-<time>\ in the stretch's session folder.
#
#   tools\le2-halcyon-run\atlas-arms.ps1 -Holder <you> [-Tag a] [-Only level,swing]
param(
    [Parameter(Mandatory)][string]$Holder,
    [string]$Tag = 'a',
    [string[]]$Only = @(),
    [string[]]$Look = @('level', 'up', 'claw', 'fire', 'swing')
)
$ErrorActionPreference = 'Stop'
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Look = @($Look | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
$out = Join-Path $open.session ("atlas-arms-$Tag-" + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value ((Get-Date -Format 'HH:mm:ss.fff') + " > $command`n$joined`n")
    return $joined
}
function Read-Atlas {
    $text = Ask 'mevr atlas status'
    $from = $text.IndexOf('{"piloting"')
    if ($from -lt 0) { return $null }
    $end = $text.IndexOf("`n", $from)
    $json = if ($end -lt 0) { $text.Substring($from) } else { $text.Substring($from, $end - $from) }
    return $json.Substring(0, $json.LastIndexOf('}') + 1) | ConvertFrom-Json
}
# Tracking space (metres; -Z ahead): the left and the right hand's places, a plan's part for each.
$level = 'lat@-0.22@-0.22@-0.45+rat@0.22@-0.22@-0.45'
$back = 'lat@-0.22@-0.12@-0.10+rat@0.22@-0.22@-0.45'
$stroke = (0..9 | ForEach-Object { 'lat@-0.22@-0.12@{0:0.00}+rat@0.22@-0.22@-0.45:0.012' -f (-0.10 - 0.05 * $_) }) -join ','   # 0.45 m at about 4 m/s
$push = (0..29 | ForEach-Object { 'lat@-0.22@-0.12@{0:0.000}+rat@0.22@-0.22@-0.45:0.034' -f (-0.10 - 0.015 * $_) }) -join ','   # the same at 0.45 m/s
$reach = 'lat@-0.22@-0.12@-0.55+rat@0.22@-0.22@-0.45'
$steps = [ordered]@{
    level = "$level`:40"
    right = "$level+aim@35@0:40"
    left  = "$level+aim@-30@0:40"
    up    = "$level+aim@10@30:40"
    down  = "$level+aim@0@-25:40"
    claw  = "$level+lgrip:40"
    sides = 'lat@-0.24@-0.62@-0.02+rat@0.24@-0.62@-0.02:40'
    fire  = "$level+aim@15@10:1,$level+aim@15@10+rt:40"
    rocket = "$level+aim@-20@12:1,$level+aim@-20@12+lt:0.6,$level+aim@-20@12:40"
    push  = "$back`:1,$push,$reach`:40"
    swing = "$back`:1,$stroke,$reach`:40"
    after = "$level`:40"
    front = 'lat@-0.05@-0.10@-0.50+rat@0.10@-0.12@-0.50:40'
    lookdown = 'lat@-0.24@-0.62@-0.02+rat@0.24@-0.62@-0.02+look@0@-45:40'
}
$rows = New-Object Collections.Generic.List[object]
$names = @($steps.Keys | Where-Object { $Only.Count -eq 0 -or $Only -contains $_ })
# Every recording first, side by side: the game waits for none of them.
$makers = foreach ($name in $names) {
    $hz = if ($name -in 'swing', 'push') { 250 } else { 90 }
    Start-Process python -PassThru -WindowStyle Hidden -ArgumentList ('"{0}" "{1}" 3 {2} --hands view --plan "{3}"' -f (Join-Path $W 'tools\make-walk-recording.py'), (Join-Path $out "$name.mevrrec"), $hz, $steps[$name])
}
$makers | Wait-Process -Timeout 60
$now = Read-Atlas
if (-not $now -or -not $now.piloting) { throw 'not in the Atlas (atlas-use.ps1 -BoardOnly first)' }
foreach ($name in $names) {
    $file = Join-Path $out "$name.mevrrec"
    if (-not (Test-Path -LiteralPath $file)) { throw "no recording for $name" }
    $before = $now
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Path $file -Inputs | Out-Null
    # The smash is looked at while it plays; everything else once the arms have settled.
    if ($name -eq 'swing') { Start-Sleep -Milliseconds 1300 } else { Start-Sleep -Milliseconds 2200 }
    if ($Look -contains $name) {
        $shots = @(& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\snapshot.ps1') -Tag "atlasarms-$Tag-$name" 2>$null)
        $shots | Add-Content -LiteralPath (Join-Path $out 'snapshots.txt')
        # Kept here: the shared folder keeps only the newest.
        foreach ($line in $shots) { if ($line -match '(\S.*-(left|right)\.png)\s*$' -and $Matches[1] -notmatch 'source|copied' -and (Test-Path -LiteralPath $Matches[1])) { Copy-Item -LiteralPath $Matches[1] -Destination (Join-Path $out "$name-$($Matches[2]).png") } }
    }
    $now = Read-Atlas
    if (-not $now -or -not $now.piloting) { Write-Output "${name}: not in the Atlas"; $rows.Add([pscustomobject]@{ step = $name; piloting = $false }); continue }
    $row = [pscustomobject]@{ step = $name; piloting = $true; arms = $now.copy; copyPoses = $now.copyPoses - $before.copyPoses; meshPoses = $now.meshPoses - $before.meshPoses
        rightPoints = $now.right.points -join ' '; rightWrist = $now.right.wrist -join ' '; muzzle = $now.right.muzzle -join ' '; leftWrist = $now.left.wrist -join ' '
        leftPoints = $now.left.points -join ' '; aimsAt = $now.aim.what; shots = $now.shots - $before.shots; swings = $now.swings - $before.swings; smashes = $now.melees - $before.melees; rockets = $now.rockets - $before.rockets }
    $rows.Add($row)
    Write-Output ('{0,-6} arms {1}, {2} poses; right wrist {3} points {4}; left wrist {5} points {6}; shots {7}, strokes {8}, smashes {9}; aims at {10}' -f $name, $row.arms,
        $row.copyPoses, $row.rightWrist, $row.rightPoints, $row.leftWrist, $row.leftPoints, $row.shots, $row.swings, $row.smashes, $row.aimsAt)
}
Ask 'mevr atlas bones' | Out-Null
Ask 'mevr atlas copy' | Out-Null
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\replay.ps1') -Stop | Out-Null
$rows | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $out 'steps.json') -Encoding utf8

function Side([object]$row) { return [double](($row.rightPoints -split ' ')[1]) }   # how far right the barrel points
function Up([object]$row) { return [double](($row.rightPoints -split ' ')[2]) }
$by = @{}; foreach ($r in $rows) { $by[$r.step] = $r }
$checks = [ordered]@{ inTheAtlas = @($rows | Where-Object { -not $_.piloting }).Count -eq 0; armsDrawn = @($rows | Where-Object { $_.arms -ne 'drawn' -or $_.copyPoses -lt 20 }).Count -eq 0 }
if ($by.right -and $by.left -and $by.level) { $checks.aimsAside = (Side $by.right) -gt (Side $by.level) + 0.3 -and (Side $by.left) -lt (Side $by.level) - 0.3 }
if ($by.up -and $by.down) { $checks.aimsUpAndDown = (Up $by.up) -gt 0.3 -and (Up $by.down) -lt -0.25 }
if ($by.fire) { $checks.shotsAimed = $by.fire.shots -gt 0 }
if ($by.rocket) { $checks.rocketFlies = $by.rocket.rockets -eq 1 }
if ($by.swing) { $checks.swingSmashes = $by.swing.smashes -eq 1 }
if ($by.push) { $checks.slowPushDoesNot = $by.push.smashes -eq 0 }
$checks | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $out 'checks.json') -Encoding utf8
Write-Output (($checks.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" }) -join ' ')
Write-Output "results: $out"

# SPDX-License-Identifier: MIT
# Biotics by gesture on ME1 under a replayed left hand (research/88 section 10): UNC20 on foot (tools/mako-start.ps1,
# tools/power-arena.ps1 -Here: god mode, a row of four soldiers 20 m ahead), every bonus talent (Lift, Throw, Singularity,
# Barrier, Warp, Stasis among them), Biotics equipped through the wheel's console, Shepard turned to the soldiers, then
# tools/make-biotics-recording.py's gestures replayed with their inputs. Results in <session>\biotics\ (after.txt: casts and
# refusals per gesture) and the session's LE1MEVR.log (`power wheel: biotics:`). Dot-sourced by the session tool:
#
#   tools\le2-halcyon-run\run-lock.ps1 -Take -Holder <you> -Note biotics
#   tools\fake-headset-session.ps1 -Tag biotics -Run tools\biotics-check-le1.ps1 -IgnoreSlot
#   tools\le2-halcyon-run\run-lock.ps1 -Release -Holder <you>
# The Tech tile instead (research/88 section 15): a run script that sets `$Tile = 'Tech'` and dot-sources this one (the same
# gestures; the bonus talents give Overload, Damping, AI Hacking, Sabotage); results in <session>\tech\.
$W = (Get-Location).Path
$tileName = if ((Get-Variable -Name Tile -ValueOnly -ErrorAction SilentlyContinue) -eq 'Tech') { 'Tech' } else { 'Biotics' }
$kind = $tileName.ToLowerInvariant()
$rec = "$env:LOCALAPPDATA\MEVR\recordings\biotics-gestures.mevrrec"
New-Item -ItemType Directory -Force (Split-Path $rec) | Out-Null
& python -I "$W\tools\make-biotics-recording.py" $rec | Out-Null
$out = Join-Path $Session $kind
New-Item -ItemType Directory -Force $out | Out-Null
function Ask([string]$c) { ((& "$W\tools\console.ps1" $c) | Out-String) }
function Note([string]$name, [string]$text) { $text | Set-Content -LiteralPath (Join-Path $out $name) -Encoding utf8; Say "$name`: $(($text -split "`n" | Select-Object -First 3) -join ' / ')" }

Say 'to UNC20 (the Mako drop)'
& "$W\tools\mako-start.ps1" *> (Join-Path $out 'mako-start.txt')
Say 'out of the Mako, god mode, powers, a row of soldiers'
& "$W\tools\power-arena.ps1" -Here -Count 4 -Row *> (Join-Path $out 'arena.txt')
Get-Content (Join-Path $out 'arena.txt') -Tail 4 | ForEach-Object { Say "arena: $_" }

# Every other bonus talent too (the roster says which are biotics: Lift, Warp, Stasis among them, research/55's ids unread).
foreach ($id in 7, 14, 21, 50, 56, 64, 84, 86, 91, 93, 98, 99) { Ask "GiveBonusTalent $id" | Out-Null; Ask "ScaleTalentByIncrement $id 1" | Out-Null }
Start-Sleep -Seconds 2
Note 'roster.txt' (Ask 'mevr powerwheel roster')
Note 'assignment.txt' (Ask "mevr powerwheel $kind")

# Equip the Biotics tile through the wheel's console.
Ask 'mevr powerwheel open' | Out-Null
Start-Sleep -Milliseconds 1200
$status = (Ask 'mevr powerwheel status') -split "`n" | Where-Object { $_ -match '^\s*\{' } | Select-Object -First 1
$wheel = $status | ConvertFrom-Json
$roster = @($wheel.roster)
$index = [array]::IndexOf($roster, $tileName)
Say "the wheel: $($roster -join ', '); $tileName at $index"
if ($index -lt 0) { Ask 'mevr powerwheel close' | Out-Null; Say "NO $tileName tile: stopping"; return }
Ask "mevr powerwheel pick $index" | Out-Null
Start-Sleep -Milliseconds 600
Ask 'mevr powerwheel equip' | Out-Null
Start-Sleep -Milliseconds 1500
Note 'equipped.txt' (Ask "mevr powerwheel $kind")
& "$W\tools\snapshot.ps1" -Count 1 -Tag "$kind-card" *> (Join-Path $out 'snap-card.txt')

# The gestures: lift 3.0 s, push 7.4, pull 11.6, slam 15.9, shield 20.3, fist push 24.1, fist lift 28.3, fist pull 32.7,
# fist slam 37.0, lift without the trigger 41.4 (each motion about 1.3 s after its segment starts); 48.8 s in all.
# Shepard turned to face the row of soldiers (the replayed head looks along his facing): their middle from the lock's scan.
& "$W\tools\replay.ps1" -Path $rec -Inputs | Out-Null
Start-Sleep -Seconds 2
$scan = Ask 'mevr powerwheel lock'
& "$W\tools\replay.ps1" -Stop | Out-Null
Note 'lock-scan.txt' $scan
$eyes = [regex]::Match($scan, 'the eyes at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)')
$far = @([regex]::Matches($scan, '\n\s+(\S+) at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\): ([\d.]+) m') | Where-Object { [double]$_.Groups[5].Value -gt 10 })
if ($eyes.Success -and $far.Count) {
    $mx = ($far | ForEach-Object { [double]$_.Groups[2].Value } | Measure-Object -Average).Average
    $my = ($far | ForEach-Object { [double]$_.Groups[3].Value } | Measure-Object -Average).Average
    $yaw = [Math]::Atan2($my - [double]$eyes.Groups[2].Value, $mx - [double]$eyes.Groups[1].Value) * 180 / [Math]::PI
    $at = ((Ask 'mevr qa status') -split "`n" | Where-Object { $_ -match '^\s*\{' } | Select-Object -First 1 | ConvertFrom-Json).place
    Note 'turn.txt' (Ask ('mevr qa place {0:F0} {1:F0} {2:F0} {3:F1}' -f $at.x, $at.y, ($at.z + 5), $yaw))
    Start-Sleep -Seconds 2
} else { Say 'no soldiers in the scan to turn to' }

Say "replay: the $kind gestures"
& "$W\tools\replay.ps1" -Path $rec -Inputs | Out-Null
$t0 = Get-Date
Start-Sleep -Milliseconds 2200
Note 'lock-before-lift.txt' (Ask 'mevr powerwheel lock')
& "$W\tools\snapshot.ps1" -Count 1 -Delay 1.6 -Tag "$kind-lift" *> (Join-Path $out 'snap-lift.txt')
while (((Get-Date) - $t0).TotalSeconds -lt 51) { Start-Sleep -Milliseconds 500 }
& "$W\tools\replay.ps1" -Stop | Out-Null
Note 'after.txt' (Ask "mevr powerwheel $kind")
Note 'roster-after.txt' (Ask 'mevr powerwheel roster')
Note 'lock-after.txt' (Ask 'mevr powerwheel lock')

Say 'done with the gestures'
